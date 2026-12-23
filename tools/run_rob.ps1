param(
    # short name of the condition, e.g. base, wifi, weak20, weak20_wifi, weak40, weak40_wifi
    [Parameter(Mandatory)] [string]$Cond,
    # radio output power on BOTH boards: 0 (default firmware), -20 or -40 dBm
    [ValidateSet(0, -20, -40)] [int]$Tx = 0,
    # free-text bench notes saved with the run: distance, Wi-Fi on/off, what is streaming, obstacles
    [string]$Note = "",
    [int]$Runs = 30,
    # longest capture; the run stops earlier when the central prints ALL DONE. A very weak link needs
    # ~20 s per attempt (timeouts, reconnects), so 30 attempts can take 10+ minutes.
    [int]$Seconds = 900,
    # also run a second pass with both serial consoles (peripheral-side radio counts too)
    [switch]$Consoles,
    [switch]$BuildOnly
)
# Packet-loss / interference test, one condition: setting C (MTU 247, DLE, 1M PHY, 50 ms), the thesis
# baseline crypto, plus per-handshake link-layer radio counts (configs/rf_stats.conf) and the chosen TX power.
# The central reconnects after a dropped link and keeps going until $Runs handshakes were attempted, so
# completion rate = OK / attempted. Energy per handshake comes from the PPK2 on the peripheral, as before.
# Wiring: the normal energy wiring (peripheral powered by the PPK2 on P22, cap off, D0 -> P1.08, D1 -> P1.07).
$ErrorActionPreference = "Stop"
$Q = Split-Path $PSScriptRoot -Parent
$R = "$Q\logs\rob"; New-Item -ItemType Directory -Force $R | Out-Null
$extra = @("rf_stats.conf")
if ($Tx -eq -20) { $extra += "tx_m20.conf" } elseif ($Tx -eq -40) { $extra += "tx_m40.conf" }
# never overwrite an earlier run of the same condition: a repeat is saved as <cond>_r2, _r3, ...
if (-not $BuildOnly -and (Test-Path "$R\energy_cfgC_rob_$Cond.csv")) {
    $n = 2; while (Test-Path "$R\energy_cfgC_rob_${Cond}_r$n.csv") { $n++ }
    $Cond = "${Cond}_r$n"; "earlier run kept; this repeat is saved as $Cond"
}
$tag = "_rob_$Cond"

# record the condition before measuring (one line per run, kept even if the run fails)
$cfile = "$R\conditions.csv"
if (-not (Test-Path $cfile)) { "time,cond,tx_dbm,runs,note" | Set-Content -Encoding ascii $cfile }
if (-not $BuildOnly) {
    "$(Get-Date -Format s),$Cond,$Tx,$Runs,`"$($Note -replace '"', "'")`"" | Add-Content -Encoding ascii $cfile
}

# pass 1: energy + central console (stops at ALL DONE; at most 8 minutes)
$args1 = @{ Cfgs = @("C"); Runs = $Runs; Extra = $extra; Tag = $tag; Seconds = $Seconds; OutDir = $R }
if ($BuildOnly) { $args1.BuildOnly = $true }
& "$Q\tools\run_energy.ps1" @args1

# pass 2 (optional): both consoles, peripheral powered from the PPK2
if ($Consoles -and -not $BuildOnly) {
    & "$Q\tools\run_hs.ps1" -Cfg C -Runs $Runs -Extra $extra -Tag "rob_${Cond}_consoles" -Hold -Seconds $Seconds
    Move-Item -Force "$Q\logs\rob_${Cond}_consoles.txt", "$Q\logs\rob_${Cond}_consoles.csv" $R
}
if (-not $BuildOnly) {
    $py = "C:\ncs\toolchains\5f5ef0cea0\opt\bin\python.exe"
    & $py -I "$Q\tools\summarize_rob.py" $R
}
