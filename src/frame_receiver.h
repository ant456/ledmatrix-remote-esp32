// frame_receiver.h -- WebSocket /frame endpoint: receives whole RGB565 frames
// from the Windows LEDMatrix Remote backend (src/remote_matrix.py on the PC)
// and writes them straight into the Display framebuffer. Replaces the old
// dmdstream.cpp (ZeDMD UDP protocol), which this project doesn't use.
#pragma once
#include <cstdint>

class AsyncWebServer;
class Display;

namespace frame_receiver {
// Call once, via net::setRouteHook(), before net::begin().
void registerRoutes(AsyncWebServer *server, Display *display);

// millis() of the last frame actually applied to the framebuffer (0 = none yet).
uint32_t lastFrameMs();
}  // namespace frame_receiver
