#ifndef SDCARD_H
#define SDCARD_H

#include <stdbool.h>
#include <stdint.h>
#include "bus_spi.h"
#include "hw_sys.h"

#define SD_BLOCK_SIZE 512u
#define SD_INIT_CLOCK_HZ 400000u
#define SD_FAST_CLOCK_HZ 12000000u
#define SD_CMD0_RETRIES 10u
#define SD_ACMD41_TIMEOUT_MS 1000u
#define SD_TOKEN_TIMEOUT_MS 200u
#define SD_BUSY_TIMEOUT_MS 500u
#define SD_R1_IDLE 0x01u
#define SD_R1_ILLEGAL_CMD 0x04u
#define SD_TOKEN_START 0xFEu
#define SD_DATA_ACCEPTED 0x05u
#define SD_CMD8_ARG 0x000001AAu
#define SD_OCR_CCS 0x40000000u
#define SD_ACMD41_HCS 0x40000000u

typedef enum
{
  SD_TYPE_NONE = 0,
  SD_TYPE_V1,
  SD_TYPE_V2_SC,
  SD_TYPE_V2_HC
} sd_type_t;

typedef enum
{
  SD_STAGE_NONE = 0,
  SD_STAGE_CMD0,
  SD_STAGE_CMD8,
  SD_STAGE_ACMD41,
  SD_STAGE_CMD58,
  SD_STAGE_CMD16,
  SD_STAGE_CMD9,
  SD_STAGE_CMD10,
  SD_STAGE_DONE
} sd_stage_t;

typedef struct
{
  const bus_spi_t *spi;
  const hw_time_t *time;
  sd_type_t type;
  sd_stage_t stage;
  uint8_t last_r1;
  uint8_t r7[4];
  uint32_t ocr;
  uint8_t cid[16];
  uint8_t csd[16];
  uint32_t blocks;
  uint32_t clock_hz;
  uint32_t crc_errors;
  bool has_cid;
  bool has_csd;
} sdcard_t;

typedef struct
{
  uint8_t mid;
  char oid[3];
  char pnm[6];
  uint8_t prv;
  uint32_t psn;
} sd_cid_t;

uint8_t sd_crc7(const uint8_t *data, uint32_t len);
uint16_t sd_crc16(const uint8_t *data, uint32_t len);
void sd_build_cmd(uint8_t out[6], uint8_t cmd, uint32_t arg);
uint32_t sd_csd_blocks(const uint8_t csd[16]);
void sd_parse_cid(const uint8_t cid[16], sd_cid_t *out);
const char *sd_type_str(sd_type_t t);
const char *sd_stage_str(sd_stage_t s);

hw_status_t sd_attach(sdcard_t *sd, const bus_spi_t *spi, const hw_time_t *time);
hw_status_t sd_init(sdcard_t *sd);
hw_status_t sd_read_block(sdcard_t *sd, uint32_t lba, uint8_t *buf);
hw_status_t sd_write_block(sdcard_t *sd, uint32_t lba, const uint8_t *buf);

#endif
