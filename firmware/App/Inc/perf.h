#ifndef PERF_H
#define PERF_H

#include <stdint.h>

#define PERF_HIST_BINS 5u

typedef struct
{
  uint32_t n;
  uint32_t min;
  uint32_t max;
  uint64_t sum;
} perf_stat_t;

typedef struct
{
  uint32_t period_us;
  uint32_t t_prev;
  uint32_t n;
  int32_t jmin;
  int32_t jmax;
  uint32_t missed;
  uint32_t hist[PERF_HIST_BINS];
} perf_jitter_t;

extern const uint32_t perf_hist_edges_us[PERF_HIST_BINS - 1u];

void perf_add(perf_stat_t *s, uint32_t v);
uint32_t perf_avg(const perf_stat_t *s);
void perf_jitter_reset(perf_jitter_t *j, uint32_t period_us);
void perf_jitter_mark(perf_jitter_t *j, uint32_t now_us);

#endif
