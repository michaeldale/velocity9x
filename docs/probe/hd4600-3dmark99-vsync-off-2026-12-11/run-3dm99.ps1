# 3DMark 99 Max default benchmark on the 4570 with vsync off (VSync=2),
# to check the Gen7 render workarounds (hsw_wa.c) on the HD 4600.
# SYSTEM.INI is saved first and put back byte for byte afterwards.
param([string]$Out = 'C:\everything\velocity9x\docs\probe\hd4600-3dmark99-vsync-off-2026-12-11')
$c = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$t = '10.0.1.254'
New-Item -ItemType Directory -Force $Out | Out-Null
$orig = Join-Path $Out 'SYSTEM-before.INI'

if (-not (Test-Path $orig)) {
    & $c -Target $t get -Source 'C:\WINDOWS\SYSTEM.INI' -Destination $orig -Json | Out-Null
}
$text = [IO.File]::ReadAllText($orig, [Text.Encoding]::GetEncoding(1252))
if ($text -notmatch "(?m)^VSync=0\r?$") { throw 'SYSTEM.INI has no VSync=0 line' }
$off = $text -replace "(?m)^VSync=0(\r?)$", 'VSync=2$1'
$offPath = Join-Path $env:TEMP 'v9x-system-vsync2.ini'
[IO.File]::WriteAllText($offPath, $off, [Text.Encoding]::GetEncoding(1252))
& $c -Target $t put -Source $offPath -Destination 'C:\WINDOWS\SYSTEM.INI' -Json | Out-Null
Write-Output ((& $c -Target $t cat -Path 'C:\WINDOWS\SYSTEM.INI' | Out-String) -split "`r?`n" | Where-Object { $_ -match '^VSync=' })

& $c -Target $t exec -Application 'C:\Program Files\3DMark 99 Max\3dmark.exe' -WorkingDirectory 'C:\Program Files\3DMark 99 Max' -Detach -Json | Out-Null
Write-Output 'started'
