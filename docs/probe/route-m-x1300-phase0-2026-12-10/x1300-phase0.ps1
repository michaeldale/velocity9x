$c = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$r = 'M-5CAPM3'
$out = 'C:\everything\velocity9x\docs\probe\route-m-x1300-phase0-2026-12-10'
New-Item -ItemType Directory -Force $out | Out-Null
& $c -Relay $r put -Source 'C:\everything\velocity9x\build\rv515-mmio-probe\v9xrvmm.exe' -Destination 'C:\V9XRVMM.EXE' -Json | Out-Null
$old = Join-Path $out 'RVMM-previous.VXD'
if (-not (Test-Path $old)) { & $c -Relay $r get -Source 'C:\WINDOWS\SYSTEM\RVMM.VXD' -Destination $old -Json | Out-Null }
& $c -Relay $r put -Source 'C:\everything\velocity9x\build\rv515-mmio-probe\rvmm.vxd' -Destination 'C:\WINDOWS\SYSTEM\RVMM.VXD' -Json | Out-Null
& $c -Relay $r exec -Application 'C:\V9XRVMM.EXE' -Arguments '/rom' -WaitForExit -WaitSeconds 120 -Json | Out-Null
& $c -Relay $r get -Source 'C:\V9XDIAG\V9XRVMM.INI' -Destination (Join-Path $out 'V9XRVMM-rom.INI') -Json | Out-Null
& $c -Relay $r get -Source 'C:\V9XDIAG\V9XROM.BIN' -Destination (Join-Path $out 'V9XROM.BIN') -Json | Out-Null
& $c -Relay $r get -Source 'C:\V9XDIAG\V9XBOOT.INI' -Destination (Join-Path $out 'V9XBOOT.INI') -Json | Out-Null
& $c -Relay $r get -Source 'C:\V9XDIAG\V9XMODES.INI' -Destination (Join-Path $out 'V9XMODES.INI') -Json | Out-Null
Get-ChildItem $out | Select-Object Name, Length | Format-Table -AutoSize | Out-String
