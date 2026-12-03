# Builds and flashes one of the two Koteach firmwares.
#   .\flash.ps1 main COM3      # MAIN (U5), header X7
#   .\flash.ps1 dop  COM4      # DOP  (U6), header X11
#   .\flash.ps1 main 192.168.1.11   # MAIN over Wi-Fi (OTA)
#   .\flash.ps1 main           # build only
param(
    [Parameter(Mandatory = $true)][ValidateSet('main', 'dop')][string]$Board,
    [string]$Port
)
$ErrorActionPreference = 'Stop'
$fqbn = 'esp32:esp32:esp32s3:CDCOnBoot=default,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,FlashMode=qio'
$fw = $PSScriptRoot
$out = Join-Path $PSScriptRoot "..\..\build\koteach_$Board"
arduino-cli compile --fqbn $fqbn --library (Join-Path $fw 'libraries\KoteachShared') --output-dir $out (Join-Path $fw "koteach_$Board")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($Port -match '^\d+\.\d+\.\d+\.\d+$|\.local$') {
    if ($Board -ne 'main') { throw 'OTA works for MAIN only (DOP has no Wi-Fi): flash DOP over X11' }
    $token = (Invoke-RestMethod "http://$Port/api/status").token
    $bin = Join-Path $out "koteach_$Board.ino.bin"
    curl.exe --fail -F "firmware=@$bin" "http://$Port/update?token=$token"
    exit $LASTEXITCODE
}
if ($Port) {
    arduino-cli upload -p $Port --fqbn $fqbn --input-dir $out (Join-Path $fw "koteach_$Board")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    arduino-cli monitor -p $Port -c baudrate=115200
}
