#include "relay_client.h"

#include <ArduinoJson.h>
#include <Arduino.h>
#include <Preferences.h>
#include <Update.h>
#include <WebSocketsClient.h>
#include <mbedtls/base64.h>

#include <vector>

#include "app.h"
#include "dbg.h"
#include "display.h"
#include "net.h"

namespace relay_client {
namespace {
WebSocketsClient ws;
Display *g_display = nullptr;
uint32_t g_lastFrameMs = 0;
bool g_started = false;

// Reassembly buffer for a frame split across WStype_FRAGMENT_BIN_START /
// _FRAGMENT / _FRAGMENT_FIN events. The RGB888 frame format (128*32*3 =
// 12288 bytes) crosses whatever size Cloudflare's WebSocket forwarding
// fragments at on the way to this client -- the old RGB565 format
// (8192 bytes) apparently didn't, which is why this was invisible until
// now. frame_receiver.cpp's AsyncWebSocket already has to do the same
// reassembly for the LAN path (via info->index/info->final); this mirrors
// that for the relay path.
std::vector<uint8_t> g_frameBuf;

// OTA-over-the-relay state (see also net.cpp's HTTP OTA handler, which this
// mirrors: same Update library, same dual-partition safety net -- a failed
// push here leaves the device running its current firmware, nothing worse).
bool g_otaRunning = false;
size_t g_otaReceived = 0;
size_t g_otaExpected = 0;

void sendAck(const char *ackType, bool ok, const char *message, size_t detail = 0) {
  JsonDocument doc;
  doc["type"] = ackType;
  doc["ok"] = ok;
  doc["message"] = message;
  if (detail) doc["detail"] = detail;
  String out;
  serializeJson(doc, out);
  ws.sendTXT(out);
}

void sendStatus(bool ok, const char *message, size_t written = 0) { sendAck("ota_ack", ok, message, written); }

void otaAbort(const char *why) {
  if (Update.isRunning()) Update.abort();
  g_otaRunning = false;
  sendStatus(false, why);
  dbg.printf("relay_client: OTA aborted: %s\n", why);
}

void handleOtaStart(JsonDocument &doc) {
  if (Update.isRunning()) Update.abort();
  g_otaExpected = doc["size"] | 0;
  g_otaReceived = 0;
  if (g_otaExpected == 0) {
    sendStatus(false, "ota_start missing size");
    return;
  }
  if (!Update.begin(g_otaExpected, U_FLASH)) {
    g_otaRunning = false;
    sendStatus(false, Update.errorString());
    return;
  }
  g_otaRunning = true;
  dbg.printf("relay_client: OTA starting, %u bytes expected\n", (unsigned)g_otaExpected);
  sendStatus(true, "started");
}

void handleOtaChunk(JsonDocument &doc) {
  if (!g_otaRunning) {
    sendStatus(false, "ota_chunk with no ota_start");
    return;
  }
  const char *b64 = doc["data"];
  if (!b64) {
    otaAbort("ota_chunk missing data");
    return;
  }
  const size_t b64Len = strlen(b64);
  size_t decodedLen = 0;
  // First call with a null output buffer just reports the required size.
  mbedtls_base64_decode(nullptr, 0, &decodedLen, (const unsigned char *)b64, b64Len);
  std::vector<uint8_t> decoded(decodedLen);
  size_t actualLen = 0;
  if (mbedtls_base64_decode(decoded.data(), decoded.size(), &actualLen, (const unsigned char *)b64, b64Len) != 0) {
    otaAbort("bad base64 in ota_chunk");
    return;
  }
  if (Update.write(decoded.data(), actualLen) != actualLen) {
    otaAbort(Update.errorString());
    return;
  }
  g_otaReceived += actualLen;
  sendStatus(true, "chunk ok", g_otaReceived);
}

void handleOtaEnd() {
  if (!g_otaRunning) {
    sendStatus(false, "ota_end with no ota_start");
    return;
  }
  g_otaRunning = false;
  if (!Update.end(true)) {
    sendStatus(false, Update.errorString());
    return;
  }
  dbg.println("relay_client: OTA complete, restarting");
  sendStatus(true, "done, restarting");
  delay(300);  // let the ack actually get sent before the reboot tears down the connection
  ESP.restart();
}

void handleControlMessage(const uint8_t *payload, size_t length) {
  JsonDocument doc;
  if (deserializeJson(doc, (const char *)payload, length) != DeserializationError::Ok) {
    dbg.println("relay_client: malformed control message, ignoring");
    return;
  }
  const char *type = doc["type"] | "";
  if (strcmp(type, "get_status") == 0) {
    JsonDocument out;
    out["type"] = "status_ack";
    out["ok"] = true;
    out["level"] = g_state.level;
    out["mode"] = g_state.mode;
    out["heap"] = ESP.getFreeHeap();
    out["ip"] = net::ip();
    String s;
    serializeJson(out, s);
    ws.sendTXT(s);
  } else if (strcmp(type, "set_brightness") == 0) {
    const int level = doc["level"] | -1;
    if (level < 0 || level > 15) {
      sendAck("brightness_ack", false, "level must be 0-15");
      return;
    }
    applyBrightness((uint8_t)level, true);
    sendAck("brightness_ack", true, "brightness set", (size_t)level);
  } else if (strcmp(type, "factory_reset") == 0) {
    dbg.println("relay_client: factory reset requested via relay");
    sendAck("factory_reset_ack", true, "wiping prefs and restarting");
    delay(300);  // let the ack get sent before tearing down
    Preferences p;
    p.begin("dmd", false);
    p.clear();
    p.end();
    ESP.restart();
  } else if (strcmp(type, "ota_start") == 0) {
    handleOtaStart(doc);
  } else if (strcmp(type, "ota_chunk") == 0) {
    handleOtaChunk(doc);
  } else if (strcmp(type, "ota_end") == 0) {
    handleOtaEnd();
  } else {
    dbg.printf("relay_client: unknown control message type '%s'\n", type);
  }
}

void applyFrame(const uint8_t *data, size_t length) {
  if (!g_display) return;
  const size_t expected = (size_t)g_display->width() * g_display->height() * 3;  // RGB888
  if (length != expected) {
    dbg.printf("relay_client: dropping %u-byte frame (expected %u)\n", (unsigned)length, (unsigned)expected);
    return;
  }
  g_display->showRGB888(data);
  g_lastFrameMs = millis();
}

void onEvent(WStype_t type, uint8_t *payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      dbg.println("relay_client: connected to relay");
      break;
    case WStype_DISCONNECTED:
      dbg.println("relay_client: disconnected from relay");
      if (g_otaRunning) otaAbort("relay disconnected mid-update");
      break;
    case WStype_TEXT:
      handleControlMessage(payload, length);
      break;
    case WStype_BIN: {
      // Arrived as a single frame (fin=1 on the first/only fragment) -- no
      // reassembly needed.
      applyFrame(payload, length);
      break;
    }
    case WStype_FRAGMENT_BIN_START:
      g_frameBuf.assign(payload, payload + length);
      break;
    case WStype_FRAGMENT:
      g_frameBuf.insert(g_frameBuf.end(), payload, payload + length);
      break;
    case WStype_FRAGMENT_FIN:
      g_frameBuf.insert(g_frameBuf.end(), payload, payload + length);
      applyFrame(g_frameBuf.data(), g_frameBuf.size());
      g_frameBuf.clear();
      break;
    default:
      break;
  }
}
}  // namespace

void begin(Display *display, const char *host, const char *deviceId, const char *token) {
  g_display = display;
  if (!host || !host[0]) {
    dbg.println("relay_client: no relay host configured, staying LAN-only");
    return;
  }
  const String path = String("/ws/") + deviceId + "?role=device&token=" + token;
  // No fingerprint/CA given: the library falls back to WiFiClientSecure's
  // setInsecure() (TLS encryption without certificate validation). Fine for
  // a first pass -- the per-device token is still required to join this
  // device's relay session -- but worth hardening later (pin Cloudflare's
  // CA bundle) since it doesn't protect against an active MITM.
  ws.beginSSL(host, 443, path.c_str());
  ws.onEvent(onEvent);
  ws.setReconnectInterval(3000);
  ws.enableHeartbeat(15000, 3000, 2);
  g_started = true;
  dbg.printf("relay_client: connecting to wss://%s%s\n", host, path.c_str());
}

void loop() {
  if (g_started) ws.loop();
}

bool connected() { return g_started && ws.isConnected(); }
uint32_t lastFrameMs() { return g_lastFrameMs; }
}  // namespace relay_client
