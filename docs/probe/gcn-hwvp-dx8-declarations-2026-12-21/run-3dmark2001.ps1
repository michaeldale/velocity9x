$ErrorActionPreference = 'Continue'
$ctl = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$h = '10.0.1.202'
$out = 'C:\Users\michael\AppData\Local\Temp\claude\s\524369141147\scratchpad\dx8'
function Say($m) { "[{0:HH:mm:ss}] {1}" -f (Get-Date), $m }
function Ctl { & $ctl @args -EndpointHost $h -Port 9869 }

Say 'Benchmark'
Ctl input -Sequence 'move 1023,664; click left' | Out-Null
$done = $false
for ($i = 0; $i -lt 30; $i++) {
    Start-Sleep -Seconds 60
    $w = Ctl windows | Out-String
    if ($w -match 'Result|Score|3DMarks') { $done = $true; Say "result window after $($i+1) min"; break }
    if ($w -notmatch '3DMark2001') { Say "3DMark gone after $($i+1) min"; break }
    Say "minute $($i+1)"
}
Ctl windows | Out-String
Ctl screenshot -OutFile (Join-Path $out 'end.png') | Out-Null
Ctl kill -Name '3DMARK2001SE.EXE' -RestoreDisplay | Out-Null
Start-Sleep -Seconds 5
Ctl get -Source 'C:\V9XDIAG\V9XPS.LOG' -Destination (Join-Path $out 'V9XPS.LOG') | Out-Null
Ctl get -Source 'C:\V9XDIAG\V9XHWVP.LOG' -Destination (Join-Path $out 'V9XHWVP.LOG') | Out-Null
Say "done=$done"
