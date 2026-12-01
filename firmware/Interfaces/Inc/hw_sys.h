#ifndef HW_SYS_H
#define HW_SYS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum
{
  HW_PIN_LED = 0,
  HW_PIN_TRIG,
  HW_PIN_ADC_MARK,
  HW_PIN_PROBE_TASK,
  HW_PIN_PROBE_LONG,
  HW_PIN_PROBE_REACT
} hw_pin_t;

typedef enum
{
  HW_CNT_RX_DROPPED = 0,
  HW_CNT_RX_OVERRUN,
  HW_CNT_EOL_DROPPED,
  HW_CNT_BTN_EDGES,
  HW_CNT_STACK_USED,
  HW_CNT_STACK_AREA,
  HW_CNT_HEAP_USED,
  HW_CNT_COUNT
} hw_counter_t;

typedef struct
{
  void *ctx;
  uint32_t cyc_per_us;
  uint32_t (*now_ms)(void *ctx);
  uint32_t (*now_us)(void *ctx);
  uint32_t (*now_cyc)(void *ctx);
  void (*delay_ms)(void *ctx, uint32_t ms);
} hw_time_t;

typedef struct
{
  void *ctx;
  uint32_t baud;
  void (*write)(void *ctx, const char *s, size_t len);
  int (*getc)(void *ctx);
  bool (*eol_time)(void *ctx, uint32_t *t_cyc);
} hw_console_t;

typedef struct
{
  void *ctx;
  void (*pin_write)(void *ctx, hw_pin_t pin, bool level);
  bool (*pin_read)(void *ctx, hw_pin_t pin);
  bool (*button_pressed)(void *ctx);
  bool (*button_event)(void *ctx, uint32_t *t_cyc);
  uint32_t (*counter)(void *ctx, hw_counter_t id);
  uint32_t (*sysclk_hz)(void *ctx);
  void (*reset)(void *ctx);
  void (*critical)(void *ctx, bool enter);
} hw_board_t;

#endif
