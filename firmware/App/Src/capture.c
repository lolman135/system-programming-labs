#include <inttypes.h>
#include <string.h>
#include "app_ctx.h"

#define CAP_GUARD_MS 1u
#define CAP_PWM_HOLD_MS 50u
#define CAP_ADC_ROUNDS 10u
#define CAP_WRONG_ADDR 0x3Du
#define CAP_CONTRAST 0x7Fu

typedef hw_status_t (*cap_fn_t)(app_ctx_t *c);

static void trig(const app_ctx_t *c, bool level)
{
  c->hw->board->pin_write(c->hw->board->ctx, HW_PIN_TRIG, level);
}

static hw_status_t cap_i2c(app_ctx_t *c)
{
  const uint8_t contrast[2] = { 0x81, CAP_CONTRAST };
  const uint8_t window[6] = { 0x21, 0x00, 0x0F, 0x22, 0x07, 0x07 };
  uint8_t data[16];
  for (unsigned i = 0; i < sizeof data; i++)
    data[i] = (uint8_t)(1u << (i & 7u));
  trig(c, true);
  app_delay(c, CAP_GUARD_MS);
  hw_status_t p = ssd1306_probe(&c->oled);
  hw_status_t w1 = ssd1306_command(&c->oled, contrast, sizeof contrast);
  hw_status_t w2 = ssd1306_command(&c->oled, window, sizeof window);
  hw_status_t w3 = c->hw->i2c->write_reg(c->hw->i2c->ctx, c->oled.addr, SSD1306_CTRL_DATA, data, sizeof data);
  app_delay(c, CAP_GUARD_MS);
  trig(c, false);
  c->oled.dirty |= 0x80u;
  app_out(c, "CAP DATA addr=0x%02X probe=%s cmd=00:81%02X:%s window=00:21000F220707:%s data=40:", c->oled.addr,
          hw_status_str(p), CAP_CONTRAST, hw_status_str(w1), hw_status_str(w2));
  for (unsigned i = 0; i < sizeof data; i++)
    app_out(c, "%02X", data[i]);
  app_out(c, ":%s\r\n", hw_status_str(w3));
  return (p == HW_OK && w1 == HW_OK && w2 == HW_OK && w3 == HW_OK) ? HW_OK : HW_ERROR;
}

static hw_status_t cap_i2c_read(app_ctx_t *c)
{
  uint8_t st = 0;
  const uint8_t on = 0xAF;
  trig(c, true);
  app_delay(c, CAP_GUARD_MS);
  hw_status_t r = ssd1306_read_status(&c->oled, &st);
  hw_status_t w = ssd1306_command(&c->oled, &on, 1);
  hw_status_t p = ssd1306_probe(&c->oled);
  app_delay(c, CAP_GUARD_MS);
  trig(c, false);
  app_out(c, "CAP DATA read=%s:%02X write_after=%s probe_after=%s\r\n", hw_status_str(r), st, hw_status_str(w),
          hw_status_str(p));
  return r;
}

static hw_status_t cap_i2c_nack(app_ctx_t *c)
{
  const uint8_t cmd = 0xAF;
  trig(c, true);
  app_delay(c, CAP_GUARD_MS);
  hw_status_t p = c->hw->i2c->probe(c->hw->i2c->ctx, CAP_WRONG_ADDR);
  hw_status_t w = c->hw->i2c->write_reg(c->hw->i2c->ctx, CAP_WRONG_ADDR, SSD1306_CTRL_CMD, &cmd, 1);
  app_delay(c, CAP_GUARD_MS);
  trig(c, false);
  app_out(c, "CAP DATA addr=0x%02X probe=%s write=%s\r\n", CAP_WRONG_ADDR, hw_status_str(p), hw_status_str(w));
  return (p == HW_NACK && w == HW_NACK) ? HW_OK : HW_ERROR;
}

static hw_status_t cap_spi_init(app_ctx_t *c)
{
  trig(c, true);
  app_delay(c, CAP_GUARD_MS);
  hw_status_t st = sd_init(&c->sd);
  app_delay(c, CAP_GUARD_MS);
  trig(c, false);
  c->sd_st = st;
  app_out(c, "CAP DATA init=%s stage=%s r1=0x%02X r7=%02X%02X%02X%02X ocr=0x%08" PRIX32 " type=%s cid=", hw_status_str(st),
          sd_stage_str(c->sd.stage), c->sd.last_r1, c->sd.r7[0], c->sd.r7[1], c->sd.r7[2], c->sd.r7[3], c->sd.ocr,
          sd_type_str(c->sd.type));
  for (unsigned i = 0; i < 16u; i++)
    app_out(c, "%02X", c->sd.cid[i]);
  app_out(c, " csd=");
  for (unsigned i = 0; i < 16u; i++)
    app_out(c, "%02X", c->sd.csd[i]);
  app_out(c, " blocks=%" PRIu32 "\r\n", c->sd.blocks);
  return st;
}

static hw_status_t cap_spi_rw(app_ctx_t *c)
{
  if (c->sd.stage != SD_STAGE_DONE)
    return HW_ERROR;
  uint32_t lba = app_sd_scratch_lba(c);
  hw_status_t st = sd_read_block(&c->sd, lba, c->blk_a);
  if (st != HW_OK)
    return st;
  for (uint32_t i = 0; i < SD_BLOCK_SIZE; i++)
    c->blk_b[i] = (uint8_t)(i * 7u + 0xA5u);
  trig(c, true);
  app_delay(c, CAP_GUARD_MS);
  hw_status_t w = sd_write_block(&c->sd, lba, c->blk_b);
  memset(c->blk_b, 0, sizeof c->blk_b);
  hw_status_t r = w == HW_OK ? sd_read_block(&c->sd, lba, c->blk_b) : w;
  app_delay(c, CAP_GUARD_MS);
  trig(c, false);
  uint32_t mism = 0;
  for (uint32_t i = 0; i < SD_BLOCK_SIZE; i++)
    if (c->blk_b[i] != (uint8_t)(i * 7u + 0xA5u))
      mism++;
  hw_status_t rs = sd_write_block(&c->sd, lba, c->blk_a);
  app_out(c, "CAP DATA lba=%" PRIu32 " addr=0x%08" PRIX32 " write=%s read=%s mismatch=%" PRIu32 " head=%02X%02X%02X%02X crc16=%04X restore=%s\r\n",
          lba, c->sd.type == SD_TYPE_V2_HC ? lba : lba * SD_BLOCK_SIZE, hw_status_str(w), hw_status_str(r), mism,
          c->blk_b[0], c->blk_b[1], c->blk_b[2], c->blk_b[3], sd_crc16(c->blk_b, SD_BLOCK_SIZE), hw_status_str(rs));
  if (w != HW_OK)
    return w;
  if (r != HW_OK)
    return r;
  return mism == 0u ? HW_OK : HW_EVERIFY;
}

static hw_status_t cap_pwm(app_ctx_t *c)
{
  static const uint16_t az[3] = { 0, 90, 180 };
  static const uint16_t el[3] = { 0, 45, 90 };
  uint16_t az0 = c->az.deg;
  uint16_t el0 = c->el.deg;
  hw_status_t st = HW_OK;
  trig(c, true);
  for (unsigned i = 0; i < 3u && st == HW_OK; i++)
  {
    st = servo_set_deg(&c->az, az[i]);
    if (st == HW_OK)
      st = servo_set_deg(&c->el, el[i]);
    app_delay(c, CAP_PWM_HOLD_MS);
  }
  trig(c, false);
  app_out(c, "CAP DATA steps=3 hold_ms=%u", CAP_PWM_HOLD_MS);
  for (unsigned i = 0; i < 3u; i++)
    app_out(c, " az%u=%u:%u el%u=%u:%u", i, az[i], servo_deg_to_us(az[i]), i, el[i], servo_deg_to_us(el[i]));
  app_out(c, " period_us=%" PRIu32 "\r\n", c->hw->pwm->period_us(c->hw->pwm->ctx));
  (void)servo_set_deg(&c->az, az0);
  (void)servo_set_deg(&c->el, el0);
  return st;
}

static hw_status_t cap_uart(app_ctx_t *c)
{
  static const char msg[] = "UART-CAP U 0123456789\r\n";
  trig(c, true);
  app_delay(c, CAP_GUARD_MS);
  c->hw->con->write(c->hw->con->ctx, msg, sizeof msg - 1u);
  app_delay(c, CAP_GUARD_MS);
  trig(c, false);
  app_out(c, "CAP DATA bytes=%u baud=%" PRIu32 "\r\n", (unsigned)(sizeof msg - 1u), c->hw->con->baud);
  return HW_OK;
}

static hw_status_t cap_adc(app_ctx_t *c)
{
  uint32_t t0 = app_now(c);
  trig(c, true);
  for (uint32_t i = 0; i < CAP_ADC_ROUNDS; i++)
  {
    while (app_now(c) - t0 < i * APP_ADC_PERIOD_MS)
    {
    }
    app_sample_ldr(c);
  }
  trig(c, false);
  uint32_t dt = app_now(c) - t0;
  app_out(c, "CAP DATA rounds=%u period_ms=%u span_ms=%" PRIu32 " tl=%u tr=%u bl=%u br=%u\r\n", CAP_ADC_ROUNDS,
          APP_ADC_PERIOD_MS, dt, c->ldr[0].raw, c->ldr[1].raw, c->ldr[2].raw, c->ldr[3].raw);
  return c->ldr_st;
}

static const struct
{
  const char *name;
  cap_fn_t fn;
} caps[] = {
  { "i2c", cap_i2c },
  { "i2c-nack", cap_i2c_nack },
  { "i2c-read", cap_i2c_read },
  { "spi-init", cap_spi_init },
  { "spi-rw", cap_spi_rw },
  { "pwm", cap_pwm },
  { "uart", cap_uart },
  { "adc", cap_adc },
};

void capture_list(const app_ctx_t *c)
{
  app_out(c, "CAP LIST");
  for (unsigned i = 0; i < sizeof caps / sizeof caps[0]; i++)
    app_out(c, " %s", caps[i].name);
  app_out(c, "\r\n");
}

hw_status_t capture_run(app_ctx_t *c, const char *name)
{
  for (unsigned i = 0; i < sizeof caps / sizeof caps[0]; i++)
  {
    if (strcmp(caps[i].name, name) != 0)
      continue;
    app_out(c, "CAP BEGIN name=%s t_ms=%" PRIu32 "\r\n", name, app_now(c));
    hw_status_t st = caps[i].fn(c);
    app_out(c, "CAP END name=%s status=%s t_ms=%" PRIu32 "\r\n", name, hw_status_str(st), app_now(c));
    return st;
  }
  app_out(c, "ERR unknown capture: %s\r\n", name);
  return HW_EINVAL;
}
