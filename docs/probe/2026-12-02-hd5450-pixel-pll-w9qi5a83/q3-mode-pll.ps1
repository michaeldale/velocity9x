param([int[]]$Modes = @(4, 5, 3))
# For each Quake 3 r_mode: switch, wait, dump the PLLs, count the clock 60 s.
$env:V9XSIGN = 'C:\everything\v9x-remote-agent\build\tools\v9xsign.exe'
$ctl = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$here = 'C:\Users\michael\AppData\Local\Temp\claude\f001bc2e0422c670\c513b3e4-2f0b-4e88-9a4c-ca210cb7e512\scratchpad\hsw5450'
foreach ($m in $Modes) {
    & $ctl input -Address 10.0.1.254 -Sequence "type ``; delay 800; type r_mode $m; key enter; delay 300; type vid_restart; key enter" | Out-Null
    Start-Sleep -Seconds 20
    & (Join-Path $here 'run-egae.ps1') -Mode pll -Tag "pll-rmode$m" | Select-String -Pattern '^PLL\.004(0[048]|18|4[048])|_TOTAL' | ForEach-Object Line
    & (Join-Path $here 'run-egae.ps1') -Mode 'rate /ms:60000' -Tag "rate-rmode$m" | Select-String -Pattern 'Total=|Frames|Milliseconds|ClockKHz' | ForEach-Object Line
    "---- r_mode $m done"
}
