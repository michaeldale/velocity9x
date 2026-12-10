# End to end on the 86Box clone: the 16-colour trap repaired by V9xSyncModes.
#   1. install the s3 package (driver writes Active=, V9XSETP repairs);
#   2. simulate the failed Enable: V9XBOOT.INI Stage=fail-mode-map, as the
#      driver writes it, plus Windows' BitsPerPixel=4 / 640,480; reset;
#   3. under vga.drv the logon Run entry should repair the registry;
#   4. a normal restart should come up on the driver, and its logon clear
#      the repair count.
param([int]$Port = 9879,
      [string]$Package = 'C:\everything\velocity9x\build\win98se-s3',
      [string]$Out = 'C:\everything\velocity9x\docs\probe\mode-trap-repair-2026-12-10')
$c = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$key = 'HKLM\Config\0001\Display\Settings'
New-Item -ItemType Directory -Force $Out | Out-Null

function Info { & $c -Port $Port info -Json | Out-String | ConvertFrom-Json }
function Settings([string]$label) {
    $r = & $c -Port $Port reg -Key $key -Json | Out-String | ConvertFrom-Json
    $bpp = ($r.Values | Where-Object { $_.Name -eq 'BitsPerPixel' }).Data
    $res = ($r.Values | Where-Object { $_.Name -eq 'Resolution' }).Data
    Write-Output "$label settings: BitsPerPixel='$bpp' Resolution='$res'"
}
function IniLines([string]$path, [string]$pattern, [string]$label) {
    $text = & $c -Port $Port cat -Path $path 2>$null | Out-String
    $lines = $text -split "`r?`n" | Where-Object { $_ -match $pattern }
    Write-Output "$label : $($lines -join ' | ')"
}
function Restart-Guest([string]$verb) {
    $before = (Info).BootCounter
    & $c -Port $Port $verb -Json | Out-Null
    $deadline = (Get-Date).AddMinutes(6)
    do {
        Start-Sleep -Seconds 10
        $i = $null
        try { $i = Info } catch {}
    } while ((-not $i -or $i.BootCounter -eq $before -or -not $i.DesktopReady) -and (Get-Date) -lt $deadline)
    Write-Output "$verb : boot $before -> $($i.BootCounter), screen $($i.ScreenWidth)x$($i.ScreenHeight)"
    Start-Sleep -Seconds 30  # the logon Run entry
}

& 'C:\everything\velocity9x\scripts\update-associated-driver.ps1' -PackagePath $Package -ControllerPath $c -Port $Port -ResultsDirectory (Join-Path $Out 'install') | Out-Null
Start-Sleep -Seconds 30
Write-Output "1 installed: boot $((Info).BootCounter), screen $((Info).ScreenWidth)x$((Info).ScreenHeight)"
Settings '1'
IniLines 'C:\V9XDIAG\V9XBOOT.INI' '^Stage=' '1 V9XBOOT'
IniLines 'C:\V9XDIAG\V9XMODES.INI' '^(Build|Active|Display)=' '1 V9XMODES'
IniLines 'C:\V9XDIAG\V9XSYNC.INI' '^(Build|Status|Trap)' '1 V9XSYNC'

$boot = Join-Path $Out 'V9XBOOT-real.INI'
& $c -Port $Port get -Source 'C:\V9XDIAG\V9XBOOT.INI' -Destination $boot -Json | Out-Null
$failed = Join-Path $Out 'V9XBOOT-simulated-fail.INI'
[IO.File]::WriteAllText($failed, ((Get-Content -LiteralPath $boot -Raw) -replace 'Stage=enable-ok', 'Stage=fail-mode-map'), [Text.Encoding]::ASCII)
& $c -Port $Port put -Source $failed -Destination 'C:\V9XDIAG\V9XBOOT.INI' -Json | Out-Null
& $c -Port $Port reg -Set -Key $key -Name 'BitsPerPixel' -String '4' -Json | Out-Null
& $c -Port $Port reg -Set -Key $key -Name 'Resolution' -String '640,480' -Json | Out-Null
Settings '2 trapped'
Restart-Guest 'reset'
Settings '3 after logon under vga.drv'
IniLines 'C:\V9XDIAG\V9XBOOT.INI' '^Stage=' '3 V9XBOOT'
IniLines 'C:\V9XDIAG\V9XSYNC.INI' '^(Status|Trap|Op)' '3 V9XSYNC'

Restart-Guest 'reboot'
Settings '4 after normal restart'
IniLines 'C:\V9XDIAG\V9XBOOT.INI' '^(Stage|Surface)=' '4 V9XBOOT'
IniLines 'C:\V9XDIAG\V9XSYNC.INI' '^(Status|Trap|Op)' '4 V9XSYNC'
& $c -Port $Port get -Source 'C:\V9XDIAG\V9XSYNC.INI' -Destination (Join-Path $Out 'V9XSYNC-after.INI') -Json | Out-Null
& $c -Port $Port get -Source 'C:\V9XDIAG\V9XMODES.INI' -Destination (Join-Path $Out 'V9XMODES-after.INI') -Json | Out-Null
