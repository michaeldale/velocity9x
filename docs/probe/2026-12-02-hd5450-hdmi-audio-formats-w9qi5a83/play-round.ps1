param([switch]$Upload, [string[]]$Names, [string]$Player = 'sndrec')
# Play each test WAV on the 4570 once, logging when each started relative
# to the call, for matching against the OBS recording.
$ErrorActionPreference = 'Stop'
$env:V9XSIGN = 'C:\everything\v9x-remote-agent\build\tools\v9xsign.exe'
$ctl = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$a = @{ Address = '10.0.1.254' }
$local = 'C:\Users\michael\AppData\Local\Temp\claude\f001bc2e0422c670\c513b3e4-2f0b-4e88-9a4c-ca210cb7e512\scratchpad\hsw5450\formats\wav'
if ($Upload) {
    & $ctl mkdir @a -Path 'C:\V9XDIAG\FMT' | Out-Null
    foreach ($file in Get-ChildItem $local -Filter *.WAV) {
        & $ctl put @a -Source $file.FullName -Destination "C:\V9XDIAG\FMT\$($file.Name)" | Out-Null
    }
    'uploaded'
}
if (-not $Names) {
    $Names = (Get-ChildItem $local -Filter *.WAV | Sort-Object Name).BaseName
}
$t0 = Get-Date
foreach ($name in $Names) {
    $path = "C:\V9XDIAG\FMT\$name.WAV"
    if ($Player -eq 'mplayer') {
        & $ctl exec @a -Application 'C:\WINDOWS\MPLAYER.EXE' -Arguments "/play /close $path" -Detach | Out-Null
        "{0,6:N1} {1} mplayer" -f ((Get-Date) - $t0).TotalSeconds, $name
        Start-Sleep 9
        continue
    }
    & $ctl exec @a -Application 'C:\WINDOWS\SNDREC32.EXE' -Arguments $path -Detach | Out-Null
    $window = $null
    for ($try = 0; $try -lt 10 -and -not $window; ++$try) {
        Start-Sleep 1
        $window = (& $ctl windows @a -Json | ConvertFrom-Json).Windows |
            Where-Object { $_.Class -eq 'SoundRec' } | Select-Object -First 1
    }
    if (-not $window) { "$name no window"; continue }
    # Play sits at (137, 131) inside the window (measured at 640x480).
    $x = $window.X + 137
    $y = $window.Y + 131
    & $ctl input @a -Sequence "move $x,$y; click left" | Out-Null
    "{0,6:N1} {1} play" -f ((Get-Date) - $t0).TotalSeconds, $name
    Start-Sleep 8
    & $ctl close-window @a -Title $window.Title | Out-Null
    Start-Sleep 1
}
"{0,6:N1} end" -f ((Get-Date) - $t0).TotalSeconds
