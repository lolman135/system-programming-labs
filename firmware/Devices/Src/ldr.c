#include "ldr.h"

#include <stddef.h>
#include "fixmath.h"

const ldr_model_t ldr_model_wokwi = {
  .vcc_mv = 3300,
  .r_fixed_ohm = 10000,
  .rl10_ohm = 50000,
  .gamma_milli = 700,
  .raw_min_valid = 8,
  .raw_max_valid = 4087,
};

uint16_t ldr_raw_to_mv(uint16_t raw, uint16_t vref_mv, uint16_t full_scale)
{
  if (full_scale == 0)
    return 0;
  if (raw > full_scale)
    raw = full_scale;
  return (uint16_t)(((uint32_t)raw * vref_mv + full_scale / 2u) / full_scale);
}

uint32_t ldr_mv_to_ohm(uint16_t mv, const ldr_model_t *m)
{
  if (m == NULL || mv >= m->vcc_mv)
    return LDR_OHM_INF;
  uint64_t num = (uint64_t)m->r_fixed_ohm * mv;
  uint32_t den = (uint32_t)(m->vcc_mv - mv);
  return (uint32_t)((num + den / 2u) / den);
}

uint32_t ldr_ohm_to_lux(uint32_t ohm, const ldr_model_t *m)
{
  if (m == NULL || ohm == LDR_OHM_INF || m->gamma_milli == 0u)
    return 0;
  if (ohm == 0u)
    return UINT32_MAX;
  int64_t diff = (int64_t)fix_log2(m->rl10_ohm) - fix_log2(ohm);
  int64_t e = fix_div_s64(diff * 1000, m->gamma_milli) + fix_log2(10);
  if (e >= (int64_t)32 * FIX_ONE)
    return UINT32_MAX;
  uint32_t ovf = 0;
  uint32_t lux = fix_exp2((int32_t)e, &ovf);
  return ovf ? UINT32_MAX : lux;
}

uint32_t ldr_lux_to_ohm(uint32_t lux, const ldr_model_t *m)
{
  if (m == NULL || lux == 0u)
    return LDR_OHM_INF;
  int64_t diff = (int64_t)fix_log2(10) - fix_log2(lux);
  int64_t e = (int64_t)fix_log2(m->rl10_ohm) + fix_div_s64(diff * m->gamma_milli, 1000);
  if (e >= (int64_t)32 * FIX_ONE)
    return LDR_OHM_INF;
  uint32_t ovf = 0;
  uint32_t ohm = fix_exp2((int32_t)e, &ovf);
  return ovf ? LDR_OHM_INF : ohm;
}

uint16_t ldr_ohm_to_raw(uint32_t ohm, const ldr_model_t *m, uint16_t vref_mv, uint16_t full_scale)
{
  if (m == NULL || vref_mv == 0u || ohm == LDR_OHM_INF)
    return full_scale;
  uint64_t mv_num = (uint64_t)m->vcc_mv * ohm;
  uint64_t den = (uint64_t)ohm + m->r_fixed_ohm;
  uint64_t raw = (mv_num * full_scale + den * vref_mv / 2u) / (den * vref_mv);
  return raw > full_scale ? full_scale : (uint16_t)raw;
}

int ldr_raw_plausible(uint16_t raw, const ldr_model_t *m)
{
  if (m == NULL)
    return 0;
  return raw >= m->raw_min_valid && raw <= m->raw_max_valid;
}

hw_status_t ldr_sample(const hw_adc_t *adc, uint8_t index, const ldr_model_t *m, ldr_sample_t *out)
{
  if (adc == NULL || m == NULL || out == NULL || index >= LDR_COUNT)
    return HW_EINVAL;
  uint16_t raw = 0;
  hw_status_t st = adc->read(adc->ctx, index, &raw);
  if (st != HW_OK)
    return st;
  out->raw = raw;
  out->mv = ldr_raw_to_mv(raw, adc->vref_mv, adc->full_scale);
  out->ohm = ldr_mv_to_ohm(out->mv, m);
  out->lux = ldr_ohm_to_lux(out->ohm, m);
  return ldr_raw_plausible(raw, m) ? HW_OK : HW_ERANGE;
}

hw_status_t ldr_sample_all(const hw_adc_t *adc, const ldr_model_t *m, ldr_sample_t out[LDR_COUNT])
{
  hw_status_t worst = HW_OK;
  for (uint8_t i = 0; i < LDR_COUNT; i++)
  {
    hw_status_t st = ldr_sample(adc, i, m, &out[i]);
    if (st != HW_OK && st != HW_ERANGE)
      return st;
    if (st != HW_OK)
      worst = st;
  }
  return worst;
}

const char *ldr_name(uint8_t index)
{
  static const char *const names[LDR_COUNT] = { "tl", "tr", "bl", "br" };
  return index < LDR_COUNT ? names[index] : "?";
}
