#ifndef APP_H
#define APP_H

#include "bus_i2c.h"
#include "bus_spi.h"
#include "hw_adc.h"
#include "hw_pwm.h"
#include "hw_sys.h"

#define APP_FW_NAME "heliostat-lr3"


typedef struct
{
  const bus_i2c_t *i2c;
  const bus_spi_t *spi;
  const hw_adc_t *adc;
  const hw_pwm_t *pwm;
  const hw_time_t *time;
  const hw_console_t *con;
  const hw_board_t *board;
} app_hw_t;

void app_init(const app_hw_t *hw);
void app_poll(void);

#endif
