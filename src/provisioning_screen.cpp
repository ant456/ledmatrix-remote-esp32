#include "provisioning_screen.h"

#include <Arduino.h>

#include "display.h"
#include "net.h"
#include "qrcodegen/qrcodegen.h"

namespace provisioning_screen {
namespace {
constexpr uint32_t kSwitchIntervalMs = 4000;
bool showingQr = true;
uint32_t lastSwitchMs = 0;
bool drawnOnce = false;

// capped at version 3 (29x29) so it always fits the panel's 32px height with
// at least a sliver of quiet-zone margin; see qrcodegen.h for the macro.
constexpr int kMaxVersion = 3;
constexpr size_t kBufLen = qrcodegen_BUFFER_LEN_FOR_VERSION(kMaxVersion);

// Escapes the characters the WIFI: QR format treats specially inside a
// field (backslash, semicolon, comma, colon) -- see the "MECARD"-style
// WIFI: URI that Android/iOS camera apps recognize as "join this network".
String wifiQrEscape(const String &s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '\\' || c == ';' || c == ',' || c == ':') o += '\\';
    o += c;
  }
  return o;
}

// A WIFI: QR both joins the hotspot AND (via the captive-portal DNS catch-all
// in net.cpp) gets the phone's own OS to pop the setup page automatically
// once it's connected -- no separate "scan this other code" step needed.
String wifiQrPayload() {
  return "WIFI:T:WPA;S:" + wifiQrEscape(net::apSsid()) + ";P:" + wifiQrEscape(net::apPassword()) + ";;";
}

void drawQr(Display *disp) {
  uint8_t tempBuf[kBufLen];
  uint8_t qr[kBufLen];
  const String payload = wifiQrPayload();
  disp->clearScreen();
  if (!qrcodegen_encodeText(payload.c_str(), tempBuf, qr, qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN, kMaxVersion,
                            qrcodegen_Mask_AUTO, true)) {
    // Shouldn't happen (the payload is short), but fall back to text rather
    // than show a blank panel.
    disp->setTextColor(Display::color565(0, 200, 255));
    disp->setCursor(4, 12);
    disp->print(net::apSsid().c_str());
    disp->show();
    return;
  }
  const int size = qrcodegen_getSize(qr);
  const int ox = (disp->width() - size) / 2;
  const int oy = (disp->height() - size) / 2;
  const int margin = 1;  // as generous as the panel's height allows
  disp->fillRect(ox - margin, oy - margin, size + 2 * margin, size + 2 * margin, Display::color565(255, 255, 255));
  for (int y = 0; y < size; y++) {
    for (int x = 0; x < size; x++) {
      if (qrcodegen_getModule(qr, x, y)) disp->drawPixel(ox + x, oy + y, 0);  // dark module on the white quiet zone
    }
  }
  disp->show();
}

// Shown if the QR doesn't scan: what to type into a phone's Wi-Fi settings
// by hand (SSID + password -- the IP is only needed after joining, and the
// captive portal handles that step automatically once connected).
void drawText(Display *disp) {
  disp->clearScreen();
  disp->setTextColor(Display::color565(255, 200, 0));
  disp->setCursor(2, 8);
  disp->print(net::apSsid().c_str());
  disp->setTextColor(Display::color565(0, 200, 255));
  disp->setCursor(2, 20);
  disp->print(net::apPassword().c_str());
  disp->show();
}
}  // namespace

void tick(Display *disp, uint32_t now) {
  if (drawnOnce && now - lastSwitchMs < kSwitchIntervalMs) return;
  if (drawnOnce) showingQr = !showingQr;  // first call starts on the QR frame
  lastSwitchMs = now;
  drawnOnce = true;
  if (showingQr) drawQr(disp);
  else drawText(disp);
}
}  // namespace provisioning_screen
