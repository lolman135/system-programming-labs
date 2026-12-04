#ifndef TRACK_H
#define TRACK_H

#include <stdbool.h>
#include <stdint.h>

#define TRACK_DEAD_BAND_PM 30
#define TRACK_PM_PER_DEG 20
#define TRACK_MAX_STEP_DEG 8
#define TRACK_NIGHT_LUX 20u
#define TRACK_DAY_LUX 40u
#define TRACK_NIGHT_HOLD_MS 10000u
#define TRACK_DAY_HOLD_MS 1000u

typedef enum
{
  MODE_AUTO = 0,
  MODE_MANUAL,
  MODE_NIGHT
} track_mode_t;

typedef struct
{
  bool armed;
  uint32_t since;
} track_night_t;

const char *track_mode_str(track_mode_t m);
int32_t track_error_pm(uint32_t pos, uint32_t neg);
int32_t track_step(int32_t err_pm);
uint16_t track_apply(uint16_t deg, int32_t step, uint16_t min, uint16_t max);
track_mode_t track_night_update(track_night_t *n, track_mode_t mode, uint32_t avg_lux, uint32_t now_ms);

#endif
