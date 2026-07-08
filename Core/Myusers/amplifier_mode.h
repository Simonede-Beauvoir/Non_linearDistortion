#ifndef __AMPLIFIER_MODE_H
#define __AMPLIFIER_MODE_H

#include "main.h"
#include <stdint.h>

/**
 * 屏幕返回值与模式枚举值一一对应：
 *
 * 0：正常
 * 1：顶部失真
 * 2：底部失真
 * 3：双向失真
 * 4：交越失真
 */
typedef enum
{
    AMP_MODE_NORMAL = 0,
    AMP_MODE_TOP_CLIP,
    AMP_MODE_BOTTOM_CLIP,
    AMP_MODE_BIDIRECTIONAL_CLIP,
    AMP_MODE_CROSSOVER,

    AMP_MODE_COUNT
} AmplifierMode_t;


/* 模式切换后，等待模拟电路稳定的时间 */
#define AMP_MODE_SETTLE_TIME_MS    300U


/**
 * @brief 初始化放大器模式控制，默认进入正常模式
 */
void AmplifierMode_Init(void);


/**
 * @brief 切换放大器输出模式
 *
 * @param mode 目标模式
 * @return HAL_OK：切换成功
 *         HAL_ERROR：模式参数非法
 */
HAL_StatusTypeDef AmplifierMode_Set(AmplifierMode_t mode);


/**
 * @brief 获取当前模式
 */
AmplifierMode_t AmplifierMode_Get(void);


/**
 * @brief 判断模式切换后的模拟电路是否已经稳定
 *
 * @return 1：已经稳定，可以进行THD采样
 *         0：尚未稳定
 */
uint8_t AmplifierMode_IsStable(void);


/**
 * @brief 获取模式对应的英文名称
 */
const char *AmplifierMode_GetName(AmplifierMode_t mode);

#endif