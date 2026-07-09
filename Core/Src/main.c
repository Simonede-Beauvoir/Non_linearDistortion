/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "adc.h"
#include "dma.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>

#include "arm_math.h"
#include "delay.h"
#include "amplifier_mode.h"
#include "arm_common_tables.h"
#include "tjcHMI.h"
#include "math.h"

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
int32_t mode;
char THD[20] = {0};
static volatile uint8_t amplifier_stable_debug = 0U;
/* ==================== ==================== */
#define FFT_SIZE                   4096U
#define ADC_DMA_BUFFER_SIZE        (FFT_SIZE * 2U)

// 200MHz / (0 + 1) / (6249 + 1) = 32000Hz
#define TIM2_CLOCK_HZ              200000000.0f
#define TIM2_PRESCALER             0U
#define TIM2_PERIOD                6249U

#define SAMPLE_RATE_HZ             \
(TIM2_CLOCK_HZ /               \
((TIM2_PRESCALER + 1.0f) *     \
(TIM2_PERIOD + 1.0f)))
/* 32kHz??????4096??FFT????????? */
#define FUNDAMENTAL_BIN            128U
#define SECOND_HARMONIC_BIN        256U
#define THIRD_HARMONIC_BIN         384U
#define FOURTH_HARMONIC_BIN        512U
#define FIFTH_HARMONIC_BIN         640U
/*
 * ?????????????????????????
 * ??8???????????62.5Hz??
 */
#define FUNDAMENTAL_SEARCH_WIDTH   8U
/*
 * Hann?????????????????????
 * ?????????��??????????????????2?????
 */
#define HARMONIC_BAND_WIDTH        2U
#define ADC_REFERENCE_VOLTAGE      3.3f
#define ADC_FULL_SCALE             65535.0f

#define ADC_FRONTEND_RATIO         1.0f//ADC??????

/* ADC DMA????????8192??
 * 0??4095???????
 * 4096??8191???????
 *32??????????STM32H7??????*/
__attribute__((section(".dma_buffer")))
__attribute__((aligned(32)))
uint16_t adc_dma_buffer[ADC_DMA_BUFFER_SIZE];
/* FFT?????????????? */
static float32_t fft_input[FFT_SIZE];
static float32_t fft_output[FFT_SIZE];
static float32_t hann_window[FFT_SIZE];

static arm_rfft_fast_instance_f32 fft_instance;

/* DMA??????????????? */
static volatile uint8_t adc_half_ready = 0U;
static volatile uint8_t adc_full_ready = 0U;

/*???��???????????????????FFT????? ?????????��??????��???????*/
static volatile uint8_t fft_discard_blocks = 0U;

/* FFT??????? */
typedef struct
{
  float thd_percent;

  /*ADC??????????*/
  float adc_vpp;

  /* ??ADC????????????????????????*/
  float output_vpp;
  /*???????????????????????????THD????��???��????????��?*/
  float harmonic_magnitude[5];
  uint32_t fundamental_bin;
  float fundamental_frequency;
  uint8_t valid;
} FFT_MeasurementResult_t;

static FFT_MeasurementResult_t fft_result;


volatile uint32_t adc_half_count = 0U;
volatile uint32_t adc_full_count = 0U;
volatile uint32_t fft_call_count = 0U;

volatile uint8_t fft_debug_stage = 0U;

volatile uint16_t adc_debug_min = 0U;
volatile uint16_t adc_debug_max = 0U;

volatile HAL_StatusTypeDef adc_start_status = HAL_ERROR;
volatile HAL_StatusTypeDef tim_start_status = HAL_ERROR;

volatile uint32_t dma_remaining_debug = 0U;


volatile uint32_t tim2_cnt_debug = 0U;
volatile uint32_t tim2_enabled_debug = 0U;

volatile uint32_t adc_started_debug = 0U;

volatile uint32_t adc_error_count = 0U;
volatile uint32_t adc_error_code = 0U;
volatile uint32_t dma_error_code = 0U;

volatile uint32_t adc_buffer_addr_debug = 0U;
volatile HAL_DMA_StateTypeDef dma_state_debug =
    HAL_DMA_STATE_RESET;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MPU_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/**
 * @brief ??????FFT???????
 *
 * CMSIS???FFT????????
 *
 * fft_output[2*k]     = ??k??????
 * fft_output[2*k + 1] = ??k?????
 */
static float FFT_GetBinPower(uint32_t bin)
{
    float real_part;
    float imag_part;

    if ((bin == 0U) || (bin >= (FFT_SIZE / 2U)))
    {
        return 0.0f;
    }

    real_part = fft_output[2U * bin];
    imag_part = fft_output[2U * bin + 1U];

    return real_part * real_part +
           imag_part * imag_part;
}


/**
 * @brief ??????????????????????
 *
 * @param center_bin ???????
 * @param half_width ?????????????????
 */
static float FFT_GetBandPower(uint32_t center_bin,
                              uint32_t half_width)
{
    float total_power = 0.0f;
    uint32_t start_bin;
    uint32_t end_bin;
    uint32_t bin;

    if (center_bin <= half_width)
    {
        start_bin = 1U;
    }
    else
    {
        start_bin = center_bin - half_width;
    }

    end_bin = center_bin + half_width;

    if (end_bin >= (FFT_SIZE / 2U))
    {
        end_bin = FFT_SIZE / 2U - 1U;
    }

    for (bin = start_bin; bin <= end_bin; bin++)
    {
        total_power += FFT_GetBinPower(bin);
    }

    return total_power;
}


/**
 * @brief ??1kHz??????????????????????
 */
static uint32_t FFT_FindFundamentalBin(void)
{
    uint32_t start_bin;
    uint32_t end_bin;
    uint32_t bin;
    uint32_t peak_bin = FUNDAMENTAL_BIN;

    float peak_power = 0.0f;
    float current_power;

    start_bin = FUNDAMENTAL_BIN -
                FUNDAMENTAL_SEARCH_WIDTH;

    end_bin = FUNDAMENTAL_BIN +
              FUNDAMENTAL_SEARCH_WIDTH;

    for (bin = start_bin; bin <= end_bin; bin++)
    {
        current_power = FFT_GetBinPower(bin);

        if (current_power > peak_power)
        {
            peak_power = current_power;
            peak_bin = bin;
        }
    }

    return peak_bin;
}


/**
 * @brief ?????4096??FFT??Hann??
 */
static void FFT_MeasurementInit(void)
{
    uint32_t i;
    float phase;

    if (arm_rfft_fast_init_f32(&fft_instance,
                               FFT_SIZE) != ARM_MATH_SUCCESS)
    {
        Error_Handler();
    }

    /*
     * Hann????
     *
     * w[n] = 0.5 - 0.5*cos(2*pi*n/(N-1))
     */
    for (i = 0U; i < FFT_SIZE; i++)
    {
        phase = 6.2831853071795864769f *
                (float)i /
                (float)(FFT_SIZE - 1U);

        hann_window[i] =
            0.5f - 0.5f * cosf(phase);
    }

    fft_result.valid = 0U;
}


/**
 * @brief ?????4096??????????FFT??THD????
 */
static void FFT_ProcessBlock(const uint16_t *adc_data)
{
    uint32_t i;

    uint32_t adc_sum = 0U;
    uint16_t adc_min = 65535U;
    uint16_t adc_max = 0U;

    float adc_mean;

    uint32_t fundamental_bin;
    uint32_t harmonic_bin[5];

    float harmonic_power[5];
    float harmonic_sum;

    float adc_vpp;

    /*
     * ?????????????????????????��???
     *
     * 4096 ?? 65535 = 268431360??
     * ??????uint32_t??��??
     */
    for (i = 0U; i < FFT_SIZE; i++)
    {
        adc_sum += adc_data[i];

        if (adc_data[i] < adc_min)
        {
            adc_min = adc_data[i];
        }

        if (adc_data[i] > adc_max)
        {
            adc_max = adc_data[i];
        }
    }
    adc_debug_min = adc_min;
    adc_debug_max = adc_max;

    adc_mean = (float)adc_sum /
               (float)FFT_SIZE;


    /*
     * ?????????????????????Hann????
     */
    for (i = 0U; i < FFT_SIZE; i++)
    {
        fft_input[i] =
            ((float)adc_data[i] - adc_mean) *
            hann_window[i];
    }


    /*
     * ???????????4096?????FFT??
     */
    arm_rfft_fast_f32(&fft_instance,
                      fft_input,
                      fft_output,
                      0U);


    /*
     * ?????????1kHz????????????????
     */
    fundamental_bin = FFT_FindFundamentalBin();

    /*
     * ??????????????????????????��?????????
     */
    harmonic_bin[0] = fundamental_bin;
    harmonic_bin[1] = fundamental_bin * 2U;
    harmonic_bin[2] = fundamental_bin * 3U;
    harmonic_bin[3] = fundamental_bin * 4U;
    harmonic_bin[4] = fundamental_bin * 5U;
    /* ??????��???????��???????*/
    if (harmonic_bin[4] >= (FFT_SIZE / 2U))
    {
        fft_result.valid = 0U;
        return;
    }


    /* ???�????????��???????????????? */
    for (i = 0U; i < 5U; i++)
    {
        harmonic_power[i] =
            FFT_GetBandPower(harmonic_bin[i],
                             HARMONIC_BAND_WIDTH);

        fft_result.harmonic_magnitude[i] =
            sqrtf(harmonic_power[i]);
    }

    /* ??????��?????????��???????*/
    if (harmonic_power[0] < 1.0f)
    {
        fft_result.valid = 0U;
        return;
    }


    /* THD = sqrt(P2 + P3 + P4 + P5) / sqrt(P1)=sqrt((P2 + P3 + P4 + P5) / P1) */
    harmonic_sum =
        harmonic_power[1] +
        harmonic_power[2] +
        harmonic_power[3] +
        harmonic_power[4];

    fft_result.thd_percent =
        100.0f *
        sqrtf(harmonic_sum /
              harmonic_power[0]);

    /* ????ADC???????? */
    adc_vpp =
        ((float)adc_max - (float)adc_min) *
        ADC_REFERENCE_VOLTAGE /
        ADC_FULL_SCALE;

    fft_result.adc_vpp = adc_vpp;

    /* ????????????????????????? */
    if (ADC_FRONTEND_RATIO > 0.0f)
    {
        fft_result.output_vpp =
            adc_vpp / ADC_FRONTEND_RATIO;
    }
    else
    {
        fft_result.output_vpp = 0.0f;
    }


    fft_result.fundamental_bin =
        fundamental_bin;

    fft_result.fundamental_frequency =
        (float)fundamental_bin *
        SAMPLE_RATE_HZ /
        (float)FFT_SIZE;

    fft_result.valid = 1U;
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */


  /* USER CODE END 1 */

  /* MPU Configuration--------------------------------------------------------*/
  MPU_Config();

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_ADC1_Init();
  MX_TIM2_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
    AmplifierMode_Init();
    tjcHMI_Init();
    FFT_MeasurementInit();

  tjcSetText("t2","Ready");
    tjcSetText("t4", "0");
  HAL_Delay(100);
  tjcClick("bt0",1);

  AmplifierMode_Set(0);

  if (HAL_ADCEx_Calibration_Start(&hadc1,ADC_CALIB_OFFSET,ADC_SINGLE_ENDED)!=HAL_OK) {
      Error_Handler();
  }
    /**ADC|DMA开启以后再开启TIM2**/
    adc_buffer_addr_debug =
    (uint32_t)&adc_dma_buffer[0];

    adc_start_status =
        HAL_ADC_Start_DMA(&hadc1,
                          (uint32_t *)adc_dma_buffer,
                          ADC_DMA_BUFFER_SIZE);

    if (adc_start_status != HAL_OK)
    {
        Error_Handler();
    }

    tim_start_status =
        HAL_TIM_Base_Start(&htim2);

    if (tim_start_status != HAL_OK)
    {
        Error_Handler();
    }
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
      tim2_cnt_debug =
    __HAL_TIM_GET_COUNTER(&htim2);

      tim2_enabled_debug =
          ((TIM2->CR1 & TIM_CR1_CEN) != 0U) ? 1U : 0U;

      adc_started_debug =
          ((ADC1->CR & ADC_CR_ADSTART) != 0U) ? 1U : 0U;

      if (hadc1.DMA_Handle != NULL)
      {
          dma_remaining_debug =
              __HAL_DMA_GET_COUNTER(hadc1.DMA_Handle);
          dma_state_debug =
        HAL_DMA_GetState(hadc1.DMA_Handle);


      }
      if (tjc_numFlag == 1U) {
          int32_t new_mode;
          new_mode = tjc_rxNum;
          tjc_numFlag = 0U;

          if ((new_mode >=0)&&(new_mode <AMP_MODE_COUNT)) {
              if (AmplifierMode_Set((AmplifierMode_t)new_mode) == HAL_OK) {
                  mode = new_mode;
                  tjcSetText("t2","Run");
                  /** 模式切换后丢弃一个FFT数据块，等待模拟电路稳定*/
                  fft_discard_blocks = 1U;
                  fft_result.valid = 0U;
              }
          }

      }
    /*========================================================
       DMA 0-4095
    ========================================================*/
      if (adc_half_ready == 1U)
      {
          adc_half_ready = 0U;
          fft_debug_stage = 1U;

          if (fft_discard_blocks > 0U)
          {
              fft_discard_blocks--;
              fft_debug_stage = 2U;
          }
          else
          {
              fft_debug_stage = 3U;
              fft_call_count++;

              FFT_ProcessBlock(&adc_dma_buffer[0]);

              if (fft_result.valid == 1U)
              {
                  fft_debug_stage = 4U;

                  snprintf(THD,
                           sizeof(THD),
                           "%.1f%%",
                           fft_result.thd_percent);

                  tjcSetText("t4", THD);
                  tjcSetText("t2", "FFT_OK");
              }
              else
              {
                  fft_debug_stage = 5U;
                  tjcSetText("t2", "FFT_INVALID");
              }
          }
      }
    /** ========================================================
      DMA 4096-8191
    ========================================================*/
      if (adc_full_ready == 1U)
      {
          adc_full_ready = 0U;
          fft_debug_stage = 11U;

          if (fft_discard_blocks > 0U)
          {
              fft_discard_blocks--;
              fft_debug_stage = 12U;
          }
          else
          {
              fft_debug_stage = 13U;
              fft_call_count++;

              FFT_ProcessBlock(&adc_dma_buffer[FFT_SIZE]);

              if (fft_result.valid == 1U)
              {
                  fft_debug_stage = 14U;

                  snprintf(THD,
                           sizeof(THD),
                           "%.1f%%",
                           fft_result.thd_percent);

                  tjcSetText("t4", THD);
                  tjcSetText("t2", "FFT_OK");
              }
              else
              {
                  fft_debug_stage = 15U;
                  tjcSetText("t2", "FFT_INVALID");
              }
          }
      }

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }

  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Supply configuration update enable
  */
  HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);

  /** Configure the main internal regulator output voltage
  */
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  while(!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) {}

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 2;
  RCC_OscInitStruct.PLL.PLLN = 64;
  RCC_OscInitStruct.PLL.PLLP = 2;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;
  RCC_OscInitStruct.PLL.PLLRGE = RCC_PLL1VCIRANGE_3;
  RCC_OscInitStruct.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
  RCC_OscInitStruct.PLL.PLLFRACN = 0;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2
                              |RCC_CLOCKTYPE_D3PCLK1|RCC_CLOCKTYPE_D1PCLK1;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.SYSCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB3CLKDivider = RCC_APB3_DIV2;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_APB1_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_APB2_DIV2;
  RCC_ClkInitStruct.APB4CLKDivider = RCC_APB4_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        adc_error_count++;

        adc_error_code =
            HAL_ADC_GetError(hadc);

        if (hadc->DMA_Handle != NULL)
        {
            dma_error_code =
                HAL_DMA_GetError(hadc->DMA_Handle);
        }
    }
}

void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        adc_half_count++;
        adc_half_ready = 1U;
    }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        adc_full_count++;
        adc_full_ready = 1U;
    }
}

/* USER CODE END 4 */

 /* MPU Configuration */

void MPU_Config(void)
{
  MPU_Region_InitTypeDef MPU_InitStruct = {0};

  /* Disables the MPU */
  HAL_MPU_Disable();

  /** Initializes and configures the Region and the memory to be protected
  */
  MPU_InitStruct.Enable = MPU_REGION_ENABLE;
  MPU_InitStruct.Number = MPU_REGION_NUMBER0;
  MPU_InitStruct.BaseAddress = 0x0;
  MPU_InitStruct.Size = MPU_REGION_SIZE_4GB;
  MPU_InitStruct.SubRegionDisable = 0x87;
  MPU_InitStruct.TypeExtField = MPU_TEX_LEVEL0;
  MPU_InitStruct.AccessPermission = MPU_REGION_NO_ACCESS;
  MPU_InitStruct.DisableExec = MPU_INSTRUCTION_ACCESS_DISABLE;
  MPU_InitStruct.IsShareable = MPU_ACCESS_SHAREABLE;
  MPU_InitStruct.IsCacheable = MPU_ACCESS_NOT_CACHEABLE;
  MPU_InitStruct.IsBufferable = MPU_ACCESS_NOT_BUFFERABLE;

  HAL_MPU_ConfigRegion(&MPU_InitStruct);
  /* Enables the MPU */
  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);

}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
