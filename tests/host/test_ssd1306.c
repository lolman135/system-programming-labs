#include "check.h"
#include "fakes.h"
#include "font5x7.h"
#include "ssd1306.h"

static fake_i2c_t bus;
static ssd1306_t oled;

static void setup(uint8_t present)
{
  fake_i2c_init(&bus, present);
  CHECK_EQ(ssd1306_attach(&oled, &bus.port, SSD1306_ADDR_DEFAULT), HW_OK);
}

static void check_window(const fake_i2c_rec_t *r, uint8_t page)
{
  const uint8_t window[6] = { 0x21, 0x00, 0x7F, 0x22, page, page };
  CHECK_EQ(r->op, 'W');
  CHECK_EQ(r->reg, SSD1306_CTRL_CMD);
  CHECK_EQ(r->len, 6);
  CHECK_MEM(r->data, window, 6);
}

static void attach_probe_identify(void)
{
  CHECK_EQ(ssd1306_attach(NULL, &bus.port, 0x3C), HW_EINVAL);
  CHECK_EQ(ssd1306_attach(&oled, NULL, 0x3C), HW_EINVAL);
  setup(0x3C);
  CHECK_EQ(ssd1306_probe(&oled), HW_OK);
  CHECK_EQ(bus.log[0].op, 'P');
  CHECK_EQ(bus.log[0].addr, 0x3C);
  CHECK_EQ(bus.port.probe(bus.port.ctx, 0x3D), HW_NACK);
  CHECK_EQ(ssd1306_probe(NULL), HW_EINVAL);
  uint8_t st = 0;
  CHECK_EQ(ssd1306_read_status(&oled, &st), HW_OK);
  CHECK_EQ(st, 0xFF);
  CHECK_EQ(ssd1306_read_status(&oled, NULL), HW_EINVAL);
  setup(0x3D);
  CHECK_EQ(ssd1306_probe(&oled), HW_NACK);
  CHECK_EQ(ssd1306_read_status(&oled, &st), HW_NACK);
}

static void init_sequence(void)
{
  setup(0x3C);
  CHECK_EQ(ssd1306_init_seq_len, 25);
  CHECK_EQ(ssd1306_init(&oled), HW_OK);
  CHECK(oled.ready);
  CHECK_EQ(oled.dirty, 0);
  CHECK_EQ(bus.n, 42);
  CHECK_EQ(fake_i2c_count(&bus, 'W'), 42);
  CHECK_EQ(bus.log[0].reg, SSD1306_CTRL_CMD);
  CHECK_EQ(bus.log[0].len, 25);
  CHECK_MEM(bus.log[0].data, ssd1306_init_seq, 25);
  CHECK_EQ(bus.log[0].data[0], 0xAE);
  for (uint8_t p = 0; p < SSD1306_PAGES; p++)
  {
    const fake_i2c_rec_t *w = &bus.log[1u + p * 5u];
    check_window(w, p);
    for (unsigned c = 1; c <= 4u; c++)
    {
      CHECK_EQ(w[c].reg, SSD1306_CTRL_DATA);
      CHECK_EQ(w[c].len, SSD1306_CHUNK);
    }
  }
  CHECK_EQ(bus.log[41].reg, SSD1306_CTRL_CMD);
  CHECK_EQ(bus.log[41].len, 1);
  CHECK_EQ(bus.log[41].data[0], 0xAF);
}

static void init_bus_errors(void)
{
  setup(0x3D);
  CHECK_EQ(ssd1306_init(&oled), HW_NACK);
  CHECK(!oled.ready);
  CHECK_EQ(bus.total, 1);

  setup(0x3C);
  bus.fail_after = 5;
  bus.fail_status = HW_TIMEOUT;
  CHECK_EQ(ssd1306_init(&oled), HW_TIMEOUT);
  CHECK(!oled.ready);
  CHECK_EQ(fake_i2c_count(&bus, 'W'), 5);

  setup(0x3C);
  bus.fail_after = 41;
  CHECK_EQ(ssd1306_init(&oled), HW_ERROR);
  CHECK(!oled.ready);
  CHECK_EQ(ssd1306_init(NULL), HW_EINVAL);
}

static void text_and_dirty_flush(void)
{
  setup(0x3C);
  CHECK_EQ(ssd1306_init(&oled), HW_OK);
  bus.n = 0;
  ssd1306_text(&oled, 1, 2, "AB");
  CHECK_EQ(oled.dirty, 1u << 2);
  const uint8_t *row = &oled.fb[2u * SSD1306_WIDTH];
  CHECK_MEM(&row[6], font5x7_glyph('A'), 5);
  CHECK_MEM(&row[12], font5x7_glyph('B'), 5);
  CHECK_EQ(row[11], 0);
  CHECK_EQ(ssd1306_flush(&oled), HW_OK);
  CHECK_EQ(oled.dirty, 0);
  CHECK_EQ(bus.n, 5);
  check_window(&bus.log[0], 2);
  CHECK_EQ(bus.log[1].reg, SSD1306_CTRL_DATA);
  CHECK_MEM(bus.log[1].data, row, SSD1306_CHUNK);

  bus.n = 0;
  ssd1306_text(&oled, 1, 2, "AB");
  CHECK_EQ(oled.dirty, 0);
  CHECK_EQ(ssd1306_flush(&oled), HW_OK);
  CHECK_EQ(bus.n, 0);

  ssd1306_text(&oled, 0, 7, "x");
  ssd1306_text(&oled, 0, 3, "y");
  CHECK_EQ(oled.dirty, (1u << 7) | (1u << 3));
  bus.fail_after = 6;
  CHECK_EQ(ssd1306_flush(&oled), HW_ERROR);
  CHECK_EQ(oled.dirty, 1u << 7);
  bus.fail_after = -1;
  CHECK_EQ(ssd1306_flush(&oled), HW_OK);
  CHECK_EQ(oled.dirty, 0);
  CHECK_EQ(ssd1306_flush(NULL), HW_EINVAL);
  CHECK_EQ(ssd1306_flush_all(NULL), HW_EINVAL);
}

static void text_clipping_and_bounds(void)
{
  setup(0x3C);
  ssd1306_text(&oled, 0, 0, "0123456789012345678901234567");
  const uint8_t *row = oled.fb;
  CHECK_MEM(&row[20u * 6u], font5x7_glyph('0'), 5);
  CHECK_EQ(row[126], 0);
  CHECK_EQ(row[127], 0);
  CHECK_EQ(SSD1306_COLS, 21);

  oled.dirty = 0;
  ssd1306_text(&oled, 0, SSD1306_PAGES, "z");
  ssd1306_text(&oled, 0, 1, NULL);
  ssd1306_text(NULL, 0, 1, "z");
  CHECK_EQ(oled.dirty, 0);

  ssd1306_text(&oled, 0, 4, "\x01~");
  CHECK_MEM(&oled.fb[4u * SSD1306_WIDTH], font5x7_glyph('?'), 5);
  CHECK(memcmp(font5x7_glyph('~'), font5x7_glyph('?'), 5) != 0);
  CHECK_MEM(font5x7_glyph((char)0xC8), font5x7_glyph('?'), 5);
  static const uint8_t blank[5] = { 0 };
  CHECK_MEM(font5x7_glyph(' '), blank, 5);
}

static void clear_marks_only_used_pages(void)
{
  setup(0x3C);
  ssd1306_text(&oled, 0, 5, "hi");
  oled.dirty = 0;
  ssd1306_clear(&oled);
  CHECK_EQ(oled.dirty, 1u << 5);
  for (unsigned i = 0; i < SSD1306_FB_SIZE; i++)
    CHECK_EQ(oled.fb[i], 0);
  oled.dirty = 0;
  ssd1306_clear(&oled);
  CHECK_EQ(oled.dirty, 0);
  ssd1306_clear(NULL);
}

static void commands(void)
{
  setup(0x3C);
  const uint8_t contrast[2] = { 0x81, 0x7F };
  CHECK_EQ(ssd1306_command(&oled, contrast, 2), HW_OK);
  CHECK_EQ(bus.log[0].reg, SSD1306_CTRL_CMD);
  CHECK_MEM(bus.log[0].data, contrast, 2);
  CHECK_EQ(ssd1306_command(&oled, contrast, 0), HW_EINVAL);
  CHECK_EQ(ssd1306_command(&oled, NULL, 1), HW_EINVAL);
  CHECK_EQ(ssd1306_command(NULL, contrast, 1), HW_EINVAL);
  CHECK_EQ(ssd1306_set_display(&oled, false), HW_OK);
  CHECK_EQ(bus.log[1].data[0], 0xAE);
  CHECK_EQ(ssd1306_set_display(&oled, true), HW_OK);
  CHECK_EQ(bus.log[2].data[0], 0xAF);
}

void suite_ssd1306(void)
{
  RUN(attach_probe_identify);
  RUN(init_sequence);
  RUN(init_bus_errors);
  RUN(text_and_dirty_flush);
  RUN(text_clipping_and_bounds);
  RUN(clear_marks_only_used_pages);
  RUN(commands);
}
