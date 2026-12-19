param(
  [string]$File,                 # poses\*.json（rbm2json.py 產生）
  [string]$Port = "COM7",
  [double]$Slow = 1,             # 時間乘數：4 ＝ 放慢 4 倍
  [int]$From = 0, [int]$To = 999,
  [int]$MinMs = 40,              # 每段最短時間（ESP32 每輪逐顆送約 11 ms）
  [int]$Torq = -1,               # -1 ＝ 用檔案裡的扭力
  [int]$Repeat = 1               # From..To 重複幾輪（走路：-From 2 -To 7 -Repeat 4）
)
# 逐段送 @goto 給 ESP32（rqhuno_bus 0.2），每段等 @ok goto 再送下一段；任何 @err 立刻停
$j = Get-Content -Raw -Encoding UTF8 $File | ConvertFrom-Json
$p = New-Object System.IO.Ports.SerialPort $Port, 460800
$p.DtrEnable = $false; $p.RtsEnable = $false
try { $p.Open() } catch { "@err port " + $_.Exception.Message; exit 1 }
$null = $p.ReadExisting()
$last = [Math]::Min($To, $j.keys.Count - 1)
$seq = for ($r = 0; $r -lt $Repeat; $r++) { $From..$last }
foreach ($i in $seq) {
  $k = $j.keys[$i]
  $ms = [int][Math]::Max($MinMs, $k.ms * $Slow)
  $tq = if ($Torq -ge 0) { $Torq } else { $k.torq }
  $p.Write("@goto $ms $tq " + ($k.pos -join ' ') + "`n")
  $sw = [Diagnostics.Stopwatch]::StartNew(); $buf = ""; $ok = $false
  while ($sw.ElapsedMilliseconds -lt ($ms + 3000)) {
    Start-Sleep -Milliseconds 5
    $buf += $p.ReadExisting()
    if ($buf -match '@ok goto') { $ok = $true; break }
    if ($buf -match '(@err[^\r\n]*)') { break }
  }
  "{0,2} {1,-14} {2,5} ms  {3}" -f $i, $k.name, $ms, $(if ($ok) { "ok" } else { "停：" + $Matches[1] })
  if (-not $ok) { break }
}
$p.Close()
