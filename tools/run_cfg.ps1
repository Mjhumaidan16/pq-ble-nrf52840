param(
    [Parameter(Mandatory)] [ValidateSet("A","B","C","D")] [string]$Cfg,
    [int]$Runs = 3, [int]$Seconds = 25, [switch]$NoBuild, [switch]$NoFlash
)
# Build + flash + run one test configuration on both boards.
# Peripheral = SN 1050207830 (COM6), central = SN 1050221870 (COM8).
$ErrorActionPreference = "Stop"
$Q = Split-Path $PSScriptRoot -Parent
. "$Q\tools\ncs_env.ps1"
$env:ZEPHYR_BASE = "C:\ncs\v3.4.3\zephyr"
$nu = (Get-Command nrfutil).Source
$boards = @{ peripheral = "1050207830"; central = "1050221870" }
New-Item -ItemType Directory -Force "$Q\logs" | Out-Null
Push-Location C:\ncs\v3.4.3
try {
    foreach ($app in "peripheral", "central") {
        $b = "$Q\build\${app}_$Cfg"
        if (-not $NoBuild) {
            cmd /c "west build -p always -b nrf52840dk/nrf52840 -s `"$Q\$app`" -d `"$b`" -- -DEXTRA_CONF_FILE=`"$Q\configs\cfg_$Cfg.conf`" > `"$Q\logs\build_${app}_$Cfg.txt`" 2>&1"
            if ($LASTEXITCODE) { throw "build $app $Cfg failed, see logs\build_${app}_$Cfg.txt" }
            $mem = Select-String -Path "$Q\logs\build_${app}_$Cfg.txt" -Pattern '^\s+(FLASH|RAM):' | ForEach-Object { $_.Line.Trim() }
            "build $app $Cfg OK  $($mem -join ' | ')"
        }
        if (-not $NoFlash) {
            cmd /c "west flash -d `"$b`" --dev-id $($boards[$app]) > `"$Q\logs\flash_${app}_$Cfg.txt`" 2>&1"
            if ($LASTEXITCODE) { throw "flash $app $Cfg failed, see logs\flash_${app}_$Cfg.txt" }
            "flash $app -> $($boards[$app]) OK"
        }
    }
} finally { Pop-Location }
for ($i = 1; $i -le $Runs; $i++) {
    $out = "$Q\logs\step6_cfg_${Cfg}_run$i.txt"
    $lines = & "$Q\tools\dual_capture.ps1" -Nrfutil $nu -Seconds $Seconds -OutFile $out
    "--- cfg $Cfg run $i ($out)"
    $lines | Select-String -Pattern '\[(P|C)\] (LINK|RX|TX|RESULT|PHY|DLE|MTU)' | ForEach-Object { $_.Line }
}
