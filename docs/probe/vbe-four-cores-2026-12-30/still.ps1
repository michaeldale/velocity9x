# The spawn view, frozen, and optionally timed demos in the same session.
param([string]$Tag, [int]$Demos = 0)
$c='C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'; $h=@{Host='10.0.1.254';ConnectTimeoutSeconds=30}; $o=$PSScriptRoot
function J([string]$v,[hashtable]$a=@{}){ $r=& $c $v @a @h -Json 2>$null | Select-Object -Last 1; if($r){ try{ return ($r|ConvertFrom-Json) }catch{} }; $null }
$null=J 'exec' @{Application='C:\Sierra\Half-Life\hl.exe';Arguments='-d3d -window -w 640 -h 480 -console -condebug';WorkingDirectory='C:\Sierra\Half-Life';Detach=$true}
$null=J 'wait-window' @{Title='Half-Life';WaitSeconds=40}; Start-Sleep 12
$null=J 'input' @{Window='Half-Life';Sequence='move 295,337; click left'}; Start-Sleep 9
for($i=0;$i -lt $Demos;$i++){ $null=J 'input' @{Window='Half-Life';Sequence='type timedemo mwd5; key ENTER'}; Start-Sleep 14 }
if($Demos){ ((J 'cat' @{RemotePath='C:\Sierra\Half-Life\valve\qconsole.log';Tail=40}).Text -split "`n") | Select-String 'fps' | Select-Object -Last $Demos | ForEach-Object { "$Tag $($_.Line.Trim())" } }
$null=J 'input' @{Window='Half-Life';Sequence='type exec v9xh.cfg; key ENTER'}; Start-Sleep 9
$null=J 'input' @{Window='Half-Life';Sequence='key F8; delay 900'}
$null=J 'screenshot' @{OutFile="$o\$Tag-still.png"}
$null=J 'exec' @{Application='C:\V9XDIAG\WCLOSE.EXE';Arguments='HL.EXE';WorkingDirectory='C:\V9XDIAG';TimeoutSeconds=20}; Start-Sleep 4
$t=(J 'cat' @{RemotePath='C:\V9XDIAG\V9XVC.INI'}).Text; "$Tag sharing: "+(($t -split "`r?`n" | Where-Object {$_ -match '^(Running|Shared|SharedTriangles|Small|Unreachable|Lost)='}) -join ' ')
