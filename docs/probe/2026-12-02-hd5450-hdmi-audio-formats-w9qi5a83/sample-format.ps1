param([Parameter(Mandatory)][string]$Name)
# Open one test WAV, press Play, sample the HD Audio stream's format and
# rate with V9XRNHD while it plays, close it.
$ErrorActionPreference = 'Stop'
$env:V9XSIGN = 'C:\everything\v9x-remote-agent\build\tools\v9xsign.exe'
$ctl = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$a = @{ Address = '10.0.1.254' }
$out = 'C:\Users\michael\AppData\Local\Temp\claude\f001bc2e0422c670\c513b3e4-2f0b-4e88-9a4c-ca210cb7e512\scratchpad\hsw5450\formats'
& $ctl exec @a -Application 'C:\WINDOWS\SNDREC32.EXE' -Arguments "C:\V9XDIAG\FMT\$Name.WAV" -Detach | Out-Null
$window = $null
for ($try = 0; $try -lt 10 -and -not $window; ++$try) {
    Start-Sleep 1
    $window = (& $ctl windows @a -Json | ConvertFrom-Json).Windows |
        Where-Object { $_.Class -eq 'SoundRec' } | Select-Object -First 1
}
& $ctl input @a -Sequence "move $($window.X + 137),$($window.Y + 131); click left" | Out-Null
& $ctl exec @a -Application 'C:\V9XDIAG\EGAU\V9XRNHD.EXE' -WorkingDirectory 'C:\V9XDIAG\EGAU' -TimeoutSeconds 60 | Out-Null
& $ctl get @a -Source 'C:\V9XDIAG\V9XRNHD.INI' -Destination (Join-Path $out "RNHD-$Name.INI") | Out-Null
Start-Sleep 3
& $ctl close-window @a -Title $window.Title | Out-Null
$lines = Get-Content (Join-Path $out "RNHD-$Name.INI")
$t = $lines | Where-Object { $_ -match '^T\d+=.* S0=' }
"$Name Fmt=$(($lines | Where-Object { $_ -match '^Fmt=' }) -replace 'Fmt=','') samples-with-stream=$($t.Count)"
$t | Select-Object -First 3
