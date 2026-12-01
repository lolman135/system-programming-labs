#ifndef APP_CTX_H
#define APP_CTX_H

#include <stdbool.h>
#include <stdint.h>
#include "app.h"
#include "journal.h"
#include "ldr.h"
#include "perf.h"
#include "sdcard.h"
#include "servo.h"
#include "ssd1306.h"
#include "track.h"

#define APP_LINE_MAX 48u
#define APP_SENSE_PERIOD_MS 100u
#define APP_OLED_PERIOD_MS 500u
#define APP_LOG_PERIOD_MS 10000u
#define APP_STREAM_PERIOD_MS 1000u
#define APP_OLED_RETRY_MS 5000u
#define APP_SD_RETRY_MS 10000u
#define APP_LOAD_WINDOW_US 1000000u
#define APP_DEBOUNCE_MS 50u
#define APP_PERIOD_MIN_MS 1u
#define APP_PERIOD_MAX_MS 60000u
#define APP_FILL_MAX 500u
#define APP_EVT_RING 64u
#define APP_AZ_MIN 0u
#define APP_AZ_MAX 180u
#define APP_EL_MIN 0u
#define APP_EL_MAX 90u
#define APP_AZ_PARK 90u
#define APP_EL_PARK 0u
#define APP_SD_SCRATCH_FALLBACK_LBA 2048u
#define APP_PWM_CH_AZ 0u
#define APP_PWM_CH_EL 1u
#define APP_OLED_FAULT_ADDR 0x3Du
#define APP_WAIT_FOREVER UINT32_MAX

typedef enum
{
  ST_LOOP = 0,
  ST_CLI,
  ST_BUTTON,
  ST_SENSE,
  ST_OLED,
  ST_LOG,
  ST_STREAM,
  ST_RETRY,
  ST_BTN_LAT,
  ST_CMD_LAT,
  ST_TX,
  ST_COUNT
} st_id_t;

typedef enum
{
  J_SENSE = 0,
  J_OLED,
  J_LOG,
  J_COUNT
} jit_id_t;

typedef enum
{
  EV_BOOT = 0,
  EV_READY,
  EV_FIRST_LDR,
  EV_BTN_IRQ,
  EV_BTN_REACT,
  EV_MODE,
  EV_LOG_WRITE,
  EV_LOG_FAIL,
  EV_CMD_RX,
  EV_CMD_DONE,
  EV_OLED_LOST,
  EV_OLED_BACK,
  EV_SD_LOST,
  EV_SD_BACK,
  EV_COUNT
} ev_id_t;

typedef enum
{
  FAULT_NONE = 0,
  FAULT_OLED,
  FAULT_SD,
  FAULT_POWERLOSS
} fault_t;

typedef struct
{
  uint32_t t_us;
  uint16_t arg;
  uint8_t id;
} evt_t;

typedef struct
{
  const app_hw_t *hw;
  const app_os_t *os;
  bus_spi_t spi;
  ssd1306_t oled;
  sdcard_t sd;
  journal_t journal;
  servo_t az;
  servo_t el;
  ldr_sample_t ldr[LDR_COUNT];
  uint32_t lux[LDR_COUNT];
  uint16_t cal[LDR_COUNT];
  hw_status_t oled_st;
  hw_status_t sd_st;
  hw_status_t ldr_st;
  hw_status_t cal_st;
  track_mode_t mode;
  track_night_t night;
  int32_t err_h;
  int32_t err_v;
  uint32_t moves;
  fault_t fault;
  bool stream;
  bool log_now;
  bool oled_force;
  bool first_ldr;
  uint32_t per_sense;
  uint32_t per_oled;
  uint32_t t_sense;
  uint32_t t_oled;
  uint32_t t_log;
  uint32_t t_stream;
  uint32_t t_oled_retry;
  uint32_t t_sd_retry;
  uint32_t adc_count;
  uint32_t btn_last_ms;
  uint32_t btn_events;
  uint32_t btn_ignored;
  uint32_t load_last_pm;
  uint32_t load_max_pm;
  uint32_t load_windows;
  perf_stat_t st[ST_COUNT];
  perf_jitter_t jit[J_COUNT];
  evt_t evt[APP_EVT_RING];
  uint8_t evt_head;
  uint8_t evt_count;
  uint32_t evt_lost;
  char line[APP_LINE_MAX];
  uint8_t line_len;
  bool line_overflow;
  uint8_t blk_a[SD_BLOCK_SIZE];
  uint8_t blk_b[SD_BLOCK_SIZE];
} app_ctx_t;

extern const char app_fw_src[];

app_ctx_t *app_ctx(void);
uint32_t app_now(const app_ctx_t *c);
uint32_t app_cyc(const app_ctx_t *c);
uint32_t app_us(const app_ctx_t *c);
void app_delay(const app_ctx_t *c, uint32_t ms);
void app_out(app_ctx_t *c, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void app_probe(const app_ctx_t *c, hw_pin_t pin, bool level);
void app_evt(app_ctx_t *c, ev_id_t id, uint32_t t_us, uint16_t arg);
void app_sample_ldr(app_ctx_t *c);
void app_set_mode(app_ctx_t *c, track_mode_t m);
void app_park(app_ctx_t *c);
hw_status_t app_cal(app_ctx_t *c);
void app_stats_reset(app_ctx_t *c);
uint32_t app_sd_scratch_lba(const app_ctx_t *c);
hw_status_t app_sd_rw_check(app_ctx_t *c, uint32_t lba, uint8_t seed, bool restore, uint32_t *mismatch);
void app_critical(const app_ctx_t *c, bool enter);
void app_stat(app_ctx_t *c, st_id_t id, uint32_t cyc);
bool app_request(app_ctx_t *c, app_req_t req, uint32_t arg);
void app_redraw(app_ctx_t *c);
void app_load_window(app_ctx_t *c, uint32_t busy_us, uint32_t win_us);
bool app_cli_step(app_ctx_t *c);
bool app_button_step(app_ctx_t *c);
void app_sense_step(app_ctx_t *c);
bool app_oled_step(app_ctx_t *c);
bool app_oled_retry(app_ctx_t *c);
uint32_t app_oled_wait_ms(const app_ctx_t *c);
bool app_log_step(app_ctx_t *c);
bool app_sd_retry(app_ctx_t *c);
uint32_t app_log_wait_ms(const app_ctx_t *c);
void app_log_fill(app_ctx_t *c, uint32_t n);
bool app_stream_step(app_ctx_t *c);
uint32_t app_stream_wait_ms(const app_ctx_t *c);

int selftest_run(app_ctx_t *c);
void cli_feed(app_ctx_t *c, int ch);
void cli_exec(app_ctx_t *c, char *line);

#endif
