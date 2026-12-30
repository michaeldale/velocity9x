# One boot's timings: Half-Life's mwd5 three times, 3DMark 2000's first scene
# (flips over a fixed stretch, twice), and the row sharer's own counts.
param([string]$Tag)
$c='C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'; $h=@{Host='10.0.1.254';ConnectTimeoutSeconds=30}; $o=$PSScriptRoot
function J([string]$v,[hashtable]$a=@{}){ $r=& $c $v @a @h -Json 2>$null | Select-Object -Last 1; if($r){ try{ return ($r|ConvertFrom-Json) }catch{} }; $null }
function Beat { $null=J 'exec' @{Application='C:\WINDOWS\SYSTEM\V9XTRACE.EXE';Arguments='-beat';WorkingDirectory='C:\V9XDIAG';TimeoutSeconds=30}; $t=(J 'cat' @{RemotePath='C:\V9XDIAG\V9XBEAT.INI'}).Text; [pscustomobject]@{T=[int64][regex]::Match($t,'Tick=(\d+)').Groups[1].Value;F=[int64][regex]::Match($t,'FlipHandled=(\d+)').Groups[1].Value} }
function Sharing([string]$n){ $t=(J 'cat' @{RemotePath='C:\V9XDIAG\V9XVC.INI'}).Text; if($t){ "sharing after $n`: "+(($t -split "`r?`n" | Where-Object {$_ -match '^(Reason|Workers|Running|Shared|SharedTriangles|SpareBatches|SpareLate|Small|Unreachable|Lost|LostResult)='}) -join ' ') } else { "sharing after $n`: no report" } }
"== $Tag $(Get-Date -Format HH:mm:ss)"
$null=J 'exec' @{Application='C:\Sierra\Half-Life\hl.exe';Arguments='-d3d -window -w 640 -h 480 -console -condebug';WorkingDirectory='C:\Sierra\Half-Life';Detach=$true}
$null=J 'wait-window' @{Title='Half-Life';WaitSeconds=40}; Start-Sleep 12
$null=J 'input' @{Window='Half-Life';Sequence='move 295,337; click left'}; Start-Sleep 9
foreach($i in 1..3){ $null=J 'input' @{Window='Half-Life';Sequence='type timedemo mwd5; key ENTER'}; Start-Sleep 20 }
((J 'cat' @{RemotePath='C:\Sierra\Half-Life\valve\qconsole.log';Tail=60}).Text -split "`n") | Select-String 'fps' | Select-Object -Last 3 | ForEach-Object { "Half-Life $($_.Line.Trim())" }
$null=J 'screenshot' @{OutFile="$o\$Tag-hl.png"}
$null=J 'exec' @{Application='C:\V9XDIAG\WCLOSE.EXE';Arguments='HL.EXE';WorkingDirectory='C:\V9XDIAG';TimeoutSeconds=20}; Start-Sleep 5
Sharing 'Half-Life'
while((Beat).T -lt 170000){ Start-Sleep 5 }
$d='C:\Program Files\MadOnion.com\3DMark2000'
foreach($run in 1,2){
    $null=J 'exec' @{Application="$d\3DMark2000.exe";WorkingDirectory=$d;Detach=$true}; $null=J 'wait-window' @{Title='3DMark2000';WaitSeconds=30}
    $ok=$false; for($i=0;$i -lt 8 -and -not $ok;$i++){ $null=J 'input' @{Sequence='move 481,408; click left'}; $ok=[bool](J 'wait-window' @{Title='3DMark - Display Window';WaitSeconds=5}).Success }
    Start-Sleep 14; $a=Beat; Start-Sleep 12; $b=Beat; Start-Sleep 12; $e=Beat
    "3DMark run $run started=$ok  first $([math]::Round(1000.0*($b.F-$a.F)/($b.T-$a.T),2)) then $([math]::Round(1000.0*($e.F-$b.F)/($e.T-$b.T),2)) flips a second ($($e.F-$a.F) in $($e.T-$a.T) ms)"
    $null=J 'kill' @{Name='3DMARK2000.EXE'}; Start-Sleep 4; $null=J 'display' @{Restore=$true}
}
Sharing '3DMark'
"== done $(Get-Date -Format HH:mm:ss)"
