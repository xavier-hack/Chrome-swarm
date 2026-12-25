// CHROME SWARM for LilyGO T-Embed CC1101
// Board: "ESP32S3 Dev Module", USB CDC On Boot: Enabled. No extra libraries needed.
#include <Arduino.h>
#include <SPI.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include "game.h"
#include "gfx.h"

struct Button {
  uint8_t pin;
  bool down, longSent;
  uint32_t since;
};

// ---- change these if your unit differs ----
#define FLIP_SCREEN   1   // 1 or 0: turns the picture upside down
#define SWAP_RED_BLUE 0   // set to 1 if the yellow title looks cyan
#define REVERSE_KNOB  0   // set to 1 if turning steers the wrong way

// pins, from LilyGO's T-Embed-CC1101 repository
#define PIN_PWR_EN 15
#define PIN_TFT_BL 21
#define PIN_TFT_CS 41
#define PIN_TFT_DC 16
#define PIN_SCK    11
#define PIN_MOSI    9
#define PIN_MISO   10
#define PIN_SD_CS  13
#define PIN_CC_CS  12
#define PIN_ENC_A   4
#define PIN_ENC_B   5
#define PIN_ENC_KEY 0
#define PIN_SIDE    6

static SPIClass spi(FSPI);
static Preferences prefs;

void plat_save(const void* data, size_t len) { prefs.putBytes("save", data, len); }
bool plat_load(void* data, size_t len) {
  return prefs.getBytesLength("save") == len && prefs.getBytes("save", data, len) == len;
}

// ---- ST7789 ----
static void cmd(uint8_t c, const uint8_t* d = nullptr, size_t n = 0) {
  digitalWrite(PIN_TFT_CS, LOW);
  digitalWrite(PIN_TFT_DC, LOW);
  spi.transfer(c);
  digitalWrite(PIN_TFT_DC, HIGH);
  if (n) spi.writeBytes(d, n);
  digitalWrite(PIN_TFT_CS, HIGH);
}
static void lcdInit() {
  spi.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
  cmd(0x01); delay(150);                       // software reset
  cmd(0x11); delay(120);                       // sleep out
  uint8_t fmt = 0x55; cmd(0x3A, &fmt, 1);      // 16-bit colour
  uint8_t mad = (FLIP_SCREEN ? 0xA0 : 0x60) | (SWAP_RED_BLUE ? 0x08 : 0x00);
  cmd(0x36, &mad, 1);
  cmd(0x21);                                   // IPS panel: inversion on
  cmd(0x13); cmd(0x29); delay(20);             // normal mode, display on
  spi.endTransaction();
}
static void lcdPush() {
  const uint8_t col[4] = {0, 0, (gfx::W - 1) >> 8, (gfx::W - 1) & 0xFF};
  const uint8_t row[4] = {0, 35, 0, 35 + gfx::H - 1};  // 170-line panel sits 35 lines in
  spi.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
  cmd(0x2A, col, 4);
  cmd(0x2B, row, 4);
  digitalWrite(PIN_TFT_CS, LOW);
  digitalWrite(PIN_TFT_DC, LOW);
  spi.transfer(0x2C);
  digitalWrite(PIN_TFT_DC, HIGH);
  spi.writePixels(gfx::fb, gfx::W * gfx::H * 2);  // writePixels handles byte order
  digitalWrite(PIN_TFT_CS, HIGH);
  spi.endTransaction();
}

// ---- rotary encoder (interrupt driven, 2 steps per click) ----
static volatile int encClicks = 0;
static void IRAM_ATTR encISR() {
  static uint8_t prev = 3;
  static int8_t acc = 0;
  static const DRAM_ATTR int8_t T[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t cur = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
  acc += T[(prev << 2) | cur];
  prev = cur;
  if (cur == 0 || cur == 3) {
    if (acc > 0) encClicks++;
    else if (acc < 0) encClicks--;
    acc = 0;
  }
}

// ---- buttons ----
static Button side = {PIN_SIDE, false, false, 0};
static void readButton(Button& b, bool& tap, bool& hold) {
  bool now = digitalRead(b.pin) == LOW;
  uint32_t ms = millis();
  tap = hold = false;
  if (now != b.down && ms - b.since > 25) {
    if (!now && !b.longSent) tap = true;
    b.down = now;
    b.since = ms;
    b.longSent = false;
  } else if (b.down && !b.longSent && ms - b.since > 600) {
    hold = b.longSent = true;
  }
}
// the knob fires on press (not release) so the Sandevistan feels instant
static bool knobPressed() {
  static bool last = false;
  static uint32_t t = 0;
  bool now = digitalRead(PIN_ENC_KEY) == LOW;
  if (now != last && millis() - t > 25) {
    last = now;
    t = millis();
    return now;
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_PWR_EN, OUTPUT);
  digitalWrite(PIN_PWR_EN, HIGH);
  // park every other device on the shared SPI bus
  const int cs[] = {PIN_TFT_CS, PIN_SD_CS, PIN_CC_CS};
  for (int p : cs) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }
  pinMode(PIN_TFT_DC, OUTPUT);
  pinMode(PIN_TFT_BL, OUTPUT);
  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);
  pinMode(PIN_ENC_KEY, INPUT_PULLUP);
  pinMode(PIN_SIDE, INPUT_PULLUP);
  delay(100);

  gfx::fb = (uint16_t*)heap_caps_malloc(gfx::W * gfx::H * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!gfx::fb) gfx::fb = (uint16_t*)ps_malloc(gfx::W * gfx::H * 2);
  if (!gfx::fb) { Serial.println("No memory for frame buffer"); while (true) delay(1000); }

  spi.begin(PIN_SCK, PIN_MISO, PIN_MOSI, -1);
  lcdInit();
  prefs.begin("chromeswarm", false);
  gameInit(esp_random());
  gameDraw();
  lcdPush();
  digitalWrite(PIN_TFT_BL, HIGH);

  attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), encISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), encISR, CHANGE);
}

void loop() {
  static uint32_t last = millis();
  static Input in = {0, false, false, false};
  bool tap, hold;
  if (knobPressed()) in.press = true;
  readButton(side, tap, hold);
  in.back |= tap;
  in.hold |= hold;

  uint32_t now = millis();
  if (now - last < 33) { delay(2); return; }  // cap at ~30 fps
  float dt = (now - last) / 1000.0f;
  if (dt > 0.07f) dt = 0.07f;
  last = now;

  noInterrupts();
  int clicks = encClicks;
  encClicks = 0;
  interrupts();
  in.turn = REVERSE_KNOB ? -clicks : clicks;

  gameUpdate(dt, in);
  gameDraw();
  lcdPush();
  in = {0, false, false, false};
}
