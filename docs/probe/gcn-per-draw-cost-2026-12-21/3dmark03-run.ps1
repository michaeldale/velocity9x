$ErrorActionPreference = 'Continue'
$ctl = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$h = '10.0.1.202'
$out = 'C:\Users\michael\AppData\Local\Temp\claude\s\524369141147\scratchpad\m03'
$exe = 'C:\Program Files\Futuremark\3DMark03\3DMark03.exe'
function Say($m) { "[{0:HH:mm:ss}] {1}" -f (Get-Date), $m }
function Ctl { & $ctl @args -EndpointHost $h -Port 9869 }

Say 'V9XD9 full run (main probe)'
Ctl put -Source 'C:\everything\velocity9x\build\d3d9-probe\V9XD9.EXE' -Destination 'C:\V9XDIAG\V9XD9.EXE' -Force | Out-Null
Ctl exec -Application 'C:\V9XDIAG\V9XD9.EXE' -TimeoutSeconds 300 -Json | Out-Null
Start-Sleep -Seconds 5
Ctl get -Source 'C:\V9XDIAG\V9XD9.TXT' -Destination (Join-Path $out 'V9XD9.TXT') | Out-Null
(Get-Content (Join-Path $out 'V9XD9.TXT')) | Select-String '^Result|PASS=|FAIL=' | Select-Object -Last 3

Say 'desktop to 1920x1080x32'
Ctl exec -Application 'C:\V9XMSW.EXE' -Arguments '/set:1920x1080x32' -TimeoutSeconds 60 -Json | Out-Null
Say 'start 3DMark03'
Ctl exec -Application $exe -WorkingDirectory 'C:\Program Files\Futuremark\3DMark03' -Detach -Json | Out-Null
Start-Sleep -Seconds 45
Ctl input -Sequence 'move 1066,640; click left' | Out-Null
Start-Sleep -Seconds 6
Ctl input -Sequence 'move 735,657; click left' | Out-Null
$done = $false
for ($i = 0; $i -lt 25; $i++) {
    Start-Sleep -Seconds 60
    $w = Ctl windows | Out-String
    if ($w -match '3DMark Score') { $done = $true; Say "score window after $($i+1) min"; break }
}
Ctl screenshot -OutFile (Join-Path $out 'score.png') | Out-Null
Ctl kill -Name '3DMARK03.EXE' -RestoreDisplay | Out-Null
Start-Sleep -Seconds 5
Ctl exec -Application 'C:\V9XMSW.EXE' -Arguments '/set:1920x1080x16' -TimeoutSeconds 60 -Json | Out-Null
Ctl get -Source 'C:\V9XDIAG\V9XD7.LOG' -Destination (Join-Path $out 'V9XD7.LOG') | Out-Null
Say "done=$done"
(Get-Content (Join-Path $out 'V9XD7.LOG')) | Select-String 'dx9-fetch' | Select-Object -Last 30
