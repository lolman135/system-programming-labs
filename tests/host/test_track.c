#include <math.h>
#include "check.h"
#include "perf.h"
#include "track.h"

static void stat_min_max_avg(void)
{
  perf_stat_t s = { 0 };
  CHECK_EQ(perf_avg(&s), 0);
  perf_add(&s, 30);
  perf_add(&s, 10);
  perf_add(&s, 20);
  CHECK_EQ(s.n, 3);
  CHECK_EQ(s.min, 10);
  CHECK_EQ(s.max, 30);
  CHECK_EQ(perf_avg(&s), 20);
  perf_add(&s, UINT32_MAX);
  CHECK_EQ(s.max, UINT32_MAX);
  CHECK_EQ(s.sum, 60ull + UINT32_MAX);
}

static void counter_wrap(void)
{
  uint32_t t0 = 0xFFFFFF00u;
  uint32_t t1 = 0x00000100u;
  CHECK_EQ(t1 - t0, 0x200u);
  perf_jitter_t j;
  perf_jitter_reset(&j, 100000u);
  perf_jitter_mark(&j, 0xFFFF0000u);
  perf_jitter_mark(&j, 0xFFFF0000u + 100000u);
  CHECK_EQ(j.jmin, 0);
  CHECK_EQ(j.jmax, 0);
  CHECK_EQ(j.hist[0], 1);
}

static void jitter_bins_and_missed(void)
{
  perf_jitter_t j;
  perf_jitter_reset(&j, 100000u);
  uint32_t t = 5000u;
  perf_jitter_mark(&j, t);
  CHECK_EQ(j.n, 1);
  CHECK_EQ(j.hist[0] + j.hist[1] + j.hist[2] + j.hist[3] + j.hist[4], 0);
  static const int32_t dt[] = { 100050, 100500, 95000, 130000, 350000, 99000 };
  for (unsigned i = 0; i < sizeof dt / sizeof dt[0]; i++)
  {
    t += (uint32_t)dt[i];
    perf_jitter_mark(&j, t);
  }
  CHECK_EQ(j.n, 7);
  CHECK_EQ(j.jmin, -5000);
  CHECK_EQ(j.jmax, 250000);
  CHECK_EQ(j.hist[0], 1);
  CHECK_EQ(j.hist[1], 1);
  CHECK_EQ(j.hist[2], 2);
  CHECK_EQ(j.hist[3], 1);
  CHECK_EQ(j.hist[4], 1);
  CHECK_EQ(j.missed, 2);
}

void suite_perf(void)
{
  RUN(stat_min_max_avg);
  RUN(counter_wrap);
  RUN(jitter_bins_and_missed);
}

static void error_and_step(void)
{
  CHECK_EQ(track_error_pm(0, 0), 0);
  CHECK_EQ(track_error_pm(1000, 1000), 0);
  CHECK_EQ(track_error_pm(3000, 1000), 500);
  CHECK_EQ(track_error_pm(1000, 3000), -500);
  CHECK_EQ(track_error_pm(10, 0), 1000);
  CHECK_EQ(track_error_pm(UINT32_MAX / 2u, UINT32_MAX / 2u), 0);
  CHECK_EQ(track_step(0), 0);
  CHECK_EQ(track_step(TRACK_DEAD_BAND_PM - 1), 0);
  CHECK_EQ(track_step(-(TRACK_DEAD_BAND_PM - 1)), 0);
  CHECK_EQ(track_step(TRACK_DEAD_BAND_PM), 1);
  CHECK_EQ(track_step(-TRACK_DEAD_BAND_PM), -1);
  CHECK_EQ(track_step(100), 5);
  CHECK_EQ(track_step(-100), -5);
  CHECK_EQ(track_step(1000), TRACK_MAX_STEP_DEG);
  CHECK_EQ(track_step(-1000), -TRACK_MAX_STEP_DEG);
  CHECK_EQ(track_apply(90, 5, 0, 180), 95);
  CHECK_EQ(track_apply(2, -8, 0, 180), 0);
  CHECK_EQ(track_apply(178, 8, 0, 180), 180);
  CHECK_EQ(track_apply(88, 8, 0, 90), 90);
  CHECK_STR(track_mode_str(MODE_AUTO), "AUTO");
  CHECK_STR(track_mode_str(MODE_MANUAL), "MANUAL");
  CHECK_STR(track_mode_str(MODE_NIGHT), "NIGHT");
}

static void night_mode(void)
{
  track_night_t n = { 0 };
  track_mode_t m = MODE_AUTO;
  uint32_t t = 1000;
  m = track_night_update(&n, m, TRACK_NIGHT_LUX - 1u, t);
  CHECK_EQ(m, MODE_AUTO);
  m = track_night_update(&n, m, TRACK_NIGHT_LUX - 1u, t + TRACK_NIGHT_HOLD_MS - 1u);
  CHECK_EQ(m, MODE_AUTO);
  m = track_night_update(&n, m, TRACK_NIGHT_LUX, t + TRACK_NIGHT_HOLD_MS - 1u);
  CHECK_EQ(m, MODE_AUTO);
  m = track_night_update(&n, m, 0, t + TRACK_NIGHT_HOLD_MS);
  CHECK_EQ(m, MODE_AUTO);
  m = track_night_update(&n, m, 0, t + 2u * TRACK_NIGHT_HOLD_MS - 1u);
  CHECK_EQ(m, MODE_AUTO);
  m = track_night_update(&n, m, 0, t + 2u * TRACK_NIGHT_HOLD_MS);
  CHECK_EQ(m, MODE_NIGHT);
  t += 2u * TRACK_NIGHT_HOLD_MS;
  m = track_night_update(&n, m, TRACK_DAY_LUX - 1u, t + 5000u);
  CHECK_EQ(m, MODE_NIGHT);
  m = track_night_update(&n, m, TRACK_DAY_LUX, t + 6000u);
  CHECK_EQ(m, MODE_NIGHT);
  m = track_night_update(&n, m, TRACK_DAY_LUX, t + 6000u + TRACK_DAY_HOLD_MS);
  CHECK_EQ(m, MODE_AUTO);
  CHECK(!n.armed);
  CHECK_EQ(track_night_update(&n, MODE_MANUAL, 0, t), MODE_MANUAL);
  CHECK_EQ(track_night_update(&n, MODE_MANUAL, 0, t + 60000u), MODE_MANUAL);
  CHECK(!n.armed);
}

static double clampd(double v, double lo, double hi)
{
  return v < lo ? lo : (v > hi ? hi : v);
}

static uint32_t plant_lux(double delta_deg, int sign)
{
  return (uint32_t)(500.0 * (1.0 + sign * 0.8 * clampd(delta_deg / 45.0, -1.0, 1.0)));
}

static unsigned settle_steps(uint16_t az0, uint16_t el0, double az_s, double el_s)
{
  uint16_t az = az0;
  uint16_t el = el0;
  for (unsigned step = 0; step < 100u; step++)
  {
    double dh = az_s - az;
    double dv = el_s - el;
    uint32_t tl = (plant_lux(dh, 1) + plant_lux(dv, 1)) / 2u;
    uint32_t tr = (plant_lux(dh, -1) + plant_lux(dv, 1)) / 2u;
    uint32_t bl = (plant_lux(dh, 1) + plant_lux(dv, -1)) / 2u;
    uint32_t br = (plant_lux(dh, -1) + plant_lux(dv, -1)) / 2u;
    int32_t sa = track_step(track_error_pm(tl + bl, tr + br));
    int32_t se = track_step(track_error_pm(tl + tr, bl + br));
    if (sa == 0 && se == 0)
      return step;
    az = track_apply(az, sa, 0, 180);
    el = track_apply(el, se, 0, 90);
  }
  return 100u;
}

static void closed_loop_fr05(void)
{
  unsigned worst = 0;
  for (unsigned az0 = 0; az0 <= 180u; az0 += 30u)
    for (unsigned el0 = 0; el0 <= 90u; el0 += 30u)
      for (unsigned s = 0; s <= 180u; s += 45u)
      {
        unsigned n = settle_steps((uint16_t)az0, (uint16_t)el0, s, (double)(s / 2u));
        if (n > worst)
          worst = n;
      }
  printf("    fr05 worst settle: %u steps = %u ms at %u ms period\n", worst, worst * 100u, 100u);
  CHECK(worst * 100u <= 3000u);
  CHECK_EQ(settle_steps(90, 45, 90.0, 45.0), 0);
  CHECK(settle_steps(0, 0, 180.0, 90.0) > 20u);
}

void suite_track(void)
{
  RUN(error_and_step);
  RUN(night_mode);
  RUN(closed_loop_fr05);
}
