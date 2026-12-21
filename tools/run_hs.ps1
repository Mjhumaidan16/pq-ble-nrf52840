param(
    [Parameter(Mandatory)] [ValidateSet("A","B","C","D","L")] [string]$Cfg,
    [int]$Runs = 30, [int]$Fault = 0, [string]$Tag = "", [int]$Seconds = 0,
    [switch]$NoBuild, [switch]$NoFlash,
    # extensions: extra conf files from configs/ for both apps; -Hold powers the peripheral from the PPK2
    [string[]]$Extra = @(), [switch]$Hold
)
# Step 8-10: build + flash both boards for one configuration, run $Runs X-Wing
# handshakes on one connection, save the raw dual-console log and a merged CSV.
# Peripheral = SN 1050207830 (COM6), central = SN 1050221870 (COM8).
$ErrorActionPreference = "Stop"
$Q = Split-Path $PSScriptRoot -Parent
. "$Q\tools\ncs_env.ps1"
$env:ZEPHYR_BASE = "C:\ncs\v3.4.3\zephyr"
$nu = (Get-Command nrfutil).Source
$boards = @{ peripheral = "1050207830"; central = "1050221870" }
if (-not $Tag) { $Tag = "hs_cfg$Cfg" + $(if ($Fault) { "_fault$Fault" } else { "" }) }
New-Item -ItemType Directory -Force "$Q\logs" | Out-Null
$py = "C:\ncs\toolchains\5f5ef0cea0\opt\bin\python.exe"
$stop = "$Q\logs\.stop_hold_hs"; Remove-Item $stop -ErrorAction SilentlyContinue
$h = $null
if ($Hold) {
    for ($try = 0; $try -lt 5; $try++) {
        $h = Start-Process -FilePath $py -ArgumentList "-I `"$Q\tools\ppk_hold.py`" `"$stop`" 1200" -NoNewWindow -PassThru
        Start-Sleep 3
        if (-not $h.HasExited) { break }
        "PPK2 busy, retrying"; Start-Sleep 5
    }
    if ($h.HasExited) { throw "could not hold PPK2 power" }
}
Push-Location C:\ncs\v3.4.3
try {
    foreach ($app in "peripheral", "central") {
        $b = "$Q\build\hs_${app}_$Cfg" + $(if ($Extra.Count) { "_$Tag" } else { "" })
        $xc = ($Extra | ForEach-Object { ";$Q\configs\$_" }) -join ""
        if (-not $NoBuild) {
            cmd /c "west build -p always -b nrf52840dk/nrf52840 -s `"$Q\$app`" -d `"$b`" -- -DEXTRA_CONF_FILE=`"$Q\configs\cfg_$Cfg.conf$xc`" -DCONFIG_PQBLE_RUNS=$Runs -DCONFIG_PQBLE_FAULT=$Fault > `"$Q\logs\build_hs_${app}_$Cfg.txt`" 2>&1"
            if ($LASTEXITCODE) { throw ("build $app $Cfg failed, last lines of logs\build_hs_${app}_$Cfg.txt:`n" + ((Get-Content "$Q\logs\build_hs_${app}_$Cfg.txt" -Tail 15) -join "`n")) }
            $mem = Select-String -Path "$Q\logs\build_hs_${app}_$Cfg.txt" -Pattern '^\s+(FLASH|RAM):' | ForEach-Object { $_.Line.Trim() }
            "build $app $Cfg OK  $($mem -join ' | ')"
        }
        if (-not $NoFlash) {
            cmd /c "west flash -d `"$b`" --dev-id $($boards[$app]) > `"$Q\logs\flash_hs_${app}_$Cfg.txt`" 2>&1"
            if ($LASTEXITCODE) { throw "flash $app $Cfg failed, see logs\flash_hs_${app}_$Cfg.txt" }
            "flash $app -> $($boards[$app]) OK"
        }
    }
} finally { Pop-Location }

if (-not $Seconds) { $Seconds = 30 + [int]($Runs * 2.5) }
$raw = "$Q\logs\$Tag.txt"
try {
    $lines = & "$Q\tools\dual_capture.ps1" -Nrfutil $nu -Seconds $Seconds -OutFile $raw -StopPattern 'C\| \[C\] ALL DONE' -StopDelayMs 2500
} finally {
    if ($h) { New-Item $stop -ItemType File -Force | Out-Null; if (-not $h.WaitForExit(20000)) { Stop-Process -Id $h.Id -Force }; Remove-Item $stop -ErrorAction SilentlyContinue }
}

# merge CSV_C and CSV_P rows by run id
$crow = @{}; $prow = @{}; $chdr = $null; $phdr = $null
foreach ($l in $lines) {
    if ($l -match 'C\| CSV_C,(.*)$') { $v = $Matches[1]; if ($v -like 'cfg,*') { $chdr = $v } else { $crow[[int]($v.Split(',')[1])] = $v } }
    elseif ($l -match 'P\| CSV_P,(.*)$') { $v = $Matches[1]; if ($v -like 'run,*') { $phdr = $v } else { $prow[[int]($v.Split(',')[0])] = $v } }
}
if (-not $chdr) { $chdr = "cfg,run,ok,abort,att_mtu,frag,ll_tx,ll_rx,phy,interval_us,encaps_cyc,kdf_cyc,verify_cyc,rng_cyc,pk_wait_us,pk_rx_us,pk_frags,ct_frags,ct_queue_us,confirm_wait_us,e2e_us" }
if (-not $phdr) { $phdr = "run,ok,abort,att_mtu,frag,keygen_cyc,decaps_cyc,kdf_cyc,verify_cyc,rng_cyc,ct_rx_us,ct_frags,e2e_us,pk_frags" }
$out = @($chdr + "," + (($phdr.Split(',') | ForEach-Object { "p_$_" }) -join ","))
foreach ($r in ($crow.Keys | Sort-Object)) {
    $p = if ($prow.ContainsKey($r)) { $prow[$r] } else { (@("") * $phdr.Split(',').Count) -join "," }
    $out += $crow[$r] + "," + $p
}
$csv = "$Q\logs\$Tag.csv"
$out | Set-Content -Encoding ascii $csv
$ok = ($crow.Values | Where-Object { $_.Split(',')[2] -eq '1' }).Count
$pok = ($prow.Values | Where-Object { $_.Split(',')[1] -eq '1' }).Count
"cfg $Cfg fault $Fault : central rows $($crow.Count), ok $ok ; peripheral rows $($prow.Count), ok $pok"
"raw: $raw"; "csv: $csv"
$lines | Select-String -Pattern '\[(C|P)\] (LINK|SUMMARY|HS run=\d+ FAIL)|STACK,|disconnected' | ForEach-Object { $_.Line }
