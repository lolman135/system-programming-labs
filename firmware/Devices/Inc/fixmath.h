#ifndef FIXMATH_H
#define FIXMATH_H

#include <stdint.h>

#define FIX_Q 16
#define FIX_ONE ((int32_t)1 << FIX_Q)

int32_t fix_log2(uint32_t x);
uint32_t fix_exp2(int32_t q16, uint32_t *overflow);
int64_t fix_div_s64(int64_t n, uint32_t d);

#endif
