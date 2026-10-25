#include "ssd1306.h"

#include <stddef.h>
#include <string.h>
#include "font5x7.h"

const uint8_t ssd1306_init_seq[] = {
  0xAE,
  0xD5, 0x80,
  0xA8, 0x3F,
  0xD3, 0x00,
  0x40,
  0x8D, 0x14,
  0x20, 0x00,
  0xA1,
  0xC8,
  0xDA, 0x12,
  0x81, 0xCF,
  0xD9, 0xF1,
  0xDB, 0x40,
  0xA4,
  0xA6,
  0x2E,
};

const uint8_t ssd1306_init_seq_len = (uint8_t)sizeof ssd1306_init_seq;

hw_status_t ssd1306_attach(ssd1306_t *d, const bus_i2c_t *bus, uint8_t addr)
{
  if (d == NULL || bus == NULL)
    return HW_EINVAL;
  d->bus = bus;
  d->addr = addr;
  d->ready = false;
  d->dirty = 0;
  memset(d->fb, 0, sizeof d->fb);
  return HW_OK;
}

hw_status_t ssd1306_probe(const ssd1306_t *d)
{
  if (d == NULL || d->bus == NULL)
    return HW_EINVAL;
  return d->bus->probe(d->bus->ctx, d->addr);
}

hw_status_t ssd1306_read_status(const ssd1306_t *d, uint8_t *status)
{
  if (d == NULL || d->bus == NULL || status == NULL)
    return HW_EINVAL;
  return d->bus->read(d->bus->ctx, d->addr, status, 1);
}

hw_status_t ssd1306_command(const ssd1306_t *d, const uint8_t *cmd, uint8_t len)
{
  if (d == NULL || d->bus == NULL || cmd == NULL || len == 0)
    return HW_EINVAL;
  return d->bus->write_reg(d->bus->ctx, d->addr, SSD1306_CTRL_CMD, cmd, len);
}

hw_status_t ssd1306_set_display(const ssd1306_t *d, bool on)
{
  uint8_t cmd = on ? 0xAF : 0xAE;
  return ssd1306_command(d, &cmd, 1);
}

hw_status_t ssd1306_init(ssd1306_t *d)
{
  if (d == NULL)
    return HW_EINVAL;
  d->ready = false;
  hw_status_t st = ssd1306_command(d, ssd1306_init_seq, ssd1306_init_seq_len);
  if (st != HW_OK)
    return st;
  ssd1306_clear(d);
  st = ssd1306_flush_all(d);
  if (st != HW_OK)
    return st;
  st = ssd1306_set_display(d, true);
  if (st == HW_OK)
    d->ready = true;
  return st;
}

void ssd1306_clear(ssd1306_t *d)
{
  if (d == NULL)
    return;
  for (uint8_t p = 0; p < SSD1306_PAGES; p++)
  {
    uint8_t *row = &d->fb[(uint32_t)p * SSD1306_WIDTH];
    for (uint32_t x = 0; x < SSD1306_WIDTH; x++)
    {
      if (row[x] != 0u)
      {
        memset(row, 0, SSD1306_WIDTH);
        d->dirty |= (uint8_t)(1u << p);
        break;
      }
    }
  }
}

void ssd1306_text(ssd1306_t *d, uint8_t col, uint8_t page, const char *s)
{
  if (d == NULL || s == NULL || page >= SSD1306_PAGES)
    return;
  uint32_t x = (uint32_t)col * 6u;
  uint8_t *row = &d->fb[(uint32_t)page * SSD1306_WIDTH];
  while (*s != '\0' && x + FONT5X7_WIDTH <= SSD1306_WIDTH)
  {
    const uint8_t *g = font5x7_glyph(*s++);
    if (memcmp(&row[x], g, FONT5X7_WIDTH) != 0 || row[x + FONT5X7_WIDTH] != 0u)
    {
      memcpy(&row[x], g, FONT5X7_WIDTH);
      row[x + FONT5X7_WIDTH] = 0;
      d->dirty |= (uint8_t)(1u << page);
    }
    x += 6u;
  }
}

static hw_status_t ssd1306_flush_page(const ssd1306_t *d, uint8_t page)
{
  const uint8_t window[] = { 0x21, 0x00, SSD1306_WIDTH - 1u, 0x22, page, page };
  hw_status_t st = ssd1306_command(d, window, (uint8_t)sizeof window);
  const uint8_t *row = &d->fb[(uint32_t)page * SSD1306_WIDTH];
  for (uint32_t off = 0; st == HW_OK && off < SSD1306_WIDTH; off += SSD1306_CHUNK)
    st = d->bus->write_reg(d->bus->ctx, d->addr, SSD1306_CTRL_DATA, &row[off], SSD1306_CHUNK);
  return st;
}

hw_status_t ssd1306_flush(ssd1306_t *d)
{
  if (d == NULL || d->bus == NULL)
    return HW_EINVAL;
  for (uint8_t p = 0; p < SSD1306_PAGES; p++)
  {
    if ((d->dirty & (1u << p)) == 0u)
      continue;
    hw_status_t st = ssd1306_flush_page(d, p);
    if (st != HW_OK)
      return st;
    d->dirty &= (uint8_t)~(1u << p);
  }
  return HW_OK;
}

hw_status_t ssd1306_flush_all(ssd1306_t *d)
{
  if (d == NULL)
    return HW_EINVAL;
  d->dirty = 0xFFu;
  return ssd1306_flush(d);
}
