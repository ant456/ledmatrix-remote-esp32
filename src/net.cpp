#include "net.h"

#include <stdio.h>
#include <sys/stat.h>

#include <algorithm>
#include <vector>

#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>

#include "app.h"
#include "dbg.h"
#include "identity.h"

namespace {
AsyncWebServer *server = nullptr;
DNSServer dnsServer;
void (*routeHook)(AsyncWebServer *) = nullptr;
Preferences prefs;
String savedSsid, savedPass;
bool ap = false;
bool dnsUp = false;
uint32_t connectStart = 0;
bool started = false;
bool mdnsUp = false;
String apName;
net::ProvState provState = net::ProvState::Booting;
bool g_relayRegistered = false;
uint32_t g_relayRegisterAttempt = 0;
void registerWithRelay();  // forward declaration

constexpr const char *kApPassword = "dmds3setup";
constexpr const char *kFwVersion = "0.5.3";
constexpr const char *kDefaultOtaKey = "dmds3ota";  // change it with POST /api/otakey?old=..&new=.. (see the page)
// Default Cloudflare relay baked into the firmware so a freshly-flashed or
// factory-reset gift device dials the relay and self-registers with no manual
// POST /api/relay step. Overridable at runtime via POST /api/relay (saved to
// NVS as "relayhost"); this constant is only used when none is saved.
constexpr const char *kDefaultRelayHost = "ledmatrix-relay.narberthfire.workers.dev";

String macTag() {
  const uint64_t mac = ESP.getEfuseMac();  // valid before WiFi starts (WiFi.macAddress() is zero until then)
  char b[8];
  snprintf(b, sizeof(b), "%02X%02X", (unsigned)((mac >> 32) & 0xFF), (unsigned)((mac >> 40) & 0xFF));
  return String(b);
}

String otaKey() {
  Preferences p;
  p.begin("dmd", true);
  String k = p.getString("otakey", kDefaultOtaKey);
  p.end();
  return k;
}

uint32_t lastOtaMs = 0;   // when the last upload chunk arrived
bool otaAllowed = false;  // set when an upload starts with the right key
bool otaFailed = false;

String jsonEscape(const String &s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') {
      o += '\\';
      o += c;
    } else if ((uint8_t)c >= 32) {
      o += c;
    }
  }
  return o;
}

const char kIndexHtml[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>LEDMatrix Remote</title>
<style>
:root{--bg:#10141a;--panel:#181d25;--fg:#e8ebf0;--muted:#97a1b0;--line:#2a313c;--acc:#6fa3ff}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 system-ui,sans-serif;padding:16px}
main{max-width:640px;margin:0 auto;display:flex;flex-direction:column;gap:14px}
h1{font-size:22px;margin:0}h2{font-size:14px;letter-spacing:.06em;text-transform:uppercase;color:var(--acc);margin:0 0 8px}
section{background:var(--panel);border:1px solid var(--line);border-radius:8px;padding:14px}
.row{display:flex;justify-content:space-between;gap:12px;padding:4px 0;border-top:1px solid var(--line)}
.row:first-of-type{border-top:0}.k{color:var(--muted)}
label{display:block;margin:8px 0 4px;color:var(--muted)}
input[type=text],input[type=password]{width:100%;padding:9px;border-radius:6px;border:1px solid var(--line);background:var(--bg);color:var(--fg);font-size:15px}
input[type=range]{width:100%}
button{margin-top:10px;padding:9px 14px;border-radius:6px;border:0;background:var(--acc);color:#06101f;font-weight:600;font-size:15px}
small{color:var(--muted)}
</style></head><body><main>
<h1>LEDMatrix Remote <small id="ver"></small></h1>
<section><h2>Status</h2><div id="st"></div></section>
<section><h2>Brightness</h2>
<input id="br" type="range" min="1" max="15" value="12" oninput="bv.textContent=this.value">
<div class="row"><span class="k">Level (1-15)</span><b id="bv">12</b></div>
<button onclick="setBr()">Apply and save</button></section>
<section><h2>Colors</h2>
<button onclick="colorTest()">Color test: red, green, blue, white (3 s each)</button>
<label for="ro">Color order (0-5)</label>
<select id="ro"><option>0</option><option>1</option><option>2</option><option>3</option><option>4</option><option>5</option></select>
<button onclick="setRo()">Save order and restart</button>
<p><small>Run the test and watch the panel. If the colors come out in the wrong order, pick another order and save. The board restarts to apply it.</small></p></section>
<section><h2>Update</h2>
<label for="uk">Update key</label><input id="uk" type="password" autocomplete="off" placeholder="default: dmds3ota">
<label for="uf">Firmware file (firmware.bin)</label><input id="uf" type="file" accept=".bin">
<button onclick="upd('')">Update program</button>
<label for="ug">Storage image (littlefs.bin)</label><input id="ug" type="file" accept=".bin">
<button onclick="upd('fs')">Update storage</button>
<progress id="up" value="0" max="100" style="width:100%;margin-top:10px"></progress>
<p><small>The board restarts when the update finishes.</small></p></section>
<section><h2>WiFi</h2>
<label for="sl">Network (2.4 GHz)</label>
<select id="sl" onchange="if(this.value!=='__manual__'){$('ss').value=this.value;$('ss').style.display='none'}else{$('ss').value='';$('ss').style.display='block';$('ss').focus()}"><option value="">Scanning...</option></select>
<input id="ss" type="text" placeholder="Network name" autocomplete="off" style="display:none;margin-top:8px">
<button onclick="scanWifi()" type="button">Rescan</button>
<label for="pw">Password</label><input id="pw" type="password" autocomplete="off">
<button onclick="saveWifi()">Save and restart</button>
<p><small>The board restarts and joins this network. If it can't, it starts its own hotspot again.</small></p></section>
<section><h2>Factory Reset</h2>
<p><small>Erases all saved settings (WiFi, brightness, relay host, OTA key). The board will restart into setup-hotspot mode. Use this before giving the display to someone or if you need to re-pair it.</small></p>
<button onclick="factoryReset()" style="background:#e06060;color:#fff">Factory reset &amp; restart</button></section>
<p id="msg"></p>
</main><script>
const $=id=>document.getElementById(id);
async function load(){try{const s=await (await fetch('/api/status')).json();
$('ver').textContent='v'+s.version;
const rows=[['Mode',s.mode],['IP',s.ip],['Network',s.ssid||'(hotspot)'],['Signal',s.rssi+' dBm'],['Free memory',Math.round(s.heap/1024)+' KB'],['Uptime',Math.round(s.uptime/60)+' min']];
$('st').innerHTML=rows.map(r=>'<div class="row"><span class="k">'+r[0]+'</span><span>'+r[1]+'</span></div>').join('');
$('br').value=s.level;$('bv').textContent=s.level;
if(document.activeElement!==$('ro'))$('ro').value=s.rgb;}catch(e){}}
function upd(t){const f=$(t==='fs'?'ug':'uf').files[0];if(!f){$('msg').textContent='Choose a file first.';return}
const x=new XMLHttpRequest();x.open('POST','/api/update?key='+encodeURIComponent($('uk').value||'dmds3ota')+(t?'&target='+t:''));
x.upload.onprogress=e=>{if(e.lengthComputable)$('up').value=e.loaded*100/e.total};
x.onload=()=>{$('msg').textContent=x.status==200?'Update done. Restarting...':'Update failed: '+x.responseText};
x.onerror=()=>{$('msg').textContent='Upload error (the board may be restarting).'};
const d=new FormData();d.append('file',f);x.send(d);$('msg').textContent='Uploading...'}
async function colorTest(){$('msg').textContent=(await post('/api/test',{}))?'Color test running: red, green, blue, white.':'Failed.'}
async function setRo(){$('msg').textContent=(await post('/api/rgb',{order:$('ro').value}))?'Saved. Restarting...':'Failed.'}
async function post(u,d){const r=await fetch(u,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams(d)});return r.ok}
async function setBr(){$('msg').textContent=(await post('/api/brightness',{level:$('br').value}))?'Brightness saved.':'Failed.'}
async function saveWifi(){const ssid=$('ss').style.display!=='none'?$('ss').value:$('sl').value;
if(!ssid){$('msg').textContent='Pick or enter a network name.';return}
$('msg').textContent=(await post('/api/wifi',{ssid:ssid,password:$('pw').value}))?'Saved. Restarting...':'Failed.'}
async function scanWifi(){
$('sl').innerHTML='<option value="">Scanning...</option>';
for(let i=0;i<15;i++){
  const r=await (await fetch('/api/scan')).json();
  if(r.status==='done'){
    const opts=r.networks.map(n=>'<option value="'+n.ssid.replace(/"/g,'&quot;')+'">'+n.ssid+' ('+n.rssi+' dBm)'+(n.secure?'':' — open')+'</option>');
    opts.push('<option value="__manual__">Type network name manually…</option>');
    $('sl').innerHTML=opts.join('')||'<option value="__manual__">No networks found — type manually</option>';
    return;
  }
  await new Promise(r=>setTimeout(r,500));
}
$('sl').innerHTML='<option value="__manual__">Scan timed out — type manually</option>';
}
async function factoryReset(){if(!confirm("Factory reset this device? All saved settings will be erased and it will restart in hotspot mode."))return;$("msg").textContent=(await post("/api/factory_reset",{}))?'Resetting...':'Failed.';}
load();scanWifi();setInterval(load,3000);
</script></body></html>)HTML";

void startAp() {
  ap = true;
  provState = net::ProvState::Provisioning;
  WiFi.mode(WIFI_AP_STA);
  apName = "LEDMatrix-" + macTag();
  WiFi.softAP(apName.c_str(), kApPassword);
  dbg.printf("net: hotspot '%s' (password %s) at %s\n", apName.c_str(), kApPassword,
                WiFi.softAPIP().toString().c_str());
  // Captive portal: answer every DNS query with our own AP IP, so a phone
  // that just joined the hotspot gets its "sign in to network" popup
  // instead of needing to be told an address to type in.
  if (dnsServer.start(53, "*", WiFi.softAPIP())) dnsUp = true;
}

void startMdns() {
  if (mdnsUp) return;
  if (MDNS.begin("dmd-s3")) {
    MDNS.addService("http", "tcp", 80);
    mdnsUp = true;
    dbg.println("net: mDNS dmd-s3.local");
  }
}

void setupRoutes() {
  server = new AsyncWebServer(80);

  server->on("/tools", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(200, "text/html", kIndexHtml); });  // the board's own tools page (colour order, WiFi updater)

  server->on("/api/status", HTTP_GET, [](AsyncWebServerRequest *r) {
    String j = "{";
    j += "\"version\":\"" + String(kFwVersion) + "\",";
    j += "\"mode\":\"" + g_state.mode + "\",";
    j += "\"ip\":\"" + net::ip() + "\",";
    j += "\"ssid\":\"" + jsonEscape(WiFi.SSID()) + "\",";
    j += "\"rssi\":" + String(WiFi.RSSI()) + ",";
    j += "\"heap\":" + String(ESP.getFreeHeap()) + ",";
    j += "\"uptime\":" + String(millis() / 1000) + ",";
    j += "\"level\":" + String(g_state.level) + ",";
    j += "\"rgb\":" + String(g_state.rgbOrder);
    j += "}";
    r->send(200, "application/json", j);
  });

  server->on("/api/log", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(200, "text/plain", dbg.dump()); });

  // --- Wi-Fi network scan for the setup page's picker: GET repeatedly until status != "scanning" ---
  server->on("/api/scan", HTTP_GET, [](AsyncWebServerRequest *r) {
    const int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) {
      r->send(200, "application/json", "{\"status\":\"scanning\"}");
      return;
    }
    if (n == WIFI_SCAN_FAILED || n < 0) {
      WiFi.scanNetworks(true /* async */, false, false, 300, 0);
      r->send(200, "application/json", "{\"status\":\"scanning\"}");
      return;
    }
    // Scan finished: build the list, then free it and arm the next one so a
    // later poll re-scans instead of replaying stale results forever.
    String j = "{\"status\":\"done\",\"networks\":[";
    // Strongest first, and de-duplicated by SSID (the same network's multiple
    // APs/channels show up as separate scan entries otherwise).
    std::vector<int> order(n);
    for (int i = 0; i < n; i++) order[i] = i;
    std::sort(order.begin(), order.end(), [](int a, int b) { return WiFi.RSSI(a) > WiFi.RSSI(b); });
    std::vector<String> seen;
    bool first = true;
    for (int idx : order) {
      const String ssid = WiFi.SSID(idx);
      if (ssid.length() == 0 || std::find(seen.begin(), seen.end(), ssid) != seen.end()) continue;
      seen.push_back(ssid);
      if (!first) j += ",";
      first = false;
      j += "{\"ssid\":\"" + jsonEscape(ssid) + "\",\"rssi\":" + String(WiFi.RSSI(idx)) +
           ",\"secure\":" + (WiFi.encryptionType(idx) == WIFI_AUTH_OPEN ? "false" : "true") + "}";
    }
    j += "]}";
    WiFi.scanDelete();
    r->send(200, "application/json", j);
  });

  // --- this device's pairing identity (see identity.h) ---
  server->on("/api/identity", HTTP_GET, [](AsyncWebServerRequest *r) {
    String j = "{\"device_id\":\"" + identity::deviceId() + "\",\"token\":\"" + identity::token() + "\"}";
    r->send(200, "application/json", j);
  });

  server->on("/api/brightness", HTTP_POST, [](AsyncWebServerRequest *r) {
    if (!r->hasParam("level", true)) {
      r->send(400, "text/plain", "level missing");
      return;
    }
    int lv = r->getParam("level", true)->value().toInt();
    if (lv < 1) lv = 1;
    if (lv > 15) lv = 15;
    applyBrightness((uint8_t)lv, true);
    r->send(200, "text/plain", "ok");
  });

  server->on("/api/test", HTTP_POST, [](AsyncWebServerRequest *r) {
    startColorTest();
    r->send(200, "text/plain", "ok");
  });

  server->on("/api/rgb", HTTP_POST, [](AsyncWebServerRequest *r) {
    if (!r->hasParam("order", true)) {
      r->send(400, "text/plain", "order missing");
      return;
    }
    int o = r->getParam("order", true)->value().toInt();
    if (o < 0 || o > 5) {
      r->send(400, "text/plain", "order 0-5");
      return;
    }
    prefs.begin("dmd", false);
    prefs.putUChar("rgb", (uint8_t)o);
    prefs.end();
    r->send(200, "text/plain", "ok");
    dbg.printf("net: color order %d saved, restarting\n", o);
    g_state.restartAt = millis() + 600;
  });

  // --- Cloudflare relay hostname (M3): applied live, no restart needed ---
  server->on("/api/relay", HTTP_POST, [](AsyncWebServerRequest *r) {
    const String host = r->hasParam("host", true) ? r->getParam("host", true)->value() : "";
    prefs.begin("dmd", false);
    prefs.putString("relayhost", host);
    prefs.putBool("relayreg", false);  // force re-registration with new host
    prefs.end();
    g_relayRegistered = false;  // reset runtime flag too
    r->send(200, "text/plain", "ok, restarting to apply it");
    g_state.restartAt = millis() + 600;
  });

  server->on("/api/wifi", HTTP_POST, [](AsyncWebServerRequest *r) {
    if (!r->hasParam("ssid", true)) {
      r->send(400, "text/plain", "ssid missing");
      return;
    }
    String s = r->getParam("ssid", true)->value();
    String p = r->hasParam("password", true) ? r->getParam("password", true)->value() : "";
    prefs.begin("dmd", false);
    prefs.putString("ssid", s);
    prefs.putString("pass", p);
    prefs.end();
    r->send(200, "text/plain", "ok");
    dbg.println("net: WiFi saved, restarting");
    g_state.restartAt = millis() + 600;
  });

  // --- WiFi update: POST /api/update?key=<key>[&target=fs] with the .bin as multipart "file" ---
  // target omitted = program (firmware.bin), target=fs = the storage image (littlefs.bin).
  server->on(
      "/api/update", HTTP_POST,
      [](AsyncWebServerRequest *r) {
        if (!otaAllowed) {
          r->send(403, "text/plain", "wrong key");
          return;
        }
        const bool ok = !otaFailed && !Update.hasError() && Update.isFinished();
        AsyncWebServerResponse *resp =
            r->beginResponse(ok ? 200 : 500, "text/plain", ok ? "OK, restarting" : String("FAILED: ") + Update.errorString());
        resp->addHeader("Connection", "close");
        r->send(resp);
        otaAllowed = false;
        if (ok) {
          g_state.restartAt = millis() + 800;
        } else {
          g_state.mode = "waiting";  // failed: go back to normal operation
        }
      },
      [](AsyncWebServerRequest *r, String filename, size_t index, uint8_t *data, size_t len, bool final) {
        lastOtaMs = millis();
        if (index == 0) {
          if (Update.isRunning()) {
            dbg.println("update: aborting a half-finished earlier update");
            Update.abort();
          }
          otaAllowed = r->hasParam("key") && r->getParam("key")->value() == otaKey();
          otaFailed = false;
          if (!otaAllowed) {
            dbg.println("update: refused (wrong key)");
            return;
          }
          const bool fs = r->hasParam("target") && r->getParam("target")->value() == "fs";
          g_state.mode = "update";
          dbg.printf("update: %s (%s)\n", filename.c_str(), fs ? "storage" : "program");
          if (!Update.begin(UPDATE_SIZE_UNKNOWN, fs ? U_SPIFFS : U_FLASH)) {
            otaFailed = true;
            dbg.printf("update: begin failed: %s\n", Update.errorString());
            return;
          }
        }
        if (!otaAllowed || otaFailed) return;
        if (Update.write(data, len) != len) {
          otaFailed = true;
          dbg.printf("update: write failed: %s\n", Update.errorString());
          return;
        }
        if (final) {
          if (!Update.end(true)) {
            otaFailed = true;
            dbg.printf("update: end failed: %s\n", Update.errorString());
          } else {
            dbg.println("update: done");
          }
        }
      });

  server->on("/api/otakey", HTTP_POST, [](AsyncWebServerRequest *r) {
    if (!r->hasParam("old", true) || !r->hasParam("new", true) || r->getParam("old", true)->value() != otaKey()) {
      r->send(403, "text/plain", "wrong key");
      return;
    }
    const String nk = r->getParam("new", true)->value();
    if (nk.length() < 4) {
      r->send(400, "text/plain", "new key too short");
      return;
    }
    Preferences p;
    p.begin("dmd", false);
    p.putString("otakey", nk);
    p.end();
    r->send(200, "text/plain", "ok");
  });

  server->on("/api/factory_reset", HTTP_POST, [](AsyncWebServerRequest *r) {
    r->send(200, "text/plain", "ok, wiping settings and restarting");
    dbg.println("net: factory reset via HTTP");
    prefs.begin("dmd", false);
    prefs.clear();
    prefs.end();
    g_state.restartAt = millis() + 600;
  });

  if (routeHook) routeHook(server);
  server->onNotFound([](AsyncWebServerRequest *r) {
    if (ap) {
      // Captive portal: send every unknown path to the setup page, so an
      // OS's "is this hotspot open or does it need a login" probe (Android's
      // /generate_204, Apple's /hotspot-detect.html, Windows' ncsi.txt, ...)
      // triggers that OS's own captive-portal popup pointed at /tools.
      r->redirect("/tools");
      return;
    }
    r->send(404, "text/plain", "not found");
  });
  server->begin();
  dbg.println("net: web server on port 80");
}
}  // namespace

namespace net {
void begin() {
  prefs.begin("dmd", true);
  savedSsid = prefs.getString("ssid", "");
  savedPass = prefs.getString("pass", "");
  g_relayRegistered = prefs.getBool("relayreg", false);
  prefs.end();

  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  if (savedSsid.length() == 0) {
    dbg.println("net: no saved WiFi, starting hotspot");
    startAp();
  } else {
    provState = net::ProvState::Connecting;
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);  // no modem sleep: avoids the slow, spiky pings seen with the ZeDMD build
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
    connectStart = millis();
    dbg.printf("net: joining '%s'\n", savedSsid.c_str());
  }
  setupRoutes();
  started = true;
}

void loop(uint32_t now) {
  if (!started) return;
  // An upload that went silent (connection dropped) must not leave the board frozen in "update" mode.
  if (g_state.mode == "update" && now - lastOtaMs > 15000) {
    dbg.println("update: no data for 15 s, abandoning it");
    if (Update.isRunning()) Update.abort();
    otaAllowed = false;
    g_state.mode = "waiting";
  }
  if (dnsUp) dnsServer.processNextRequest();
  if (!ap) {
    if (WiFi.status() == WL_CONNECTED) {
      startMdns();
      provState = net::ProvState::Running;
      // Try to self-register with relay if configured
      ::registerWithRelay();
    } else if (now - connectStart > 25000) {
      dbg.println("net: could not join the network, starting hotspot");
      startAp();
    }
  } else if (WiFi.status() == WL_CONNECTED) {
    // The hotspot stays up (WIFI_AP_STA), but once STA also comes up (e.g.
    // auto-reconnect finally succeeded) the device is no longer "stuck"
    // provisioning -- the web UI and provisioning screen both watch this.
    provState = net::ProvState::Running;
    ::registerWithRelay();
  }
}

bool connected() { return WiFi.status() == WL_CONNECTED; }
bool apMode() { return ap; }
String ip() { return ap && WiFi.status() != WL_CONNECTED ? WiFi.softAPIP().toString() : WiFi.localIP().toString(); }
ProvState state() { return provState; }
String apSsid() { return apName; }
String apPassword() { return kApPassword; }
String relayHost() {
  Preferences p;
  p.begin("dmd", true);
  // Fall back to the firmware's baked-in default so a fresh device connects
  // and self-registers with zero manual setup. An explicit POST /api/relay
  // with a host overrides it; setting it to a non-default value persists.
  String h = p.getString("relayhost", kDefaultRelayHost);
  p.end();
  return h;
}
String setupUrl() { return "http://" + WiFi.softAPIP().toString() + "/"; }
}  // namespace net

namespace {

void registerWithRelay() {
  if (g_relayRegistered) return;
  String host = net::relayHost();
  if (host.length() == 0) return;  // no relay configured

  // Only try once every 30 seconds to avoid hammering the relay
  uint32_t now = millis();
  if (g_relayRegisterAttempt && now - g_relayRegisterAttempt < 30000) return;
  g_relayRegisterAttempt = now;

  String deviceId = identity::deviceId();
  String token = identity::token();
  if (deviceId.length() == 0 || token.length() == 0) return;

  HTTPClient http;
  http.setInsecure();  // Cloudflare TLS cert not in Arduino CA bundle
  String url = "https://" + host + "/api/device/register";
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  String payload = "{\"device_id\":\"" + deviceId + "\",\"token\":\"" + token + "\"}";
  int code = http.POST(payload);
  if (code == 200) {
    dbg.printf("net: relay self-registration OK for %s\n", deviceId.c_str());
    g_relayRegistered = true;
    // Mark as registered in NVS so we don't retry on next boot
    Preferences p;
    p.begin("dmd", false);
    p.putBool("relayreg", true);
    p.end();
  } else {
    dbg.printf("net: relay self-registration failed (%d): %s\n", code, http.errorToString(code).c_str());
  }
  http.end();
}

// --- end relay self-registration ---

}  // namespace

namespace net {
void setRouteHook(void (*fn)(AsyncWebServer *)) { routeHook = fn; }
}  // namespace net
