// dbg.h -- log output. USB host mode (for the memory stick) takes over the USB port, so logs can no longer go out over USB.
// Everything printed here goes to the UART (unused pins) AND into a ring buffer served at /api/log.
#pragma once
#include <Arduino.h>

class DbgPrint : public Print {
 public:
  void begin();
  size_t write(uint8_t c) override;
  size_t write(const uint8_t *buf, size_t n) override;
  String dump();  // current ring contents, oldest first

 private:
  static constexpr size_t kSize = 4096;
  char ring_[kSize];
  size_t head_ = 0;
  bool wrapped_ = false;
  portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
};
extern DbgPrint dbg;
