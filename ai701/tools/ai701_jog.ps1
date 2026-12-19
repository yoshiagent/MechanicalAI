# AI-701 small jog test: per motor, read pos P -> move to P+Delta (toward center) at slowest speed -> sample -> move back to P -> sample
# Position Move: FF, (speed<<5)|ID, pos, (d1^d2)&7F ; speed 0 = fastest .. 4 = slowest. Reply: [load, position]
# Only Status Read + Position Move are sent. No ID/baud/parameter writes.
param(
  [string]$Port = 'COM5',
  [int]$Baud = 9600,
  [int[]]$Ids = @(7, 8, 9),
  [int]$Delta = 10,
  [int]$Speed = 4,
  [int]$HoldMs = 1200
)
function Xfer($sp, [byte]$d1, [byte]$d2) {
  $ck = ($d1 -bxor $d2) -band 0x7F
  $sp.DiscardInBuffer()
  $sp.Write([byte[]](0xFF, $d1, $d2, $ck), 0, 4)
  $sw = [Diagnostics.Stopwatch]::StartNew(); $b = @()
  while ($sw.ElapsedMilliseconds -lt 80 -and $b.Count -lt 2) {
    while ($sp.BytesToRead -gt 0) { $b += $sp.ReadByte() }
    Start-Sleep -Milliseconds 1
  }
  if ($b.Count -ge 2) { return ,$b } else { return $null }
}
function ReadPos($sp, $id) { Xfer $sp (0xA0 -bor $id) 0 }
function MoveTo($sp, $id, $pos) { Xfer $sp ((($Speed -band 7) -shl 5) -bor $id) $pos }
function Track($sp, $id, $ms) {
  $sw = [Diagnostics.Stopwatch]::StartNew(); $tr = @(); $ld = @()
  while ($sw.ElapsedMilliseconds -lt $ms) {
    $r = ReadPos $sp $id
    if ($r) { $tr += $r[1]; $ld += $r[0] } else { $tr += 'x' }
    Start-Sleep -Milliseconds 60
  }
  return "pos: " + ($tr -join ',') + "  load max: " + (($ld | Measure-Object -Maximum).Maximum)
}

$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
$sp.Open(); Start-Sleep -Milliseconds 50
foreach ($id in $Ids) {
  $r = ReadPos $sp $id
  if (-not $r) { Write-Output "ID ${id}: no reply, skip"; continue }
  $p0 = [int]$r[1]
  $tgt = if ($p0 -gt 127) { $p0 - $Delta } else { $p0 + $Delta }
  Write-Output "ID ${id}: start $p0 -> target $tgt (speed $Speed)"
  $m = MoveTo $sp $id $tgt
  Write-Output ("  move ack: " + $(if ($m) { ($m | ForEach-Object { '{0:X2}' -f $_ }) -join ' ' } else { 'none' }))
  Write-Output ("  " + (Track $sp $id $HoldMs))
  $m = MoveTo $sp $id $p0
  Write-Output ("  back ack: " + $(if ($m) { ($m | ForEach-Object { '{0:X2}' -f $_ }) -join ' ' } else { 'none' }))
  Write-Output ("  " + (Track $sp $id $HoldMs))
}
$sp.Close()
Write-Output "done (motors now hold position with torque on)"
