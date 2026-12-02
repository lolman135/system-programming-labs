#include <inttypes.h>
#include "app_ctx.h"
#include "fmt.h"

typedef struct
{
  unsigned ok;
  unsigned warn;
  unsigned fail;
} tally_t;

typedef enum
{
  RES_OK = 0,
  RES_WARN,
  RES_FAIL
} res_t;

static const char *res_str(res_t r)
{
  return r == RES_OK ? "OK" : (r == RES_WARN ? "WARN" : "FAIL");
}

static void count(tally_t *t, res_t r)
{
  if (r == RES_OK)
    t->ok++;
  else if (r == RES_WARN)
    t->warn++;
  else
    t->fail++;
}

static void head(const app_ctx_t *c, tally_t *t, const char *dev, const char *iface, res_t r)
{
  count(t, r);
  app_out(c, "ST %-8s %-9s %-4s", dev, iface, res_str(r));
}

static void st_uart(app_ctx_t *c, tally_t *t)
{
  head(c, t, "uart", "USART2", RES_OK);
  app_out(c, " baud=%" PRIu32 " frame=8N1\r\n", c->hw->con->baud);
}

static void st_pwm(app_ctx_t *c, tally_t *t)
{
  const hw_pwm_t *pwm = c->hw->pwm;
  hw_status_t start = pwm->start(pwm->ctx);
  uint32_t period = pwm->period_us(pwm->ctx);
  res_t r = (start == HW_OK && period == 20000u) ? RES_OK : RES_FAIL;
  head(c, t, "pwm", "TIM3", r);
  app_out(c, " start=%s period_us=%" PRIu32 " freq_hz=%" PRIu32 "\r\n", hw_status_str(start), period,
          period ? 1000000u / period : 0u);

  static const struct
  {
    const char *name;
    const char *iface;
    uint8_t ch;
    uint16_t min;
    uint16_t max;
    uint16_t test;
    uint16_t park;
  } axes[2] = {
    { "servo_az", "TIM3_CH1", APP_PWM_CH_AZ, APP_AZ_MIN, APP_AZ_MAX, 180u, APP_AZ_PARK },
    { "servo_el", "TIM3_CH2", APP_PWM_CH_EL, APP_EL_MIN, APP_EL_MAX, 90u, APP_EL_PARK },
  };
  for (unsigned i = 0; i < 2u; i++)
  {
    servo_t *s = i == 0u ? &c->az : &c->el;
    hw_status_t st = servo_init(s, pwm, axes[i].ch, axes[i].min, axes[i].max, axes[i].test);
    uint16_t us_test = 0;
    if (st == HW_OK)
      st = servo_verify(s, &us_test);
    hw_status_t st_range = servo_set_deg(s, (int32_t)axes[i].max + 1);
    hw_status_t st_park = servo_set_deg(s, axes[i].park);
    uint16_t us_park = 0;
    if (st_park == HW_OK)
      st_park = servo_verify(s, &us_park);
    res_t res = (st == HW_OK && st_park == HW_OK && st_range == HW_ERANGE) ? RES_OK : RES_FAIL;
    head(c, t, axes[i].name, axes[i].iface, res);
    app_out(c, " range=%u..%u test_deg=%u test_us=%u reject_deg=%u:%s park_deg=%u park_us=%u\r\n",
            axes[i].min, axes[i].max, axes[i].test, us_test, axes[i].max + 1u, hw_status_str(st_range),
            s->deg, us_park);
  }
}

static void st_ldr(app_ctx_t *c, tally_t *t)
{
  static const char *const iface[LDR_COUNT] = { "ADC1_IN0", "ADC1_IN1", "ADC1_IN4", "ADC1_IN18" };
  c->ldr_st = HW_OK;
  for (uint8_t i = 0; i < LDR_COUNT; i++)
  {
    ldr_sample_t s = { 0 };
    hw_status_t st = ldr_sample(c->hw->adc, i, &ldr_model_wokwi, &s);
    c->ldr[i] = s;
    res_t r = st == HW_OK ? RES_OK : RES_FAIL;
    if (st != HW_OK)
      c->ldr_st = st;
    char name[8];
    fmt_buf(name, sizeof name, "ldr_%s", ldr_name(i));
    head(c, t, name, iface[i], r);
    app_out(c, " status=%s raw=%u mv=%u ohm=%" PRIu32 " lux=%" PRIu32 "\r\n", hw_status_str(st), s.raw, s.mv,
            s.ohm, s.lux);
  }
}

static void st_oled(app_ctx_t *c, tally_t *t)
{
  const char *iface = "I2C1";
  hw_status_t probe = ssd1306_probe(&c->oled);
  hw_status_t alias = c->hw->i2c->probe(c->hw->i2c->ctx, (uint8_t)(c->oled.addr ^ 1u));
  if (probe != HW_OK)
  {
    c->oled_st = probe;
    head(c, t, "oled", iface, RES_FAIL);
    app_out(c, " addr=0x%02X probe=%s\r\n", c->oled.addr, hw_status_str(probe));
    return;
  }
  hw_status_t init = ssd1306_init(&c->oled);
  ssd1306_text(&c->oled, 0, 0, "HELIOSTAT LR2");
  ssd1306_text(&c->oled, 0, 2, "SELFTEST");
  hw_status_t fl = init == HW_OK ? ssd1306_flush(&c->oled) : init;
  c->oled_st = fl;
  res_t r = fl != HW_OK ? RES_FAIL : (alias == HW_NACK ? RES_OK : RES_WARN);
  head(c, t, "oled", iface, r);
  app_out(c, " addr=0x%02X probe=OK neighbour=0x%02X:%s clock_hz=%" PRIu32 " init_bytes=%u init=%s flush=%s\r\n",
          c->oled.addr, (unsigned)(c->oled.addr ^ 1u), hw_status_str(alias), c->hw->i2c->clock_hz,
          (unsigned)ssd1306_init_seq_len, hw_status_str(init), hw_status_str(fl));
}

static void st_sd(app_ctx_t *c, tally_t *t)
{
  const char *iface = "SPI1";
  hw_status_t st = sd_init(&c->sd);
  c->sd_st = st;
  if (st != HW_OK)
  {
    head(c, t, "sd", iface, RES_FAIL);
    app_out(c, " init=%s stage=%s r1=0x%02X\r\n", hw_status_str(st), sd_stage_str(c->sd.stage), c->sd.last_r1);
    return;
  }
  sd_cid_t cid = { 0 };
  if (c->sd.has_cid)
    sd_parse_cid(c->sd.cid, &cid);
  uint32_t lba = app_sd_scratch_lba(c);
  uint32_t mism = 0;
  hw_status_t rw = app_sd_rw_check(c, lba, (uint8_t)app_now(c), true, &mism);
  c->sd_st = rw;
  res_t r = rw != HW_OK ? RES_FAIL : ((c->sd.has_cid && c->sd.has_csd && c->sd.crc_errors == 0u) ? RES_OK : RES_WARN);
  head(c, t, "sd", iface, r);
  app_out(c, " type=%s r7=%02X%02X%02X%02X ocr=0x%08" PRIX32 " blocks=%" PRIu32 " mb=%" PRIu32, sd_type_str(c->sd.type),
          c->sd.r7[0], c->sd.r7[1], c->sd.r7[2], c->sd.r7[3], c->sd.ocr, c->sd.blocks, c->sd.blocks / 2048u);
  app_out(c, " cid=%s mid=0x%02X oid=%s pnm=%s psn=0x%08" PRIX32 " clock_hz=%" PRIu32, c->sd.has_cid ? "OK" : "NA",
          cid.mid, cid.oid, cid.pnm, cid.psn, c->sd.clock_hz);
  app_out(c, " rw_lba=%" PRIu32 " rw=%s mismatch=%" PRIu32 " crc_err=%" PRIu32 "\r\n", lba, hw_status_str(rw), mism,
          c->sd.crc_errors);
}

static void st_gpio(app_ctx_t *c, tally_t *t)
{
  const hw_board_t *b = c->hw->board;
  b->pin_write(b->ctx, HW_PIN_LED, true);
  bool hi = b->pin_read(b->ctx, HW_PIN_LED);
  b->pin_write(b->ctx, HW_PIN_LED, false);
  bool lo = b->pin_read(b->ctx, HW_PIN_LED);
  head(c, t, "led", "GPIO_PA5", hi && !lo ? RES_OK : RES_FAIL);
  app_out(c, " set1=%d set0=%d\r\n", hi, lo);
  bool pressed = b->button_pressed(b->ctx);
  head(c, t, "button", "GPIO_PC13", pressed ? RES_WARN : RES_OK);
  app_out(c, " pressed=%d\r\n", pressed);
  b->pin_write(b->ctx, HW_PIN_TRIG, false);
  b->pin_write(b->ctx, HW_PIN_ADC_MARK, false);
}

int selftest_run(app_ctx_t *c)
{
  tally_t t = { 0 };
  app_out(c, "SELFTEST BEGIN fw=%s sysclk_hz=%" PRIu32 "\r\n", APP_FW_NAME, c->hw->board->sysclk_hz(c->hw->board->ctx));
  st_uart(c, &t);
  st_gpio(c, &t);
  st_pwm(c, &t);
  st_ldr(c, &t);
  st_oled(c, &t);
  st_sd(c, &t);
  app_out(c, "SELFTEST END ok=%u warn=%u fail=%u\r\n", t.ok, t.warn, t.fail);
  return (int)t.fail;
}
