# AI-701 single-motor repeat move test with stall guard
# Only Status Read + Position Move. If no progress for StallMs with load>=3, re-command current position to stop pushing.
param(
  [string]$Port = 'COM5',
  [int]$Baud = 9600,
  [int]$Id = 7,
  [int[]]$Offsets = @(10, 0, -10, 0, 20, 0, -20, 0, 10, 0, -10, 0),
  [int]$Speed = 4,
  [int]$StallMs = 1000,
  [int]$MaxMs = 2500
)
$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
$sp.Open(); Start-Sleep -Milliseconds 50
function X([int]$d1, [int]$d2) {
  $ck = ($d1 -bxor $d2) -band 0x7F
  $sp.DiscardInBuffer(); $sp.Write([byte[]](0xFF, $d1, $d2, $ck), 0, 4)
  $sw = [Diagnostics.Stopwatch]::StartNew(); $b = @()
  while ($sw.ElapsedMilliseconds -lt 80 -and $b.Count -lt 2) { while ($sp.BytesToRead -gt 0) { $b += $sp.ReadByte() }; Start-Sleep -Milliseconds 1 }
  if ($b.Count -ge 2) { return ,$b } else { return $null }
}
$r = X (0xA0 -bor $Id) 0
if (-not $r) { Write-Output "ID $Id no reply"; $sp.Close(); exit 1 }
$base = [int]$r[1]
Write-Output "ID $Id base $base"
$n = 0
foreach ($off in $Offsets) {
  $n++
  $tgt = [Math]::Max(1, [Math]::Min(253, $base + $off))
  $null = X ((($Speed -band 7) -shl 5) -bor $Id) $tgt
  $sw = [Diagnostics.Stopwatch]::StartNew(); $tr = @(); $maxLoad = 0
  $lastPos = -1; $lastMove = 0; $reach = $null; $stalled = $false
  while ($sw.ElapsedMilliseconds -lt $MaxMs) {
    $s = X (0xA0 -bor $Id) 0
    if ($s) {
      $p = [int]$s[1]; $tr += $p; if ($s[0] -gt $maxLoad) { $maxLoad = $s[0] }
      if ($p -ne $lastPos) { $lastPos = $p; $lastMove = $sw.ElapsedMilliseconds }
      if ($reach -eq $null -and [Math]::Abs($p - $tgt) -le 1) { $reach = $sw.ElapsedMilliseconds }
      if ($reach -ne $null -and $sw.ElapsedMilliseconds - $reach -gt 300) { break }
      if (($sw.ElapsedMilliseconds - $lastMove) -gt $StallMs -and $s[0] -ge 3 -and [Math]::Abs($p - $tgt) -gt 1) {
        $null = X ((($Speed -band 7) -shl 5) -bor $Id) $p; $stalled = $true; break
      }
    }
    Start-Sleep -Milliseconds 50
  }
  $final = $tr[-1]
  $res = if ($reach -ne $null) { "OK  reach ${reach}ms" } elseif ($stalled) { "STALL(guard)" } else { "SHORT" }
  Write-Output ("#{0,2} target {1,3} final {2,3} err {3,3}  maxload {4}  {5}   [{6}]" -f $n, $tgt, $final, ($final - $tgt), $maxLoad, $res, (($tr | Select-Object -First 12) -join ','))
}
$sp.Close()
