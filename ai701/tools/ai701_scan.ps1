# AI-701 (AI-Motor) read-only bus scanner
# Sends ONLY Status Read packets: FF, (5<<5)|ID, 00, (d1^d2)&7F  -> reply: [load, position]
# Never sends position/ID/baud/parameter write commands.
param(
  [string]$Port = 'COM5',
  [int[]]$Bauds = @(115200, 57600, 38400, 19200, 9600, 230400, 4800, 2400),
  [int]$IdMax = 30,
  [int]$TimeoutMs = 40,
  [int]$Repeat = 50
)

function Send-StatusRead($sp, [int]$id) {
  $d1 = 0xA0 -bor $id
  $d2 = 0
  $ck = ($d1 -bxor $d2) -band 0x7F
  $pkt = [byte[]](0xFF, $d1, $d2, $ck)
  $sp.DiscardInBuffer()
  $sp.Write($pkt, 0, 4)
  $buf = New-Object System.Collections.Generic.List[byte]
  $sw = [Diagnostics.Stopwatch]::StartNew()
  while ($sw.ElapsedMilliseconds -lt $TimeoutMs) {
    while ($sp.BytesToRead -gt 0) { $buf.Add([byte]$sp.ReadByte()) }
    # strip local echo (half-duplex wiring) if present
    $b = $buf.ToArray()
    if ($b.Length -ge 4 -and $b[0] -eq 0xFF -and $b[1] -eq $d1 -and $b[2] -eq $d2 -and $b[3] -eq $ck) { $b = $b[4..($b.Length-1)] ; if ($b -eq $null) { $b = @() } }
    if ($b.Length -ge 2) { return ,$b }
    Start-Sleep -Milliseconds 1
  }
  $b = $buf.ToArray()
  if ($b.Length -gt 0) { return ,$b }
  return $null
}

$sp = New-Object System.IO.Ports.SerialPort $Port, 115200, 'None', 8, 'One'
$sp.ReadTimeout = 50
try { $sp.Open() } catch { Write-Output "OPEN FAIL $Port : $($_.Exception.Message)"; exit 1 }
Write-Output "Opened $Port"

$found = @{}
foreach ($baud in $Bauds) {
  $sp.BaudRate = $baud
  Start-Sleep -Milliseconds 30
  $hits = @()
  for ($id = 0; $id -le $IdMax; $id++) {
    $r = Send-StatusRead $sp $id
    if ($r -ne $null) {
      $hex = ($r | ForEach-Object { '{0:X2}' -f $_ }) -join ' '
      $hits += "  ID $id -> $hex"
      if ($r.Length -ge 2) { $found["$baud|$id"] = $true }
    }
  }
  Write-Output ("baud {0}: {1} replies" -f $baud, $hits.Count)
  $hits | ForEach-Object { Write-Output $_ }
}

# Stability test on IDs that replied with >=2 bytes
foreach ($k in $found.Keys) {
  $baud, $id = $k -split '\|'
  $sp.BaudRate = [int]$baud
  $ok = 0; $to = 0; $pos = @()
  for ($i = 0; $i -lt $Repeat; $i++) {
    $r = Send-StatusRead $sp ([int]$id)
    if ($r -ne $null -and $r.Length -ge 2) { $ok++; $pos += $r[1] } else { $to++ }
  }
  $mn = ($pos | Measure-Object -Minimum).Minimum; $mx = ($pos | Measure-Object -Maximum).Maximum
  Write-Output ("STAB baud {0} ID {1}: ok {2}/{3} timeout {4} pos min {5} max {6}" -f $baud, $id, $ok, $Repeat, $to, $mn, $mx)
}
$sp.Close()
