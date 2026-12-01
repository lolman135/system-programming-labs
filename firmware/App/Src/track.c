#include "track.h"
#include "fixmath.h"

const char *track_mode_str(track_mode_t m)
{
  if (m == MODE_AUTO)
    return "AUTO";
  if (m == MODE_MANUAL)
    return "MANUAL";
  return "NIGHT";
}

int32_t track_error_pm(uint32_t pos, uint32_t neg)
{
  uint32_t sum = pos + neg;
  if (sum == 0u)
    return 0;
  int64_t diff = (int64_t)pos - (int64_t)neg;
  return (int32_t)fix_div_s64(diff * 1000, sum);
}

int32_t track_step(int32_t err_pm)
{
  if (err_pm > -TRACK_DEAD_BAND_PM && err_pm < TRACK_DEAD_BAND_PM)
    return 0;
  uint32_t mag = (uint32_t)(err_pm < 0 ? -err_pm : err_pm) / (uint32_t)TRACK_PM_PER_DEG;
  if (mag > (uint32_t)TRACK_MAX_STEP_DEG)
    mag = (uint32_t)TRACK_MAX_STEP_DEG;
  return err_pm < 0 ? -(int32_t)mag : (int32_t)mag;
}

uint16_t track_apply(uint16_t deg, int32_t step, uint16_t min, uint16_t max)
{
  int32_t t = (int32_t)deg + step;
  if (t < (int32_t)min)
    t = min;
  if (t > (int32_t)max)
    t = max;
  return (uint16_t)t;
}

static bool held(track_night_t *n, bool cond, uint32_t now_ms, uint32_t hold_ms)
{
  if (!cond)
  {
    n->armed = false;
    return false;
  }
  if (!n->armed)
  {
    n->armed = true;
    n->since = now_ms;
  }
  if (now_ms - n->since < hold_ms)
    return false;
  n->armed = false;
  return true;
}

track_mode_t track_night_update(track_night_t *n, track_mode_t mode, uint32_t avg_lux, uint32_t now_ms)
{
  if (mode == MODE_AUTO)
    return held(n, avg_lux < TRACK_NIGHT_LUX, now_ms, TRACK_NIGHT_HOLD_MS) ? MODE_NIGHT : MODE_AUTO;
  if (mode == MODE_NIGHT)
    return held(n, avg_lux >= TRACK_DAY_LUX, now_ms, TRACK_DAY_HOLD_MS) ? MODE_AUTO : MODE_NIGHT;
  n->armed = false;
  return mode;
}
