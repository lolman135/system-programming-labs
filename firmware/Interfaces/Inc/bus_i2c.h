#ifndef BUS_I2C_H
#define BUS_I2C_H

#include <stddef.h>
#include <stdint.h>
#include "hw_status.h"

typedef struct
{
  void *ctx;
  uint32_t clock_hz;
  hw_status_t (*probe)(void *ctx, uint8_t addr7);
  hw_status_t (*write_reg)(void *ctx, uint8_t addr7, uint8_t reg, const uint8_t *data, size_t len);
  hw_status_t (*read)(void *ctx, uint8_t addr7, uint8_t *data, size_t len);
} bus_i2c_t;

#endif
