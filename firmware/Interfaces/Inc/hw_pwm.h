#ifndef HW_PWM_H
#define HW_PWM_H

#include <stdint.h>
#include "hw_status.h"

typedef struct
{
  void *ctx;
  hw_status_t (*start)(void *ctx);
  hw_status_t (*set_us)(void *ctx, uint8_t ch, uint16_t pulse_us);
  uint16_t (*get_us)(void *ctx, uint8_t ch);
  uint32_t (*period_us)(void *ctx);
} hw_pwm_t;

#endif
