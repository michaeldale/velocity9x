# Does a registry repair of the 16-colour trap survive a normal Windows
# restart while vga.drv is running? Measured on the 86Box clone.
#   1. set 16 / 800,600, reset, confirm our driver enabled at 800x600x16;
#   2. set 4 / 640,480 (what Windows writes after a refused Enable), reset,
#      confirm our driver did not load (V9XBOOT.INI BootId unchanged);
#   3. under vga.drv write 16 / 800,600 back, then `reboot` (ExitWindowsEx,
#      the normal restart path), and read the values and the driver again.
param([int]$Port = 9879)
$c = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$key = 'HKLM\Config\0001\Display\Settings'

function Read-Settings([string]$label) {
    $r = & $c -Port $Port reg -Key $key -Json | Out-String | ConvertFrom-Json
    $bpp = ($r.Values | Where-Object { $_.Name -eq 'BitsPerPixel' }).Data
    $res = ($r.Values | Where-Object { $_.Name -eq 'Resolution' }).Data
    Write-Output "$label : BitsPerPixel='$bpp' Resolution='$res'"
}
function Read-Driver([string]$label) {
    $text = & $c -Port $Port cat -Path 'C:\V9XDIAG\V9XBOOT.INI' 2>$null | Out-String
    $lines = $text -split "`r?`n" | Where-Object { $_ -match '^(Stage|BootId|Surface)=' }
    Write-Output "$label : $($lines -join ' | ')"
}
function Set-Mode([string]$bpp, [string]$res) {
    & $c -Port $Port reg -Set -Key $key -Name 'BitsPerPixel' -String $bpp -Json | Out-Null
    & $c -Port $Port reg -Set -Key $key -Name 'Resolution' -String $res -Json | Out-Null
}
function Restart-Guest([string]$verb) {
    $before = (& $c -Port $Port info -Json | Out-String | ConvertFrom-Json).BootCounter
    & $c -Port $Port $verb -Json | Out-Null
    $deadline = (Get-Date).AddMinutes(6)
    do {
        Start-Sleep -Seconds 10
        $i = $null
        try { $i = & $c -Port $Port info -Json 2>$null | Out-String | ConvertFrom-Json } catch {}
    } while ((-not $i -or $i.BootCounter -eq $before -or -not $i.DesktopReady) -and (Get-Date) -lt $deadline)
    Write-Output "$verb : boot $before -> $($i.BootCounter), desktop $($i.DesktopReady), screen $($i.ScreenWidth)x$($i.ScreenHeight)"
}

Set-Mode '16' '800,600'
Restart-Guest 'reset'
Read-Settings '1 known state'
Read-Driver '1 driver'

Set-Mode '4' '640,480'
Restart-Guest 'reset'
Read-Settings '2 trapped'
Read-Driver '2 driver (BootId unchanged = not loaded)'

Set-Mode '16' '800,600'
Read-Settings '3 repaired under vga.drv'
Restart-Guest 'reboot'
Read-Settings '3 after normal restart'
Read-Driver '3 driver'
