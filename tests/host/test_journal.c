#include <stdlib.h>
#include "check.h"
#include "fakes.h"
#include "journal.h"

static fake_time_t tm;
static fake_sd_t card;
static sdcard_t sd;
static journal_t jr;
static uint8_t scratch[SD_BLOCK_SIZE];

static void setup(void)
{
  fake_time_init(&tm);
  fake_sd_init(&card, FAKE_SD_HC);
  card.blank = true;
  CHECK_EQ(sd_attach(&sd, &card.port, &tm.port), HW_OK);
  CHECK_EQ(sd_init(&sd), HW_OK);
}

static size_t line_for(char *buf, uint32_t t)
{
  const uint16_t ldr[4] = { 1001, 447, 2045, 3413 };
  return journal_format(buf, JOURNAL_LINE_MAX, t, "AUTO", 90, 45, ldr);
}

static void format_and_crc(void)
{
  char buf[JOURNAL_LINE_MAX];
  size_t n = line_for(buf, 12345);
  CHECK_EQ(n, strlen(buf));
  CHECK_EQ(memcmp(buf, "12345,AUTO,90,45,1001,447,2045,3413,", 36), 0);
  CHECK_EQ(buf[n - 1u], '\n');
  CHECK(journal_line_valid(buf, n));
  buf[2] = '9';
  CHECK(!journal_line_valid(buf, n));
  buf[2] = '3';
  buf[n - 2u] = buf[n - 2u] == '0' ? '1' : '0';
  CHECK(!journal_line_valid(buf, n));
  CHECK(!journal_line_valid(buf, n - 1u));
  CHECK(!journal_line_valid("x\n", 2));
  CHECK(!journal_line_valid("1,2,3,ZZZZ\n", 11));
  char tiny[8];
  const uint16_t ldr[4] = { 0 };
  CHECK_EQ(journal_format(tiny, sizeof tiny, 1, "AUTO", 0, 0, ldr), 0);
}

typedef struct
{
  uint32_t n;
  uint32_t first_t;
  uint32_t last_t;
} seen_t;

static void on_line(void *ctx, const char *line, size_t len, bool valid)
{
  seen_t *s = ctx;
  (void)len;
  if (!valid)
    return;
  uint32_t t = (uint32_t)strtoul(line, NULL, 10);
  if (s->n == 0u)
    s->first_t = t;
  s->last_t = t;
  s->n++;
}

static void open_append_reopen(void)
{
  setup();
  CHECK_EQ(journal_open(&jr, &sd), HW_OK);
  CHECK(jr.ready);
  CHECK_EQ(jr.lba, JOURNAL_FIRST_LBA);
  CHECK_EQ(jr.off, 0);
  char buf[JOURNAL_LINE_MAX];
  size_t n = line_for(buf, 1);
  unsigned per_block = SD_BLOCK_SIZE / (unsigned)n;
  unsigned total = per_block * 2u + 3u;
  for (unsigned i = 0; i < total; i++)
  {
    n = line_for(buf, 1000u + i);
    CHECK_EQ(journal_append(&jr, buf, n), HW_OK);
  }
  CHECK_EQ(jr.appended, total);
  CHECK_EQ(jr.lba, JOURNAL_FIRST_LBA + 2u);
  uint32_t lines = 0;
  uint32_t bad = 0;
  seen_t seen = { 0 };
  CHECK_EQ(journal_scan(&jr, scratch, on_line, &seen, &lines, &bad), HW_OK);
  CHECK_EQ(lines, total);
  CHECK_EQ(bad, 0);
  CHECK_EQ(seen.first_t, 1000);
  CHECK_EQ(seen.last_t, 1000u + total - 1u);

  journal_t again;
  CHECK_EQ(journal_open(&again, &sd), HW_OK);
  CHECK_EQ(again.lba, jr.lba);
  CHECK_EQ(again.off, jr.off);
  n = line_for(buf, 99999);
  CHECK_EQ(journal_append(&again, buf, n), HW_OK);
  CHECK_EQ(journal_scan(&again, scratch, NULL, NULL, &lines, &bad), HW_OK);
  CHECK_EQ(lines, total + 1u);
  CHECK_EQ(bad, 0);
}

static void reopen_after_full_block(void)
{
  setup();
  CHECK_EQ(journal_open(&jr, &sd), HW_OK);
  char buf[JOURNAL_LINE_MAX];
  size_t n = line_for(buf, 1);
  while (jr.lba == JOURNAL_FIRST_LBA && jr.off + n <= SD_BLOCK_SIZE - JOURNAL_LINE_MAX + n)
    CHECK_EQ(journal_append(&jr, buf, n), HW_OK);
  journal_t again;
  CHECK_EQ(journal_open(&again, &sd), HW_OK);
  CHECK(again.lba == JOURNAL_FIRST_LBA || again.lba == JOURNAL_FIRST_LBA + 1u);
  CHECK_EQ(journal_append(&again, buf, n), HW_OK);
  uint32_t lines = 0;
  uint32_t bad = 0;
  CHECK_EQ(journal_scan(&again, scratch, NULL, NULL, &lines, &bad), HW_OK);
  CHECK_EQ(lines, jr.appended + 1u);
}

static void write_failure_keeps_state(void)
{
  setup();
  CHECK_EQ(journal_open(&jr, &sd), HW_OK);
  char buf[JOURNAL_LINE_MAX];
  size_t n = line_for(buf, 1);
  CHECK_EQ(journal_append(&jr, buf, n), HW_OK);
  uint16_t off = jr.off;
  card.data_resp = 0x0B;
  CHECK(journal_append(&jr, buf, n) != HW_OK);
  CHECK_EQ(jr.off, off);
  CHECK_EQ(jr.errors, 1);
  CHECK_EQ(jr.blk[off], 0);
  card.data_resp = 0x05;
  CHECK_EQ(journal_append(&jr, buf, n), HW_OK);
  uint32_t lines = 0;
  uint32_t bad = 0;
  CHECK_EQ(journal_scan(&jr, scratch, NULL, NULL, &lines, &bad), HW_OK);
  CHECK_EQ(lines, 2);
  CHECK_EQ(journal_append(&jr, buf, 0), HW_EINVAL);
  CHECK_EQ(journal_append(&jr, buf, JOURNAL_LINE_MAX + 1u), HW_EINVAL);
  jr.ready = false;
  CHECK_EQ(journal_append(&jr, buf, n), HW_ERROR);
  CHECK_EQ(journal_scan(&jr, scratch, NULL, NULL, &lines, &bad), HW_ERROR);
}

static void corrupt_line_detected(void)
{
  setup();
  CHECK_EQ(journal_open(&jr, &sd), HW_OK);
  char buf[JOURNAL_LINE_MAX];
  size_t n = line_for(buf, 7);
  CHECK_EQ(journal_append(&jr, buf, n), HW_OK);
  CHECK_EQ(journal_append(&jr, buf, n), HW_OK);
  jr.blk[3] ^= 0x01;
  uint32_t lines = 0;
  uint32_t bad = 0;
  CHECK_EQ(journal_scan(&jr, scratch, NULL, NULL, &lines, &bad), HW_OK);
  CHECK_EQ(lines, 2);
  CHECK_EQ(bad, 1);
}

static void read_errors(void)
{
  setup();
  CHECK_EQ(journal_open(&jr, &sd), HW_OK);
  char buf[JOURNAL_LINE_MAX];
  size_t n = line_for(buf, 1);
  while (jr.lba == JOURNAL_FIRST_LBA)
    CHECK_EQ(journal_append(&jr, buf, n), HW_OK);
  card.present = false;
  uint32_t lines = 0;
  uint32_t bad = 0;
  CHECK(journal_scan(&jr, scratch, NULL, NULL, &lines, &bad) != HW_OK);
  journal_t again;
  CHECK(journal_open(&again, &sd) != HW_OK);
  CHECK(!again.ready);
}

static void too_small_card(void)
{
  setup();
  sd.blocks = JOURNAL_FIRST_LBA;
  CHECK_EQ(journal_open(&jr, &sd), HW_ERANGE);
  CHECK(!jr.ready);
}

static void journal_full(void)
{
  setup();
  CHECK_EQ(journal_open(&jr, &sd), HW_OK);
  jr.lba = JOURNAL_FIRST_LBA + JOURNAL_BLOCKS - 1u;
  jr.off = SD_BLOCK_SIZE - 10u;
  char buf[JOURNAL_LINE_MAX];
  size_t n = line_for(buf, 1);
  CHECK_EQ(journal_append(&jr, buf, n), HW_ERANGE);
}

static void calibration_roundtrip(void)
{
  setup();
  uint16_t k[4] = { 0 };
  CHECK_EQ(journal_cal_load(&sd, scratch, k), HW_EID);
  const uint16_t want[4] = { 1024, 900, 1200, 1500 };
  CHECK_EQ(journal_cal_save(&sd, scratch, want), HW_OK);
  memset(scratch, 0, sizeof scratch);
  CHECK_EQ(journal_cal_load(&sd, scratch, k), HW_OK);
  CHECK_MEM(k, want, sizeof want);
  const uint16_t bad[4] = { 1024, 100, 1024, 1024 };
  CHECK_EQ(journal_cal_save(&sd, scratch, bad), HW_OK);
  uint16_t keep[4] = { 1, 2, 3, 4 };
  CHECK_EQ(journal_cal_load(&sd, scratch, keep), HW_ERANGE);
  CHECK_EQ(keep[0], 1);
  CHECK_EQ(journal_cal_save(&sd, scratch, want), HW_OK);
  uint8_t blk[SD_BLOCK_SIZE];
  CHECK_EQ(sd_read_block(&sd, JOURNAL_CAL_LBA, blk), HW_OK);
  blk[6] ^= 0xFF;
  CHECK_EQ(sd_write_block(&sd, JOURNAL_CAL_LBA, blk), HW_OK);
  CHECK_EQ(journal_cal_load(&sd, scratch, k), HW_EVERIFY);
  card.present = false;
  CHECK(journal_cal_load(&sd, scratch, k) != HW_OK);
}

void suite_journal(void)
{
  RUN(format_and_crc);
  RUN(open_append_reopen);
  RUN(reopen_after_full_block);
  RUN(write_failure_keeps_state);
  RUN(corrupt_line_detected);
  RUN(read_errors);
  RUN(too_small_card);
  RUN(journal_full);
  RUN(calibration_roundtrip);
}
