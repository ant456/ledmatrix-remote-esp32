// net.h -- WiFi (station, with a captive-portal setup hotspot fallback), mDNS and the settings web page.
#pragma once
#include <Arduino.h>

class AsyncWebServer;

namespace net {
enum class ProvState { Booting, Provisioning, Connecting, Running };

void setRouteHook(void (*fn)(AsyncWebServer *));  // called once the web server exists, before it starts: register extra routes

void begin();            // start WiFi and the web server (non-blocking)
void loop(uint32_t now); // connection watchdog: falls back to the hotspot when the network can't be joined
bool connected();
bool apMode();
String ip();
ProvState state();
String apSsid();     // the setup hotspot's SSID (only meaningful once startAp() has run)
String apPassword(); // the setup hotspot's password
String setupUrl();   // "http://<ap-ip>/" -- what the provisioning QR/text points at
String relayHost();  // saved Cloudflare relay hostname, "" if not configured (see /api/relay)
}  // namespace net
