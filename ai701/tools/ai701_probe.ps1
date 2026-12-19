# AI-701 read-only probe with timing: Status Read only, long timeout, logs arrival time of each byte
param(
  [string]$Port = 'COM5',
  [int]$Baud = 9600,
  [int[]]$Ids = (0..30),
  [int]$TimeoutMs = 250,
  [int]$Rounds = 1,
  [int]$GapMs = 20
)
$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
try { $sp.Open() } catch { Write-Output "OPEN FAIL $Port : $($_.Exception.Message)"; exit 1 }
Start-Sleep -Milliseconds 50
$sp.DiscardInBuffer()
$stat = @{}
for ($r = 0; $r -lt $Rounds; $r++) {
  foreach ($id in $Ids) {
    $d1 = 0xA0 -bor $id; $ck = $d1 -band 0x7F
    $sp.DiscardInBuffer()
    $sp.Write([byte[]](0xFF, $d1, 0, $ck), 0, 4)
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $log = @()
    while ($sw.ElapsedMilliseconds -lt $TimeoutMs) {
      while ($sp.BytesToRead -gt 0) { $log += ('{0:X2}@{1}' -f $sp.ReadByte(), $sw.ElapsedMilliseconds) }
      Start-Sleep -Milliseconds 1
    }
    if (-not $stat.ContainsKey($id)) { $stat[$id] = @{ok=0; to=0; pos=@()} }
    if ($log.Count -ge 2) { $stat[$id].ok++; $stat[$id].pos += [Convert]::ToInt32(($log[1] -split '@')[0], 16) } else { $stat[$id].to++ }
    if ($Rounds -eq 1 -and $log.Count -gt 0) { Write-Output ("ID {0,2}: {1}" -f $id, ($log -join ' ')) }
    Start-Sleep -Milliseconds $GapMs
  }
}
if ($Rounds -gt 1) {
  foreach ($id in $Ids) {
    $s = $stat[$id]; if ($s.ok -eq 0) { continue }
    $m = $s.pos | Measure-Object -Minimum -Maximum
    Write-Output ("ID {0,2}: ok {1}/{2} timeout {3}  pos min {4} max {5}" -f $id, $s.ok, $Rounds, $s.to, $m.Minimum, $m.Maximum)
  }
}
$sp.Close()
Write-Output "done"
