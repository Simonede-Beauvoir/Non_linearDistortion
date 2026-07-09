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
#define JB_AB_LEVEL    GPIO_PIN_RESET
#define JB_B_LEVEL     GPIO_PIN_SET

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


/*
 * ============================================================
 * Q2 偏置支路选择逻辑
 * ============================================================
 * T_CTL / N_CTL / B_CTL 必须配置为开漏输出。
 *
 * GPIO_PIN_RESET -> 开漏导通，该支路接地，参与偏置
 * GPIO_PIN_SET   -> 开漏关闭，该支路释放，高阻
 */
#define BIAS_GPIO_PORT      T_CTL_GPIO_Port

#define BIAS_TOP_PIN        T_CTL_Pin
#define BIAS_NORMAL_PIN     N_CTL_Pin
#define BIAS_BOTTOM_PIN     B_CTL_Pin

#define BIAS_ALL_PINS       (BIAS_TOP_PIN | BIAS_NORMAL_PIN | BIAS_BOTTOM_PIN)


static void Bias_SelectPin(uint16_t selected_pin)
{
    uint32_t bsrr;
    uint16_t released_pins;

    if ((selected_pin != BIAS_TOP_PIN) &&
        (selected_pin != BIAS_NORMAL_PIN) &&
        (selected_pin != BIAS_BOTTOM_PIN))
    {
        return;
    }

    /*
     * 未选中的支路：ODR = 1，开漏释放，高阻
     * 选中的支路：  ODR = 0，开漏导通，接地
     *
     * BSRR低16位写1：置位
     * BSRR高16位写1：复位
     */
    released_pins = (uint16_t)(BIAS_ALL_PINS & (uint16_t)(~selected_pin));

    bsrr = (uint32_t)released_pins;
    bsrr |= ((uint32_t)selected_pin << 16U);

    BIAS_GPIO_PORT->BSRR = bsrr;
}


static void Bias_SelectTop(void)
{
    Bias_SelectPin(BIAS_TOP_PIN);
}


static void Bias_SelectNormal(void)
{
    Bias_SelectPin(BIAS_NORMAL_PIN);
}


static void Bias_SelectBottom(void)
{
    Bias_SelectPin(BIAS_BOTTOM_PIN);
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
    current_mode = AMP_MODE_COUNT;

    (void)AmplifierMode_Set(AMP_MODE_NORMAL);
}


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