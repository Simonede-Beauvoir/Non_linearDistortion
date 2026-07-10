#include "amplifier_mode.h"


/*
 * ============================================================
 * 输出级继电器逻辑
 * ============================================================
 * 根据实测：
 * JB = RESET -> AB类
 * JB = SET   -> B类，产生交越失真
 *
 * 如果实测逻辑相反，只需要交换下面两个宏。
 */
#define JB_AB_LEVEL    GPIO_PIN_RESET
#define JB_B_LEVEL     GPIO_PIN_SET


/*
 * ============================================================
 * BIDIR_CTRL 逻辑
 * ============================================================
 * RESET：AO3400A关闭，正常增益
 * SET：  AO3400A导通，高增益，产生双向失真
 */
#define BIDIR_NORMAL_LEVEL     GPIO_PIN_RESET
#define BIDIR_HIGH_GAIN_LEVEL  GPIO_PIN_SET


/*
 * ============================================================
 * 74HC4051 偏置支路选择逻辑
 * ============================================================
 *
 * 硬件连接：
 *
 * PD0 -> 74HC4051 S0
 * PD1 -> 74HC4051 S1
 * PD2 -> 74HC4051 S2
 *
 * 74HC4051 公共端 COM/Z 接 GND
 *
 * Y1 -> T_CTL，对应顶部失真偏置支路
 * Y2 -> N_CTL，对应正常偏置支路
 * Y4 -> B_CTL，对应底部失真偏置支路
 *
 * 4051 通道选择规则：
 *
 * S2 S1 S0 = 0 0 1 -> Y1
 * S2 S1 S0 = 0 1 0 -> Y2
 * S2 S1 S0 = 1 0 0 -> Y4
 *
 * 注意：
 * PD0 / PD1 / PD2 现在不再直接接 T_CTL / N_CTL / B_CTL，
 * 而是作为 74HC4051 的地址控制脚。
 *
 * 因此 CubeMX 中 PD0 / PD1 / PD2 应配置为：
 * Output Push Pull
 * No pull-up and no pull-down
 * Low speed
 */


/*
 * 如果你在 CubeMX 中还保留原来的标签：
 *
 * PD0 -> T_CTL
 * PD1 -> N_CTL
 * PD2 -> B_CTL
 *
 * 那么这里直接复用原来的宏即可。
 *
 * 实际含义已经变为：
 * T_CTL_Pin -> 4051_S0
 * N_CTL_Pin -> 4051_S1
 * B_CTL_Pin -> 4051_S2
 */

#define MUX_CH_TOP          1U    /* Y1：T_CTL */
#define MUX_CH_NORMAL       2U    /* Y2：N_CTL */
#define MUX_CH_BOTTOM       4U    /* Y4：B_CTL */


/*
 * 当前模式。
 * 初始化前先放置一个非法值，确保 Init 时会真正执行切换。
 */
static AmplifierMode_t current_mode = AMP_MODE_COUNT;


/* 最近一次切换模式的时间 */
static uint32_t mode_change_tick = 0U;


/**
 * @brief  选择 74HC4051 的通道
 * @param  channel: 0~7，对应 Y0~Y7
 * @retval 无
 */
static void Mux4051_Select(uint8_t channel)
{
    channel &= 0x07U;

    /*
     * channel bit0 -> S0
     * channel bit1 -> S1
     * channel bit2 -> S2
     */
    HAL_GPIO_WritePin(MUX_S0_GPIO_Port,
                      MUX_S0_Pin,
                      (channel & 0x01U) ? GPIO_PIN_SET : GPIO_PIN_RESET);

    HAL_GPIO_WritePin(MUX_S1_GPIO_Port,
                      MUX_S1_Pin,
                      (channel & 0x02U) ? GPIO_PIN_SET : GPIO_PIN_RESET);

    HAL_GPIO_WritePin(MUX_S2_GPIO_Port,
                      MUX_S2_Pin,
                      (channel & 0x04U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}


/**
 * @brief 选择顶部失真的 Q2 静态工作点
 *
 * 4051 选择 Y1：
 * S2 S1 S0 = 0 0 1
 *
 * Y1 接 GND，T_CTL 支路被选中。
 */
static void Bias_SelectTop(void)
{
    Mux4051_Select(MUX_CH_TOP);
}


/**
 * @brief 选择正常静态工作点
 *
 * 4051 选择 Y2：
 * S2 S1 S0 = 0 1 0
 *
 * Y2 接 GND，N_CTL 支路被选中。
 */
static void Bias_SelectNormal(void)
{
    Mux4051_Select(MUX_CH_NORMAL);
}


/**
 * @brief 选择底部失真的 Q2 静态工作点
 *
 * 4051 选择 Y4：
 * S2 S1 S0 = 1 0 0
 *
 * Y4 接 GND，B_CTL 支路被选中。
 */
static void Bias_SelectBottom(void)
{
    Mux4051_Select(MUX_CH_BOTTOM);
}


/**
 * @brief 设置 Q2 正常增益
 */
static void Gain_SetNormal(void)
{
    HAL_GPIO_WritePin(BIDIR_CTRL_GPIO_Port,
                      BIDIR_CTRL_Pin,
                      BIDIR_NORMAL_LEVEL);
}


/**
 * @brief 设置 Q2 高增益
 */
static void Gain_SetHigh(void)
{
    HAL_GPIO_WritePin(BIDIR_CTRL_GPIO_Port,
                      BIDIR_CTRL_Pin,
                      BIDIR_HIGH_GAIN_LEVEL);
}


/**
 * @brief 设置输出级为 AB 类
 */
static void OutputStage_SetAB(void)
{
    HAL_GPIO_WritePin(JB_GPIO_Port,
                      JB_Pin,
                      JB_AB_LEVEL);
}


/**
 * @brief 设置输出级为 B 类
 */
static void OutputStage_SetB(void)
{
    HAL_GPIO_WritePin(JB_GPIO_Port,
                      JB_Pin,
                      JB_B_LEVEL);
}


/**
 * @brief 放大器模式控制初始化
 */
void AmplifierMode_Init(void)
{
    current_mode = AMP_MODE_COUNT;

    (void)AmplifierMode_Set(AMP_MODE_NORMAL);
}


/**
 * @brief  设置放大器模式
 * @param  mode: 目标模式
 * @retval HAL_OK / HAL_ERROR
 */
HAL_StatusTypeDef AmplifierMode_Set(AmplifierMode_t mode)
{
    if ((uint32_t)mode >= (uint32_t)AMP_MODE_COUNT)
    {
        return HAL_ERROR;
    }

    /*
     * 如果当前已经是该模式，不重复动作。
     * 可以避免继电器反复吸合。
     */
    if (mode == current_mode)
    {
        return HAL_OK;
    }

    /*
     * 每次切换前，先恢复成较安全的状态：
     *
     * 1. 关闭 Q2 高增益；
     * 2. 输出级恢复 AB 类；
     *
     * 然后再设置目标模式。
     */
    Gain_SetNormal();
    OutputStage_SetAB();

    switch (mode)
    {
        case AMP_MODE_NORMAL:
        {
            /*
             * 正常模式：
             * Y2 -> N_CTL 接地
             * 正常增益
             * AB 类输出级
             */
            Bias_SelectNormal();
            break;
        }

        case AMP_MODE_TOP_CLIP:
        {
            /*
             * 顶部失真：
             * Y1 -> T_CTL 接地
             * 正常增益
             * AB 类输出级
             */
            Bias_SelectTop();
            break;
        }

        case AMP_MODE_BOTTOM_CLIP:
        {
            /*
             * 底部失真：
             * Y4 -> B_CTL 接地
             * 正常增益
             * AB 类输出级
             */
            Bias_SelectBottom();
            break;
        }

        case AMP_MODE_BIDIRECTIONAL_CLIP:
        {
            /*
             * 双向失真：
             * Y2 -> N_CTL 接地
             * Q2 高增益
             * AB 类输出级
             */
            Bias_SelectNormal();
            Gain_SetHigh();
            break;
        }

        case AMP_MODE_CROSSOVER:
        {
            /*
             * 交越失真：
             * Y2 -> N_CTL 接地
             * 正常增益
             * B 类输出级
             */
            Bias_SelectNormal();
            OutputStage_SetB();
            break;
        }

        default:
        {
            return HAL_ERROR;
        }
    }

    current_mode = mode;
    mode_change_tick = HAL_GetTick();

    return HAL_OK;
}


/**
 * @brief 获取当前模式
 */
AmplifierMode_t AmplifierMode_Get(void)
{
    return current_mode;
}


/**
 * @brief 判断模式切换后是否已经稳定
 */
uint8_t AmplifierMode_IsStable(void)
{
    uint32_t elapsed_time;

    elapsed_time = HAL_GetTick() - mode_change_tick;

    if (elapsed_time >= AMP_MODE_SETTLE_TIME_MS)
    {
        return 1U;
    }

    return 0U;
}


/**
 * @brief 获取模式名称字符串
 */
const char *AmplifierMode_GetName(AmplifierMode_t mode)
{
    switch (mode)
    {
        case AMP_MODE_NORMAL:
            return "Normal";

        case AMP_MODE_TOP_CLIP:
            return "Top Clip";

        case AMP_MODE_BOTTOM_CLIP:
            return "Bottom Clip";

        case AMP_MODE_BIDIRECTIONAL_CLIP:
            return "Bidirectional";

        case AMP_MODE_CROSSOVER:
            return "Crossover";

        default:
            return "Unknown";
    }
}