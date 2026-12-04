#include "fakes.h"

#include <string.h>

const uint8_t vcd_csd[16] = { 0x40, 0x0E, 0x00, 0x5A, 0x5B, 0x09, 0x00, 0x00,
                              0x00, 0x0F, 0x40, 0x80, 0x0A, 0x40, 0x00, 0x00 };
const uint8_t vcd_cid[16] = { 0x42, 0x43, 0x4D, 0x57, 0x4F, 0x4B, 0x57, 0x49,
                              0x10, 0xFE, 0xCA, 0xFE, 0xCA, 0x01, 0xB9, 0x00 };

static uint32_t time_now(void *ctx)
{
  fake_time_t *t = ctx;
  uint32_t v = t->now;
  t->now += t->tick;
  return v;
}

static uint32_t time_now_us(void *ctx)
{
  fake_time_t *t = ctx;
  return t->now * 1000u;
}

static uint32_t time_now_cyc(void *ctx)
{
  fake_time_t *t = ctx;
  return t->now * 1000u;
}

static void time_delay(void *ctx, uint32_t ms)
{
  fake_time_t *t = ctx;
  t->now += ms;
  t->delays++;
}

void fake_time_init(fake_time_t *t)
{
  memset(t, 0, sizeof *t);
  t->tick = 1;
  t->port.ctx = t;
  t->port.now_ms = time_now;
  t->port.delay_ms = time_delay;
  t->port.now_us = time_now_us;
  t->port.now_cyc = time_now_cyc;
  t->port.cyc_per_us = 1;
}

static fake_i2c_rec_t *i2c_rec(fake_i2c_t *b, char op, uint8_t addr)
{
  b->total++;
  if (b->n >= FAKE_I2C_LOG)
    return NULL;
  fake_i2c_rec_t *r = &b->log[b->n++];
  memset(r, 0, sizeof *r);
  r->op = op;
  r->addr = addr;
  return r;
}

static hw_status_t i2c_probe(void *ctx, uint8_t addr)
{
  fake_i2c_t *b = ctx;
  (void)i2c_rec(b, 'P', addr);
  return addr == b->present ? HW_OK : HW_NACK;
}

static hw_status_t i2c_write(void *ctx, uint8_t addr, uint8_t reg, const uint8_t *data, size_t len)
{
  fake_i2c_t *b = ctx;
  if (addr != b->present)
  {
    (void)i2c_rec(b, 'N', addr);
    return HW_NACK;
  }
  if (b->fail_after == 0)
  {
    (void)i2c_rec(b, 'F', addr);
    return b->fail_status;
  }
  if (b->fail_after > 0)
    b->fail_after--;
  fake_i2c_rec_t *r = i2c_rec(b, 'W', addr);
  if (r != NULL)
  {
    r->reg = reg;
    r->len = (uint8_t)len;
    memcpy(r->data, data, len < FAKE_I2C_DATA ? len : FAKE_I2C_DATA);
  }
  return HW_OK;
}

static hw_status_t i2c_read(void *ctx, uint8_t addr, uint8_t *data, size_t len)
{
  fake_i2c_t *b = ctx;
  (void)i2c_rec(b, 'R', addr);
  if (addr != b->present)
    return HW_NACK;
  memset(data, b->read_value, len);
  return HW_OK;
}

void fake_i2c_init(fake_i2c_t *b, uint8_t present)
{
  memset(b, 0, sizeof *b);
  b->present = present;
  b->fail_after = -1;
  b->fail_status = HW_ERROR;
  b->read_value = 0xFF;
  b->port.ctx = b;
  b->port.clock_hz = 100000;
  b->port.probe = i2c_probe;
  b->port.write_reg = i2c_write;
  b->port.read = i2c_read;
}

uint32_t fake_i2c_count(const fake_i2c_t *b, char op)
{
  uint32_t n = 0;
  for (uint32_t i = 0; i < b->n; i++)
    if (b->log[i].op == op)
      n++;
  return n;
}

static hw_status_t adc_read(void *ctx, uint8_t index, uint16_t *raw)
{
  fake_adc_t *a = ctx;
  a->reads++;
  if (index >= 4u)
    return HW_EINVAL;
  if (a->st[index] != HW_OK)
    return a->st[index];
  *raw = a->raw[index];
  return HW_OK;
}

void fake_adc_init(fake_adc_t *a, uint16_t raw)
{
  memset(a, 0, sizeof *a);
  for (unsigned i = 0; i < 4u; i++)
    a->raw[i] = raw;
  a->port.ctx = a;
  a->port.vref_mv = 3300;
  a->port.full_scale = 4095;
  a->port.read = adc_read;
}

static hw_status_t pwm_start(void *ctx)
{
  (void)ctx;
  return HW_OK;
}

static hw_status_t pwm_set(void *ctx, uint8_t ch, uint16_t us)
{
  fake_pwm_t *p = ctx;
  p->sets++;
  if (p->set_status != HW_OK)
    return p->set_status;
  p->us[ch & 3u] = us;
  return HW_OK;
}

static uint16_t pwm_get(void *ctx, uint8_t ch)
{
  fake_pwm_t *p = ctx;
  return (uint16_t)(p->us[ch & 3u] + p->drift);
}

static uint32_t pwm_period(void *ctx)
{
  (void)ctx;
  return 20000;
}

void fake_pwm_init(fake_pwm_t *p)
{
  memset(p, 0, sizeof *p);
  p->port.ctx = p;
  p->port.start = pwm_start;
  p->port.set_us = pwm_set;
  p->port.get_us = pwm_get;
  p->port.period_us = pwm_period;
}

uint8_t fake_crc7(const uint8_t *d, unsigned n)
{
  unsigned reg = 0;
  for (unsigned i = 0; i < n * 8u; i++)
  {
    unsigned bit = (d[i / 8u] >> (7u - i % 8u)) & 1u;
    unsigned top = (reg >> 6) & 1u;
    reg = (reg << 1) & 0x7Fu;
    if ((top ^ bit) != 0u)
      reg ^= 0x09u;
  }
  return (uint8_t)((reg << 1) | 1u);
}

uint16_t fake_crc16(const uint8_t *d, unsigned n)
{
  static uint16_t table[256];
  static int ready;
  if (!ready)
  {
    for (unsigned i = 0; i < 256u; i++)
    {
      uint16_t c = (uint16_t)(i << 8);
      for (int b = 0; b < 8; b++)
        c = (uint16_t)(((c & 0x8000u) != 0u) ? ((unsigned)c << 1) ^ 0x1021u : (unsigned)c << 1);
      table[i] = c;
    }
    ready = 1;
  }
  uint16_t crc = 0;
  for (unsigned i = 0; i < n; i++)
    crc = (uint16_t)((crc << 8) ^ table[((crc >> 8) ^ d[i]) & 0xFFu]);
  return crc;
}

enum
{
  RX_CMD = 0,
  RX_WTOKEN,
  RX_WDATA
};

static void push(fake_sd_t *s, uint8_t b)
{
  if (s->out_len < sizeof s->out)
    s->out[s->out_len++] = b;
}

const uint8_t *fake_sd_block(const fake_sd_t *s, uint32_t lba)
{
  for (uint32_t i = 0; i < s->mem_used; i++)
    if (s->mem_lba[i] == lba)
      return s->mem[i];
  return NULL;
}

static void store(fake_sd_t *s, uint32_t lba, const uint8_t *data)
{
  uint32_t slot = s->mem_used;
  for (uint32_t i = 0; i < s->mem_used; i++)
    if (s->mem_lba[i] == lba)
      slot = i;
  if (slot == s->mem_used)
  {
    if (s->mem_used < FAKE_SD_BLOCKS)
      s->mem_used++;
    else
      slot = 0;
  }
  s->mem_lba[slot] = lba;
  memcpy(s->mem[slot], data, 512);
}

static void push_data(fake_sd_t *s, uint8_t cmd, const uint8_t *data, unsigned len)
{
  if (s->no_token_cmd == cmd)
    return;
  push(s, 0xFF);
  push(s, 0xFF);
  push(s, s->bad_token != 0u ? s->bad_token : 0xFE);
  for (unsigned i = 0; i < len; i++)
    push(s, data[i]);
  uint16_t crc = fake_crc16(data, len);
  if (s->corrupt_crc)
    crc ^= 1u;
  push(s, (uint8_t)(crc >> 8));
  push(s, (uint8_t)crc);
}

static bool to_lba(const fake_sd_t *s, uint32_t arg, uint32_t *lba)
{
  if (s->kind == FAKE_SD_HC)
  {
    *lba = arg;
    return true;
  }
  if (arg % 512u != 0u)
    return false;
  *lba = arg / 512u;
  return true;
}

static void command(fake_sd_t *s)
{
  uint8_t cmd = s->frame[0] & 0x3Fu;
  uint32_t arg = ((uint32_t)s->frame[1] << 24) | ((uint32_t)s->frame[2] << 16) | ((uint32_t)s->frame[3] << 8) |
                 s->frame[4];
  if (s->ncmd == 0u)
    s->clocks_before_first_cmd = s->clocks_idle;
  if (s->ncmd < FAKE_SD_LOG)
  {
    s->cmd_log[s->ncmd] = cmd;
    s->arg_log[s->ncmd] = arg;
  }
  s->ncmd++;
  if (!s->present)
    return;
  s->out_len = 0;
  s->out_pos = 0;
  push(s, 0xFF);
  uint8_t idle = s->idle ? 1u : 0u;
  if (fake_crc7(s->frame, 5) != s->frame[5])
  {
    s->crc7_fail++;
    push(s, (uint8_t)(0x08u | idle));
    return;
  }
  bool app = s->app;
  s->app = false;
  if (cmd == s->r1_override_cmd)
  {
    push(s, s->r1_override);
    return;
  }
  uint32_t lba = 0;
  switch (cmd)
  {
    case 0:
      s->idle = true;
      push(s, 0x01);
      break;
    case 8:
      if (s->kind == FAKE_SD_V1)
      {
        push(s, 0x05);
        break;
      }
      push(s, idle);
      push(s, 0x00);
      push(s, 0x00);
      push(s, s->bad_r7 ? 0x02 : 0x01);
      push(s, (uint8_t)arg);
      break;
    case 55:
      s->app = true;
      push(s, idle);
      break;
    case 41:
      if (!app)
        push(s, (uint8_t)(0x04u | idle));
      else if (s->acmd41_never_ready)
        push(s, 0x01);
      else if (s->acmd41_busy > 0)
      {
        s->acmd41_busy--;
        push(s, 0x01);
      }
      else
      {
        s->idle = false;
        push(s, 0x00);
      }
      break;
    case 58:
    {
      uint32_t ocr = s->kind == FAKE_SD_HC ? 0xC0FF8000u : 0x80FF8000u;
      push(s, idle);
      push(s, (uint8_t)(ocr >> 24));
      push(s, (uint8_t)(ocr >> 16));
      push(s, (uint8_t)(ocr >> 8));
      push(s, (uint8_t)ocr);
      break;
    }
    case 16:
      push(s, arg == 512u ? idle : (uint8_t)(0x40u | idle));
      break;
    case 9:
      push(s, 0x00);
      push_data(s, cmd, s->csd, 16);
      break;
    case 10:
      push(s, 0x00);
      push_data(s, cmd, s->cid, 16);
      break;
    case 17:
    {
      if (!to_lba(s, arg, &lba))
      {
        push(s, 0x20);
        break;
      }
      uint8_t blk[512];
      const uint8_t *src = fake_sd_block(s, lba);
      if (src == NULL)
      {
        for (unsigned i = 0; i < 512u; i++)
          blk[i] = s->blank ? 0u : (uint8_t)(i ^ lba);
        src = blk;
      }
      push(s, 0x00);
      push_data(s, cmd, src, 512);
      break;
    }
    case 24:
      if (!to_lba(s, arg, &lba))
      {
        push(s, 0x20);
        break;
      }
      push(s, 0x00);
      s->waddr = lba;
      s->rx_state = RX_WTOKEN;
      break;
    case 13:
      push(s, 0x00);
      push(s, 0x00);
      break;
    default:
      push(s, (uint8_t)(0x04u | idle));
      break;
  }
}

static void finish_write(fake_sd_t *s)
{
  uint16_t got = (uint16_t)(((uint16_t)s->wbuf[512] << 8) | s->wbuf[513]);
  uint8_t resp = s->data_resp;
  if (got != fake_crc16(s->wbuf, 512))
  {
    s->crc16_fail++;
    resp = 0x0B;
  }
  if (resp == 0x05u)
    store(s, s->waddr, s->wbuf);
  s->out_len = 0;
  s->out_pos = 0;
  push(s, (uint8_t)(0xE0u | resp));
  if (s->busy_forever)
    s->busy_inf = true;
  else
    for (int i = 0; i < s->busy_bytes; i++)
      push(s, 0x00);
  s->rx_state = RX_CMD;
}

static uint8_t exchange(fake_sd_t *s, uint8_t tx)
{
  if (!s->cs)
  {
    s->clocks_idle += 8u;
    return 0xFF;
  }
  if (s->miso_low)
    return 0x00;
  if (s->out_pos < s->out_len)
    return s->out[s->out_pos++];
  if (s->busy_inf)
    return 0x00;
  switch (s->rx_state)
  {
    case RX_WTOKEN:
      if (tx == 0xFEu)
      {
        s->rx_state = RX_WDATA;
        s->wpos = 0;
      }
      return 0xFF;
    case RX_WDATA:
      s->wbuf[s->wpos++] = tx;
      if (s->wpos == sizeof s->wbuf)
        finish_write(s);
      return 0xFF;
    default:
      break;
  }
  if (s->frame_len == 0u && (tx & 0xC0u) != 0x40u)
    return 0xFF;
  s->frame[s->frame_len++] = tx;
  if (s->frame_len == sizeof s->frame)
  {
    s->frame_len = 0;
    command(s);
  }
  return 0xFF;
}

static hw_status_t sd_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
  fake_sd_t *s = ctx;
  if (s->xfer_status != HW_OK)
    return s->xfer_status;
  if (s->xfer_fail_min_len != 0u && len >= s->xfer_fail_min_len)
    return HW_ERROR;
  for (size_t i = 0; i < len; i++)
  {
    uint8_t r = exchange(s, tx != NULL ? tx[i] : 0xFF);
    if (rx != NULL)
      rx[i] = r;
  }
  return HW_OK;
}

static void sd_select(void *ctx, bool active)
{
  fake_sd_t *s = ctx;
  s->cs = active;
  if (!active)
  {
    s->out_len = 0;
    s->out_pos = 0;
    s->frame_len = 0;
    s->busy_inf = false;
    s->rx_state = RX_CMD;
  }
}

static uint32_t sd_clock(void *ctx, uint32_t hz)
{
  fake_sd_t *s = ctx;
  if (s->nclk < 8u)
    s->clk_log[s->nclk] = hz;
  s->nclk++;
  return hz > 12000000u ? 12000000u : hz;
}

void fake_sd_init(fake_sd_t *s, fake_sd_kind_t kind)
{
  memset(s, 0, sizeof *s);
  s->kind = kind;
  s->present = true;
  s->data_resp = 0x05;
  s->busy_bytes = 17;
  s->r1_override_cmd = FAKE_SD_NO_CMD;
  s->no_token_cmd = FAKE_SD_NO_CMD;
  memcpy(s->csd, vcd_csd, 16);
  memcpy(s->cid, vcd_cid, 16);
  s->port.ctx = s;
  s->port.xfer = sd_xfer;
  s->port.select = sd_select;
  s->port.set_clock = sd_clock;
}
