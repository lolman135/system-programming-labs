#include "servo.h"

#include <stddef.h>

uint16_t servo_deg_to_us(uint16_t deg)
{
  if (deg > SERVO_SWEEP_DEG)
    deg = SERVO_SWEEP_DEG;
  uint32_t span = SERVO_US_MAX - SERVO_US_MIN;
  return (uint16_t)(SERVO_US_MIN + ((uint32_t)deg * span + SERVO_SWEEP_DEG / 2u) / SERVO_SWEEP_DEG);
}

uint16_t servo_us_to_deg(uint16_t us)
{
  if (us <= SERVO_US_MIN)
    return 0;
  if (us >= SERVO_US_MAX)
    return SERVO_SWEEP_DEG;
  uint32_t span = SERVO_US_MAX - SERVO_US_MIN;
  return (uint16_t)(((uint32_t)(us - SERVO_US_MIN) * SERVO_SWEEP_DEG + span / 2u) / span);
}

hw_status_t servo_init(servo_t *s, const hw_pwm_t *pwm, uint8_t ch, uint16_t min_deg, uint16_t max_deg, uint16_t start_deg)
{
  if (s == NULL || pwm == NULL || min_deg > max_deg || max_deg > SERVO_SWEEP_DEG)
    return HW_EINVAL;
  s->pwm = pwm;
  s->ch = ch;
  s->min_deg = min_deg;
  s->max_deg = max_deg;
  s->deg = min_deg;
  return servo_set_deg(s, start_deg);
}

hw_status_t servo_set_deg(servo_t *s, int32_t deg)
{
  if (s == NULL || s->pwm == NULL)
    return HW_EINVAL;
  if (deg < (int32_t)s->min_deg || deg > (int32_t)s->max_deg)
    return HW_ERANGE;
  hw_status_t st = s->pwm->set_us(s->pwm->ctx, s->ch, servo_deg_to_us((uint16_t)deg));
  if (st == HW_OK)
    s->deg = (uint16_t)deg;
  return st;
}

hw_status_t servo_verify(const servo_t *s, uint16_t *pulse_us)
{
  if (s == NULL || s->pwm == NULL)
    return HW_EINVAL;
  uint16_t us = s->pwm->get_us(s->pwm->ctx, s->ch);
  if (pulse_us != NULL)
    *pulse_us = us;
  if (us != servo_deg_to_us(s->deg))
    return HW_EVERIFY;
  if (us < SERVO_US_MIN || us > SERVO_US_MAX)
    return HW_ERANGE;
  return HW_OK;
}
