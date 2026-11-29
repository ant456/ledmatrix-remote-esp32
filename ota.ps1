# ota.ps1 -- build the firmware and push it to the board over WiFi (no USB, no power cycling).
#   .\ota.ps1                    build + update the program on 192.168.0.173
#   .\ota.ps1 -Fs                also build and update the storage image (GIFs etc. in data/)
#   .\ota.ps1 -NoBuild           just upload the last build
param(
  [string]$Board = "192.168.0.173",
  [string]$Key = "dmds3ota",
  [switch]$Fs,
  [switch]$NoBuild
)
$ErrorActionPreference = "Continue"  # compiler warnings go to stderr; we stop on real failures via exit codes below
$env:PLATFORMIO_CORE_DIR = "C:\pio"
Set-Location $PSScriptRoot
$out = ".pio\build\hdwf2"

function Status { try { (Invoke-WebRequest "http://$Board/api/status" -UseBasicParsing -TimeoutSec 4).Content | ConvertFrom-Json } catch { $null } }

if (-not $NoBuild) {
  py -3 -m platformio run -e hdwf2
  if ($LASTEXITCODE -ne 0) { throw "build failed" }
  if ($Fs) {
    py -3 -m platformio run -e hdwf2 -t buildfs
    if ($LASTEXITCODE -ne 0) { throw "filesystem build failed" }
  }
}

# Upload one file, then wait for the board to restart and answer again (the board closes the connection while it
# restarts, so curl may report a read error even when the update worked; the restart is the real proof).
function Send($file, $target) {
  $before = Status
  if (-not $before) { throw "board $Board does not answer" }
  $url = "http://$Board/api/update?key=$Key" + $(if ($target) { "&target=$target" } else { "" })
  Write-Host "uploading $file -> $url"
  $reply = curl.exe -sS --max-time 120 -F "file=@$file" $url 2>&1
  if ($reply) { Write-Host "board says: $reply" }
  if ("$reply" -match "wrong key|FAILED") { throw "update refused: $reply" }
  for ($i = 0; $i -lt 25; $i++) {
    Start-Sleep 3
    $s = Status
    if ($s -and $s.uptime -lt $before.uptime) { Write-Host "board restarted: version $($s.version), uptime $($s.uptime) s, mode $($s.mode)"; return }
  }
  throw "the board did not restart within 75 s"
}

Send "$out\firmware.bin" ""
if ($Fs) { Send "$out\littlefs.bin" "fs" }
Write-Host "done"
