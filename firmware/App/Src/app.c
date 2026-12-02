#include "app.h"

#include <inttypes.h>
#include <stdarg.h>
#include <string.h>
#include "app_ctx.h"
#include "fmt.h"

static app_ctx_t ctx;

app_ctx_t *app_ctx(void)
{
  return &ctx;
}

uint32_t app_now(const app_ctx_t *c)
{
  return c->hw->time->now_ms(c->hw->time->ctx);
}

void app_delay(const app_ctx_t *c, uint32_t ms)
{
  c->hw->time->delay_ms(c->hw->time->ctx, ms);
}

void app_out(const app_ctx_t *c, const char *fmt, ...)
{
  char buf[160];
  va_list ap;
  va_start(ap, fmt);
  size_t n = fmt_vbuf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  size_t len = n < sizeof buf ? n : sizeof buf - 1u;
  c->hw->con->write(c->hw->con->ctx, buf, len);
}

void app_sample_ldr(app_ctx_t *c)
{
  c->ldr_st = ldr_sample_all(c->hw->adc, &ldr_model_wokwi, c->ldr);
  c->adc_count++;
}

void app_oled_render(app_ctx_t *c)
{
  if (!c->oled.ready)
    return;
  char row[SSD1306_COLS + 1u];
  ssd1306_text(&c->oled, 0, 0, "HELIOSTAT LR2");
  ssd1306_text(&c->oled, 0, 1, "MODE BRING-UP");
  fmt_buf(row, sizeof row, "AZ %3u   EL %3u", c->az.deg, c->el.deg);
  ssd1306_text(&c->oled, 0, 2, row);
  fmt_buf(row, sizeof row, "TL %4u  TR %4u", c->ldr[LDR_TL].raw, c->ldr[LDR_TR].raw);
  ssd1306_text(&c->oled, 0, 3, row);
  fmt_buf(row, sizeof row, "BL %4u  BR %4u", c->ldr[LDR_BL].raw, c->ldr[LDR_BR].raw);
  ssd1306_text(&c->oled, 0, 4, row);
  uint32_t lux = 0;
  for (uint8_t i = 0; i < LDR_COUNT; i++)
    lux += c->ldr[i].lux / LDR_COUNT;
  fmt_buf(row, sizeof row, "LUX %-7" PRIu32, lux);
  ssd1306_text(&c->oled, 0, 5, row);
  fmt_buf(row, sizeof row, "SD %-4s", c->sd_st == HW_OK ? "OK" : "ERR");
  ssd1306_text(&c->oled, 0, 6, row);
  fmt_buf(row, sizeof row, "UP %-8" PRIu32, app_now(c) / 1000u);
  ssd1306_text(&c->oled, 0, 7, row);
  c->oled_st = ssd1306_flush(&c->oled);
  if (c->oled_st != HW_OK)
    c->oled.ready = false;
}

uint32_t app_sd_scratch_lba(const app_ctx_t *c)
{
  return c->sd.blocks > 0u ? c->sd.blocks - 1u : APP_SD_SCRATCH_FALLBACK_LBA;
}

hw_status_t app_sd_rw_check(app_ctx_t *c, uint32_t lba, uint8_t seed, bool restore, uint32_t *mismatch)
{
  *mismatch = 0;
  hw_status_t st = sd_read_block(&c->sd, lba, c->blk_a);
  if (st != HW_OK)
    return st;
  for (uint32_t i = 0; i < SD_BLOCK_SIZE; i++)
    c->blk_b[i] = (uint8_t)(i * 7u + seed);
  st = sd_write_block(&c->sd, lba, c->blk_b);
  if (st != HW_OK)
    return st;
  memset(c->blk_b, 0, sizeof c->blk_b);
  st = sd_read_block(&c->sd, lba, c->blk_b);
  if (st != HW_OK)
    return st;
  for (uint32_t i = 0; i < SD_BLOCK_SIZE; i++)
    if (c->blk_b[i] != (uint8_t)(i * 7u + seed))
      (*mismatch)++;
  if (restore)
  {
    hw_status_t rst = sd_write_block(&c->sd, lba, c->blk_a);
    if (rst != HW_OK)
      return rst;
  }
  return *mismatch == 0u ? HW_OK : HW_EVERIFY;
}

void app_init(const app_hw_t *hw)
{
  memset(&ctx, 0, sizeof ctx);
  ctx.hw = hw;
  ctx.oled_st = HW_ERROR;
  ctx.sd_st = HW_ERROR;
  ctx.ldr_st = HW_ERROR;
  (void)ssd1306_attach(&ctx.oled, hw->i2c, SSD1306_ADDR_DEFAULT);
  (void)sd_attach(&ctx.sd, hw->spi, hw->time);
  app_out(&ctx, "\r\nBOOT fw=%s\r\n", APP_FW_NAME);
  (void)selftest_run(&ctx);
  uint32_t now = app_now(&ctx);
  ctx.t_adc = now;
  ctx.t_oled = now;
  ctx.t_stream = now;
  app_out(&ctx, "READY\r\n");
}

void app_poll(void)
{
  app_ctx_t *c = &ctx;
  for (int ch = c->hw->con->getc(c->hw->con->ctx); ch >= 0; ch = c->hw->con->getc(c->hw->con->ctx))
    cli_feed(c, ch);

  uint32_t now = app_now(c);
  if (now - c->t_adc >= APP_ADC_PERIOD_MS)
  {
    c->t_adc += APP_ADC_PERIOD_MS;
    if (now - c->t_adc >= APP_ADC_PERIOD_MS)
      c->t_adc = now;
    app_sample_ldr(c);
  }
  if (now - c->t_oled >= APP_OLED_PERIOD_MS)
  {
    c->t_oled = now;
    bool led = c->hw->board->pin_read(c->hw->board->ctx, HW_PIN_LED);
    c->hw->board->pin_write(c->hw->board->ctx, HW_PIN_LED, !led);
    app_oled_render(c);
  }
  if (c->stream && now - c->t_stream >= APP_STREAM_PERIOD_MS)
  {
    c->t_stream = now;
    app_out(c, "DATA t_ms=%" PRIu32 " tl=%u tr=%u bl=%u br=%u lux=%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 " az=%u el=%u\r\n",
            now, c->ldr[0].raw, c->ldr[1].raw, c->ldr[2].raw, c->ldr[3].raw,
            c->ldr[0].lux, c->ldr[1].lux, c->ldr[2].lux, c->ldr[3].lux, c->az.deg, c->el.deg);
  }
}
