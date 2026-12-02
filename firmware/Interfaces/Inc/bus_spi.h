#ifndef BUS_SPI_H
#define BUS_SPI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hw_status.h"

typedef struct
{
  void *ctx;
  hw_status_t (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);
  void (*select)(void *ctx, bool active);
  uint32_t (*set_clock)(void *ctx, uint32_t max_hz);
} bus_spi_t;

#endif
