/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    i2c.c
  * @brief   This file provides code for the configuration
  *          of the I2C instances.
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
#include "i2c.h"
#include "gpio.h"

/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

void MX_I2C1_Init(void)
{
  LL_GPIO_SetPinOutputType(GPIOB, LL_GPIO_PIN_8 | LL_GPIO_PIN_9, LL_GPIO_OUTPUT_OPENDRAIN);
  gpio_af(GPIOB, LL_GPIO_PIN_8 | LL_GPIO_PIN_9, LL_GPIO_AF_6);
  LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_I2C1);
  LL_I2C_Disable(I2C1);
  LL_I2C_SetTiming(I2C1, 0x10805D88);
  LL_I2C_EnableAnalogFilter(I2C1);
  LL_I2C_SetDigitalFilter(I2C1, 0);
  LL_I2C_Enable(I2C1);
}

/* USER CODE BEGIN 1 */

/* USER CODE END 1 */

