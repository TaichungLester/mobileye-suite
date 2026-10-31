# 神盾魚眼 MasterLess 模組 量產燒錄 + 設定 + 驗證
# 用法: 雙擊 factory_flash.bat，或  powershell -ExecutionPolicy Bypass -File factory_flash.ps1 [-Profile rac700] [-NoFlash] [-RequireGyro]
param(
  [ValidateSet("rac700", "rac750", "kuga")][string]$Profile = "rac700",
  [switch]$NoFlash,          # 只做設定與驗證 (已燒好的板子)
  [switch]$RequireGyro,      # 板子一定要有陀螺儀 (LSM6DSO)：沒偵測到就 FAIL。預設是自動判斷，有就檢查，沒有就以無陀螺儀模式運作
  [int]$Baud = 921600
)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$fwVersion = "1.2.2"
$image = Join-Path $here "esp32_vehicle_v$fwVersion`_merged.bin"
$esptool = Join-Path $here "esptool.exe"
$logFile = Join-Path $here "factory_log.csv"

# 車型設定: 送給模組的序列指令，以及驗證條件
$profiles = @{
  "rac700" = @{ cmds = @("P 0", "C 250 16", "M 9"); kbps = 250; mask = 9 }   # RAC-700: 0x0CFF0C22 @250k, MOIS x1
  "rac750" = @{ cmds = @("P 0", "C 500 16", "M 9"); kbps = 500; mask = 9 }   # RAC-750: same message @500k
  "kuga"   = @{ cmds = @("P 202 6 BE 0.01", "C 500 16", "M 9"); kbps = 500; mask = 9 }
}
$prof = $profiles[$Profile]

function Say($msg, $color = "Gray") { Write-Host $msg -ForegroundColor $color }
function Find-Port {
  # COM ports that exist right now, matched against the Espressif (VID 303A) entries in the registry: fast, no WMI
  $present = [System.IO.Ports.SerialPort]::GetPortNames()
  if (-not $present) { return $null }
  $names = Get-ChildItem "HKLM:\SYSTEM\CurrentControlSet\Enum\USB" -ErrorAction SilentlyContinue |
    Where-Object { $_.PSChildName -like "VID_303A*" } |
    ForEach-Object { Get-ChildItem $_.PSPath -ErrorAction SilentlyContinue } |
    ForEach-Object { (Get-ItemProperty (Join-Path $_.PSPath "Device Parameters") -ErrorAction SilentlyContinue).PortName } |
    Where-Object { $_ -and ($present -contains $_) }
  return @($names)
}
function Wait-Port([int]$seconds) {
  $deadline = (Get-Date).AddSeconds($seconds)
  do { $p = @(Find-Port) | Select-Object -First 1; if ($p) { return $p }; Start-Sleep -Milliseconds 300 } while ((Get-Date) -lt $deadline)
  return $null
}
function Send-Cmd($sp, [string]$cmd) {
  $sp.DiscardInBuffer(); $sp.Write("$cmd`n"); Start-Sleep -Milliseconds 900
  $lines = $sp.ReadExisting() -split "`n" | Where-Object { $_.Trim().StartsWith("{") }
  if (-not $lines) { return $null }
  try { return ($lines | Select-Object -Last 1) | ConvertFrom-Json } catch { return $null }
}
function Write-Log($mac, $port, $result, $detail) {
  if (-not (Test-Path $logFile)) { "time,mac,port,profile,fw,result,detail" | Out-File $logFile -Encoding utf8 }
  "{0},{1},{2},{3},{4},{5},{6}" -f (Get-Date -Format "yyyy-MM-dd HH:mm:ss"), $mac, $port, $Profile, $fwVersion, $result, $detail | Out-File $logFile -Append -Encoding utf8
}

Say "=============================================" Cyan
Say " 魚眼 MasterLess 模組 量產燒錄  韌體 v$fwVersion  車型 $Profile" Cyan
Say "=============================================" Cyan
$mac = ""

if (-not $NoFlash) {
  if (-not (Test-Path $image)) { Say "找不到韌體檔 $image" Red; exit 1 }
  if (-not (Test-Path $esptool)) { Say "找不到 esptool.exe" Red; exit 1 }
  Say ""
  Say "1. USB-C 線接上模組。" White
  Say "2. 按住 BOOT 不放，按一下 RESET，再放開 BOOT (進入燒錄模式)。" White
  Read-Host "完成後按 Enter" | Out-Null
  $port = Wait-Port 10
  if (-not $port) { Say "找不到模組的 COM port，請確認 USB 線與燒錄模式。" Red; Write-Log "" "" "FAIL" "no port"; exit 1 }
  Say "燒錄中 ($port)，約 1 分鐘，請勿拔線..." Yellow
  $out = & $esptool --chip esp32s3 --port $port --baud $Baud --before no_reset --after no_reset write_flash 0x0 $image 2>&1 | Out-String
  if ($out -match "MAC:\s+([0-9a-fA-F:]{17})") { $mac = $Matches[1] }
  $hashOk = ([regex]::Matches($out, "Hash of data verified")).Count -ge 1
  if ($LASTEXITCODE -ne 0 -or -not $hashOk) {
    Say $out DarkGray; Say "燒錄失敗。" Red; Write-Log $mac $port "FAIL" "flash"; exit 1
  }
  Say "燒錄完成 (MAC $mac)。" Green
  Say ""
  Say "3. 按一下 RESET (不要按 BOOT)，讓模組開機。" White
  Read-Host "完成後按 Enter" | Out-Null
}

# After RESET the board re-enumerates with a NEW COM number (download-mode COM8 -> app COM17 on the first test),
# so ask every Espressif port for a status line and keep the one that answers.
Say "等待模組開機..." Yellow
$sp = $null; $st = $null; $port = $null
$deadline = (Get-Date).AddSeconds(25)
while (-not $st -and (Get-Date) -lt $deadline) {
  foreach ($p in @(Find-Port)) {
    $try = New-Object System.IO.Ports.SerialPort $p, 115200, "None", 8, "One"
    $try.ReadTimeout = 500; $try.WriteTimeout = 500; $try.DtrEnable = $true; $try.RtsEnable = $false   # the board (TinyUSB CDC) only sends while DTR is set
    try {
      $try.Open(); $s = Send-Cmd $try "?"
      if ($s) { $sp = $try; $st = $s; $port = $p; break } else { $try.Close() }
    } catch { try { $try.Close() } catch {} }
  }
  if (-not $st) { Start-Sleep -Milliseconds 700 }
}
if (-not $st) { Say "模組沒有回應 (25 秒內沒有找到開機後的模組)。" Red; Write-Log $mac "" "FAIL" "no status after reset"; exit 1 }
Say "模組已開機 ($port)。" Green
try {
  Say "寫入車型設定 ($Profile)..." Yellow
  foreach ($c in $prof.cmds) { $null = Send-Cmd $sp $c }
  $st = Send-Cmd $sp "?"

  $checks = [ordered]@{
    "韌體版本 $fwVersion"           = ($st.fw -eq $fwVersion)
    "車輛 CAN 晶片 (CAN2)"          = ($st.veh.chip -eq 1)
    "車輛 CAN $($prof.kbps) kbps 固定" = ($st.veh.kbps -eq $prof.kbps -and $st.veh.forced -eq 1)
    "車輛 CAN 只聽模式"             = ($st.veh.ack -eq 0)
    "鏡頭清單 0x0$($prof.mask)"     = ($st.savedMask -eq $prof.mask)
  }
  if ($Profile -ne "kuga") { $checks["自訂車速訊息關閉"] = ($st.prof.en -eq 0) }
  $gyroOk = ($st.imu.ok -eq 1 -and $st.imu.who -eq "6C")
  if ($RequireGyro) { $checks["陀螺儀 LSM6DSO 偵測到 (I2C 0x6A)"] = $gyroOk }
  $fail = @()
  Say ""
  foreach ($k in $checks.Keys) {
    if ($checks[$k]) { Say ("  [OK]   " + $k) Green } else { Say ("  [FAIL] " + $k) Red; $fail += $k }
  }
  if (-not $RequireGyro) {
    if ($gyroOk) { Say "  [OK]   陀螺儀 LSM6DSO 偵測到 (自動判斷)" Green }
    else { Say "  [資訊] 沒有偵測到陀螺儀，將以無陀螺儀模式運作 (送出預錄的 yaw，陀螺儀位元為不可用)" Yellow }
  }
  Say ""
  $gyroTxt = $(if ($gyroOk) { "gyro=yes" } else { "gyro=no" })
  if ($fail.Count -eq 0) {
    Say "  ######  PASS  ######" Green
    Write-Log $mac $port "PASS" $gyroTxt
  } else {
    Say "  ######  FAIL  ######" Red
    Write-Log $mac $port "FAIL" ($fail -join " / ")
    exit 1
  }
} finally { $sp.Close() }
Say "紀錄已寫入 factory_log.csv。拔掉 USB 線即可。" Gray
