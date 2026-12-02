#ifndef HW_ADC_H
#define HW_ADC_H

#include <stdint.h>
#include "hw_status.h"

typedef struct
{
  void *ctx;
  uint16_t vref_mv;
  uint16_t full_scale;
  hw_status_t (*read)(void *ctx, uint8_t index, uint16_t *raw);
} hw_adc_t;

#endif
