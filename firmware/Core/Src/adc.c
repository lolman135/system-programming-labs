/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    adc.c
  * @brief   This file provides code for the configuration
  *          of the ADC instances.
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
#include "adc.h"
#include "gpio.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

void MX_ADC1_Init(void)
{
  LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_ADC);
  gpio_mode(GPIOA, LDR_TL_Pin | LDR_TR_Pin | LDR_BL_Pin, LL_GPIO_MODE_ANALOG);
  gpio_mode(LDR_BR_GPIO_Port, LDR_BR_Pin, LL_GPIO_MODE_ANALOG);
  LL_ADC_SetClock(ADC1, LL_ADC_CLOCK_SYNC_PCLK_DIV2);
  LL_ADC_SetSamplingTimeCommonChannels(ADC1, LL_ADC_SAMPLINGTIME_COMMON_1, LL_ADC_SAMPLINGTIME_39CYCLES_5);
  LL_ADC_EnableInternalRegulator(ADC1);
  HAL_Delay(1);
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

