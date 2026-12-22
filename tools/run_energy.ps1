param(
    [string[]]$Cfgs = @("A","B","C","D","L"), [int]$Runs = 30, [double]$Vdd = 3.0,
    [switch]$BuildOnly, [switch]$NoBuild,
    # extension runs: extra conf files from configs/ for BOTH apps, and a tag added to build/output names
    [string[]]$Extra = @(), [string]$Tag = "",
    # loss/interference runs: longest capture in seconds (stops earlier at ALL DONE), and an output folder
    [int]$Seconds = 0, [string]$OutDir = ""
)
# Energy runs with the PPK2 (ampere-meter mode) on the peripheral (SB40 cut).
# Peripheral firmware: cfg + configs/energy_noserial.conf (no UART). Central: cfg, $Runs handshakes.
# The PPK2 only powers the peripheral nRF while it measures, so flashing is done under ppk_hold.py.
$ErrorActionPreference = "Stop"
$Q = Split-Path $PSScriptRoot -Parent
. "$Q\tools\ncs_env.ps1"
$env:ZEPHYR_BASE = "C:\ncs\v3.4.3\zephyr"
$nu = (Get-Command nrfutil).Source
$py = "C:\ncs\toolchains\5f5ef0cea0\opt\bin\python.exe"
$E = $(if ($OutDir) { $OutDir } else { "$Q\logs\energy" }); New-Item -ItemType Directory -Force $E | Out-Null

foreach ($c in $Cfgs) {
    $bp = "$Q\build\en_peripheral_$c$Tag"; $bc = "$Q\build\en_central_$c$Tag"
    $xc = ($Extra | ForEach-Object { ";$Q\configs\$_" }) -join ""
    if (-not $NoBuild) {
        Push-Location C:\ncs\v3.4.3
        cmd /c "west build -p always -b nrf52840dk/nrf52840 -s `"$Q\peripheral`" -d `"$bp`" -- `"-DEXTRA_CONF_FILE=$Q\configs\cfg_$c.conf;$Q\configs\energy_noserial.conf$xc`" > `"$E\build_en_peripheral_$c$Tag.txt`" 2>&1"
        if ($LASTEXITCODE) { Pop-Location; throw ("build peripheral $c failed, last lines of $E\build_en_peripheral_$c$Tag.txt:`n" + ((Get-Content "$E\build_en_peripheral_$c$Tag.txt" -Tail 15) -join "`n")) }
        cmd /c "west build -p always -b nrf52840dk/nrf52840 -s `"$Q\central`" -d `"$bc`" -- -DEXTRA_CONF_FILE=`"$Q\configs\cfg_$c.conf$xc`" -DCONFIG_PQBLE_RUNS=$Runs > `"$E\build_en_central_$c$Tag.txt`" 2>&1"
        if ($LASTEXITCODE) { Pop-Location; throw ("build central $c failed, last lines of $E\build_en_central_$c$Tag.txt:`n" + ((Get-Content "$E\build_en_central_$c$Tag.txt" -Tail 15) -join "`n")) }
        Pop-Location
        "built $c"
    }
    if ($BuildOnly) { continue }

    $stop = "$E\.stop_hold"; Remove-Item $stop -ErrorAction SilentlyContinue
    for ($try = 0; $try -lt 4; $try++) {
        $h = Start-Process -FilePath $py -ArgumentList "-I `"$Q\tools\ppk_hold.py`" `"$stop`" 300" -NoNewWindow -PassThru
        Start-Sleep 3
        if (-not $h.HasExited) { break }
        "PPK2 busy, retrying"; Start-Sleep 3
    }
    if ($h.HasExited) { throw "could not hold PPK2 power" }
    cmd /c "west flash -d `"$bp`" --dev-id 1050207830 > `"$E\flash_en_peripheral_$c$Tag.txt`" 2>&1"; $fp = $LASTEXITCODE
    cmd /c "west flash -d `"$bc`" --dev-id 1050221870 > `"$E\flash_en_central_$c$Tag.txt`" 2>&1"; $fc = $LASTEXITCODE
    New-Item $stop -ItemType File | Out-Null; if (-not $h.WaitForExit(20000)) { cmd /c "taskkill /PID $($h.Id) /T /F > nul 2>&1" }; Start-Sleep 2; Get-CimInstance Win32_Process -Filter "Name='python.exe'" | Where-Object { $_.CommandLine -match "ppk_hold" } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force }; Remove-Item $stop -ErrorAction SilentlyContinue
    if ($fp -or $fc) { throw "flash failed for $c (P=$fp C=$fc)" }
    "flashed $c"; Start-Sleep 3

    $secs = $(if ($Seconds) { $Seconds } else { 15 + [int]($Runs * 1.2) })
    & $py -I "$Q\tools\ppk_capture.py" --out "$E\energy_cfg$c$Tag" --seconds $secs --tail 2 --reset --nrfutil $nu --vdd $Vdd --label "$c$Tag"
}

