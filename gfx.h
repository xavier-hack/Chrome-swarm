// Tiny software renderer: everything is drawn into a 320x170 RGB565 buffer.
#pragma once
#include <stdint.h>

namespace gfx {
const int W = 320, H = 170;
extern uint16_t* fb;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
void clear(uint16_t c);
void pixel(int x, int y, uint16_t c);
void rect(int x, int y, int w, int h, uint16_t c);
void frame(int x, int y, int w, int h, uint16_t c);
void line(int x0, int y0, int x1, int y1, uint16_t c);
void circle(int cx, int cy, int r, uint16_t c);
void disc(int cx, int cy, int r, uint16_t c);
void dim();  // darken the whole screen (behind pop-ups)
void text(int x, int y, const char* s, uint16_t c, int scale = 1);
int textW(const char* s, int scale = 1);
void textC(int cx, int y, const char* s, uint16_t c, int scale = 1);
// rows are strings; each letter is looked up in keys[] -> cols[], '.' is clear
void sprite(int cx, int cy, const char* const* rows, int n, const char* keys,
            const uint16_t* cols, bool flip = false, int tint = -1);
}
