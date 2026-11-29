# LEDMatrix Remote — ESP32 firmware

Dumb HUB75 display receiver for [LEDMatrix Remote](https://github.com/ant456/ledmatrix-remote-fleet-manager).
Runs on a Huidu HD-WF2 (ESP32-S3). Receives rendered frames over WebSocket —
directly on the LAN, or through [ledmatrix-remote-relay](https://github.com/ant456/ledmatrix-remote-relay)
over the internet — and shows them on a HUB75 LED matrix panel. Forked from
a RecalBoxDMD-style marquee firmware; see `third_party_notices/`.

## What it does

- Wi-Fi provisioning: no saved network → starts its own setup hotspot and
  shows a scannable QR code (joins the hotspot directly) or SSID/password
  text on the panel itself, plus a captive-portal redirect so a phone's
  "sign in to network" prompt opens the setup page automatically.
- `/frame`: a local WebSocket server for LAN-only use.
- `relay_client`: an outbound WSS client to a relay (see relay-worker),
  for devices that aren't on the same network as the PC rendering content.
- Remote OTA firmware updates and brightness control, both over the relay's
  `ctl` channel — no LAN access needed once a device has shipped.

## Build & flash

Requires [PlatformIO](https://platformio.org/).

```powershell
$env:PLATFORMIO_CORE_DIR = "C:\pio"      # or wherever you keep PlatformIO's cache
$env:PYTHONIOENCODING = "utf-8"          # avoids a Windows console crash mid-flash
py -3 -m platformio run -e hdwf2
py -3 -m platformio device list          # find the board's COM port (VID 303A)
py -3 -m platformio run -e hdwf2 -t upload --upload-port COM<n>
```

First flash needs the board in bootloader mode — connect via its own USB-A
port (not an external USB-serial adapter) with a USB-A-to-USB-C cable; if
auto-reset into the bootloader doesn't work, bridge GPIO0 to GND while
powering up.

Later updates don't need USB at all:

```powershell
curl -F "file=@.pio/build/hdwf2/firmware.bin" "http://<device-ip>/api/update?key=dmds3ota"
```

...or, once paired with a relay, push one through it instead (see
relay-worker's `push_ota.py`) — the way an already-shipped device actually
gets updated.

## Hardware

Huidu HD-WF2 (ESP32-S3, 8MB flash, no PSRAM), 2x 64x32 HUB75 panels
chained (128x32 total). Pin mapping in `src/backend_hub75.cpp`.
