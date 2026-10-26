#include <inttypes.h>
#include <string.h>
#include "app_ctx.h"
#include "fmt.h"

#define CLI_MAX_ARGS 4u

static void cmd_help(app_ctx_t *c)
{
  app_out(c, "CMD help | status | selftest | set az|el <deg> | stream on|off | cap <name> | cap list | sd read <lba> | reboot\r\n");
}

static void cmd_status(app_ctx_t *c)
{
  app_out(c, "STATUS t_ms=%" PRIu32 " adc_n=%" PRIu32 " ldr=%s tl=%u tr=%u bl=%u br=%u az=%u el=%u oled=%s sd=%s stream=%d\r\n",
          app_now(c), c->adc_count, hw_status_str(c->ldr_st), c->ldr[0].raw, c->ldr[1].raw, c->ldr[2].raw,
          c->ldr[3].raw, c->az.deg, c->el.deg, hw_status_str(c->oled_st), hw_status_str(c->sd_st), c->stream);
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
  if (strcmp(argv[1], "az") == 0)
    s = &c->az;
  else if (strcmp(argv[1], "el") == 0)
    s = &c->el;
  if (s == NULL)
  {
    app_out(c, "ERR unknown axis %s\r\n", argv[1]);
    return;
  }
  hw_status_t st = servo_set_deg(s, deg);
  if (st == HW_ERANGE)
  {
    app_out(c, "ERR range %s=%" PRId32 " allowed=%u..%u\r\n", argv[1], deg, s->min_deg, s->max_deg);
    return;
  }
  uint16_t us = 0;
  if (st == HW_OK)
    st = servo_verify(s, &us);
  app_out(c, "%s %s deg=%u pulse_us=%u\r\n", st == HW_OK ? "OK" : "ERR", argv[1], s->deg, us);
}

static void cmd_stream(app_ctx_t *c, int argc, char **argv)
{
  if (argc == 2 && strcmp(argv[1], "on") == 0)
    c->stream = true;
  else if (argc == 2 && strcmp(argv[1], "off") == 0)
    c->stream = false;
  else
  {
    app_out(c, "ERR usage: stream on|off\r\n");
    return;
  }
  c->t_stream = app_now(c) - APP_STREAM_PERIOD_MS;
  app_out(c, "OK stream=%d\r\n", c->stream);
}

static void cmd_sd(app_ctx_t *c, int argc, char **argv)
{
  int32_t lba = 0;
  if (argc != 3 || strcmp(argv[1], "read") != 0 || !fmt_parse_i32(argv[2], &lba) || lba < 0)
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
  int argc = 0;
  argc = (int)fmt_split(line, argv, CLI_MAX_ARGS);
  if (argc == 0)
    return;
  if (strcmp(argv[0], "help") == 0)
    cmd_help(c);
  else if (strcmp(argv[0], "status") == 0)
    cmd_status(c);
  else if (strcmp(argv[0], "selftest") == 0)
    (void)selftest_run(c);
  else if (strcmp(argv[0], "set") == 0)
    cmd_set(c, argc, argv);
  else if (strcmp(argv[0], "stream") == 0)
    cmd_stream(c, argc, argv);
  else if (strcmp(argv[0], "cap") == 0 && argc == 2 && strcmp(argv[1], "list") == 0)
    capture_list(c);
  else if (strcmp(argv[0], "cap") == 0 && argc == 2)
    (void)capture_run(c, argv[1]);
  else if (strcmp(argv[0], "sd") == 0)
    cmd_sd(c, argc, argv);
  else if (strcmp(argv[0], "reboot") == 0)
  {
    app_out(c, "OK reboot\r\n");
    app_delay(c, 10);
    c->hw->board->reset(c->hw->board->ctx);
  }
  else
    app_out(c, "ERR unknown command: %s\r\n", argv[0]);
}

void cli_feed(app_ctx_t *c, int ch)
{
  if (ch == '\r' || ch == '\n')
  {
    if (c->line_overflow)
      app_out(c, "ERR line too long\r\n");
    else if (c->line_len > 0u)
    {
      c->line[c->line_len] = '\0';
      cli_exec(c, c->line);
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
