# flash-esp32custom.ps1 -- build and flash the DOIT ESP32 DevKit V1 board over USB (serial).
# For a NEW or factory-reset board that isn't on WiFi yet (use ota.ps1 later, once it's on the network).
#   .\flash-esp32custom.ps1                 build + flash to the auto-detected USB serial port
#   .\flash-esp32custom.ps1 -Port COM5      build + flash to a specific port
#   .\flash-esp32custom.ps1 -NoBuild        just flash the last build
#   .\flash-esp32custom.ps1 -Monitor        open the serial monitor after flashing (Ctrl+C to quit)
param(
  [string]$Port = "",
  [switch]$NoBuild,
  [switch]$Monitor
)
$ErrorActionPreference = "Continue"  # compiler warnings go to stderr; real failures are caught via exit codes below
if (-not $env:PLATFORMIO_CORE_DIR) { $env:PLATFORMIO_CORE_DIR = "C:\pio-core" }  # short path avoids MAX_PATH issues
Set-Location $PSScriptRoot
$EnvName = "esp32custom"
$bin = ".pio\build\$EnvName\firmware.bin"

if (-not $NoBuild) {
  Write-Host "building [$EnvName]..."
  py -3 -m platformio run -e $EnvName
  if ($LASTEXITCODE -ne 0) { throw "build failed" }
}
if (-not (Test-Path $bin)) { throw "no build found at $bin -- run without -NoBuild first" }

$size = "{0:N0}" -f (Get-Item $bin).Length
Write-Host "firmware.bin: $size bytes"

$uploadArgs = @("run", "-e", $EnvName, "-t", "upload")
if ($Port) { $uploadArgs += @("--upload-port", $Port) }
Write-Host "flashing over USB..."
py -3 -m platformio @uploadArgs
if ($LASTEXITCODE -ne 0) {
  Write-Host ""
  Write-Host "Upload failed. Common fixes:" -ForegroundColor Yellow
  Write-Host "  - Hold the BOOT (IO0) button, tap EN/RST, release BOOT, then re-run (some DevKit V1 clones need manual boot mode)."
  Write-Host "  - If several serial ports exist, pass -Port COMx (see: py -3 -m platformio device list)."
  throw "upload failed"
}
Write-Host "flash complete. The board is rebooting into its setup hotspot (LEDMatrix-XXXX, password dmds3setup)."

if ($Monitor) {
  Write-Host "opening serial monitor at 115200 (Ctrl+C to quit)..."
  $monArgs = @("device", "monitor", "-b", "115200")
  if ($Port) { $monArgs += @("--port", $Port) }
  py -3 -m platformio @monArgs
}
