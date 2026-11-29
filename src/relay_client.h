// relay_client.h -- outbound WSS client to the Cloudflare relay (M3), the
// internet-reachable counterpart to frame_receiver.cpp's LAN-only WebSocket
// server. Dials out to relay-worker/ at wss://<host>/ws/<device_id>?role=
// device&token=<token> so it works from behind the recipient's NAT with no
// port forwarding; the Windows PC makes the matching role=pc connection.
#pragma once
#include <cstdint>

class Display;

namespace relay_client {
// host: relay hostname (no scheme), e.g. "ledmatrix-relay.<account>.workers.dev".
// Safe to call with host == "" -- the client then just never connects (relay
// use is opt-in per device until M5's pairing flow sets this).
void begin(Display *display, const char *host, const char *deviceId, const char *token);
void loop();  // call every main-loop iteration once begin() has been called

bool connected();
uint32_t lastFrameMs();  // millis() of the last frame actually applied (0 = none yet)
}  // namespace relay_client
