// LEDMatrix Remote -- ESP32 (Huidu HD-WF2) dumb display receiver.
//
// Forked from dmd-s3 (the RecalBoxDMD-style marquee firmware); everything
// specific to that project (GIF playlist, Recalbox protocol, widgets, USB
// storage, the ZeDMD UDP stream) has been removed. What's kept: Wi-Fi/NVS
// bootstrap and OTA (net.cpp), the HUB75 driver (backend_hub75.*, display.*).
// New: frame_receiver.cpp, a WebSocket endpoint that receives whole rendered
// frames from the Windows LEDMatrix Remote backend (src/remote_matrix.py).
#include <Arduino.h>
#include <esp_system.h>
#include <Preferences.h>
#include <ESPAsyncWebServer.h>

#include "app.h"
#include "backend_hub75.h"
#include "dbg.h"
#include "display.h"
#include "frame_receiver.h"
#include "identity.h"
#include "net.h"
#include "provisioning_screen.h"
#include "relay_client.h"

// Brightness table copied from ZeDMD (levels 0..15).
static const uint8_t kLumval[16] = {0, 50, 66, 82, 98, 114, 130, 146, 162, 178, 194, 210, 226, 242, 250, 254};

AppState g_state;
static Display *disp = nullptr;

void applyBrightness(uint8_t level, bool save) {
  if (level > 15) level = 15;
  g_state.level = level;
  if (disp) {
    disp->setBrightness8(kLumval[level]);
    disp->show();
  }
  if (save) {
    Preferences p;
    p.begin("dmd", false);
    p.putUChar("level", level);
    p.end();
  }
}

void startColorTest() { g_state.testUntil = millis() + 12000; }

// Colour test: full-screen red, green, blue, white for 3 s each.
static void runColorTest(uint32_t now) {
  const uint32_t startedAt = g_state.testUntil - 12000;
  const int step = (int)((now - startedAt) / 3000);
  static int lastStep = -1;
  if (step == lastStep) return;
  lastStep = step;
  const uint16_t cols[4] = {Display::color565(255, 0, 0), Display::color565(0, 255, 0), Display::color565(0, 0, 255),
                            Display::color565(255, 255, 255)};
  disp->fillScreen(cols[step > 3 ? 3 : step]);
  disp->show();
  if (step == 0) lastStep = 0;
}

static void drawWaitingScreen() {
  disp->clearScreen();
  disp->setTextColor(Display::color565(255, 200, 0));
  disp->setCursor(10, 8);
  disp->print("LEDMatrix");
  disp->setTextColor(Display::color565(0, 200, 255));
  disp->setCursor(16, 20);
  disp->print("waiting...");
  disp->show();
}

void setup() {
  dbg.begin();
  delay(500);
  dbg.println("\n=== LEDMatrix Remote (ESP32 receiver) ===");
  {
    static const char *const names[] = {"unknown", "power-on", "external", "software", "PANIC", "interrupt watchdog",
                                        "task watchdog", "other watchdog", "deep sleep", "brownout", "sdio"};
    const int rr = (int)esp_reset_reason();
    dbg.printf("last reset: %s\n", rr >= 0 && rr < 11 ? names[rr] : "?");
    dbg.printf("build %s %s\n", __DATE__, __TIME__);
  }

  Preferences p;
  p.begin("dmd", true);
  g_state.level = p.getUChar("level", 10);
  g_state.rgbOrder = p.getUChar("rgb", 0);
  p.end();
  if (g_state.level > 15) g_state.level = 10;
  if (g_state.rgbOrder > 5) g_state.rgbOrder = 0;
  dbg.printf("settings: brightness level %u, color order %u\n", g_state.level, g_state.rgbOrder);

  disp = new Display(new BackendHub75(g_state.rgbOrder));
  if (!disp->begin()) {
    dbg.println("display init FAILED");
    return;
  }
  disp->setBrightness8(kLumval[g_state.level]);
  drawWaitingScreen();

  identity::begin();
  dbg.printf("device id %s\n", identity::deviceId().c_str());
  net::setRouteHook([](AsyncWebServer *s) { frame_receiver::registerRoutes(s, disp); });
  net::begin();
  relay_client::begin(disp, net::relayHost().c_str(), identity::deviceId().c_str(), identity::token().c_str());

  g_state.mode = "waiting";
  dbg.printf("ready, heap free %u\n", (unsigned)ESP.getFreeHeap());
}

void loop() {
  if (!disp) {
    delay(1000);
    return;
  }
  const uint32_t now = millis();
  net::loop(now);
  relay_client::loop();
  if (g_state.restartAt && (int32_t)(now - g_state.restartAt) >= 0) {
    dbg.println("restarting");
    delay(100);
    ESP.restart();
  }

  // a firmware update is being written: stop touching the screen
  if (g_state.mode == "update") {
    delay(20);
    return;
  }

  // Not paired yet: the panel shows the QR/text setup screen instead of
  // waiting for frames that will never arrive until someone pairs it.
  static bool wasProvisioning = false;
  const bool provisioning = net::state() == net::ProvState::Provisioning;
  if (provisioning) {
    wasProvisioning = true;
    g_state.mode = "provisioning";
    provisioning_screen::tick(disp, now);
    delay(10);
    return;
  } else if (wasProvisioning) {
    wasProvisioning = false;
    g_state.mode = "waiting";
    drawWaitingScreen();
  }

  // colour test owns the screen while it runs
  if ((int32_t)(g_state.testUntil - now) > 0) {
    if (g_state.mode != "test") g_state.mode = "test";
    runColorTest(now);
    delay(20);
    return;
  } else if (g_state.mode == "test") {
    g_state.mode = (frame_receiver::lastFrameMs() || relay_client::lastFrameMs()) ? "streaming" : "waiting";
    if (g_state.mode == "waiting") drawWaitingScreen();
  }

  // Frames arrive asynchronously (AsyncWebSocket callback writes straight into
  // the framebuffer); this loop only tracks mode. The PC side legitimately
  // skips resending a frame that hasn't changed (DisplayManager's dirty-frame
  // check), which can mean no new frame for many seconds even while content
  // is correctly showing -- so once the first real frame has ever arrived,
  // the panel just keeps showing the framebuffer as-is and never reverts to
  // the waiting splash on its own. (M3's relay work is the right place to
  // add a real "the PC went away" signal, distinct from "it had nothing new
  // to send".)
  static uint32_t lastReport = 0;
  const uint32_t lanFrame = frame_receiver::lastFrameMs();
  const uint32_t relayFrame = relay_client::lastFrameMs();
  const uint32_t lastFrame = lanFrame > relayFrame ? lanFrame : relayFrame;
  if (lastFrame != 0 && g_state.mode != "streaming" && g_state.mode != "test") {
    g_state.mode = "streaming";
  }

  if (now - lastReport > 5000) {
    lastReport = now;
    dbg.printf("[%s] heap free %u, ip %s\n", g_state.mode.c_str(), (unsigned)ESP.getFreeHeap(), net::ip().c_str());
  }
  delay(5);
}
