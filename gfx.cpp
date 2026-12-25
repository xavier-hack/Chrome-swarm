#include "gfx.h"
#include <string.h>

namespace gfx {
uint16_t* fb = nullptr;

// 5x7 font, ASCII 32..90, one byte per column (bit0 = top)
static const uint8_t FONT[59][5] = {
  {0,0,0,0,0},{0,0,0x5F,0,0},{0,7,0,7,0},{0x14,0x7F,0x14,0x7F,0x14},{0x24,0x2A,0x7F,0x2A,0x12},
  {0x23,0x13,8,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0,5,3,0,0},{0,0x1C,0x22,0x41,0},{0,0x41,0x22,0x1C,0},
  {0x14,8,0x3E,8,0x14},{8,8,0x3E,8,8},{0,0x50,0x30,0,0},{8,8,8,8,8},{0,0x60,0x60,0,0},{0x20,0x10,8,4,2},
  {0x3E,0x51,0x49,0x45,0x3E},{0,0x42,0x7F,0x40,0},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
  {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{1,0x71,9,5,3},
  {0x36,0x49,0x49,0x49,0x36},{6,0x49,0x49,0x29,0x1E},{0,0x36,0x36,0,0},{0,0x56,0x36,0,0},{8,0x14,0x22,0x41,0},
  {0x14,0x14,0x14,0x14,0x14},{0,0x41,0x22,0x14,8},{2,1,0x51,9,6},{0x32,0x49,0x79,0x41,0x3E},
  {0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},{0x7F,0x41,0x41,0x22,0x1C},
  {0x7F,0x49,0x49,0x49,0x41},{0x7F,9,9,9,1},{0x3E,0x41,0x49,0x49,0x7A},{0x7F,8,8,8,0x7F},{0,0x41,0x7F,0x41,0},
  {0x20,0x40,0x41,0x3F,1},{0x7F,8,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},{0x7F,2,0x0C,2,0x7F},
  {0x7F,4,8,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},{0x7F,9,9,9,6},{0x3E,0x41,0x51,0x21,0x5E},
  {0x7F,9,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{1,1,0x7F,1,1},{0x3F,0x40,0x40,0x40,0x3F},
  {0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},{0x63,0x14,8,0x14,0x63},{7,8,0x70,8,7},
  {0x61,0x51,0x49,0x45,0x43}};

void clear(uint16_t c) { for (int i = 0; i < W * H; i++) fb[i] = c; }
void pixel(int x, int y, uint16_t c) { if ((unsigned)x < W && (unsigned)y < H) fb[y * W + x] = c; }
void rect(int x, int y, int w, int h, uint16_t c) {
  int x1 = x + w, y1 = y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x1 > W) x1 = W;
  if (y1 > H) y1 = H;
  for (int j = y; j < y1; j++)
    for (int i = x; i < x1; i++) fb[j * W + i] = c;
}
void frame(int x, int y, int w, int h, uint16_t c) {
  rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c);
  rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}
static int iabs(int v) { return v < 0 ? -v : v; }
void line(int x0, int y0, int x1, int y1, uint16_t c) {
  if (iabs(x0) > 2000 || iabs(y0) > 2000 || iabs(x1) > 2000 || iabs(y1) > 2000) return;
  int dx = iabs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -iabs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
  for (;;) {
    pixel(x0, y0, c);
    if (x0 == x1 && y0 == y1) break;
    int e2 = 2 * e;
    if (e2 >= dy) { e += dy; x0 += sx; }
    if (e2 <= dx) { e += dx; y0 += sy; }
  }
}
void circle(int cx, int cy, int r, uint16_t c) {
  int x = r, y = 0, e = 1 - r;
  while (x >= y) {
    pixel(cx + x, cy + y, c); pixel(cx - x, cy + y, c); pixel(cx + x, cy - y, c); pixel(cx - x, cy - y, c);
    pixel(cx + y, cy + x, c); pixel(cx - y, cy + x, c); pixel(cx + y, cy - x, c); pixel(cx - y, cy - x, c);
    y++;
    if (e < 0) e += 2 * y + 1;
    else { x--; e += 2 * (y - x) + 1; }
  }
}
void disc(int cx, int cy, int r, uint16_t c) {
  for (int y = -r; y <= r; y++) {
    int x = 0;
    while ((x + 1) * (x + 1) + y * y <= r * r + r) x++;
    rect(cx - x, cy + y, 2 * x + 1, 1, c);
  }
}
void dim() { for (int i = 0; i < W * H; i++) fb[i] = (fb[i] >> 2) & 0x39E7; }
void text(int x, int y, const char* s, uint16_t c, int scale) {
  for (; *s; s++, x += 6 * scale) {
    char ch = *s;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 32 || ch > 90) continue;
    for (int i = 0; i < 5; i++)
      for (int j = 0; j < 7; j++)
        if (FONT[ch - 32][i] & (1 << j)) rect(x + i * scale, y + j * scale, scale, scale, c);
  }
}
int textW(const char* s, int scale) { return (int)strlen(s) * 6 * scale - scale; }
void textC(int cx, int y, const char* s, uint16_t c, int scale) { text(cx - textW(s, scale) / 2, y, s, c, scale); }
void sprite(int cx, int cy, const char* const* rows, int n, const char* keys,
            const uint16_t* cols, bool flip, int tint) {
  int w = (int)strlen(rows[0]);
  int x0 = cx - w / 2, y0 = cy - n / 2;
  for (int j = 0; j < n; j++)
    for (int i = 0; i < w; i++) {
      char ch = rows[j][flip ? w - 1 - i : i];
      if (ch == '.' || ch == 0) continue;
      const char* k = strchr(keys, ch);
      if (k) pixel(x0 + i, y0 + j, tint >= 0 ? (uint16_t)tint : cols[k - keys]);
    }
}
}
