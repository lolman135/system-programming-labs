#ifndef APP_CTX_H
#define APP_CTX_H

#include <stdbool.h>
#include <stdint.h>
#include "app.h"
#include "ldr.h"
#include "sdcard.h"
#include "servo.h"
#include "ssd1306.h"

#define APP_LINE_MAX 48u
#define APP_ADC_PERIOD_MS 100u
#define APP_OLED_PERIOD_MS 500u
#define APP_STREAM_PERIOD_MS 1000u
#define APP_AZ_MIN 0u
#define APP_AZ_MAX 180u
#define APP_EL_MIN 0u
#define APP_EL_MAX 90u
#define APP_AZ_PARK 90u
#define APP_EL_PARK 0u
#define APP_SD_SCRATCH_FALLBACK_LBA 2048u
#define APP_PWM_CH_AZ 0u
#define APP_PWM_CH_EL 1u

typedef struct
{
  const app_hw_t *hw;
  ssd1306_t oled;
  sdcard_t sd;
  servo_t az;
  servo_t el;
  ldr_sample_t ldr[LDR_COUNT];
  hw_status_t oled_st;
  hw_status_t sd_st;
  hw_status_t ldr_st;
  bool stream;
  uint32_t t_adc;
  uint32_t t_oled;
  uint32_t t_stream;
  uint32_t adc_count;
  char line[APP_LINE_MAX];
  uint8_t line_len;
  bool line_overflow;
  uint8_t blk_a[SD_BLOCK_SIZE];
  uint8_t blk_b[SD_BLOCK_SIZE];
} app_ctx_t;

app_ctx_t *app_ctx(void);
uint32_t app_now(const app_ctx_t *c);
void app_delay(const app_ctx_t *c, uint32_t ms);
void app_out(const app_ctx_t *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void app_sample_ldr(app_ctx_t *c);
void app_oled_render(app_ctx_t *c);
uint32_t app_sd_scratch_lba(const app_ctx_t *c);
hw_status_t app_sd_rw_check(app_ctx_t *c, uint32_t lba, uint8_t seed, bool restore, uint32_t *mismatch);

int selftest_run(app_ctx_t *c);
void cli_feed(app_ctx_t *c, int ch);
void cli_exec(app_ctx_t *c, char *line);
hw_status_t capture_run(app_ctx_t *c, const char *name);
void capture_list(const app_ctx_t *c);

#endif
