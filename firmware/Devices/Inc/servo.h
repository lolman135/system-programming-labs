#ifndef SERVO_H
#define SERVO_H

#include <stdint.h>
#include "hw_pwm.h"

#define SERVO_US_MIN 1000u
#define SERVO_US_MAX 2000u
#define SERVO_SWEEP_DEG 180u

typedef struct
{
  const hw_pwm_t *pwm;
  uint8_t ch;
  uint16_t min_deg;
  uint16_t max_deg;
  uint16_t deg;
} servo_t;

uint16_t servo_deg_to_us(uint16_t deg);
uint16_t servo_us_to_deg(uint16_t us);
hw_status_t servo_init(servo_t *s, const hw_pwm_t *pwm, uint8_t ch, uint16_t min_deg, uint16_t max_deg, uint16_t start_deg);
hw_status_t servo_set_deg(servo_t *s, int32_t deg);
hw_status_t servo_verify(const servo_t *s, uint16_t *pulse_us);

#endif
