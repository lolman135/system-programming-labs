#include "perf.h"

#include <string.h>

const uint32_t perf_hist_edges_us[PERF_HIST_BINS - 1u] = { 100u, 1000u, 10000u, 100000u };

void perf_add(perf_stat_t *s, uint32_t v)
{
  if (s->n == 0u || v < s->min)
    s->min = v;
  if (v > s->max)
    s->max = v;
  s->sum += v;
  s->n++;
}

uint32_t perf_avg(const perf_stat_t *s)
{
  return s->n ? (uint32_t)(s->sum / s->n) : 0u;
}

void perf_jitter_reset(perf_jitter_t *j, uint32_t period_us)
{
  memset(j, 0, sizeof *j);
  j->period_us = period_us;
}

void perf_jitter_mark(perf_jitter_t *j, uint32_t now_us)
{
  uint32_t prev = j->t_prev;
  j->t_prev = now_us;
  if (j->n++ == 0u)
    return;
  uint32_t dt = now_us - prev;
  int32_t jit = (int32_t)(dt - j->period_us);
  if (j->n == 2u || jit < j->jmin)
    j->jmin = jit;
  if (j->n == 2u || jit > j->jmax)
    j->jmax = jit;
  if (dt >= 2u * j->period_us)
    j->missed += dt / j->period_us - 1u;
  uint32_t mag = jit < 0 ? (uint32_t)-jit : (uint32_t)jit;
  uint32_t bin = 0;
  while (bin < PERF_HIST_BINS - 1u && mag >= perf_hist_edges_us[bin])
    bin++;
  j->hist[bin]++;
}
