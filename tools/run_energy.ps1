param(
    [string[]]$Cfgs = @("A","B","C","D","L"), [int]$Runs = 30, [double]$Vdd = 3.0,
    [switch]$BuildOnly, [switch]$NoBuild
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
$E = "$Q\logs\energy"; New-Item -ItemType Directory -Force $E | Out-Null

foreach ($c in $Cfgs) {
    $bp = "$Q\build\en_peripheral_$c"; $bc = "$Q\build\en_central_$c"
    if (-not $NoBuild) {
        Push-Location C:\ncs\v3.4.3
        cmd /c "west build -p always -b nrf52840dk/nrf52840 -s `"$Q\peripheral`" -d `"$bp`" -- `"-DEXTRA_CONF_FILE=$Q\configs\cfg_$c.conf;$Q\configs\energy_noserial.conf`" > `"$E\build_en_peripheral_$c.txt`" 2>&1"
        if ($LASTEXITCODE) { Pop-Location; throw "build peripheral $c failed" }
        cmd /c "west build -p always -b nrf52840dk/nrf52840 -s `"$Q\central`" -d `"$bc`" -- -DEXTRA_CONF_FILE=`"$Q\configs\cfg_$c.conf`" -DCONFIG_PQBLE_RUNS=$Runs > `"$E\build_en_central_$c.txt`" 2>&1"
        if ($LASTEXITCODE) { Pop-Location; throw "build central $c failed" }
        Pop-Location
        "built $c"
    }
    if ($BuildOnly) { continue }

    $stop = "$E\.stop_hold"; Remove-Item $stop -ErrorAction SilentlyContinue
    $h = Start-Process -FilePath $py -ArgumentList "-I `"$Q\tools\ppk_hold.py`" `"$stop`" 300" -NoNewWindow -PassThru
    Start-Sleep 2
    cmd /c "west flash -d `"$bp`" --dev-id 1050207830 > `"$E\flash_en_peripheral_$c.txt`" 2>&1"; $fp = $LASTEXITCODE
    cmd /c "west flash -d `"$bc`" --dev-id 1050221870 > `"$E\flash_en_central_$c.txt`" 2>&1"; $fc = $LASTEXITCODE
    New-Item $stop -ItemType File | Out-Null; $h.WaitForExit(15000) | Out-Null; Remove-Item $stop -ErrorAction SilentlyContinue
    if ($fp -or $fc) { throw "flash failed for $c (P=$fp C=$fc)" }
    "flashed $c"; Start-Sleep 3

    $secs = 15 + [int]($Runs * 1.2)
    & $py -I "$Q\tools\ppk_capture.py" --out "$E\energy_cfg$c" --seconds $secs --tail 2 --reset --nrfutil $nu --vdd $Vdd --label $c
}
