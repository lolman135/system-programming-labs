#ifndef PLATFORM_H
#define PLATFORM_H

#include "bus_i2c.h"
#include "bus_spi.h"
#include "hw_adc.h"
#include "hw_pwm.h"
#include "hw_sys.h"

void platform_init(void);
void platform_stack_paint(void);
void platform_uart_irq(void);
void platform_button_irq(void);
const bus_i2c_t *platform_i2c(void);
const bus_spi_t *platform_spi(void);
const hw_adc_t *platform_adc(void);
const hw_pwm_t *platform_pwm(void);
const hw_time_t *platform_time(void);
const hw_console_t *platform_console(void);
const hw_board_t *platform_board(void);

#endif
