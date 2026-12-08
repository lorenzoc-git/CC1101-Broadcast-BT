# Upload cc1101_pcm_tx/data → ESP32 LittleFS (Arduino IDE 2 has no ESP32FS plugin menu)
#
# Usage (PowerShell), board unplugged from Serial Monitor:
#   .\tools\upload_littlefs.ps1
#   .\tools\upload_littlefs.ps1 -Port COM5
#
# Partition: Tools → Partition Scheme → "Default 4MB with spiffs"
# (SPIFFS offset 0x290000, size 0x160000)

param(
  [string]$Port = "",
  [string]$SketchDir = ""
)

$ErrorActionPreference = "Stop"

if (-not $SketchDir) {
  $SketchDir = Join-Path $PSScriptRoot "..\cc1101_pcm_tx" | Resolve-Path
}
$DataDir = Join-Path $SketchDir "data"
if (-not (Test-Path (Join-Path $DataDir "audio.pcm"))) {
  throw "Missing $DataDir\audio.pcm"
}

$Arduino15 = Join-Path $env:LOCALAPPDATA "Arduino15\packages\esp32\tools"
$mklittlefs = Get-ChildItem "$Arduino15\mklittlefs" -Recurse -Filter "mklittlefs.exe" |
  Select-Object -First 1 -ExpandProperty FullName
$esptool = Get-ChildItem "$Arduino15\esptool_py" -Recurse -Filter "esptool.exe" |
  Select-Object -First 1 -ExpandProperty FullName

if (-not $mklittlefs) { throw "mklittlefs.exe not found under $Arduino15" }
if (-not $esptool) { throw "esptool.exe not found under $Arduino15" }

$Offset = "0x290000"
$Size = "0x160000"

if (-not $Port) {
  $ports = @([System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object)
  if ($ports.Count -eq 0) { throw "No COM ports found. Plug in the ESP32." }
  if ($ports.Count -eq 1) {
    $Port = $ports[0]
  } else {
    Write-Host "Available ports: $($ports -join ', ')"
    $Port = Read-Host "Enter COM port (e.g. COM5)"
  }
}
if ($Port -notmatch '^COM\d+$') {
  throw "Invalid port '$Port'. Use e.g. -Port COM3"
}

$Image = Join-Path $env:TEMP "cc1101_littlefs.bin"
Write-Host "Building LittleFS image ($Size) from $DataDir ..."
& $mklittlefs -c $DataDir -p 256 -b 4096 -s $Size $Image
if ($LASTEXITCODE -ne 0) { throw "mklittlefs failed" }

Write-Host "Flashing $Image -> $Port @ $Offset (close Serial Monitor first) ..."
& $esptool --chip esp32 --port $Port --baud 921600 write-flash $Offset $Image
if ($LASTEXITCODE -ne 0) { throw "esptool failed" }

Write-Host "Done. Upload the sketch from Arduino IDE if you have not already."
