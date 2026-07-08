/**
  ******************************************************************************
  * @file    tjcHMI.c
  * @brief   陶晶驰串口屏通用驱动库实现 (官方协议版)
  * @note    包含 printf 重定向、官方十六进制协议解析、自动追加结束符等功能
  * 支持从屏幕直接接收字符串 (get "xxx") 和纯数字 (get n0.val)
  ******************************************************************************
  */

#include "tjcHMI.h"
#include "usart.h"   // 引入串口句柄配置
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

// ==========================================
// 硬件接口配置
// ==========================================
// 串口通道宏定义(huart2)
#define TJC_HUART &huart2
extern UART_HandleTypeDef huart2;

// ==========================================
// 内部变量定义
// ==========================================
#define TJC_RX_MAX_LEN 64            // 接收缓冲区的最大长度

// --- 供外部主程序读取的全局变量 ---
char tjc_rx_str[TJC_RX_MAX_LEN]; // 提取出的字符串本体
volatile uint8_t tjc_string_ready = 0;        // 字符串接收完成标志位 (1:完成, 0:未完成)
volatile int32_t tjc_rxNum = 0;              // 提取出的32位有符号纯数字
volatile uint8_t tjc_numFlag = 0;           // 数字接收完成标志位 (1:完成, 0:未完成)

// --- 驱动内部使用的底层变量 ---
uint8_t tjc_rx_buf[TJC_RX_MAX_LEN];  // 存放串口收到的原始十六进制数据的缓冲池
uint8_t tjc_rx_index = 0;            // 当前接收缓冲池的写入索引
uint8_t tjc_rx_temp;                 // 用于存放单次接收的 1 个字节数据

// ==========================================
// 1. printf 串口重定向 (全平台兼容)
// ==========================================
// 注：本库舍弃了 scanf 的重定向，改用非阻塞的中断状态机接收，防止系统死锁。

#ifdef __GNUC__
// GCC 编译器 (适用于 CLion, STM32CubeIDE)
int __io_putchar(int ch) {
    // 防死锁逻辑：若全局中断被屏蔽，将超时时间设为极短，避免卡死 SysTick 定时器
    uint32_t timeout = __get_PRIMASK() ? 1 : HAL_MAX_DELAY;
    HAL_UART_Transmit(TJC_HUART, (uint8_t *)&ch, 1, timeout);
    return ch;
}
#else
// MDK-ARM 编译器 (适用于 Keil5)
int fputc(int ch, FILE *f) {
    uint32_t timeout = __get_PRIMASK() ? 1 : HAL_MAX_DELAY;
    HAL_UART_Transmit(TJC_HUART, (uint8_t *)&ch, 1, timeout);
    return ch;
}
#endif

// ==========================================
// 2. 初始化与接收逻辑 (官方协议解析机)
// ==========================================

/**
  * @brief  初始化串口屏，开启后台接收
  * @note   需在 main 函数的 while(1) 之前调用一次
  */
void tjcHMI_Init(void) {
    tjc_string_ready = 0;
    tjc_numFlag = 0;
    tjc_rx_index = 0;
    memset(tjc_rx_str, 0, TJC_RX_MAX_LEN);

    // 启动第一次中断接收，每次接收 1 个字节放入 tjc_rx_temp
    HAL_UART_Receive_IT(TJC_HUART, &tjc_rx_temp, 1);
}

/**
  * @brief  串口接收中断数据处理函数 (核心解析器)
  * @param  rx_data 接收到的单个字节数据
  * @note   必须在 HAL_UART_RxCpltCallback 中调用
  */
void tjc_FeedRxByte(uint8_t rx_data)
{
    uint8_t frame_len;
    uint8_t str_len;

    /* 防止写入越界 */
    if (tjc_rx_index >= TJC_RX_MAX_LEN)
    {
        tjc_rx_index = 0U;
    }

    /* 保存当前收到的字节 */
    tjc_rx_buf[tjc_rx_index++] = rx_data;

    /*
     * 检查帧结束符：
     * FF FF FF
     */
    if ((tjc_rx_index >= 3U) &&
        (tjc_rx_buf[tjc_rx_index - 1U] == 0xFFU) &&
        (tjc_rx_buf[tjc_rx_index - 2U] == 0xFFU) &&
        (tjc_rx_buf[tjc_rx_index - 3U] == 0xFFU))
    {
        frame_len = tjc_rx_index;

        /*
         * 情况1：官方字符串返回包
         *
         * 格式：
         * 70 + 字符串 + FF FF FF
         */
        if (tjc_rx_buf[0] == 0x70U)
        {
            str_len = frame_len - 4U;

            if (str_len >= TJC_RX_MAX_LEN)
            {
                str_len = TJC_RX_MAX_LEN - 1U;
            }

            memcpy(tjc_rx_str,
                   &tjc_rx_buf[1],
                   str_len);

            tjc_rx_str[str_len] = '\0';
            tjc_string_ready = 1U;
        }

        /*
         * 情况2：官方数字返回包
         *
         * 格式：
         * 71 + 4字节数字 + FF FF FF
         */
        else if ((tjc_rx_buf[0] == 0x71U) &&
                 (frame_len == 8U))
        {
            uint32_t value;

            value =
                ((uint32_t)tjc_rx_buf[1])        |
                ((uint32_t)tjc_rx_buf[2] << 8U)  |
                ((uint32_t)tjc_rx_buf[3] << 16U) |
                ((uint32_t)tjc_rx_buf[4] << 24U);

            tjc_rxNum = (int32_t)value;
            tjc_numFlag = 1U;
        }

        /*
         * 情况3：普通ASCII字符串
         *
         * 格式：
         * 字符串 + FF FF FF
         *
         * 例如：
         * 30 FF FF FF              -> "0"
         * 73 74 61 72 74 FF FF FF  -> "start"
         */
        else
        {
            /* 去掉最后三个FF结束符 */
            str_len = frame_len - 3U;

            if (str_len >= TJC_RX_MAX_LEN)
            {
                str_len = TJC_RX_MAX_LEN - 1U;
            }

            memcpy(tjc_rx_str,
                   tjc_rx_buf,
                   str_len);

            tjc_rx_str[str_len] = '\0';
            tjc_string_ready = 1U;
        }

        /* 当前帧处理完毕 */
        tjc_rx_index = 0U;
    }

    /* 重新启动下一字节接收 */
    HAL_UART_Receive_IT(TJC_HUART,
                        &tjc_rx_temp,
                        1U);
}
uint8_t tjcReadString(char *output, uint16_t output_size)
{
    uint16_t copy_len;
    uint32_t primask;
    if ((output == NULL) || (output_size == 0U))
    {
        return 0U;
    }
    if (tjc_string_ready == 0U)
    {
        return 0U;
    }
    primask = __get_PRIMASK();
    __disable_irq();
    copy_len = (uint16_t)strlen(tjc_rx_str);
    if (copy_len >= output_size)
    {
        copy_len = output_size - 1U;
    }
    memcpy(output, tjc_rx_str, copy_len);
    output[copy_len] = '\0';
    tjc_string_ready = 0U;
    if (primask == 0U)
    {
        __enable_irq();
    }
    return 1U;
}

uint8_t tjcStringEquals(const char *target)
{
    if (target == NULL)
    {
        return 0U;
    }
    if (tjc_string_ready == 0U)
    {
        return 0U;
    }
    if (strcmp(tjc_rx_str, target) == 0)
    {
        return 1U;
    }
    return 0U;
}

// ==========================================
// 3. 发送控制逻辑 (自动追加结束符 \xFF\xFF\xFF)
// ==========================================

/**
  * @brief  向串口屏发送格式化指令
  * @param  format 格式化字符串 (与 printf 用法完全一致)
  */
void tjcPrintf(const char *format, ...) {
    char tmp[128];
    va_list argptr;

    // 解析可变参数，生成最终的字符串
    va_start(argptr, format);
    int len = vsnprintf(tmp, sizeof(tmp), format, argptr);
    va_end(argptr);

    // 格式化失败直接返回
    if (len <= 0) return;

    // 长度截断保护，防止字符串超出发送缓冲区
    if (len >= sizeof(tmp)) {
        len = sizeof(tmp) - 1;
    }

    // 陶晶驰标准结束符 (连续三个 0xFF)
    uint8_t end_cmd[3] = {0xFF, 0xFF, 0xFF};
    uint32_t timeout = __get_PRIMASK() ? 1 : HAL_MAX_DELAY;

    // 先发送指令本体，再紧接着发送结束符
    HAL_UART_Transmit(TJC_HUART, (uint8_t *)tmp, len, timeout);
    HAL_UART_Transmit(TJC_HUART, end_cmd, 3, timeout);
}

// 快捷 API：设置文本内容
void tjcSetText(const char *objName, const char *text) {
    tjcPrintf("%s.txt=\"%s\"", objName, text);
}

// 快捷 API：设置控件的数值 (常用于进度条、数字框)
void tjcSetValue(const char *objName, int32_t val) {
    tjcPrintf("%s.val=%d", objName, val);
}

// 快捷 API：切换当前显示的页面
void tjcChangePage(const char *pageName) {
    tjcPrintf("page %s", pageName);
}

// 快捷 API：触发屏幕上某个控件的点击事件
void tjcClick(const char *objName, uint8_t eventType) {
    tjcPrintf("click %s,%d", objName, eventType);
}

/**
 * @brief UART接收完成回调
 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart == TJC_HUART)
    {
        tjc_FeedRxByte(tjc_rx_temp);
    }
}