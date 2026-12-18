param(
    [string]$PPort = "COM6", [string]$CPort = "COM8",
    [string]$PSerial = "1050207830", [string]$CSerial = "1050221870",
    [string]$Nrfutil, [int]$Seconds = 20,
    [string]$SendToC = "", [string]$SendToP = "", [int]$SendAfter = 8,
    [string]$OutFile = "", [string]$StopPattern = "", [int]$StopDelayMs = 1500
)
# Opens both consoles at 115200 8N1, resets peripheral then central, optionally types a line
# into each console after $SendAfter seconds, and records everything with timestamps.
function Open-Port($name) {
    $sp = New-Object System.IO.Ports.SerialPort $name, 115200, ([System.IO.Ports.Parity]::None), 8, ([System.IO.Ports.StopBits]::One)
    $sp.Handshake = [System.IO.Ports.Handshake]::None
    $sp.DtrEnable = $true
    $sp.ReadTimeout = 50
    $sp.Open(); Start-Sleep -Milliseconds 200; $sp.DiscardInBuffer(); return $sp
}
$p = Open-Port $PPort; $c = Open-Port $CPort
$log = New-Object System.Collections.Generic.List[string]
$t0 = Get-Date
$pb = ""; $cb = ""
function Drain([ref]$acc, $sp, $tag) {
    try { $s = $sp.ReadExisting() } catch { $s = "" }
    if ($s) {
        $acc.Value += $s
        while ($acc.Value -match "^(.*?)\r?\n") {
            $line = $Matches[1]; $acc.Value = $acc.Value.Substring($Matches[0].Length)
            $log.Add(("{0,7:N3} {1} {2}" -f ((Get-Date) - $t0).TotalSeconds, $tag, $line))
        }
    }
}
$r1 = cmd /c "`"$Nrfutil`" device reset --serial-number $PSerial 2>&1"
Start-Sleep -Milliseconds 500
$r2 = cmd /c "`"$Nrfutil`" device reset --serial-number $CSerial 2>&1"
$sent = $false
$end = $t0.AddSeconds($Seconds)
$stopAt = $null
while ((Get-Date) -lt $end) {
    Drain ([ref]$pb) $p "P|"
    Drain ([ref]$cb) $c "C|"
    if ($StopPattern -and -not $stopAt -and ($log | Where-Object { $_ -match $StopPattern } | Select-Object -First 1)) {
        $stopAt = (Get-Date).AddMilliseconds($StopDelayMs)
    }
    if ($stopAt -and (Get-Date) -gt $stopAt) { break }
    if (-not $sent -and ((Get-Date) - $t0).TotalSeconds -ge $SendAfter) {
        if ($SendToC) { $log.Add(("{0,7:N3} >>C typed: {1}" -f ((Get-Date) - $t0).TotalSeconds, $SendToC)); $c.Write($SendToC + "`r`n") }
        Start-Sleep -Milliseconds 1500
        if ($SendToP) { $log.Add(("{0,7:N3} >>P typed: {1}" -f ((Get-Date) - $t0).TotalSeconds, $SendToP)); $p.Write($SendToP + "`r`n") }
        $sent = $true
    }
    Start-Sleep -Milliseconds 20
}
Drain ([ref]$pb) $p "P|"; Drain ([ref]$cb) $c "C|"
if ($pb) { $log.Add("        P| " + $pb) }; if ($cb) { $log.Add("        C| " + $cb) }
$p.Close(); $c.Close()
$hdr = @("P=$PPort (SN $PSerial)  C=$CPort (SN $CSerial)  115200 8N1  start $($t0.ToString('s'))",
         "reset P: $r1", "reset C: $r2")
$all = $hdr + $log
if ($OutFile) { $all | Set-Content -Path $OutFile -Encoding utf8 }
$all
