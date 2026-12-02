#ifndef HW_SYS_H
#define HW_SYS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum
{
  HW_PIN_LED = 0,
  HW_PIN_TRIG,
  HW_PIN_ADC_MARK
} hw_pin_t;

typedef struct
{
  void *ctx;
  uint32_t (*now_ms)(void *ctx);
  void (*delay_ms)(void *ctx, uint32_t ms);
} hw_time_t;

typedef struct
{
  void *ctx;
  uint32_t baud;
  void (*write)(void *ctx, const char *s, size_t len);
  int (*getc)(void *ctx);
} hw_console_t;

typedef struct
{
  void *ctx;
  void (*pin_write)(void *ctx, hw_pin_t pin, bool level);
  bool (*pin_read)(void *ctx, hw_pin_t pin);
  bool (*button_pressed)(void *ctx);
  uint32_t (*sysclk_hz)(void *ctx);
  void (*reset)(void *ctx);
} hw_board_t;

#endif
