param([Parameter(Mandatory)][string]$Name, [string[]]$Conf = @(), [string]$App = "xwing_test",
      [int]$Timeout = 120, [switch]$NoBuild, [switch]$Central)
# -Central: run on the central DK (SN 1050221870, COM8), which has normal power (no PPK2 needed).
$Dev = if ($Central) { "1050221870" } else { "1050207830" }; $Com = if ($Central) { "COM8" } else { "COM6" }
# Builds an X-Wing bench variant, flashes the peripheral DK (powered by the PPK2 through ppk_hold.py,
# because SB40 is cut), resets it and saves the COM6 console to logs/ext/<Name>.txt.
$ErrorActionPreference = "Stop"
$Q = Split-Path $PSScriptRoot -Parent
. "$Q\tools\ncs_env.ps1"
$env:ZEPHYR_BASE = "C:\ncs\v3.4.3\zephyr"
$py = "C:\ncs\toolchains\5f5ef0cea0\opt\bin\python.exe"
$L = "$Q\logs\ext"; New-Item -ItemType Directory -Force $L | Out-Null
$bd = "$Q\build\ext_$Name"
if (-not $NoBuild) {
    $extra = ""
    if ($Conf.Count) { $extra = "`"-DEXTRA_CONF_FILE=" + (($Conf | ForEach-Object { "$Q\configs\$_" }) -join ";") + "`"" }
    Push-Location C:\ncs\v3.4.3
    cmd /c "west build -p always -b nrf52840dk/nrf52840 -s `"$Q\$App`" -d `"$bd`" -- $extra > `"$L\build_$Name.txt`" 2>&1"
    $rc = $LASTEXITCODE; Pop-Location
    if ($rc) { throw ("build $Name failed, last lines of $L\build_$Name.txt:`n" + ((Get-Content "$L\build_$Name.txt" -Tail 15) -join "`n")) }
}
$stop = "$L\.stop_hold"; Remove-Item $stop -ErrorAction SilentlyContinue
$h = $null
for ($try = 0; (-not $Central) -and $try -lt 4; $try++) {
    $h = Start-Process -FilePath $py -ArgumentList "-I `"$Q\tools\ppk_hold.py`" `"$stop`" $($Timeout + 120)" -NoNewWindow -PassThru
    Start-Sleep 3
    if (-not $h.HasExited) { break }
    "PPK2 busy, retrying"; Start-Sleep 3
}
if ((-not $Central) -and $h.HasExited) { throw "could not hold PPK2 power" }
try {
    cmd /c "west flash -d `"$bd`" --dev-id $Dev > `"$L\flash_$Name.txt`" 2>&1"
    if ($LASTEXITCODE) { throw "flash $Name failed" }
    $sp = New-Object System.IO.Ports.SerialPort $Com, 115200
    $sp.ReadTimeout = 500; $sp.Open(); $sp.DiscardInBuffer()
    cmd /c "nrfutil device reset --serial-number $Dev > nul 2>&1"
    $sb = New-Object System.Text.StringBuilder; $t0 = Get-Date
    while (((Get-Date) - $t0).TotalSeconds -lt $Timeout) {
        try { [void]$sb.Append($sp.ReadExisting()) } catch {}
        if ($sb.ToString().Contains("=== done ===")) { break }
        Start-Sleep -Milliseconds 200
    }
    $sp.Close()
    $sb.ToString() | Out-File -Encoding utf8 "$L\$Name.txt"
    "saved $L\$Name.txt"
} finally {
    if ($h) { New-Item $stop -ItemType File -Force | Out-Null }; if ($h -and (-not $h.WaitForExit(20000))) { cmd /c "taskkill /PID $($h.Id) /T /F > nul 2>&1" }; Start-Sleep 2; Get-CimInstance Win32_Process -Filter "Name='python.exe'" | Where-Object { $_.CommandLine -match "ppk_hold" } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }; Remove-Item $stop -ErrorAction SilentlyContinue
}


