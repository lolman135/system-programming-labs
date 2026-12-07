#include <math.h>
#include "check.h"
#include "fakes.h"
#include "fixmath.h"
#include "ldr.h"
#include "servo.h"

static void log2_exact_powers(void)
{
  CHECK_EQ(fix_log2(0), INT32_MIN);
  for (int k = 0; k < 32; k++)
    CHECK_EQ(fix_log2(1u << k), (int32_t)k * FIX_ONE);
}

static void log2_accuracy(void)
{
  double worst = 0;
  for (uint32_t x = 1; x < 4000000000u; x = x + x / 7u + 1u)
  {
    double err = fabs(fix_log2(x) / 65536.0 - log2((double)x));
    if (err > worst)
      worst = err;
  }
  CHECK(worst < 2e-5);
  CHECK_NEAR(fix_log2(10) / 65536.0, log2(10.0), 2e-5);
  CHECK_NEAR(fix_log2(UINT32_MAX) / 65536.0, 32.0, 2e-5);
}

static void exp2_values(void)
{
  uint32_t ovf = 7;
  CHECK_EQ(fix_exp2(0, &ovf), 1);
  CHECK_EQ(ovf, 0);
  CHECK_EQ(fix_exp2(FIX_ONE, NULL), 2);
  CHECK_EQ(fix_exp2(10 * FIX_ONE, NULL), 1024);
  CHECK_EQ(fix_exp2(31 * FIX_ONE, NULL), 2147483648u);
  CHECK_EQ(fix_exp2(-FIX_ONE, NULL), 1);
  CHECK_EQ(fix_exp2(-2 * FIX_ONE, NULL), 0);
  CHECK_EQ(fix_exp2(-31 * FIX_ONE, NULL), 0);
  CHECK_EQ(fix_exp2(FIX_ONE / 2, NULL), 1);
  CHECK_NEAR(fix_exp2(20 * FIX_ONE + FIX_ONE / 2, NULL), 1048576.0 * sqrt(2.0), 1.0);
  CHECK_EQ(fix_exp2(32 * FIX_ONE, &ovf), UINT32_MAX);
  CHECK_EQ(ovf, 1);
  CHECK_EQ(fix_exp2(32 * FIX_ONE, NULL), UINT32_MAX);
  CHECK(fix_exp2(32 * FIX_ONE - 1, &ovf) > 4294000000u);
  CHECK_EQ(ovf, 0);
}

static void exp2_log2_roundtrip(void)
{
  for (uint32_t x = 1000; x < 2000000000u; x = x * 3u + 17u)
  {
    double back = fix_exp2(fix_log2(x), NULL);
    CHECK_NEAR(back / x, 1.0, 1e-4);
  }
}

static void div_s64_truncates(void)
{
  static const int64_t n[] = { 0, 7, -7, 1000, -1000, 999, -999, INT64_MAX, -INT64_MAX, (int64_t)INT32_MIN * 1000 };
  static const uint32_t d[] = { 1, 3, 7, 1000, UINT32_MAX };
  for (unsigned i = 0; i < sizeof n / sizeof n[0]; i++)
    for (unsigned j = 0; j < sizeof d / sizeof d[0]; j++)
      CHECK_EQ(fix_div_s64(n[i], d[j]), n[i] / (int64_t)d[j]);
}

void suite_fixmath(void)
{
  RUN(log2_exact_powers);
  RUN(log2_accuracy);
  RUN(exp2_values);
  RUN(exp2_log2_roundtrip);
  RUN(div_s64_truncates);
}

static double model_ohm(double lux)
{
  return 50000.0 * pow(10.0 / lux, 0.7);
}

static void ldr_divider(void)
{
  const ldr_model_t *m = &ldr_model_wokwi;
  CHECK_EQ(ldr_raw_to_mv(0, 3300, 4095), 0);
  CHECK_EQ(ldr_raw_to_mv(4095, 3300, 4095), 3300);
  CHECK_EQ(ldr_raw_to_mv(5000, 3300, 4095), 3300);
  CHECK_EQ(ldr_raw_to_mv(2048, 3300, 4095), 1650);
  CHECK_EQ(ldr_raw_to_mv(100, 3300, 0), 0);
  CHECK_EQ(ldr_mv_to_ohm(0, m), 0);
  CHECK_EQ(ldr_mv_to_ohm(1650, m), 10000);
  CHECK_EQ(ldr_mv_to_ohm(3300, m), LDR_OHM_INF);
  CHECK_EQ(ldr_mv_to_ohm(3400, m), LDR_OHM_INF);
  CHECK_EQ(ldr_mv_to_ohm(100, NULL), LDR_OHM_INF);
  CHECK_EQ(ldr_ohm_to_raw(10000, m, 3300, 4095), 2048);
  CHECK_EQ(ldr_ohm_to_raw(0, m, 3300, 4095), 0);
  CHECK_EQ(ldr_ohm_to_raw(LDR_OHM_INF, m, 3300, 4095), 4095);
  CHECK_EQ(ldr_ohm_to_raw(1000, NULL, 3300, 4095), 4095);
}

static void ldr_lux_model(void)
{
  const ldr_model_t *m = &ldr_model_wokwi;
  static const uint32_t lux[] = { 1, 10, 100, 500, 1000, 2000, 10000, 100000 };
  for (unsigned i = 0; i < sizeof lux / sizeof lux[0]; i++)
  {
    uint32_t ohm = ldr_lux_to_ohm(lux[i], m);
    CHECK_NEAR(ohm, model_ohm(lux[i]), model_ohm(lux[i]) * 1e-3 + 0.5);
    CHECK_NEAR(ldr_ohm_to_lux(ohm, m) / (double)lux[i], 1.0, 1e-2);
  }
  CHECK_EQ(ldr_lux_to_ohm(0, m), LDR_OHM_INF);
  CHECK_EQ(ldr_lux_to_ohm(10, NULL), LDR_OHM_INF);
  CHECK_EQ(ldr_ohm_to_lux(LDR_OHM_INF, m), 0);
  CHECK_EQ(ldr_ohm_to_lux(0, m), UINT32_MAX);
  CHECK_NEAR(ldr_ohm_to_lux(1, m) / (10.0 * pow(50000.0, 1.0 / 0.7)), 1.0, 1e-2);
  CHECK_EQ(ldr_ohm_to_lux(1000, NULL), 0);
  ldr_model_t huge = *m;
  huge.rl10_ohm = 4000000000u;
  CHECK_EQ(ldr_ohm_to_lux(1, &huge), UINT32_MAX);
  CHECK_EQ(ldr_lux_to_ohm(1, &huge), LDR_OHM_INF);
  ldr_model_t flat = *m;
  flat.gamma_milli = 0;
  CHECK_EQ(ldr_ohm_to_lux(1000, &flat), 0);
}

static void ldr_matches_wokwi_capture(void)
{
  static const struct
  {
    uint32_t lux;
    uint16_t raw_measured;
  } v[] = { { 2000, 447 }, { 1000, 680 }, { 100, 2045 }, { 10, 3413 } };
  for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++)
  {
    uint16_t raw = ldr_ohm_to_raw(ldr_lux_to_ohm(v[i].lux, &ldr_model_wokwi), &ldr_model_wokwi, 3300, 4095);
    CHECK_NEAR(raw, v[i].raw_measured, 2);
  }
  fake_adc_t adc;
  fake_adc_init(&adc, 1001);
  ldr_sample_t s;
  CHECK_EQ(ldr_sample(&adc.port, 0, &ldr_model_wokwi, &s), HW_OK);
  CHECK_EQ(s.raw, 1001);
  CHECK_EQ(s.mv, 807);
  CHECK_EQ(s.ohm, 3237);
  CHECK_EQ(s.lux, 499);
}

static void ldr_plausibility_and_errors(void)
{
  const ldr_model_t *m = &ldr_model_wokwi;
  CHECK(!ldr_raw_plausible(7, m));
  CHECK(ldr_raw_plausible(8, m));
  CHECK(ldr_raw_plausible(4087, m));
  CHECK(!ldr_raw_plausible(4088, m));
  CHECK(!ldr_raw_plausible(1000, NULL));

  fake_adc_t adc;
  fake_adc_init(&adc, 1001);
  ldr_sample_t s = { 0 };
  ldr_sample_t all[LDR_COUNT];
  CHECK_EQ(ldr_sample(&adc.port, 4, m, &s), HW_EINVAL);
  CHECK_EQ(ldr_sample(NULL, 0, m, &s), HW_EINVAL);
  CHECK_EQ(ldr_sample(&adc.port, 0, NULL, &s), HW_EINVAL);
  CHECK_EQ(ldr_sample(&adc.port, 0, m, NULL), HW_EINVAL);
  CHECK_EQ(adc.reads, 0);

  adc.raw[1] = 0;
  CHECK_EQ(ldr_sample(&adc.port, 1, m, &s), HW_ERANGE);
  CHECK_EQ(s.raw, 0);
  CHECK_EQ(s.ohm, 0);
  adc.raw[1] = 4095;
  CHECK_EQ(ldr_sample(&adc.port, 1, m, &s), HW_ERANGE);
  CHECK_EQ(s.ohm, LDR_OHM_INF);
  CHECK_EQ(s.lux, 0);
  CHECK_EQ(ldr_sample_all(&adc.port, m, all), HW_ERANGE);
  CHECK_EQ(all[3].raw, 1001);

  adc.st[2] = HW_TIMEOUT;
  adc.reads = 0;
  CHECK_EQ(ldr_sample_all(&adc.port, m, all), HW_TIMEOUT);
  CHECK_EQ(adc.reads, 3);

  fake_adc_init(&adc, 2000);
  CHECK_EQ(ldr_sample_all(&adc.port, m, all), HW_OK);
  CHECK_STR(ldr_name(0), "tl");
  CHECK_STR(ldr_name(3), "br");
  CHECK_STR(ldr_name(4), "?");
}

void suite_ldr(void)
{
  RUN(ldr_divider);
  RUN(ldr_lux_model);
  RUN(ldr_matches_wokwi_capture);
  RUN(ldr_plausibility_and_errors);
}

static void servo_conversion(void)
{
  CHECK_EQ(servo_deg_to_us(0), 1000);
  CHECK_EQ(servo_deg_to_us(1), 1006);
  CHECK_EQ(servo_deg_to_us(45), 1250);
  CHECK_EQ(servo_deg_to_us(90), 1500);
  CHECK_EQ(servo_deg_to_us(180), 2000);
  CHECK_EQ(servo_deg_to_us(250), 2000);
  CHECK_EQ(servo_us_to_deg(999), 0);
  CHECK_EQ(servo_us_to_deg(1250), 45);
  CHECK_EQ(servo_us_to_deg(2100), 180);
  for (uint16_t d = 0; d <= 180; d++)
    CHECK_EQ(servo_us_to_deg(servo_deg_to_us(d)), d);
}

static void servo_driver(void)
{
  fake_pwm_t pwm;
  fake_pwm_init(&pwm);
  servo_t s;
  CHECK_EQ(servo_init(&s, NULL, 0, 0, 180, 90), HW_EINVAL);
  CHECK_EQ(servo_init(&s, &pwm.port, 0, 100, 90, 90), HW_EINVAL);
  CHECK_EQ(servo_init(&s, &pwm.port, 0, 0, 181, 90), HW_EINVAL);
  CHECK_EQ(servo_init(NULL, &pwm.port, 0, 0, 180, 90), HW_EINVAL);
  CHECK_EQ(pwm.sets, 0);

  CHECK_EQ(servo_init(&s, &pwm.port, 1, 0, 90, 0), HW_OK);
  CHECK_EQ(pwm.us[1], 1000);
  CHECK_EQ(servo_set_deg(&s, 45), HW_OK);
  CHECK_EQ(pwm.us[1], 1250);
  CHECK_EQ(s.deg, 45);

  uint32_t sets = pwm.sets;
  CHECK_EQ(servo_set_deg(&s, 91), HW_ERANGE);
  CHECK_EQ(servo_set_deg(&s, -5), HW_ERANGE);
  CHECK_EQ(pwm.sets, sets);
  CHECK_EQ(s.deg, 45);

  pwm.set_status = HW_ERROR;
  CHECK_EQ(servo_set_deg(&s, 60), HW_ERROR);
  CHECK_EQ(s.deg, 45);
  pwm.set_status = HW_OK;

  uint16_t us = 0;
  CHECK_EQ(servo_verify(&s, &us), HW_OK);
  CHECK_EQ(us, 1250);
  CHECK_EQ(servo_verify(&s, NULL), HW_OK);
  pwm.drift = 3;
  CHECK_EQ(servo_verify(&s, &us), HW_EVERIFY);
  CHECK_EQ(us, 1253);
  CHECK_EQ(servo_verify(NULL, &us), HW_EINVAL);
  CHECK_EQ(servo_set_deg(NULL, 10), HW_EINVAL);
}

void suite_servo(void)
{
  RUN(servo_conversion);
  RUN(servo_driver);
}
