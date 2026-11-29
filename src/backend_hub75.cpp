#include "backend_hub75.h"

// Huidu HD-WF2 HUB75 pins (from WLED's HD-WF2 support, verified on this unit).
static constexpr int R1_PIN = 2, G1_PIN = 6, B1_PIN = 10;
static constexpr int R2_PIN = 3, G2_PIN = 7, B2_PIN = 11;
static constexpr int A_PIN = 39, B_PIN = 38, C_PIN = 37, D_PIN = 36, E_PIN = 21;
static constexpr int LAT_PIN = 33, OE_PIN = 35, CLK_PIN = 34;

// Panels: two 64x32 modules chained -> 128x32.
static constexpr int PANEL_W = 64, PANEL_H = 32, PANEL_CHAIN = 2;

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
