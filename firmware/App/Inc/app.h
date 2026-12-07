#ifndef APP_H
#define APP_H

#include "bus_i2c.h"
#include "bus_spi.h"
#include "hw_adc.h"
#include "hw_pwm.h"
#include "hw_sys.h"

#define APP_FW_NAME "heliostat-lr4"

typedef enum
{
  APP_REQ_OLED = 0,
  APP_REQ_STREAM,
  APP_REQ_LOG,
  APP_REQ_FILL
} app_req_t;

typedef struct
{
  void *ctx;
  bool (*post)(void *ctx, app_req_t req, uint32_t arg);
  bool (*command)(void *ctx, int argc, char **argv);
} app_os_t;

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

void app_init(const app_hw_t *hw, const app_os_t *os);

#endif
