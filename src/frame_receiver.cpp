#include "frame_receiver.h"

#include <Arduino.h>
#include <ESPAsyncWebServer.h>

#include <cstring>
#include <vector>

#include "dbg.h"
#include "display.h"

namespace frame_receiver {
namespace {
Display *g_display = nullptr;
AsyncWebSocket *g_ws = nullptr;
uint32_t g_lastFrameMs = 0;

// One full frame's worth of bytes, reassembled across WS callbacks (usually
// arrives in a single callback -- the PC side sends one frame per WS
// message -- but a message can be split across more than one call).
std::vector<uint8_t> g_buf;

void onEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data,
             size_t len) {
  switch (type) {
    case WS_EVT_CONNECT:
      dbg.printf("frame_receiver: client #%u connected from %s\n", client->id(),
                 client->remoteIP().toString().c_str());
      break;
    case WS_EVT_DISCONNECT:
      dbg.printf("frame_receiver: client #%u disconnected\n", client->id());
      break;
    case WS_EVT_DATA: {
      if (!g_display) break;
      AwsFrameInfo *info = (AwsFrameInfo *)arg;
      if (info->opcode != WS_BINARY) break;  // text frames aren't a valid frame payload; ignore
      const size_t expected = (size_t)g_display->width() * g_display->height() * sizeof(uint16_t);
      if (info->len != expected) {
        dbg.printf("frame_receiver: dropping %u-byte message (expected %u)\n", (unsigned)info->len,
                   (unsigned)expected);
        break;
      }
      if (info->index == 0) g_buf.resize(expected);
      if (info->index + len > g_buf.size()) break;  // malformed; drop
      memcpy(g_buf.data() + info->index, data, len);
      if (info->final && info->index + len == info->len) {
        g_display->writeFrame(reinterpret_cast<const uint16_t *>(g_buf.data()));
        g_display->show();
        g_lastFrameMs = millis();
      }
      break;
    }
    default:
      break;
  }
}
}  // namespace

void registerRoutes(AsyncWebServer *server, Display *display) {
  g_display = display;
  g_ws = new AsyncWebSocket("/frame");
  g_ws->onEvent(onEvent);
  server->addHandler(g_ws);
  dbg.println("frame_receiver: WebSocket route /frame registered");
}

uint32_t lastFrameMs() { return g_lastFrameMs; }
}  // namespace frame_receiver
