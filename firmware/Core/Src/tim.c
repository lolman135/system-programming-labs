/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    tim.c
  * @brief   This file provides code for the configuration
  *          of the TIM instances.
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
#include "tim.h"
#include "gpio.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

void MX_TIM3_Init(void)
{
  LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_TIM3);
  LL_TIM_SetPrescaler(TIM3, 47);
  LL_TIM_SetAutoReload(TIM3, 19999);
  LL_TIM_EnableARRPreload(TIM3);
  LL_TIM_OC_SetMode(TIM3, LL_TIM_CHANNEL_CH1, LL_TIM_OCMODE_PWM1);
  LL_TIM_OC_SetMode(TIM3, LL_TIM_CHANNEL_CH2, LL_TIM_OCMODE_PWM1);
  LL_TIM_OC_EnablePreload(TIM3, LL_TIM_CHANNEL_CH1);
  LL_TIM_OC_EnablePreload(TIM3, LL_TIM_CHANNEL_CH2);
  LL_TIM_OC_SetCompareCH1(TIM3, 1500);
  LL_TIM_OC_SetCompareCH2(TIM3, 1500);
  LL_TIM_GenerateEvent_UPDATE(TIM3);
  gpio_af(GPIOA, LL_GPIO_PIN_6 | LL_GPIO_PIN_7, LL_GPIO_AF_1);
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

