#include "fixmath.h"

static const uint32_t exp2_frac_q30[16] = {
  1518500250u, 1276901417u, 1170923762u, 1121280436u,
  1097253708u, 1085434106u, 1079572525u, 1076653532u,
  1075196927u, 1074469375u, 1074105770u, 1073924015u,
  1073833147u, 1073787715u, 1073765000u, 1073753642u,
};

int32_t fix_log2(uint32_t x)
{
  if (x == 0u)
    return INT32_MIN;
  int32_t ip = 31;
  while ((x & 0x80000000u) == 0u)
  {
    x <<= 1;
    ip--;
  }
  uint64_t m = x;
  int32_t frac = 0;
  for (int32_t bit = FIX_Q - 1; bit >= 0; bit--)
  {
    m = (m * m) >> 31;
    if (m >= (1ull << 32))
    {
      m >>= 1;
      frac |= (int32_t)1 << bit;
    }
  }
  return ip * FIX_ONE + frac;
}

uint32_t fix_exp2(int32_t q16, uint32_t *overflow)
{
  int32_t ip = q16 >> FIX_Q;
  uint32_t frac = (uint32_t)q16 & (FIX_ONE - 1);
  uint64_t r = 1ull << 30;
  for (int32_t i = 0; i < FIX_Q; i++)
    if ((frac & (1u << (FIX_Q - 1 - i))) != 0u)
      r = (r * exp2_frac_q30[i]) >> 30;
  if (overflow != 0)
    *overflow = 0;
  if (ip >= 32)
  {
    if (overflow != 0)
      *overflow = 1;
    return UINT32_MAX;
  }
  if (ip <= -31)
    return 0;
  uint64_t v = ip >= 30 ? r << (ip - 30) : (r + (1ull << (29 - ip))) >> (30 - ip);
  if (v > UINT32_MAX)
  {
    if (overflow != 0)
      *overflow = 1;
    return UINT32_MAX;
  }
  return (uint32_t)v;
}

int64_t fix_div_s64(int64_t n, uint32_t d)
{
  uint64_t q = (n < 0 ? 0u - (uint64_t)n : (uint64_t)n) / d;
  return n < 0 ? -(int64_t)q : (int64_t)q;
}
