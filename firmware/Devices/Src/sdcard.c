#include "sdcard.h"

#include <stddef.h>
#include <string.h>

#define SD_CMD_GO_IDLE 0u
#define SD_CMD_SEND_IF_COND 8u
#define SD_CMD_SEND_CSD 9u
#define SD_CMD_SEND_CID 10u
#define SD_CMD_SEND_STATUS 13u
#define SD_CMD_SET_BLOCKLEN 16u
#define SD_CMD_READ_SINGLE 17u
#define SD_CMD_WRITE_SINGLE 24u
#define SD_CMD_APP 55u
#define SD_CMD_READ_OCR 58u
#define SD_ACMD_SEND_OP_COND 41u
#define SD_NCR_MAX 10u
#define SD_INIT_CLOCKS_BYTES 10u

uint8_t sd_crc7(const uint8_t *data, uint32_t len)
{
  uint8_t crc = 0;
  for (uint32_t i = 0; i < len; i++)
  {
    uint8_t d = data[i];
    for (uint8_t b = 0; b < 8u; b++)
    {
      crc = (uint8_t)(crc << 1);
      if (((d ^ crc) & 0x80u) != 0u)
        crc ^= 0x09u;
      d = (uint8_t)(d << 1);
    }
  }
  return (uint8_t)(((crc & 0x7Fu) << 1) | 1u);
}

uint16_t sd_crc16(const uint8_t *data, uint32_t len)
{
  uint16_t crc = 0;
  for (uint32_t i = 0; i < len; i++)
  {
    crc = (uint16_t)(crc ^ ((uint16_t)data[i] << 8));
    for (uint8_t b = 0; b < 8u; b++)
    {
      if ((crc & 0x8000u) != 0u)
        crc = (uint16_t)((crc << 1) ^ 0x1021u);
      else
        crc = (uint16_t)(crc << 1);
    }
  }
  return crc;
}

void sd_build_cmd(uint8_t out[6], uint8_t cmd, uint32_t arg)
{
  out[0] = (uint8_t)(0x40u | (cmd & 0x3Fu));
  out[1] = (uint8_t)(arg >> 24);
  out[2] = (uint8_t)(arg >> 16);
  out[3] = (uint8_t)(arg >> 8);
  out[4] = (uint8_t)arg;
  out[5] = sd_crc7(out, 5);
}

uint32_t sd_csd_blocks(const uint8_t csd[16])
{
  uint8_t structure = (uint8_t)(csd[0] >> 6);
  if (structure == 1u)
  {
    uint32_t c_size = ((uint32_t)(csd[7] & 0x3Fu) << 16) | ((uint32_t)csd[8] << 8) | csd[9];
    return (c_size + 1u) * 1024u;
  }
  if (structure == 0u)
  {
    uint32_t read_bl_len = csd[5] & 0x0Fu;
    uint32_t c_size = ((uint32_t)(csd[6] & 0x03u) << 10) | ((uint32_t)csd[7] << 2) | ((uint32_t)csd[8] >> 6);
    uint32_t c_size_mult = ((uint32_t)(csd[9] & 0x03u) << 1) | ((uint32_t)csd[10] >> 7);
    uint32_t shift = c_size_mult + 2u + read_bl_len;
    if (shift < 9u)
      return 0;
    return (c_size + 1u) << (shift - 9u);
  }
  return 0;
}

void sd_parse_cid(const uint8_t cid[16], sd_cid_t *out)
{
  out->mid = cid[0];
  out->oid[0] = (char)cid[1];
  out->oid[1] = (char)cid[2];
  out->oid[2] = '\0';
  memcpy(out->pnm, &cid[3], 5);
  out->pnm[5] = '\0';
  for (uint8_t i = 0; i < 5u; i++)
    if (out->pnm[i] < 0x20 || out->pnm[i] > 0x7E)
      out->pnm[i] = '.';
  for (uint8_t i = 0; i < 2u; i++)
    if (out->oid[i] < 0x20 || out->oid[i] > 0x7E)
      out->oid[i] = '.';
  out->prv = cid[8];
  out->psn = ((uint32_t)cid[9] << 24) | ((uint32_t)cid[10] << 16) | ((uint32_t)cid[11] << 8) | cid[12];
}

const char *sd_type_str(sd_type_t t)
{
  switch (t)
  {
    case SD_TYPE_V1:
      return "SDv1";
    case SD_TYPE_V2_SC:
      return "SDSC";
    case SD_TYPE_V2_HC:
      return "SDHC";
    case SD_TYPE_NONE:
      break;
  }
  return "none";
}

const char *sd_stage_str(sd_stage_t s)
{
  static const char *const names[] = { "none", "cmd0", "cmd8", "acmd41", "cmd58", "cmd16", "cmd9", "cmd10", "done" };
  return (unsigned)s < sizeof names / sizeof names[0] ? names[s] : "?";
}

static uint8_t sd_byte(sdcard_t *sd, uint8_t tx)
{
  uint8_t rx = 0xFF;
  if (sd->spi->xfer(sd->spi->ctx, &tx, &rx, 1) != HW_OK)
    return 0xFF;
  return rx;
}

static void sd_deselect(sdcard_t *sd)
{
  sd->spi->select(sd->spi->ctx, false);
  (void)sd_byte(sd, 0xFF);
}

static uint32_t sd_now(const sdcard_t *sd)
{
  return sd->time->now_ms(sd->time->ctx);
}

static hw_status_t sd_wait_ready(sdcard_t *sd, uint32_t timeout_ms)
{
  uint32_t start = sd_now(sd);
  bool late;
  do
  {
    late = sd_now(sd) - start >= timeout_ms;
    if (sd_byte(sd, 0xFF) == 0xFF)
      return HW_OK;
  } while (!late);
  return HW_TIMEOUT;
}

static uint8_t sd_cmd(sdcard_t *sd, uint8_t cmd, uint32_t arg, uint8_t *extra, uint8_t extra_len)
{
  uint8_t frame[6];
  sd->spi->select(sd->spi->ctx, true);
  if (cmd != SD_CMD_GO_IDLE && sd_wait_ready(sd, SD_BUSY_TIMEOUT_MS) != HW_OK)
  {
    sd->last_r1 = 0xFF;
    return 0xFF;
  }
  sd_build_cmd(frame, cmd, arg);
  if (sd->spi->xfer(sd->spi->ctx, frame, NULL, sizeof frame) != HW_OK)
  {
    sd->last_r1 = 0xFF;
    return 0xFF;
  }
  uint8_t r1 = 0xFF;
  for (uint8_t i = 0; i < SD_NCR_MAX; i++)
  {
    r1 = sd_byte(sd, 0xFF);
    if ((r1 & 0x80u) == 0u)
      break;
  }
  if ((r1 & 0x80u) == 0u && extra != NULL && extra_len > 0u)
    (void)sd->spi->xfer(sd->spi->ctx, NULL, extra, extra_len);
  sd->last_r1 = r1;
  return r1;
}

static uint8_t sd_acmd(sdcard_t *sd, uint8_t cmd, uint32_t arg)
{
  uint8_t r1 = sd_cmd(sd, SD_CMD_APP, 0, NULL, 0);
  sd_deselect(sd);
  if (r1 > SD_R1_IDLE)
    return r1;
  return sd_cmd(sd, cmd, arg, NULL, 0);
}

static hw_status_t sd_read_data(sdcard_t *sd, uint8_t *buf, uint32_t len)
{
  uint32_t start = sd_now(sd);
  uint8_t token = 0xFF;
  bool late;
  do
  {
    late = sd_now(sd) - start >= SD_TOKEN_TIMEOUT_MS;
    token = sd_byte(sd, 0xFF);
    if (token != 0xFF)
      break;
  } while (!late);
  if (token == 0xFF)
    return HW_TIMEOUT;
  if (token != SD_TOKEN_START)
    return HW_ERROR;
  if (sd->spi->xfer(sd->spi->ctx, NULL, buf, len) != HW_OK)
    return HW_ERROR;
  uint8_t crc[2] = { 0xFF, 0xFF };
  (void)sd->spi->xfer(sd->spi->ctx, NULL, crc, 2);
  uint16_t got = (uint16_t)(((uint16_t)crc[0] << 8) | crc[1]);
  if (got != sd_crc16(buf, len))
    sd->crc_errors++;
  return HW_OK;
}

static hw_status_t sd_read_reg(sdcard_t *sd, uint8_t cmd, uint8_t out[16])
{
  uint8_t r1 = sd_cmd(sd, cmd, 0, NULL, 0);
  hw_status_t st = (r1 == 0u) ? sd_read_data(sd, out, 16) : (r1 == 0xFF ? HW_TIMEOUT : HW_ERROR);
  sd_deselect(sd);
  return st;
}

hw_status_t sd_attach(sdcard_t *sd, const bus_spi_t *spi, const hw_time_t *time)
{
  if (sd == NULL || spi == NULL || time == NULL)
    return HW_EINVAL;
  memset(sd, 0, sizeof *sd);
  sd->spi = spi;
  sd->time = time;
  return HW_OK;
}

hw_status_t sd_init(sdcard_t *sd)
{
  if (sd == NULL || sd->spi == NULL || sd->time == NULL)
    return HW_EINVAL;
  sd->type = SD_TYPE_NONE;
  sd->has_cid = false;
  sd->has_csd = false;
  sd->blocks = 0;
  sd->ocr = 0;
  sd->clock_hz = sd->spi->set_clock(sd->spi->ctx, SD_INIT_CLOCK_HZ);

  sd->stage = SD_STAGE_CMD0;
  sd->spi->select(sd->spi->ctx, false);
  for (uint8_t i = 0; i < SD_INIT_CLOCKS_BYTES; i++)
    (void)sd_byte(sd, 0xFF);
  uint8_t r1 = 0xFF;
  for (uint8_t i = 0; i < SD_CMD0_RETRIES; i++)
  {
    r1 = sd_cmd(sd, SD_CMD_GO_IDLE, 0, NULL, 0);
    sd_deselect(sd);
    if (r1 == SD_R1_IDLE)
      break;
  }
  if (r1 != SD_R1_IDLE)
    return r1 == 0xFF ? HW_TIMEOUT : HW_ERROR;

  sd->stage = SD_STAGE_CMD8;
  r1 = sd_cmd(sd, SD_CMD_SEND_IF_COND, SD_CMD8_ARG, sd->r7, sizeof sd->r7);
  sd_deselect(sd);
  bool v1 = false;
  if ((r1 & SD_R1_ILLEGAL_CMD) != 0u)
    v1 = true;
  else if (r1 != SD_R1_IDLE)
    return HW_ERROR;
  else if ((sd->r7[2] & 0x0Fu) != 0x01u || sd->r7[3] != 0xAAu)
    return HW_EID;

  sd->stage = SD_STAGE_ACMD41;
  uint32_t start = sd_now(sd);
  bool late;
  do
  {
    late = sd_now(sd) - start >= SD_ACMD41_TIMEOUT_MS;
    r1 = sd_acmd(sd, SD_ACMD_SEND_OP_COND, v1 ? 0u : SD_ACMD41_HCS);
    sd_deselect(sd);
    if (r1 == 0u || r1 > SD_R1_IDLE)
      break;
    sd->time->delay_ms(sd->time->ctx, 1);
  } while (!late);
  if (r1 != 0u)
    return r1 > SD_R1_IDLE && r1 != 0xFF ? HW_ERROR : HW_TIMEOUT;

  if (v1)
  {
    sd->type = SD_TYPE_V1;
  }
  else
  {
    sd->stage = SD_STAGE_CMD58;
    uint8_t ocr[4] = { 0 };
    r1 = sd_cmd(sd, SD_CMD_READ_OCR, 0, ocr, sizeof ocr);
    sd_deselect(sd);
    if (r1 != 0u)
      return HW_ERROR;
    sd->ocr = ((uint32_t)ocr[0] << 24) | ((uint32_t)ocr[1] << 16) | ((uint32_t)ocr[2] << 8) | ocr[3];
    sd->type = (sd->ocr & SD_OCR_CCS) ? SD_TYPE_V2_HC : SD_TYPE_V2_SC;
  }

  if (sd->type != SD_TYPE_V2_HC)
  {
    sd->stage = SD_STAGE_CMD16;
    r1 = sd_cmd(sd, SD_CMD_SET_BLOCKLEN, SD_BLOCK_SIZE, NULL, 0);
    sd_deselect(sd);
    if (r1 != 0u)
      return HW_ERROR;
  }

  sd->stage = SD_STAGE_CMD9;
  if (sd_read_reg(sd, SD_CMD_SEND_CSD, sd->csd) == HW_OK)
  {
    sd->has_csd = true;
    sd->blocks = sd_csd_blocks(sd->csd);
  }
  sd->stage = SD_STAGE_CMD10;
  if (sd_read_reg(sd, SD_CMD_SEND_CID, sd->cid) == HW_OK)
    sd->has_cid = true;

  sd->clock_hz = sd->spi->set_clock(sd->spi->ctx, SD_FAST_CLOCK_HZ);
  sd->stage = SD_STAGE_DONE;
  return HW_OK;
}

static uint32_t sd_addr(const sdcard_t *sd, uint32_t lba)
{
  return sd->type == SD_TYPE_V2_HC ? lba : lba * SD_BLOCK_SIZE;
}

hw_status_t sd_read_block(sdcard_t *sd, uint32_t lba, uint8_t *buf)
{
  if (sd == NULL || buf == NULL)
    return HW_EINVAL;
  if (sd->stage != SD_STAGE_DONE)
    return HW_ERROR;
  uint8_t r1 = sd_cmd(sd, SD_CMD_READ_SINGLE, sd_addr(sd, lba), NULL, 0);
  hw_status_t st = (r1 == 0u) ? sd_read_data(sd, buf, SD_BLOCK_SIZE) : (r1 == 0xFF ? HW_TIMEOUT : HW_ERROR);
  sd_deselect(sd);
  return st;
}

hw_status_t sd_write_block(sdcard_t *sd, uint32_t lba, const uint8_t *buf)
{
  if (sd == NULL || buf == NULL)
    return HW_EINVAL;
  if (sd->stage != SD_STAGE_DONE)
    return HW_ERROR;
  uint8_t r1 = sd_cmd(sd, SD_CMD_WRITE_SINGLE, sd_addr(sd, lba), NULL, 0);
  if (r1 != 0u)
  {
    sd_deselect(sd);
    return r1 == 0xFF ? HW_TIMEOUT : HW_ERROR;
  }
  uint16_t crc = sd_crc16(buf, SD_BLOCK_SIZE);
  uint8_t head[2] = { 0xFF, SD_TOKEN_START };
  uint8_t tail[2] = { (uint8_t)(crc >> 8), (uint8_t)crc };
  hw_status_t st = sd->spi->xfer(sd->spi->ctx, head, NULL, sizeof head);
  if (st == HW_OK)
    st = sd->spi->xfer(sd->spi->ctx, buf, NULL, SD_BLOCK_SIZE);
  if (st == HW_OK)
    st = sd->spi->xfer(sd->spi->ctx, tail, NULL, sizeof tail);
  if (st == HW_OK)
  {
    uint8_t resp = (uint8_t)(sd_byte(sd, 0xFF) & 0x1Fu);
    if (resp != SD_DATA_ACCEPTED)
      st = HW_ERROR;
  }
  if (st == HW_OK)
    st = sd_wait_ready(sd, SD_BUSY_TIMEOUT_MS);
  sd_deselect(sd);
  if (st != HW_OK)
    return st;
  uint8_t r2 = 0xFF;
  r1 = sd_cmd(sd, SD_CMD_SEND_STATUS, 0, &r2, 1);
  sd_deselect(sd);
  if (r1 != 0u || r2 != 0u)
    return HW_ERROR;
  return HW_OK;
}
