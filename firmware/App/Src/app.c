#include "app.h"

#include <inttypes.h>
#include <stdarg.h>
#include <string.h>
#include "app_ctx.h"
#include "fmt.h"

#ifndef APP_FW_SRC
#define APP_FW_SRC "unknown"
#endif

const char app_fw_src[] = APP_FW_SRC;

static app_ctx_t ctx;

app_ctx_t *app_ctx(void)
{
  return &ctx;
}

uint32_t app_now(const app_ctx_t *c)
{
  return c->hw->time->now_ms(c->hw->time->ctx);
}

uint32_t app_cyc(const app_ctx_t *c)
{
  return c->hw->time->now_cyc(c->hw->time->ctx);
}

uint32_t app_us(const app_ctx_t *c)
{
  return c->hw->time->now_us(c->hw->time->ctx);
}

void app_delay(const app_ctx_t *c, uint32_t ms)
{
  c->hw->time->delay_ms(c->hw->time->ctx, ms);
}

void app_out(app_ctx_t *c, const char *fmt, ...)
{
  char buf[160];
  va_list ap;
  va_start(ap, fmt);
  size_t n = fmt_vbuf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  size_t len = n < sizeof buf ? n : sizeof buf - 1u;
  uint32_t t0 = app_cyc(c);
  c->hw->con->write(c->hw->con->ctx, buf, len);
  app_stat(c, ST_TX, app_cyc(c) - t0);
}

void app_critical(const app_ctx_t *c, bool enter)
{
  c->hw->board->critical(c->hw->board->ctx, enter);
}

void app_stat(app_ctx_t *c, st_id_t id, uint32_t cyc)
{
  app_critical(c, true);
  perf_add(&c->st[id], cyc);
  app_critical(c, false);
}

bool app_request(app_ctx_t *c, app_req_t req, uint32_t arg)
{
  return c->os != NULL && c->os->post(c->os->ctx, req, arg);
}

void app_redraw(app_ctx_t *c)
{
  c->oled_force = true;
  (void)app_request(c, APP_REQ_OLED, 0);
}

void app_load_window(app_ctx_t *c, uint32_t busy_us, uint32_t win_us)
{
  if (win_us == 0u)
    return;
  c->load_last_pm = (uint32_t)(((uint64_t)busy_us * 1000u) / win_us);
  if (c->load_last_pm > c->load_max_pm)
    c->load_max_pm = c->load_last_pm;
  c->load_windows++;
}

void app_probe(const app_ctx_t *c, hw_pin_t pin, bool level)
{
  c->hw->board->pin_write(c->hw->board->ctx, pin, level);
}

void app_evt(app_ctx_t *c, ev_id_t id, uint32_t t_us, uint16_t arg)
{
  app_critical(c, true);
  if (c->evt_count == APP_EVT_RING)
    c->evt_lost++;
  else
  {
    evt_t *e = &c->evt[(c->evt_head + c->evt_count) % APP_EVT_RING];
    e->t_us = t_us;
    e->id = (uint8_t)id;
    e->arg = arg;
    c->evt_count++;
  }
  app_critical(c, false);
}

void app_sample_ldr(app_ctx_t *c)
{
  c->ldr_st = ldr_sample_all(c->hw->adc, &ldr_model_wokwi, c->ldr);
  c->adc_count++;
  for (uint8_t i = 0; i < LDR_COUNT; i++)
    c->lux[i] = (uint32_t)(((uint64_t)c->ldr[i].lux * c->cal[i]) / JOURNAL_CAL_ONE);
}

void app_park(app_ctx_t *c)
{
  (void)servo_set_deg(&c->az, APP_AZ_PARK);
  (void)servo_set_deg(&c->el, APP_EL_PARK);
}

void app_set_mode(app_ctx_t *c, track_mode_t m)
{
  app_critical(c, true);
  bool same = m == c->mode;
  if (!same)
  {
    c->mode = m;
    c->night.armed = false;
  }
  app_critical(c, false);
  if (same)
    return;
  if (m == MODE_NIGHT)
    app_park(c);
  c->log_now = true;
  (void)app_request(c, APP_REQ_LOG, 0);
  app_redraw(c);
  app_evt(c, EV_MODE, app_us(c), (uint16_t)m);
  app_out(c, "EV mode=%s t_ms=%" PRIu32 "\r\n", track_mode_str(m), app_now(c));
}

hw_status_t app_cal(app_ctx_t *c)
{
  if (c->ldr_st != HW_OK)
    return c->ldr_st;
  uint64_t sum = 0;
  for (uint8_t i = 0; i < LDR_COUNT; i++)
    sum += c->ldr[i].lux;
  uint32_t avg = (uint32_t)(sum / LDR_COUNT);
  uint16_t k[LDR_COUNT];
  for (uint8_t i = 0; i < LDR_COUNT; i++)
  {
    if (c->ldr[i].lux == 0u)
      return HW_ERANGE;
    uint32_t v = (uint32_t)(((uint64_t)avg * JOURNAL_CAL_ONE) / c->ldr[i].lux);
    if (v < JOURNAL_CAL_MIN || v > JOURNAL_CAL_MAX)
      return HW_ERANGE;
    k[i] = (uint16_t)v;
  }
  if (!c->journal.ready)
    return HW_ERROR;
  hw_status_t st = journal_cal_save(&c->sd, c->blk_a, k);
  if (st == HW_OK)
  {
    memcpy(c->cal, k, sizeof k);
    c->cal_st = HW_OK;
  }
  return st;
}

void app_stats_reset(app_ctx_t *c)
{
  memset(c->st, 0, sizeof c->st);
  perf_jitter_reset(&c->jit[J_SENSE], c->per_sense * 1000u);
  perf_jitter_reset(&c->jit[J_OLED], c->per_oled * 1000u);
  perf_jitter_reset(&c->jit[J_LOG], APP_LOG_PERIOD_MS * 1000u);
  c->load_last_pm = 0;
  c->load_max_pm = 0;
  c->load_windows = 0;
  c->btn_ignored = 0;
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

static void oled_render(app_ctx_t *c)
{
  char row[SSD1306_COLS + 1u];
  ssd1306_text(&c->oled, 0, 0, "HELIOSTAT LR4");
  fmt_buf(row, sizeof row, "MODE %-6s", track_mode_str(c->mode));
  ssd1306_text(&c->oled, 0, 1, row);
  fmt_buf(row, sizeof row, "AZ %3u   EL %3u", c->az.deg, c->el.deg);
  ssd1306_text(&c->oled, 0, 2, row);
  fmt_buf(row, sizeof row, "TL %4u  TR %4u", c->ldr[LDR_TL].raw, c->ldr[LDR_TR].raw);
  ssd1306_text(&c->oled, 0, 3, row);
  fmt_buf(row, sizeof row, "BL %4u  BR %4u", c->ldr[LDR_BL].raw, c->ldr[LDR_BR].raw);
  ssd1306_text(&c->oled, 0, 4, row);
  fmt_buf(row, sizeof row, "EH %5" PRId32 " EV %5" PRId32, c->err_h, c->err_v);
  ssd1306_text(&c->oled, 0, 5, row);
  fmt_buf(row, sizeof row, "SD %-3s LOG %-5" PRIu32, c->journal.ready ? "OK" : "ERR", c->journal.appended);
  ssd1306_text(&c->oled, 0, 6, row);
  fmt_buf(row, sizeof row, "UP %-8" PRIu32, app_now(c) / 1000u);
  ssd1306_text(&c->oled, 0, 7, row);
}

static void oled_lost(app_ctx_t *c, hw_status_t st)
{
  c->oled_st = st;
  c->oled.ready = false;
  c->t_oled_retry = app_now(c);
  app_evt(c, EV_OLED_LOST, app_us(c), (uint16_t)st);
  app_out(c, "ERR oled lost status=%s\r\n", hw_status_str(st));
}

static void sd_lost(app_ctx_t *c, hw_status_t st)
{
  c->sd_st = st;
  c->journal.ready = false;
  c->t_sd_retry = app_now(c);
  app_evt(c, EV_SD_LOST, app_us(c), (uint16_t)st);
  app_out(c, "ERR sd lost status=%s\r\n", hw_status_str(st));
}

bool app_cli_step(app_ctx_t *c)
{
  bool any = false;
  for (int ch = c->hw->con->getc(c->hw->con->ctx); ch >= 0; ch = c->hw->con->getc(c->hw->con->ctx))
  {
    cli_feed(c, ch);
    any = true;
  }
  return any;
}

bool app_button_step(app_ctx_t *c)
{
  uint32_t t_irq;
  if (!c->hw->board->button_event(c->hw->board->ctx, &t_irq))
    return false;
  app_probe(c, HW_PIN_PROBE_REACT, true);
  uint32_t lat = app_cyc(c) - t_irq;
  uint32_t now = app_now(c);
  uint32_t now_us = app_us(c);
  if (c->btn_events > 0u && now - c->btn_last_ms < APP_DEBOUNCE_MS)
  {
    c->btn_ignored++;
    app_probe(c, HW_PIN_PROBE_REACT, false);
    return true;
  }
  c->btn_last_ms = now;
  c->btn_events++;
  perf_add(&c->st[ST_BTN_LAT], lat);
  app_set_mode(c, c->mode == MODE_MANUAL ? MODE_AUTO : MODE_MANUAL);
  app_probe(c, HW_PIN_PROBE_REACT, false);
  app_evt(c, EV_BTN_IRQ, now_us - lat / c->hw->time->cyc_per_us, 0);
  app_evt(c, EV_BTN_REACT, now_us, (uint16_t)c->mode);
  return true;
}

static void track(app_ctx_t *c, uint32_t now)
{
  uint32_t avg = (c->lux[0] + c->lux[1] + c->lux[2] + c->lux[3]) / LDR_COUNT;
  app_set_mode(c, track_night_update(&c->night, c->mode, avg, now));
  if (c->mode != MODE_AUTO || c->ldr_st != HW_OK)
    return;
  const uint32_t *l = c->lux;
  c->err_h = track_error_pm(l[LDR_TL] + l[LDR_BL], l[LDR_TR] + l[LDR_BR]);
  c->err_v = track_error_pm(l[LDR_TL] + l[LDR_TR], l[LDR_BL] + l[LDR_BR]);
  int32_t sa = track_step(c->err_h);
  int32_t se = track_step(c->err_v);
  if (sa != 0)
    (void)servo_set_deg(&c->az, track_apply(c->az.deg, sa, c->az.min_deg, c->az.max_deg));
  if (se != 0)
    (void)servo_set_deg(&c->el, track_apply(c->el.deg, se, c->el.min_deg, c->el.max_deg));
  if (sa != 0 || se != 0)
    c->moves++;
}

void app_sense_step(app_ctx_t *c)
{
  uint32_t now = app_now(c);
  c->t_sense = now;
  app_probe(c, HW_PIN_PROBE_TASK, true);
  perf_jitter_mark(&c->jit[J_SENSE], app_us(c));
  app_sample_ldr(c);
  if (!c->first_ldr && c->ldr_st == HW_OK)
  {
    c->first_ldr = true;
    app_evt(c, EV_FIRST_LDR, app_us(c), 0);
  }
  track(c, now);
  app_probe(c, HW_PIN_PROBE_TASK, false);
}

static uint32_t left_ms(uint32_t elapsed, uint32_t period)
{
  return elapsed >= period ? 0u : period - elapsed;
}

uint32_t app_oled_wait_ms(const app_ctx_t *c)
{
  uint32_t now = app_now(c);
  if (!c->oled.ready)
    return left_ms(now - c->t_oled_retry, APP_OLED_RETRY_MS);
  return c->oled_force ? 0u : left_ms(now - c->t_oled, c->per_oled);
}

bool app_oled_step(app_ctx_t *c)
{
  uint32_t now = app_now(c);
  if (!c->oled_force && now - c->t_oled < c->per_oled)
    return false;
  if (!c->oled.ready)
    return false;
  bool forced = c->oled_force && now - c->t_oled < c->per_oled;
  c->oled_force = false;
  c->t_oled = now;
  app_probe(c, HW_PIN_PROBE_LONG, true);
  if (forced && c->jit[J_OLED].n > 0u)
    c->jit[J_OLED].t_prev = app_us(c);
  else
    perf_jitter_mark(&c->jit[J_OLED], app_us(c));
  bool led = c->hw->board->pin_read(c->hw->board->ctx, HW_PIN_LED);
  c->hw->board->pin_write(c->hw->board->ctx, HW_PIN_LED, !led);
  oled_render(c);
  hw_status_t st = ssd1306_flush(&c->oled);
  app_probe(c, HW_PIN_PROBE_LONG, false);
  c->oled_st = st;
  if (st != HW_OK)
    oled_lost(c, st);
  return true;
}

uint32_t app_log_wait_ms(const app_ctx_t *c)
{
  uint32_t now = app_now(c);
  uint32_t w = c->log_now ? 0u : left_ms(now - c->t_log, APP_LOG_PERIOD_MS);
  if (!c->journal.ready)
  {
    uint32_t r = left_ms(now - c->t_sd_retry, APP_SD_RETRY_MS);
    if (r < w)
      w = r;
  }
  return w;
}

void app_log_fill(app_ctx_t *c, uint32_t n)
{
  uint32_t t0 = app_now(c);
  app_probe(c, HW_PIN_PROBE_LONG, true);
  uint32_t done = 0;
  hw_status_t st = HW_OK;
  while (done < n && st == HW_OK)
  {
    char line[JOURNAL_LINE_MAX];
    uint16_t raw[LDR_COUNT] = { c->ldr[0].raw, c->ldr[1].raw, c->ldr[2].raw, c->ldr[3].raw };
    size_t len = journal_format(line, sizeof line, app_now(c), track_mode_str(c->mode), c->az.deg, c->el.deg, raw);
    st = journal_append(&c->journal, line, len);
    if (st == HW_OK)
      done++;
  }
  app_probe(c, HW_PIN_PROBE_LONG, false);
  app_out(c, "%s log fill n=%" PRIu32 " status=%s ms=%" PRIu32 "\r\n", st == HW_OK ? "OK" : "ERR", done,
          hw_status_str(st), app_now(c) - t0);
}

bool app_log_step(app_ctx_t *c)
{
  uint32_t now = app_now(c);
  bool periodic = now - c->t_log >= APP_LOG_PERIOD_MS;
  if (!periodic && !c->log_now)
    return false;
  if (periodic)
  {
    c->t_log += APP_LOG_PERIOD_MS;
    if (now - c->t_log >= APP_LOG_PERIOD_MS)
      c->t_log = now;
    perf_jitter_mark(&c->jit[J_LOG], app_us(c));
  }
  c->log_now = false;
  if (!c->journal.ready)
    return false;
  app_probe(c, HW_PIN_PROBE_LONG, true);
  char line[JOURNAL_LINE_MAX];
  uint16_t raw[LDR_COUNT];
  for (uint8_t i = 0; i < LDR_COUNT; i++)
    raw[i] = c->ldr[i].raw;
  size_t len = journal_format(line, sizeof line, now, track_mode_str(c->mode), c->az.deg, c->el.deg, raw);
  hw_status_t st = journal_append(&c->journal, line, len);
  app_probe(c, HW_PIN_PROBE_LONG, false);
  app_evt(c, st == HW_OK ? EV_LOG_WRITE : EV_LOG_FAIL, app_us(c), (uint16_t)st);
  if (st != HW_OK && st != HW_ERANGE)
    sd_lost(c, st);
  return true;
}

uint32_t app_stream_wait_ms(const app_ctx_t *c)
{
  return c->stream ? left_ms(app_now(c) - c->t_stream, APP_STREAM_PERIOD_MS) : APP_WAIT_FOREVER;
}

bool app_stream_step(app_ctx_t *c)
{
  uint32_t now = app_now(c);
  if (!c->stream || now - c->t_stream < APP_STREAM_PERIOD_MS)
    return false;
  c->t_stream = now;
  app_out(c, "DATA t_ms=%" PRIu32 " mode=%s tl=%u tr=%u bl=%u br=%u eh=%" PRId32 " ev=%" PRId32 " az=%u el=%u\r\n", now,
          track_mode_str(c->mode), c->ldr[0].raw, c->ldr[1].raw, c->ldr[2].raw, c->ldr[3].raw, c->err_h, c->err_v,
          c->az.deg, c->el.deg);
  return true;
}

bool app_oled_retry(app_ctx_t *c)
{
  uint32_t now = app_now(c);
  if (c->oled.ready || now - c->t_oled_retry < APP_OLED_RETRY_MS)
    return false;
  c->t_oled_retry = now;
  hw_status_t st = ssd1306_probe(&c->oled);
  if (st == HW_OK)
    st = ssd1306_init(&c->oled);
  c->oled_st = st;
  if (st == HW_OK)
  {
    c->oled_force = true;
    app_evt(c, EV_OLED_BACK, app_us(c), 0);
    app_out(c, "OK oled back\r\n");
  }
  return true;
}

bool app_sd_retry(app_ctx_t *c)
{
  uint32_t now = app_now(c);
  if (c->journal.ready || now - c->t_sd_retry < APP_SD_RETRY_MS)
    return false;
  c->t_sd_retry = now;
  hw_status_t st = sd_init(&c->sd);
  if (st == HW_OK)
    st = journal_open(&c->journal, &c->sd);
  c->sd_st = st;
  if (st == HW_OK)
  {
    c->log_now = true;
    app_evt(c, EV_SD_BACK, app_us(c), 0);
    app_out(c, "OK sd back lba=%" PRIu32 "\r\n", c->journal.lba);
  }
  return true;
}

static hw_status_t fi_xfer(void *p, const uint8_t *tx, uint8_t *rx, size_t len)
{
  app_ctx_t *c = p;
  const bus_spi_t *s = c->hw->spi;
  if (c->fault == FAULT_POWERLOSS && tx != NULL && len >= SD_BLOCK_SIZE)
  {
    (void)s->xfer(s->ctx, tx, rx, len / 2u);
    c->hw->board->reset(c->hw->board->ctx);
  }
  return s->xfer(s->ctx, tx, rx, len);
}

static void fi_select(void *p, bool active)
{
  app_ctx_t *c = p;
  c->hw->spi->select(c->hw->spi->ctx, active && c->fault != FAULT_SD);
}

static uint32_t fi_clock(void *p, uint32_t hz)
{
  app_ctx_t *c = p;
  return c->hw->spi->set_clock(c->hw->spi->ctx, hz);
}

void app_init(const app_hw_t *hw, const app_os_t *os)
{
  memset(&ctx, 0, sizeof ctx);
  ctx.hw = hw;
  ctx.os = os;
  app_evt(&ctx, EV_BOOT, app_us(&ctx), 0);
  ctx.spi = (bus_spi_t){ .ctx = &ctx, .xfer = fi_xfer, .select = fi_select, .set_clock = fi_clock };
  ctx.oled_st = HW_ERROR;
  ctx.sd_st = HW_ERROR;
  ctx.ldr_st = HW_ERROR;
  ctx.cal_st = HW_ERROR;
  ctx.mode = MODE_AUTO;
  ctx.per_sense = APP_SENSE_PERIOD_MS;
  ctx.per_oled = APP_OLED_PERIOD_MS;
  for (uint8_t i = 0; i < LDR_COUNT; i++)
    ctx.cal[i] = JOURNAL_CAL_ONE;
  (void)ssd1306_attach(&ctx.oled, hw->i2c, SSD1306_ADDR_DEFAULT);
  (void)sd_attach(&ctx.sd, &ctx.spi, hw->time);
  app_out(&ctx, "\r\nBOOT fw=%s src=%s\r\n", APP_FW_NAME, app_fw_src);
  (void)selftest_run(&ctx);
  if (ctx.sd_st == HW_OK)
    ctx.sd_st = journal_open(&ctx.journal, &ctx.sd);
  if (ctx.journal.ready)
    ctx.cal_st = journal_cal_load(&ctx.sd, ctx.blk_a, ctx.cal);
  if (ctx.cal_st != HW_OK)
    for (uint8_t i = 0; i < LDR_COUNT; i++)
      ctx.cal[i] = JOURNAL_CAL_ONE;
  app_out(&ctx, "INIT journal=%s lba=%" PRIu32 " off=%u cal=%s k=%u,%u,%u,%u\r\n", hw_status_str(ctx.sd_st),
          ctx.journal.lba, ctx.journal.off, hw_status_str(ctx.cal_st), ctx.cal[0], ctx.cal[1], ctx.cal[2], ctx.cal[3]);
  uint32_t now = app_now(&ctx);
  ctx.t_sense = now;
  ctx.t_oled = now;
  ctx.t_log = now;
  ctx.t_stream = now;
  ctx.t_oled_retry = now;
  ctx.t_sd_retry = now;
  ctx.log_now = true;
  ctx.oled_force = true;
  app_stats_reset(&ctx);
  app_evt(&ctx, EV_READY, app_us(&ctx), 0);
  app_out(&ctx, "READY t_ms=%" PRIu32 "\r\n", now);
}
