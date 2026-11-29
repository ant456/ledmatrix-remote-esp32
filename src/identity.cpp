#include "identity.h"

#include <Preferences.h>
#include <esp_system.h>

namespace identity {
namespace {
String g_id, g_token;

String randomHex(size_t bytes) {
  String s;
  s.reserve(bytes * 2);
  for (size_t i = 0; i < bytes; i++) {
    uint8_t b = (uint8_t)(esp_random() & 0xFF);
    static const char *hex = "0123456789abcdef";
    s += hex[b >> 4];
    s += hex[b & 0xF];
  }
  return s;
}
}  // namespace

void begin() {
  Preferences p;
  p.begin("dmd", false);
  g_id = p.getString("devid", "");
  g_token = p.getString("devtok", "");
  if (g_id.length() == 0 || g_token.length() == 0) {
    g_id = randomHex(8);     // 16 hex chars
    g_token = randomHex(16); // 32 hex chars
    p.putString("devid", g_id);
    p.putString("devtok", g_token);
  }
  p.end();
}

String deviceId() { return g_id; }
String token() { return g_token; }
}  // namespace identity
