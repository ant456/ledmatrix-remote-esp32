#include "backend_hub75.h"

// HUB75 pin map. The defaults below are the Huidu HD-WF2 (ESP32-S3) board
// values (from WLED's HD-WF2 support, verified on that unit), so [env:hdwf2]
// builds exactly as before. Any of them can be overridden per-board with -D
// flags in platformio.ini -- see [env:esp32custom], which drives a HUB75 cable
// from a generic classic ESP32 using the library's reference pinout. E_PIN=-1
// means "not used" (1/16-scan 64x32 panels address rows with A..D only).
#ifndef HUB75_R1_PIN
#define HUB75_R1_PIN 2
#endif
#ifndef HUB75_G1_PIN
#define HUB75_G1_PIN 6
#endif
#ifndef HUB75_B1_PIN
#define HUB75_B1_PIN 10
#endif
#ifndef HUB75_R2_PIN
#define HUB75_R2_PIN 3
#endif
#ifndef HUB75_G2_PIN
#define HUB75_G2_PIN 7
#endif
#ifndef HUB75_B2_PIN
#define HUB75_B2_PIN 11
#endif
#ifndef HUB75_A_PIN
#define HUB75_A_PIN 39
#endif
#ifndef HUB75_B_PIN
#define HUB75_B_PIN 38
#endif
#ifndef HUB75_C_PIN
#define HUB75_C_PIN 37
#endif
#ifndef HUB75_D_PIN
#define HUB75_D_PIN 36
#endif
#ifndef HUB75_E_PIN
#define HUB75_E_PIN 21
#endif
#ifndef HUB75_LAT_PIN
#define HUB75_LAT_PIN 33
#endif
#ifndef HUB75_OE_PIN
#define HUB75_OE_PIN 35
#endif
#ifndef HUB75_CLK_PIN
#define HUB75_CLK_PIN 34
#endif

#ifndef HUB75_PANEL_W
#define HUB75_PANEL_W 64
#endif
#ifndef HUB75_PANEL_H
#define HUB75_PANEL_H 32
#endif
#ifndef HUB75_PANEL_CHAIN
#define HUB75_PANEL_CHAIN 2
#endif

static constexpr int R1_PIN = HUB75_R1_PIN, G1_PIN = HUB75_G1_PIN, B1_PIN = HUB75_B1_PIN;
static constexpr int R2_PIN = HUB75_R2_PIN, G2_PIN = HUB75_G2_PIN, B2_PIN = HUB75_B2_PIN;
static constexpr int A_PIN = HUB75_A_PIN, B_PIN = HUB75_B_PIN, C_PIN = HUB75_C_PIN, D_PIN = HUB75_D_PIN,
                     E_PIN = HUB75_E_PIN;
static constexpr int LAT_PIN = HUB75_LAT_PIN, OE_PIN = HUB75_OE_PIN, CLK_PIN = HUB75_CLK_PIN;

// Panels: two 64x32 modules chained -> 128x32 (must match display.h's DMD_W/DMD_H).
static constexpr int PANEL_W = HUB75_PANEL_W, PANEL_H = HUB75_PANEL_H, PANEL_CHAIN = HUB75_PANEL_CHAIN;

// ZeDMD's rgbOrder table: for each mode, which of the board's three colour pins (0=R1, 1=G1, 2=B1) the
// panel's red, green and blue inputs are driven from.
static const uint8_t kRgbOrder[6][3] = {
    {0, 1, 2},  // 0: straight (the right one for this panel in this firmware)
    {2, 0, 1},  // 1
    {1, 2, 0},  // 2: what the ZeDMD firmware needed (it applies the order differently)
    {0, 2, 1},  // 3
    {1, 0, 2},  // 4
    {2, 1, 0},  // 5
};

bool BackendHub75::begin() {
  const int c1[3] = {R1_PIN, G1_PIN, B1_PIN};
  const int c2[3] = {R2_PIN, G2_PIN, B2_PIN};
  const uint8_t *o = kRgbOrder[rgbOrder_];
  const HUB75_I2S_CFG::i2s_pins pins = {c1[o[0]], c1[o[1]], c1[o[2]], c2[o[0]], c2[o[1]], c2[o[2]], A_PIN,
                                        B_PIN,    C_PIN,    D_PIN,    E_PIN,    LAT_PIN,  OE_PIN,   CLK_PIN};
  HUB75_I2S_CFG cfg(PANEL_W, PANEL_H, PANEL_CHAIN, pins);
  cfg.clkphase = false;
  cfg.i2sspeed = HUB75_I2S_CFG::HZ_8M;
  cfg.latch_blanking = 2;
  cfg.min_refresh_rate = 60;
  cfg.driver = HUB75_I2S_CFG::SHIFTREG;

  dma_ = new MatrixPanel_I2S_DMA(cfg);
  if (!dma_->begin()) return false;
  dma_->clearScreen();
  return true;
}

void BackendHub75::present(const uint16_t *fb, uint8_t brightness8) {
  if (!dma_) return;
  if (brightness8 != lastBrightness_) {
    dma_->setBrightness8(brightness8);
    lastBrightness_ = brightness8;
  }
  for (int y = 0; y < DMD_H; y++) {
    const uint16_t *row = fb + y * DMD_W;
    for (int x = 0; x < DMD_W; x++) dma_->drawPixel(x, y, row[x]);
  }
}

// Full 8-bit-per-channel path for network frames (see display.h's showRGB888()): drawPixelRGB888()
// keeps the library's own PIXEL_COLOR_DEPTH_BITS=6 PWM precision per channel instead of first
// rounding down to RGB565's 5/6/5 bits the way present() above has to -- this is what actually fixes
// visible banding on smooth gradients (e.g. sky-weather's sky), not spatial dithering on the PC side,
// since the panel can do real temporal PWM dithering here same as it always could for drawn graphics.
void BackendHub75::presentRGB888(const uint8_t *fb888, uint8_t brightness8) {
  if (!dma_) return;
  if (brightness8 != lastBrightness_) {
    dma_->setBrightness8(brightness8);
    lastBrightness_ = brightness8;
  }
  for (int y = 0; y < DMD_H; y++) {
    const uint8_t *row = fb888 + (size_t)y * DMD_W * 3;
    for (int x = 0; x < DMD_W; x++) {
      const uint8_t *px = row + x * 3;
      dma_->drawPixelRGB888(x, y, px[0], px[1], px[2]);
    }
  }
}
