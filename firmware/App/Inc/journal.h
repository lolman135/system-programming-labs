#ifndef JOURNAL_H
#define JOURNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sdcard.h"

#define JOURNAL_CAL_LBA 4096u
#define JOURNAL_FIRST_LBA 4097u
#define JOURNAL_BLOCKS 1024u
#define JOURNAL_LINE_MAX 64u
#define JOURNAL_CAL_ONE 1024u
#define JOURNAL_CAL_MIN 512u
#define JOURNAL_CAL_MAX 2048u

typedef struct
{
  sdcard_t *sd;
  uint32_t lba;
  uint16_t off;
  bool ready;
  uint32_t appended;
  uint32_t errors;
  uint8_t blk[SD_BLOCK_SIZE];
} journal_t;

typedef void (*journal_line_fn)(void *ctx, const char *line, size_t len, bool valid);

size_t journal_format(char *out, size_t size, uint32_t t_ms, const char *mode, uint16_t az, uint16_t el,
                      const uint16_t ldr[4]);
bool journal_line_valid(const char *line, size_t len);
hw_status_t journal_open(journal_t *j, sdcard_t *sd);
hw_status_t journal_append(journal_t *j, const char *line, size_t len);
hw_status_t journal_scan(const journal_t *j, uint8_t *buf, journal_line_fn fn, void *ctx, uint32_t *lines,
                         uint32_t *bad);
hw_status_t journal_cal_save(sdcard_t *sd, uint8_t *buf, const uint16_t k[4]);
hw_status_t journal_cal_load(sdcard_t *sd, uint8_t *buf, uint16_t k[4]);

#endif
