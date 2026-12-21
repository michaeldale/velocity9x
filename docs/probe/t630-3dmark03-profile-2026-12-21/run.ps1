$ErrorActionPreference = 'Continue'
$ctl = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$h = '10.0.1.202'
$out = 'C:\Users\michael\AppData\Local\Temp\claude\s\524369141147\scratchpad\t630-prof'
$exe = 'C:\Program Files\Futuremark\3DMark03\3DMark03.exe'
function Say($m) { "[{0:HH:mm:ss}] {1}" -f (Get-Date), $m }
function Ctl { & $ctl @args -EndpointHost $h -Port 9869 }

Say 'processes before'
(Ctl ps | Out-String) -split "`n" | Where-Object { $_ -match '3DMARK|V9XPROF' }

Say 'desktop to 1920x1080x32'
Ctl exec -Application 'C:\V9XMSW.EXE' -Arguments '/set:1920x1080x32' -TimeoutSeconds 60 -Json | Out-Null

Say 'put V9XPROF'
Ctl put -Source 'C:\everything\velocity9x\build\profile-probe\V9XPROF.EXE' -Destination 'C:\V9XDIAG\V9XPROF.EXE' -Force | Out-Null

Say 'start 3DMark03 under V9XPROF'
Ctl exec -Application 'C:\V9XDIAG\V9XPROF.EXE' -Arguments ('"' + $exe + '"') -WorkingDirectory 'C:\Program Files\Futuremark\3DMark03' -Detach -Json | Out-String
Start-Sleep -Seconds 45
Ctl windows | Out-String
Say 'Tip Close'
Ctl input -Sequence 'move 1066,640; click left' | Out-Null
Start-Sleep -Seconds 6
Say 'Run 3DMark'
Ctl input -Sequence 'move 735,657; click left' | Out-Null

$done = $false
for ($i = 0; $i -lt 30; $i++) {
    Start-Sleep -Seconds 60
    $w = Ctl windows | Out-String
    if ($w -match '3DMark Score') { $done = $true; Say "score window after $($i+1) min"; break }
    Say "minute $($i+1): no score yet"
}
Ctl screenshot -OutFile (Join-Path $out 'score.png') | Out-Null
Say 'kill 3DMark03'
Ctl kill -Name '3DMARK03.EXE' -RestoreDisplay | Out-String
Ctl wait-file -RemotePath 'C:\V9XDIAG\V9XPROF.TXT' -TimeoutSeconds 120 | Out-Null
Start-Sleep -Seconds 10
Ctl get -RemotePath 'C:\V9XDIAG\V9XPROF.TXT' -Destination (Join-Path $out 'V9XPROF.TXT') | Out-Null
Ctl get -RemotePath 'C:\V9XDIAG\V9XPROF.BIN' -Destination (Join-Path $out 'V9XPROF.BIN') | Out-Null
Say 'desktop back to 1920x1080x16'
Ctl exec -Application 'C:\V9XMSW.EXE' -Arguments '/set:1920x1080x16' -TimeoutSeconds 60 -Json | Out-Null
Get-ChildItem $out | Select-Object Name, Length | Format-Table -AutoSize | Out-String
Say "done=$done"
