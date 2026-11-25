#ifndef __WEATHERFONT_H
#define __WEATHERFONT_H

#include "fonts.h"
#include <pgmspace.h>

#define CLOCK_GLYPH_W 32
#define CLOCK_GLYPH_H 72
#define CLOCK_GLYPH_BPR 4

typedef struct {
  char ch;
  uint8_t advance;
  const uint8_t *data;
} ClockGlyphInfo;

#ifdef __cplusplus
extern "C" {
#endif

extern cFONT WeatherFont24;
extern cFONT WeatherFont18;
extern const ClockGlyphInfo ClockGlyphs[];
extern const uint8_t ClockGlyphCount;

#ifdef __cplusplus
}
#endif

#endif
