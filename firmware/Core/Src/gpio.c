/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    gpio.c
  * @brief   This file provides code for the configuration
  *          of all used GPIO pins.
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
#include "gpio.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/*----------------------------------------------------------------------------*/
/* Configure GPIO                                                             */
/*----------------------------------------------------------------------------*/
/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

void gpio_mode(GPIO_TypeDef *port, uint32_t pins, uint32_t mode)
{
  for (uint32_t pin = 1u; pin != 0u && pin <= pins; pin <<= 1)
    if ((pins & pin) != 0u)
      LL_GPIO_SetPinMode(port, pin, mode);
}

void gpio_af(GPIO_TypeDef *port, uint32_t pins, uint32_t af)
{
  for (uint32_t pin = 1u; pin != 0u && pin <= pins; pin <<= 1)
  {
    if ((pins & pin) == 0u)
      continue;
    if (pin < LL_GPIO_PIN_8)
      LL_GPIO_SetAFPin_0_7(port, pin, af);
    else
      LL_GPIO_SetAFPin_8_15(port, pin, af);
    LL_GPIO_SetPinMode(port, pin, LL_GPIO_MODE_ALTERNATE);
  }
}

void MX_GPIO_Init(void)
{
  LL_IOP_GRP1_EnableClock(LL_IOP_GRP1_PERIPH_GPIOA | LL_IOP_GRP1_PERIPH_GPIOB | LL_IOP_GRP1_PERIPH_GPIOC);

  LL_GPIO_ResetOutputPin(GPIOA, LD4_Pin | ADC_MARK_Pin);
  LL_GPIO_SetOutputPin(SD_CS_GPIO_Port, SD_CS_Pin);
  LL_GPIO_ResetOutputPin(GPIOB, DBG_TRIG_Pin | PROBE_TASK_Pin | PROBE_LONG_Pin | PROBE_REACT_Pin);

  LL_GPIO_SetPinPull(B1_GPIO_Port, B1_Pin, LL_GPIO_PULL_UP);
  LL_GPIO_SetPinMode(B1_GPIO_Port, B1_Pin, LL_GPIO_MODE_INPUT);
  LL_EXTI_SetEXTISource(LL_EXTI_CONFIG_PORTC, LL_EXTI_CONFIG_LINE13);
  LL_EXTI_EnableFallingTrig_0_31(LL_EXTI_LINE_13);
  LL_EXTI_EnableIT_0_31(LL_EXTI_LINE_13);

  gpio_mode(GPIOA, LD4_Pin | ADC_MARK_Pin, LL_GPIO_MODE_OUTPUT);
  gpio_mode(GPIOB, SD_CS_Pin | DBG_TRIG_Pin | PROBE_TASK_Pin | PROBE_LONG_Pin | PROBE_REACT_Pin, LL_GPIO_MODE_OUTPUT);

  NVIC_SetPriority(EXTI4_15_IRQn, 1);
  NVIC_EnableIRQ(EXTI4_15_IRQn);
}

/* USER CODE BEGIN 2 */

/* USER CODE END 2 */
