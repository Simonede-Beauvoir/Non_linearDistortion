#include "amplifier_mode.h"
/*
 * ============================================================
 * 输出级继电器逻辑
 * ============================================================
 * JB = SET   -> 继电器吸合，AB类
 * JB = RESET -> 继电器释放，B类，产生交越失真
 *
 * 如果实测逻辑相反，只需要交换下面两个宏。
 */
#define JB_AB_LEVEL    GPIO_PIN_SET
#define JB_B_LEVEL     GPIO_PIN_RESET

/*
 * BIDIR_CTRL逻辑：
 * RESET：AO3400A关闭，正常增益
 * SET：AO3400A导通，高增益，产生双向失真
 */
#define BIDIR_NORMAL_LEVEL    GPIO_PIN_RESET
#define BIDIR_HIGH_GAIN_LEVEL GPIO_PIN_SET


/*
 * 当前模式。
 * 初始化前先放置一个非法值，确保Init时会真正执行切换。
 */
static AmplifierMode_t current_mode = AMP_MODE_COUNT;

/* 最近一次切换模式的时间 */
static uint32_t mode_change_tick = 0U;


/**
 * @brief 选择顶部失真的Q2静态工作点
 *
 * 控制顺序：
 * 1. 先把新支路T_CTL拉低；
 * 2. 再释放其他支路。
 *
 * 避免切换过程中三个偏置支路同时断开。
 */
static void Bias_SelectTop(void)
{
    /* 选中顶部支路 */
    HAL_GPIO_WritePin(T_CTL_GPIO_Port,
                      T_CTL_Pin,
                      GPIO_PIN_RESET);

    /* 释放另外两个支路 */
    HAL_GPIO_WritePin(N_CTL_GPIO_Port,
                      N_CTL_Pin,
                      GPIO_PIN_SET);

    HAL_GPIO_WritePin(B_CTL_GPIO_Port,
                      B_CTL_Pin,
                      GPIO_PIN_SET);
}


/**
 * @brief 选择正常静态工作点
 */
static void Bias_SelectNormal(void)
{
    /* 先选中正常支路 */
    HAL_GPIO_WritePin(N_CTL_GPIO_Port,
                      N_CTL_Pin,
                      GPIO_PIN_RESET);

    /* 再释放其他支路 */
    HAL_GPIO_WritePin(T_CTL_GPIO_Port,
                      T_CTL_Pin,
                      GPIO_PIN_SET);

    HAL_GPIO_WritePin(B_CTL_GPIO_Port,
                      B_CTL_Pin,
                      GPIO_PIN_SET);
}


/**
 * @brief 选择底部失真的Q2静态工作点
 */
static void Bias_SelectBottom(void)
{
    /* 先选中底部支路 */
    HAL_GPIO_WritePin(B_CTL_GPIO_Port,
                      B_CTL_Pin,
                      GPIO_PIN_RESET);

    /* 再释放其他支路 */
    HAL_GPIO_WritePin(T_CTL_GPIO_Port,
                      T_CTL_Pin,
                      GPIO_PIN_SET);

    HAL_GPIO_WritePin(N_CTL_GPIO_Port,
                      N_CTL_Pin,
                      GPIO_PIN_SET);
}


/**
 * @brief 设置Q2正常增益
 */
static void Gain_SetNormal(void)
{
    HAL_GPIO_WritePin(BIDIR_CTRL_GPIO_Port,
                      BIDIR_CTRL_Pin,
                      BIDIR_NORMAL_LEVEL);
}


/**
 * @brief 设置Q2高增益
 */
static void Gain_SetHigh(void)
{
    HAL_GPIO_WritePin(BIDIR_CTRL_GPIO_Port,
                      BIDIR_CTRL_Pin,
                      BIDIR_HIGH_GAIN_LEVEL);
}


/**
 * @brief 设置输出级为AB类
 */
static void OutputStage_SetAB(void)
{
    HAL_GPIO_WritePin(JB_GPIO_Port,
                      JB_Pin,
                      JB_AB_LEVEL);
}


/**
 * @brief 设置输出级为B类
 */
static void OutputStage_SetB(void)
{
    HAL_GPIO_WritePin(JB_GPIO_Port,
                      JB_Pin,
                      JB_B_LEVEL);
}


void AmplifierMode_Init(void)
{
    /*
     * 上电先关闭高增益，避免Q2产生严重削顶。
     */
    Gain_SetNormal();

    /*
     * 默认使用AB类输出，减小交越失真。
     */
    OutputStage_SetAB();

    /*
     * 默认选择正常静态工作点。
     */
    Bias_SelectNormal();

    current_mode = AMP_MODE_NORMAL;
    mode_change_tick = HAL_GetTick();
}


HAL_StatusTypeDef AmplifierMode_Set(AmplifierMode_t mode)
{
    if (mode >= AMP_MODE_COUNT)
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
     * 1. 关闭Q2高增益；
     * 2. 输出级恢复AB类。
     *
     * 然后再设置目标模式。
     */
    Gain_SetNormal();
    OutputStage_SetAB();

    switch (mode)
    {
        case AMP_MODE_NORMAL:
        {
            Bias_SelectNormal();
            break;
        }

        case AMP_MODE_TOP_CLIP:
        {
            Bias_SelectTop();
            break;
        }

        case AMP_MODE_BOTTOM_CLIP:
        {
            Bias_SelectBottom();
            break;
        }

        case AMP_MODE_BIDIRECTIONAL_CLIP:
        {
            /*
             * 双向失真：
             * 正常静态工作点 + Q2高增益 + AB类输出级
             */
            Bias_SelectNormal();
            Gain_SetHigh();
            break;
        }

        case AMP_MODE_CROSSOVER:
        {
            /*
             * 交越失真：
             * 正常静态工作点 + 正常增益 + B类输出级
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


AmplifierMode_t AmplifierMode_Get(void)
{
    return current_mode;
}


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