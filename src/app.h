// app.h -- small shared state between main.cpp, the stream receiver and the web page.
#pragma once
#include <Arduino.h>

struct AppState {
  String mode = "boot";   // boot | waiting | streaming | test | update
  uint8_t level = 10;     // brightness level 0..15; default 10
  uint8_t rgbOrder = 0;   // colour order 0..5 (applied at startup); 0 = straight, right for this panel
  volatile uint32_t testUntil = 0;   // millis() until which the colour test runs (0 = off)
  volatile uint32_t restartAt = 0;   // millis() at which to restart (0 = none); set by the web handlers
};
extern AppState g_state;

// Set the panel brightness (level 0..15). save = remember it across reboots.
void applyBrightness(uint8_t level, bool save);
// Start the colour test (red, green, blue, white, 3 s each).
void startColorTest();
