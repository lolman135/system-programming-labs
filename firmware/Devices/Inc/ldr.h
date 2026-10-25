#ifndef LDR_H
#define LDR_H

#include <stdint.h>
#include "hw_adc.h"

#define LDR_COUNT 4u
#define LDR_OHM_INF UINT32_MAX

typedef enum
{
  LDR_TL = 0,
  LDR_TR = 1,
  LDR_BL = 2,
  LDR_BR = 3
} ldr_pos_t;

typedef struct
{
  uint16_t vcc_mv;
  uint32_t r_fixed_ohm;
  uint32_t rl10_ohm;
  uint16_t gamma_milli;
  uint16_t raw_min_valid;
  uint16_t raw_max_valid;
} ldr_model_t;

typedef struct
{
  uint16_t raw;
  uint16_t mv;
  uint32_t ohm;
  uint32_t lux;
} ldr_sample_t;

extern const ldr_model_t ldr_model_wokwi;

uint16_t ldr_raw_to_mv(uint16_t raw, uint16_t vref_mv, uint16_t full_scale);
uint32_t ldr_mv_to_ohm(uint16_t mv, const ldr_model_t *m);
uint32_t ldr_ohm_to_lux(uint32_t ohm, const ldr_model_t *m);
uint32_t ldr_lux_to_ohm(uint32_t lux, const ldr_model_t *m);
uint16_t ldr_ohm_to_raw(uint32_t ohm, const ldr_model_t *m, uint16_t vref_mv, uint16_t full_scale);
int ldr_raw_plausible(uint16_t raw, const ldr_model_t *m);
hw_status_t ldr_sample(const hw_adc_t *adc, uint8_t index, const ldr_model_t *m, ldr_sample_t *out);
hw_status_t ldr_sample_all(const hw_adc_t *adc, const ldr_model_t *m, ldr_sample_t out[LDR_COUNT]);
const char *ldr_name(uint8_t index);

#endif
