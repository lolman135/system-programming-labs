#ifndef FAKES_H
#define FAKES_H

#include <stdbool.h>
#include <stdint.h>
#include "bus_i2c.h"
#include "bus_spi.h"
#include "hw_adc.h"
#include "hw_pwm.h"
#include "hw_sys.h"

typedef struct
{
  uint32_t now;
  uint32_t tick;
  uint32_t delays;
  hw_time_t port;
} fake_time_t;

void fake_time_init(fake_time_t *t);

#define FAKE_I2C_LOG 64u
#define FAKE_I2C_DATA 40u

typedef struct
{
  char op;
  uint8_t addr;
  uint8_t reg;
  uint8_t len;
  uint8_t data[FAKE_I2C_DATA];
} fake_i2c_rec_t;

typedef struct
{
  uint8_t present;
  int fail_after;
  hw_status_t fail_status;
  uint8_t read_value;
  uint32_t total;
  uint32_t n;
  fake_i2c_rec_t log[FAKE_I2C_LOG];
  bus_i2c_t port;
} fake_i2c_t;

void fake_i2c_init(fake_i2c_t *b, uint8_t present);
uint32_t fake_i2c_count(const fake_i2c_t *b, char op);

typedef struct
{
  uint16_t raw[4];
  hw_status_t st[4];
  uint32_t reads;
  hw_adc_t port;
} fake_adc_t;

void fake_adc_init(fake_adc_t *a, uint16_t raw);

typedef struct
{
  uint16_t us[4];
  int16_t drift;
  hw_status_t set_status;
  uint32_t sets;
  hw_pwm_t port;
} fake_pwm_t;

void fake_pwm_init(fake_pwm_t *p);

typedef enum
{
  FAKE_SD_HC = 0,
  FAKE_SD_SC,
  FAKE_SD_V1
} fake_sd_kind_t;

#define FAKE_SD_LOG 96u
#define FAKE_SD_BLOCKS 16u
#define FAKE_SD_NO_CMD 0xFFu

typedef struct
{
  fake_sd_kind_t kind;
  bool present;
  bool bad_r7;
  bool acmd41_never_ready;
  int acmd41_busy;
  uint8_t r1_override_cmd;
  uint8_t r1_override;
  uint8_t no_token_cmd;
  uint8_t bad_token;
  bool corrupt_crc;
  uint8_t data_resp;
  int busy_bytes;
  bool busy_forever;
  hw_status_t xfer_status;
  size_t xfer_fail_min_len;
  bool miso_low;
  bool blank;
  uint8_t csd[16];
  uint8_t cid[16];

  bool cs;
  bool idle;
  bool app;
  uint8_t frame[6];
  uint8_t frame_len;
  uint8_t out[540];
  uint16_t out_len;
  uint16_t out_pos;
  bool busy_inf;
  int rx_state;
  uint16_t wpos;
  uint8_t wbuf[514];
  uint32_t waddr;

  uint32_t mem_lba[FAKE_SD_BLOCKS];
  uint8_t mem[FAKE_SD_BLOCKS][512];
  uint32_t mem_used;

  uint32_t clocks_idle;
  uint32_t clocks_before_first_cmd;
  uint32_t crc7_fail;
  uint32_t crc16_fail;
  uint32_t ncmd;
  uint8_t cmd_log[FAKE_SD_LOG];
  uint32_t arg_log[FAKE_SD_LOG];
  uint32_t nclk;
  uint32_t clk_log[8];
  bus_spi_t port;
} fake_sd_t;

void fake_sd_init(fake_sd_t *s, fake_sd_kind_t kind);
const uint8_t *fake_sd_block(const fake_sd_t *s, uint32_t lba);
uint8_t fake_crc7(const uint8_t *d, unsigned n);
uint16_t fake_crc16(const uint8_t *d, unsigned n);

extern const uint8_t vcd_csd[16];
extern const uint8_t vcd_cid[16];

#endif
