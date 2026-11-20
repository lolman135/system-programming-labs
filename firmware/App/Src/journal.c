#include "journal.h"

#include <inttypes.h>
#include <string.h>
#include "fmt.h"

static const uint8_t cal_magic[4] = { 'C', 'A', 'L', '1' };

static bool is_end(uint8_t b)
{
  return b == 0x00u || b == 0xFFu;
}

size_t journal_format(char *out, size_t size, uint32_t t_ms, const char *mode, uint16_t az, uint16_t el,
                      const uint16_t ldr[4])
{
  size_t n = fmt_buf(out, size, "%" PRIu32 ",%s,%u,%u,%u,%u,%u,%u,", t_ms, mode, az, el, ldr[0], ldr[1], ldr[2],
                     ldr[3]);
  if (n + 6u > size)
    return 0;
  uint16_t crc = sd_crc16((const uint8_t *)out, (uint32_t)n);
  return n + fmt_buf(out + n, size - n, "%04X\n", crc);
}

static int hex_val(char ch)
{
  if (ch >= '0' && ch <= '9')
    return ch - '0';
  if (ch >= 'A' && ch <= 'F')
    return ch - 'A' + 10;
  return -1;
}

bool journal_line_valid(const char *line, size_t len)
{
  if (len < 7u || line[len - 1u] != '\n' || line[len - 6u] != ',')
    return false;
  uint16_t want = 0;
  for (size_t i = len - 5u; i < len - 1u; i++)
  {
    int v = hex_val(line[i]);
    if (v < 0)
      return false;
    want = (uint16_t)((want << 4) | (uint16_t)v);
  }
  return sd_crc16((const uint8_t *)line, (uint32_t)(len - 5u)) == want;
}

static hw_status_t block_used(journal_t *j, uint32_t idx, bool *used)
{
  hw_status_t st = sd_read_block(j->sd, JOURNAL_FIRST_LBA + idx, j->blk);
  *used = st == HW_OK && !is_end(j->blk[0]);
  return st;
}

hw_status_t journal_open(journal_t *j, sdcard_t *sd)
{
  j->sd = sd;
  j->ready = false;
  j->off = 0;
  j->appended = 0;
  j->errors = 0;
  if (sd->blocks < JOURNAL_FIRST_LBA + JOURNAL_BLOCKS)
    return HW_ERANGE;
  uint32_t lo = 0;
  uint32_t hi = JOURNAL_BLOCKS;
  bool used = false;
  while (lo < hi)
  {
    uint32_t mid = (lo + hi) / 2u;
    hw_status_t st = block_used(j, mid, &used);
    if (st != HW_OK)
      return st;
    if (used)
      lo = mid + 1u;
    else
      hi = mid;
  }
  memset(j->blk, 0, sizeof j->blk);
  j->lba = JOURNAL_FIRST_LBA + lo;
  if (lo > 0u)
  {
    hw_status_t st = sd_read_block(sd, j->lba - 1u, j->blk);
    if (st != HW_OK)
      return st;
    uint16_t off = 0;
    while (off < SD_BLOCK_SIZE && !is_end(j->blk[off]))
      off++;
    if (off <= SD_BLOCK_SIZE - JOURNAL_LINE_MAX)
    {
      j->lba--;
      j->off = off;
      memset(&j->blk[off], 0, SD_BLOCK_SIZE - off);
    }
    else
      memset(j->blk, 0, sizeof j->blk);
  }
  j->ready = true;
  return HW_OK;
}

hw_status_t journal_append(journal_t *j, const char *line, size_t len)
{
  if (!j->ready)
    return HW_ERROR;
  if (len == 0u || len > JOURNAL_LINE_MAX)
    return HW_EINVAL;
  if (j->off + len > SD_BLOCK_SIZE)
  {
    j->lba++;
    j->off = 0;
    memset(j->blk, 0, sizeof j->blk);
  }
  if (j->lba >= JOURNAL_FIRST_LBA + JOURNAL_BLOCKS)
    return HW_ERANGE;
  memcpy(&j->blk[j->off], line, len);
  hw_status_t st = sd_write_block(j->sd, j->lba, j->blk);
  if (st != HW_OK)
  {
    memset(&j->blk[j->off], 0, len);
    j->errors++;
    return st;
  }
  j->off = (uint16_t)(j->off + len);
  j->appended++;
  return HW_OK;
}

static void scan_block(const uint8_t *b, journal_line_fn fn, void *ctx, uint32_t *lines, uint32_t *bad)
{
  size_t pos = 0;
  while (pos < SD_BLOCK_SIZE && !is_end(b[pos]))
  {
    size_t end = pos;
    while (end < SD_BLOCK_SIZE && !is_end(b[end]) && b[end] != '\n')
      end++;
    if (end < SD_BLOCK_SIZE && b[end] == '\n')
      end++;
    size_t len = end - pos;
    bool ok = journal_line_valid((const char *)&b[pos], len);
    (*lines)++;
    if (!ok)
      (*bad)++;
    if (fn)
      fn(ctx, (const char *)&b[pos], len, ok);
    pos = end;
  }
}

hw_status_t journal_scan(const journal_t *j, uint8_t *buf, journal_line_fn fn, void *ctx, uint32_t *lines,
                         uint32_t *bad)
{
  *lines = 0;
  *bad = 0;
  if (!j->ready)
    return HW_ERROR;
  for (uint32_t lba = JOURNAL_FIRST_LBA; lba < j->lba; lba++)
  {
    hw_status_t st = sd_read_block(j->sd, lba, buf);
    if (st != HW_OK)
      return st;
    scan_block(buf, fn, ctx, lines, bad);
  }
  if (j->lba < JOURNAL_FIRST_LBA + JOURNAL_BLOCKS)
    scan_block(j->blk, fn, ctx, lines, bad);
  return HW_OK;
}

hw_status_t journal_cal_save(sdcard_t *sd, uint8_t *buf, const uint16_t k[4])
{
  memset(buf, 0, SD_BLOCK_SIZE);
  memcpy(buf, cal_magic, sizeof cal_magic);
  for (unsigned i = 0; i < 4u; i++)
  {
    buf[4u + 2u * i] = (uint8_t)k[i];
    buf[5u + 2u * i] = (uint8_t)(k[i] >> 8);
  }
  uint16_t crc = sd_crc16(buf, 12u);
  buf[12] = (uint8_t)(crc >> 8);
  buf[13] = (uint8_t)crc;
  return sd_write_block(sd, JOURNAL_CAL_LBA, buf);
}

hw_status_t journal_cal_load(sdcard_t *sd, uint8_t *buf, uint16_t k[4])
{
  hw_status_t st = sd_read_block(sd, JOURNAL_CAL_LBA, buf);
  if (st != HW_OK)
    return st;
  if (memcmp(buf, cal_magic, sizeof cal_magic) != 0)
    return HW_EID;
  if (sd_crc16(buf, 12u) != (uint16_t)((buf[12] << 8) | buf[13]))
    return HW_EVERIFY;
  uint16_t v[4];
  for (unsigned i = 0; i < 4u; i++)
  {
    v[i] = (uint16_t)(buf[4u + 2u * i] | (buf[5u + 2u * i] << 8));
    if (v[i] < JOURNAL_CAL_MIN || v[i] > JOURNAL_CAL_MAX)
      return HW_ERANGE;
  }
  memcpy(k, v, sizeof v);
  return HW_OK;
}
