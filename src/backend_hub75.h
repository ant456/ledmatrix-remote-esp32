// backend_hub75.h -- Backend for the HD-WF2: pushes the 128x32 RGB565 framebuffer of Display to the HUB75 panels.
// Panel setup copied from the ZeDMD build that is known to work on this board (pins, DMA settings).
#pragma once
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>

#include "display.h"

class BackendHub75 : public Backend {
 public:
  // rgbOrder 0..5: same six orders as ZeDMD's "RGB order" setting. It decides which board pin carries red, green and blue
  // (this panel is wired rotated, so the right value is not 0). Read once at startup.
  explicit BackendHub75(uint8_t rgbOrder = 0) : rgbOrder_(rgbOrder > 5 ? 0 : rgbOrder) {}
  bool begin() override;
  void present(const uint16_t *fb, uint8_t brightness8) override;
  void presentRGB888(const uint8_t *fb888, uint8_t brightness8) override;

 private:
  MatrixPanel_I2S_DMA *dma_ = nullptr;
  int lastBrightness_ = -1;
  uint8_t rgbOrder_;
};
