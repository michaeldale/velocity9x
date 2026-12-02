# Play the two real-world files on the 4570: FISH.WAV in Media Player (MCI),
# SNIPPET.MP3 in Windows Media Player 6.4 (DirectShow). Sample the HD Audio
# stream format during each, and log start times.
$ErrorActionPreference = 'Stop'
$env:V9XSIGN = 'C:\everything\v9x-remote-agent\build\tools\v9xsign.exe'
$ctl = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$a = @{ Address = '10.0.1.254' }
$out = 'C:\Users\michael\AppData\Local\Temp\claude\f001bc2e0422c670\c513b3e4-2f0b-4e88-9a4c-ca210cb7e512\scratchpad\hsw5450\formats'
$runs = @(
    @{ Name = 'FISH'; App = 'C:\WINDOWS\MPLAYER.EXE'; Args = '/play /close C:\V9XDIAG\FMT\FISH.WAV'; Seconds = 95 },
    @{ Name = 'SNIPPET'; App = 'C:\Program Files\Windows Media Player\mplayer2.exe'; Args = '/play /close C:\V9XDIAG\FMT\SNIPPET.MP3'; Seconds = 66 }
)
$t0 = Get-Date
foreach ($run in $runs) {
    & $ctl exec @a -Application $run.App -Arguments $run.Args -Detach | Out-Null
    $start = Get-Date
    "{0,6:N1} {1} start" -f ($start - $t0).TotalSeconds, $run.Name
    Start-Sleep 5
    & $ctl exec @a -Application 'C:\V9XDIAG\EGAU\V9XRNHD.EXE' -WorkingDirectory 'C:\V9XDIAG\EGAU' -TimeoutSeconds 60 | Out-Null
    & $ctl get @a -Source 'C:\V9XDIAG\V9XRNHD.INI' -Destination (Join-Path $out "RNHD-$($run.Name).INI") | Out-Null
    $fmt = (Get-Content (Join-Path $out "RNHD-$($run.Name).INI") | Where-Object { $_ -match '^Fmt=' })
    "       $($run.Name) $fmt"
    $windows = (& $ctl windows @a -Json | ConvertFrom-Json).Windows | Where-Object { $_.Title -like '*Media Player*' }
    $windows | ForEach-Object { "       window: $($_.Title) | $($_.Class)" }
    $left = $run.Seconds - ((Get-Date) - $start).TotalSeconds
    if ($left -gt 0) { Start-Sleep -Seconds ([int]$left) }
    $windows = (& $ctl windows @a -Json | ConvertFrom-Json).Windows | Where-Object { $_.Title -like '*Media Player*' }
    $windows | ForEach-Object { "       still open: $($_.Title) | $($_.Class)" }
}
"{0,6:N1} end" -f ((Get-Date) - $t0).TotalSeconds
