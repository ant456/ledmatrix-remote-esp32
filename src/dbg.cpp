#include "dbg.h"

DbgPrint dbg;

// The last ~1.5 KB of log survive a crash/restart (RTC memory is not cleared by a software reset or a panic): the next boot prints them.
RTC_NOINIT_ATTR static char rtcRing[1536];
RTC_NOINIT_ATTR static uint32_t rtcCount;  // total bytes written
RTC_NOINIT_ATTR static uint32_t rtcMagic;
static const uint32_t kRtcMagic = 0xDB6C0DE2;
static String prevTail;

#include <esp_attr.h>
#include <esp_log.h>
#include <stdarg.h>

// Send ESP-IDF's own log lines (the USB host stack reports problems through them) into the same ring buffer.
static int idfVprintf(const char *fmt, va_list ap) {
  char buf[200];
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  if (n > 0) dbg.write((const uint8_t *)buf, n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1);
  return n;
}

// ESP32-Arduino routes ESP_LOGx / log_x through the ROM printf (ets_printf). Hook its output channel as well.
extern "C" void esp_rom_install_channel_putc(int channel, void (*putc)(char c));
static void romPutc(char c) { dbg.write((uint8_t)c); }

void DbgPrint::begin() {
  if (rtcMagic == kRtcMagic) {  // a previous run left its tail: keep it for display
    const uint32_t n = rtcCount < sizeof(rtcRing) ? rtcCount : sizeof(rtcRing);
    const uint32_t start = rtcCount < sizeof(rtcRing) ? 0 : rtcCount % sizeof(rtcRing);
    for (uint32_t i = 0; i < n; i++) prevTail += rtcRing[(start + i) % sizeof(rtcRing)];
  }
  rtcMagic = kRtcMagic;
  rtcCount = 0;
  Serial.begin(115200);
  esp_rom_install_channel_putc(1, romPutc);
  esp_log_set_vprintf(idfVprintf);
  esp_log_level_set("*", ESP_LOG_INFO);
  esp_log_level_set("USB HOST", ESP_LOG_VERBOSE);
  esp_log_level_set("HUB", ESP_LOG_VERBOSE);
  esp_log_level_set("hcd_dwc", ESP_LOG_VERBOSE);
  esp_log_level_set("MSC", ESP_LOG_VERBOSE);
}

size_t DbgPrint::write(uint8_t c) { return write(&c, 1); }

size_t DbgPrint::write(const uint8_t *buf, size_t n) {
  Serial.write(buf, n);
  portENTER_CRITICAL(&mux_);
  for (size_t i = 0; i < n; i++) {
    rtcRing[rtcCount++ % sizeof(rtcRing)] = (char)buf[i];
    ring_[head_++] = (char)buf[i];
    if (head_ >= kSize) {
      head_ = 0;
      wrapped_ = true;
    }
  }
  portEXIT_CRITICAL(&mux_);
  return n;
}

String DbgPrint::dump() {
  String out;
  if (prevTail.length()) {
    out += "----- end of the previous run (before the last restart) -----\n";
    out += prevTail;
    out += "\n----- this run -----\n";
  }
  out.reserve(kSize);
  portENTER_CRITICAL(&mux_);
  if (wrapped_) {
    for (size_t i = head_; i < kSize; i++) out += ring_[i];
  }
  for (size_t i = 0; i < head_; i++) out += ring_[i];
  portEXIT_CRITICAL(&mux_);
  return out;
}
