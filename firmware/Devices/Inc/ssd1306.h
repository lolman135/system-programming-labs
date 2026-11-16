#ifndef SSD1306_H
#define SSD1306_H

#include <stdbool.h>
#include <stdint.h>
#include "bus_i2c.h"

#define SSD1306_ADDR_DEFAULT 0x3Cu
#define SSD1306_WIDTH 128u
#define SSD1306_HEIGHT 64u
#define SSD1306_PAGES (SSD1306_HEIGHT / 8u)
#define SSD1306_FB_SIZE (SSD1306_WIDTH * SSD1306_PAGES)
#define SSD1306_CTRL_CMD 0x00u
#define SSD1306_CTRL_DATA 0x40u
#define SSD1306_STATUS_DISPLAY_OFF 0x40u
#define SSD1306_CHUNK 32u
#define SSD1306_COLS (SSD1306_WIDTH / 6u)

typedef struct
{
  const bus_i2c_t *bus;
  uint8_t addr;
  bool ready;
  uint8_t dirty;
  uint8_t fb[SSD1306_FB_SIZE];
} ssd1306_t;

extern const uint8_t ssd1306_init_seq[];
extern const uint8_t ssd1306_init_seq_len;

hw_status_t ssd1306_attach(ssd1306_t *d, const bus_i2c_t *bus, uint8_t addr);
hw_status_t ssd1306_probe(const ssd1306_t *d);
hw_status_t ssd1306_read_status(const ssd1306_t *d, uint8_t *status);
hw_status_t ssd1306_command(const ssd1306_t *d, const uint8_t *cmd, uint8_t len);
hw_status_t ssd1306_init(ssd1306_t *d);
hw_status_t ssd1306_set_display(const ssd1306_t *d, bool on);
void ssd1306_clear(ssd1306_t *d);
void ssd1306_text(ssd1306_t *d, uint8_t col, uint8_t page, const char *s);
hw_status_t ssd1306_flush(ssd1306_t *d);
hw_status_t ssd1306_flush_all(ssd1306_t *d);

#endif
