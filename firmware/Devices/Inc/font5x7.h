#ifndef FONT5X7_H
#define FONT5X7_H

#include <stdint.h>

#define FONT5X7_FIRST 0x20u
#define FONT5X7_LAST 0x7Eu
#define FONT5X7_WIDTH 5u

const uint8_t *font5x7_glyph(char c);

#endif
