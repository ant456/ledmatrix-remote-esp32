// identity.h -- this device's persistent ID and pairing token (NVS-backed).
//
// Generated once on first boot, never regenerated after. The ID is shown
// during provisioning (QR/text) and used to pair with the PC-side Fleet
// Manager; the token authenticates this device to it (and, from M3 on, to
// the Cloudflare relay). Follows the same Preferences("dmd") pattern as the
// existing Wi-Fi-credential/OTA-key storage in net.cpp.
#pragma once
#include <Arduino.h>

namespace identity {
void begin();        // load, or generate-and-save if this is the first boot
String deviceId();    // 16 hex chars, stable for the life of the device
String token();       // 32 hex chars, the device's pairing/auth secret
}  // namespace identity
