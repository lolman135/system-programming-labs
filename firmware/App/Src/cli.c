#include <inttypes.h>
#include <string.h>
#include "app_ctx.h"
#include "fmt.h"

#define CLI_MAX_ARGS 4u

static const char *const st_names[ST_COUNT] = {
  "loop", "cli", "button", "sense", "oled", "journal", "stream", "retry", "btn_latency", "cmd_latency", "uart_tx",
};

static const char *const jit_names[J_COUNT] = { "sense", "oled", "journal" };

static const char *const ev_names[EV_COUNT] = {
  "boot", "ready", "first_ldr", "btn_irq", "btn_react", "mode", "log_write", "log_fail",
  "cmd_rx", "cmd_done", "oled_lost", "oled_back", "sd_lost", "sd_back",
};

static bool is(const char *a, const char *b)
{
  return strcmp(a, b) == 0;
}

static void cmd_help(app_ctx_t *c)
{
  app_out(c, "CMD status | mode auto|manual | set az|el <deg> | park | cal | log [fill <n>] | reboot | selftest\r\n");
  app_out(c, "CMD stats [reset] | evt | mem | period sense|oled <ms> | fault oled|sd|powerloss|off | stream on|off\r\n");
  app_out(c, "CMD trig on|off | sd read <lba>\r\n");
}

static void cmd_status(app_ctx_t *c)
{
  app_out(c, "STATUS t_ms=%" PRIu32 " mode=%s az=%u el=%u tl=%u tr=%u bl=%u br=%u eh=%" PRId32 " ev=%" PRId32, app_now(c),
          track_mode_str(c->mode), c->az.deg, c->el.deg, c->ldr[0].raw, c->ldr[1].raw, c->ldr[2].raw, c->ldr[3].raw,
          c->err_h, c->err_v);
  app_out(c, " lux=%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 " ldr=%s oled=%s sd=%s log=%" PRIu32 " fault=%u\r\n",
          c->lux[0], c->lux[1], c->lux[2], c->lux[3], hw_status_str(c->ldr_st), hw_status_str(c->oled_st),
          hw_status_str(c->sd_st), c->journal.appended, (unsigned)c->fault);
}

static void cmd_mode(app_ctx_t *c, int argc, char **argv)
{
  if (argc == 2 && is(argv[1], "auto"))
    app_set_mode(c, MODE_AUTO);
  else if (argc == 2 && is(argv[1], "manual"))
    app_set_mode(c, MODE_MANUAL);
  else
  {
    app_out(c, "ERR usage: mode auto|manual\r\n");
    return;
  }
  app_out(c, "OK mode=%s\r\n", track_mode_str(c->mode));
}

static void cmd_set(app_ctx_t *c, int argc, char **argv)
{
  int32_t deg = 0;
  if (argc != 3 || !fmt_parse_i32(argv[2], &deg))
  {
    app_out(c, "ERR usage: set az|el <deg>\r\n");
    return;
  }
  servo_t *s = NULL;
  if (is(argv[1], "az"))
    s = &c->az;
  else if (is(argv[1], "el"))
    s = &c->el;
  if (s == NULL)
  {
    app_out(c, "ERR unknown axis %s\r\n", argv[1]);
    return;
  }
  if (deg < (int32_t)s->min_deg || deg > (int32_t)s->max_deg)
  {
    app_out(c, "ERR range %s=%" PRId32 " allowed=%u..%u\r\n", argv[1], deg, s->min_deg, s->max_deg);
    return;
  }
  app_set_mode(c, MODE_MANUAL);
  hw_status_t st = servo_set_deg(s, deg);
  uint16_t us = 0;
  if (st == HW_OK)
    st = servo_verify(s, &us);
  c->oled_force = true;
  app_out(c, "%s %s deg=%u pulse_us=%u\r\n", st == HW_OK ? "OK" : "ERR", argv[1], s->deg, us);
}

static void cmd_park(app_ctx_t *c)
{
  app_set_mode(c, MODE_MANUAL);
  app_park(c);
  c->oled_force = true;
  app_out(c, "OK park az=%u el=%u\r\n", c->az.deg, c->el.deg);
}

static void cmd_cal(app_ctx_t *c)
{
  hw_status_t st = app_cal(c);
  app_out(c, "%s cal status=%s k=%u,%u,%u,%u\r\n", st == HW_OK ? "OK" : "ERR", hw_status_str(st), c->cal[0], c->cal[1],
          c->cal[2], c->cal[3]);
}

static void log_line(void *p, const char *line, size_t len, bool valid)
{
  app_ctx_t *c = p;
  if (len > JOURNAL_LINE_MAX)
    len = JOURNAL_LINE_MAX;
  char buf[JOURNAL_LINE_MAX + 1u];
  memcpy(buf, line, len);
  while (len > 0u && (buf[len - 1u] == '\n' || buf[len - 1u] == '\r'))
    len--;
  buf[len] = '\0';
  app_out(c, "%s%s\r\n", valid ? "" : "BAD ", buf);
}

static void cmd_log(app_ctx_t *c, int argc, char **argv)
{
  int32_t n = 0;
  if (argc == 3 && is(argv[1], "fill") && fmt_parse_i32(argv[2], &n) && n > 0 && n <= (int32_t)APP_FILL_MAX)
  {
    uint32_t t0 = app_now(c);
    app_probe(c, HW_PIN_PROBE_LONG, true);
    int32_t done = 0;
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
    app_out(c, "%s log fill n=%" PRId32 " status=%s ms=%" PRIu32 "\r\n", st == HW_OK ? "OK" : "ERR", done,
            hw_status_str(st), app_now(c) - t0);
    return;
  }
  if (argc != 1 || !c->journal.ready)
  {
    app_out(c, "ERR log usage=log [fill <n>] journal=%s\r\n", c->journal.ready ? "OK" : "OFF");
    return;
  }
  uint32_t t0 = app_now(c);
  uint32_t lines = 0;
  uint32_t bad = 0;
  app_out(c, "LOG BEGIN t_ms,mode,az,el,tl,tr,bl,br,crc\r\n");
  app_probe(c, HW_PIN_PROBE_LONG, true);
  hw_status_t st = journal_scan(&c->journal, c->blk_b, log_line, c, &lines, &bad);
  app_probe(c, HW_PIN_PROBE_LONG, false);
  app_out(c, "LOG END status=%s lines=%" PRIu32 " bad=%" PRIu32 " blocks=%" PRIu32 " ms=%" PRIu32 "\r\n",
          hw_status_str(st), lines, bad, c->journal.lba - JOURNAL_FIRST_LBA + 1u, app_now(c) - t0);
}

static void stat_line(app_ctx_t *c, const char *name, const perf_stat_t *s)
{
  uint32_t k = c->hw->time->cyc_per_us;
  app_out(c, "STAT name=%s n=%" PRIu32 " min_us=%" PRIu32 " avg_us=%" PRIu32 " max_us=%" PRIu32 "\r\n", name, s->n,
          s->min / k, perf_avg(s) / k, s->max / k);
}

static void cmd_stats(app_ctx_t *c, int argc, char **argv)
{
  if (argc == 2 && is(argv[1], "reset"))
  {
    app_stats_reset(c);
    app_out(c, "OK stats reset t_ms=%" PRIu32 "\r\n", app_now(c));
    return;
  }
  perf_stat_t snap[ST_COUNT];
  memcpy(snap, c->st, sizeof snap);
  app_out(c, "STATS BEGIN t_ms=%" PRIu32 " fw=%s src=%s\r\n", app_now(c), APP_FW_NAME, app_fw_src);
  for (unsigned i = 0; i < ST_COUNT; i++)
    stat_line(c, st_names[i], &snap[i]);
  for (unsigned i = 0; i < J_COUNT; i++)
  {
    const perf_jitter_t *j = &c->jit[i];
    app_out(c, "JITTER name=%s period_us=%" PRIu32 " n=%" PRIu32 " min_us=%" PRId32 " max_us=%" PRId32 " missed=%" PRIu32
            " hist=%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 ",%" PRIu32 "\r\n",
            jit_names[i], j->period_us, j->n, j->jmin, j->jmax, j->missed, j->hist[0], j->hist[1], j->hist[2],
            j->hist[3], j->hist[4]);
  }
  uint32_t t0 = app_cyc(c);
  for (unsigned i = 0; i < 32u; i++)
    (void)app_cyc(c);
  uint32_t t1 = app_cyc(c);
  for (unsigned i = 0; i < 32u; i++)
  {
    app_probe(c, HW_PIN_PROBE_TASK, true);
    app_probe(c, HW_PIN_PROBE_TASK, false);
  }
  uint32_t t2 = app_cyc(c);
  volatile uint32_t spin = 1000u;
  while (spin != 0u)
    spin--;
  uint32_t t3 = app_cyc(c);
  app_out(c, "OVERHEAD now_cyc=%" PRIu32 " probe_pulse=%" PRIu32 " spin1000=%" PRIu32 " unit=cyc cyc_per_us=%" PRIu32 "\r\n",
          (t1 - t0) / 33u, (t2 - t1) / 32u, t3 - t2, c->hw->time->cyc_per_us);
  app_out(c, "LOAD last_pm=%" PRIu32 " max_pm=%" PRIu32 " windows=%" PRIu32 "\r\n", c->load_last_pm, c->load_max_pm,
          c->load_windows);
  const hw_board_t *b = c->hw->board;
  app_out(c, "CNT rx_dropped=%" PRIu32 " rx_overrun=%" PRIu32 " eol_dropped=%" PRIu32 " btn_edges=%" PRIu32
          " btn_events=%" PRIu32 " btn_ignored=%" PRIu32 " moves=%" PRIu32 " log_err=%" PRIu32 " evt_lost=%" PRIu32 "\r\n",
          b->counter(b->ctx, HW_CNT_RX_DROPPED), b->counter(b->ctx, HW_CNT_RX_OVERRUN),
          b->counter(b->ctx, HW_CNT_EOL_DROPPED), b->counter(b->ctx, HW_CNT_BTN_EDGES), c->btn_events, c->btn_ignored,
          c->moves, c->journal.errors, c->evt_lost);
  app_out(c, "STATS END\r\n");
}

static void cmd_evt(app_ctx_t *c)
{
  uint8_t n = c->evt_count;
  app_out(c, "EVT BEGIN n=%u lost=%" PRIu32 "\r\n", n, c->evt_lost);
  for (uint8_t i = 0; i < n; i++)
  {
    const evt_t *e = &c->evt[(c->evt_head + i) % APP_EVT_RING];
    app_out(c, "EVT t_us=%" PRIu32 " name=%s arg=%u\r\n", e->t_us, ev_names[e->id], e->arg);
  }
  c->evt_head = (uint8_t)((c->evt_head + n) % APP_EVT_RING);
  c->evt_count = (uint8_t)(c->evt_count - n);
  c->evt_lost = 0;
  app_out(c, "EVT END\r\n");
}

static void cmd_mem(app_ctx_t *c)
{
  const hw_board_t *b = c->hw->board;
  uint32_t used = b->counter(b->ctx, HW_CNT_STACK_USED);
  uint32_t area = b->counter(b->ctx, HW_CNT_STACK_AREA);
  app_out(c, "MEM stack_used=%" PRIu32 " stack_area=%" PRIu32 " stack_free=%" PRIu32 " ctx=%u heap=0\r\n", used, area,
          area - used, (unsigned)sizeof *c);
}

static void cmd_period(app_ctx_t *c, int argc, char **argv)
{
  int32_t ms = 0;
  if (argc != 3 || !fmt_parse_i32(argv[2], &ms) || ms < (int32_t)APP_PERIOD_MIN_MS || ms > (int32_t)APP_PERIOD_MAX_MS ||
      !(is(argv[1], "sense") || is(argv[1], "oled")))
  {
    app_out(c, "ERR usage: period sense|oled <ms>\r\n");
    return;
  }
  if (is(argv[1], "sense"))
    c->per_sense = (uint32_t)ms;
  else
    c->per_oled = (uint32_t)ms;
  app_stats_reset(c);
  app_out(c, "OK period sense=%" PRIu32 " oled=%" PRIu32 "\r\n", c->per_sense, c->per_oled);
}

static void cmd_fault(app_ctx_t *c, int argc, char **argv)
{
  static const char *const names[] = { "off", "oled", "sd", "powerloss" };
  for (unsigned i = 0; argc == 2 && i < sizeof names / sizeof names[0]; i++)
  {
    if (!is(argv[1], names[i]))
      continue;
    c->fault = (fault_t)i;
    c->oled.addr = c->fault == FAULT_OLED ? APP_OLED_FAULT_ADDR : SSD1306_ADDR_DEFAULT;
    app_out(c, "OK fault=%s t_ms=%" PRIu32 "\r\n", names[i], app_now(c));
    return;
  }
  app_out(c, "ERR usage: fault off|oled|sd|powerloss\r\n");
}

static bool on_off(int argc, char **argv, bool *v)
{
  if (argc != 2 || !(is(argv[1], "on") || is(argv[1], "off")))
    return false;
  *v = is(argv[1], "on");
  return true;
}

static void cmd_sd(app_ctx_t *c, int argc, char **argv)
{
  int32_t lba = 0;
  if (argc != 3 || !is(argv[1], "read") || !fmt_parse_i32(argv[2], &lba) || lba < 0)
  {
    app_out(c, "ERR usage: sd read <lba>\r\n");
    return;
  }
  hw_status_t st = sd_read_block(&c->sd, (uint32_t)lba, c->blk_a);
  if (st != HW_OK)
  {
    app_out(c, "ERR sd read lba=%" PRId32 " status=%s\r\n", lba, hw_status_str(st));
    return;
  }
  app_out(c, "OK sd lba=%" PRId32 " data=", lba);
  for (unsigned i = 0; i < 16u; i++)
    app_out(c, "%02X", c->blk_a[i]);
  app_out(c, " sig=%02X%02X crc_err=%" PRIu32 "\r\n", c->blk_a[510], c->blk_a[511], c->sd.crc_errors);
}

void cli_exec(app_ctx_t *c, char *line)
{
  char *argv[CLI_MAX_ARGS];
  int argc = (int)fmt_split(line, argv, CLI_MAX_ARGS);
  bool v = false;
  if (argc == 0)
    return;
  const char *cmd = argv[0];
  if (is(cmd, "help"))
    cmd_help(c);
  else if (is(cmd, "status"))
    cmd_status(c);
  else if (is(cmd, "mode"))
    cmd_mode(c, argc, argv);
  else if (is(cmd, "set"))
    cmd_set(c, argc, argv);
  else if (is(cmd, "park"))
    cmd_park(c);
  else if (is(cmd, "cal"))
    cmd_cal(c);
  else if (is(cmd, "log"))
    cmd_log(c, argc, argv);
  else if (is(cmd, "selftest"))
    (void)selftest_run(c);
  else if (is(cmd, "stats"))
    cmd_stats(c, argc, argv);
  else if (is(cmd, "evt"))
    cmd_evt(c);
  else if (is(cmd, "mem"))
    cmd_mem(c);
  else if (is(cmd, "period"))
    cmd_period(c, argc, argv);
  else if (is(cmd, "fault"))
    cmd_fault(c, argc, argv);
  else if (is(cmd, "stream") && on_off(argc, argv, &v))
  {
    c->stream = v;
    c->t_stream = app_now(c) - APP_STREAM_PERIOD_MS;
    app_out(c, "OK stream=%d\r\n", v);
  }
  else if (is(cmd, "trig") && on_off(argc, argv, &v))
  {
    app_probe(c, HW_PIN_TRIG, v);
    app_out(c, "OK trig=%d t_ms=%" PRIu32 "\r\n", v, app_now(c));
  }
  else if (is(cmd, "sd"))
    cmd_sd(c, argc, argv);
  else if (is(cmd, "reboot"))
  {
    app_out(c, "OK reboot\r\n");
    app_delay(c, 10);
    c->hw->board->reset(c->hw->board->ctx);
  }
  else
    app_out(c, "ERR unknown command: %s\r\n", cmd);
}

void cli_feed(app_ctx_t *c, int ch)
{
  if (ch == '\r' || ch == '\n')
  {
    uint32_t t_rx = 0;
    bool have = c->hw->con->eol_time(c->hw->con->ctx, &t_rx);
    if (c->line_overflow)
      app_out(c, "ERR line too long\r\n");
    else if (c->line_len > 0u)
    {
      if (have)
      {
        uint32_t lat = app_cyc(c) - t_rx;
        perf_add(&c->st[ST_CMD_LAT], lat);
        app_evt(c, EV_CMD_RX, app_us(c) - lat / c->hw->time->cyc_per_us, c->line_len);
      }
      c->line[c->line_len] = '\0';
      cli_exec(c, c->line);
      app_evt(c, EV_CMD_DONE, app_us(c), 0);
    }
    c->line_len = 0;
    c->line_overflow = false;
    return;
  }
  if (ch == 0x08 || ch == 0x7F)
  {
    if (c->line_len > 0u)
      c->line_len--;
    return;
  }
  if (ch < 0x20 || ch > 0x7E)
    return;
  if (c->line_len + 1u >= APP_LINE_MAX)
  {
    c->line_overflow = true;
    return;
  }
  c->line[c->line_len++] = (char)ch;
}
