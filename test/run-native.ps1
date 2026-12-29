$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (!(Test-Path $vswhere)) { throw 'Visual Studio C++ Build Tools are required.' }
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio C++ Build Tools were not found.' }
$build = Join-Path $root '.pio\build\native-tests'
New-Item -ItemType Directory -Force -Path $build | Out-Null
$sources = @(
  'test\test_wa8ded.cpp', 'src\tnc\tnc.cpp', 'src\tnc\tnc_config.cpp', 'src\tnc\tnc_control.cpp', 'src\tnc\tnc_ded.cpp',
  'src\tnc\mailbox.cpp', 'src\aprs\aprs.cpp', 'src\util\crc.cpp',
  'src\ax25\ax25_addr.cpp', 'src\ax25\ax25_frame.cpp', 'src\ax25\ax25_fcs.cpp',
  'src\ax25\ax25_kiss.cpp', 'src\ax25\ax25_l2.cpp'
) | ForEach-Object { '"' + (Join-Path $root $_) + '"' }
$includes = @('test\native', 'src', 'include', 'variants\devkitv1_e22') |
  ForEach-Object { '/I"' + (Join-Path $root $_) + '"' }
$solarIncludes = @('test\native', 'src', 'include', 'variants\sensecap_solar') |
  ForEach-Object { '/I"' + (Join-Path $root $_) + '"' }
$displaySources = @('test\test_display.cpp', 'src\display\display.cpp') |
  ForEach-Object { '"' + (Join-Path $root $_) + '"' }
$setup = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$command = 'call "' + $setup + '" >nul && cd /d "' + $build +
  '" && cl /nologo /std:c++17 /EHsc /W3 ' + ($includes -join ' ') +
  ' "' + (Join-Path $root 'test\test_duty_window.cpp') + '" /Fe:duty-tests.exe && duty-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /DAXLORA_VARIANT_RAK3112 ' +
  ($includes -join ' ') + ' "' + (Join-Path $root 'test\test_rak3112_datetime.cpp') +
  '" "' + (Join-Path $root 'src\variant\rak3112_datetime.cpp') +
  '" /Fe:rak3112-datetime-tests.exe && rak3112-datetime-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /DAXLORA_VARIANT_RAK3112 ' +
  '/I"' + (Join-Path $root 'test\native_rak3112') + '" ' +
  '/I"' + (Join-Path $root 'test\native') + '" ' +
  '/I"' + (Join-Path $root 'src') + '" ' +
  '/I"' + (Join-Path $root 'variants\rak3112') + '" ' +
  '"' + (Join-Path $root 'test\test_rak3112_backup.cpp') + '" ' +
  '"' + (Join-Path $root 'src\variant\rak3112_sensors.cpp') + '" ' +
  '"' + (Join-Path $root 'src\variant\rak3112_datetime.cpp') +
  '" /Fe:rak3112-backup-tests.exe && rak3112-backup-tests.exe success' +
  ' && rak3112-backup-tests.exe already && rak3112-backup-tests.exe write-failure' +
  ' && rak3112-backup-tests.exe absent && rak3112-backup-tests.exe busy' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_DEVKITV1_E22 ' +
  ($includes -join ' ') + ' ' + ($sources -join ' ') +
  ' /Fe:wa8ded-tests.exe && wa8ded-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_RAK3112 ' +
  '/I"' + (Join-Path $root 'test\native_rak3112') + '" ' +
  '/I"' + (Join-Path $root 'variants\rak3112') + '" ' +
  ($includes -join ' ') + ' ' + ($sources -join ' ') + ' "' +
  (Join-Path $root 'src\variant\rak3112_sensors.cpp') + '" "' +
  (Join-Path $root 'src\variant\rak3112_datetime.cpp') +
  '" /Fe:rak3112-control-tests.exe && rak3112-control-tests.exe --control' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_DEVKITV1_E22 /DAXLORA_BLE_KISS ' +
  '/I"' + (Join-Path $root 'test\native_ble') + '" ' +
  ($includes -join ' ') + ' ' + ($sources -join ' ') + ' "' +
  (Join-Path $root 'test\test_ble_kiss_stub.cpp') + '" /Fe:ble-routing-tests.exe && ble-routing-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_STATION_G2 /DAXLORA_BLE_KISS ' +
  '/I"' + (Join-Path $root 'test\native_ble') + '" ' +
  '/I"' + (Join-Path $root 'test\native') + '" ' +
  '/I"' + (Join-Path $root 'src') + '" ' +
  '/I"' + (Join-Path $root 'include') + '" ' +
  '/I"' + (Join-Path $root 'variants\station_g2') + '" ' +
  '"' + (Join-Path $root 'test\test_wifi_ble.cpp') + '" "' +
  (Join-Path $root 'src\tnc\wifi_kiss.cpp') + '" "' +
  (Join-Path $root 'src\ax25\ax25_kiss.cpp') + '" /Fe:wifi-ble-tests.exe && wifi-ble-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_DEVKITV1_E22 /DAXLORA_RELAY ' +
  ($includes -join ' ') + ' ' + ($sources -join ' ') +
  ' /Fe:esp32-relay-tests.exe && esp32-relay-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_DEVKITV1_E22 /DAXLORA_VARIANT_SENSECAP_SOLAR ' +
  ($solarIncludes -join ' ') + ' ' + ($sources -join ' ') +
  ' /Fe:sensecap-relay-tests.exe && sensecap-relay-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DNRF52_PLATFORM ' +
  ($includes -join ' ') + ' "' + (Join-Path $root 'test\test_nrf_preferences.cpp') + '" "' +
  (Join-Path $root 'src\util\nrf_preferences.cpp') + '" /Fe:nrf-preferences-tests.exe && nrf-preferences-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_DEVKITV1_E22 /DAXLORA_HAS_OLED ' +
  ($includes -join ' ') + ' ' + ($displaySources -join ' ') +
  ' /Fe:display-tests.exe && display-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_DEVKITV1_E22 /DAXLORA_HAS_OLED /DAXLORA_OLED_TIMEOUT_SEC=0 ' +
  ($includes -join ' ') + ' ' + ($displaySources -join ' ') +
  ' /Fe:display-always-on-tests.exe && display-always-on-tests.exe' +
  ' && cl /nologo /std:c++17 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /DAXLORA_VARIANT_DEVKITV1_E22 /DAXLORA_HAS_OLED /DAXLORA_OLED_SH1106 ' +
  ($includes -join ' ') + ' ' + ($displaySources -join ' ') +
  ' /Fe:display-sh1106-tests.exe && display-sh1106-tests.exe'
$steps = $command -split ' && (?=cl /nologo)'
$prefix = 'call "' + $setup + '" >nul && cd /d "' + $build + '" && '
for ($i = 0; $i -lt $steps.Length; ++$i) {
  $step = $steps[$i]
  if ($i -gt 0) { $step = $prefix + $step }
  & $env:ComSpec /c $step
  if ($LASTEXITCODE -ne 0) { throw "Native tests failed: $LASTEXITCODE" }
}
