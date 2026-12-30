# The normal package as a user has it: without VelocityCore, then with it put
# in while Windows runs, then switched off. No other setting.
$c='C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'; $h=@{Host='10.0.1.254';ConnectTimeoutSeconds=30}; $o=$PSScriptRoot; $w='C:\everything\velocity9x-wt\softqueue'
function J([string]$v,[hashtable]$a=@{}){ $r=& $c $v @a @h -Json 2>$null | Select-Object -Last 1; if($r){ try{ return ($r|ConvertFrom-Json) }catch{} }; $null }
function Report { (J 'hash' @{Path='C:\V9XDIAG\V9XVC.INI'}).Sha256 }
function Game([string]$tag){ & "$o\still.ps1" -Tag $tag -Demos 3 }
$before=Report
'== without VelocityCore'; "VELCORE.VXD there: $((J 'stat' @{Path='C:\WINDOWS\SYSTEM\VELCORE.VXD'}).Exists)"
Game 'nov'; "report file touched: $((Report) -ne $before)"
'== VelocityCore installed, no restart'
$r=J 'exec' @{Application='C:\VCTRIAL\VC013\VCSETUP.EXE';Arguments='/driver';WorkingDirectory='C:\VCTRIAL\VC013';WaitForExit=$true;WaitSeconds=90}; "VCSETUP exit=$($r.ExitCode)"
Game 'withv'
$d='C:\V9XREL'
$r=J 'exec' @{Application="$d\V9XD32P.EXE";WorkingDirectory=$d;WaitForExit=$true;WaitSeconds=100}; & $c get -Source 'C:\V9XDIAG\V9XD32.TXT' -Destination "$o\withv-V9XD32.TXT" @h | Out-Null
Select-String "$o\withv-V9XD32.TXT" -Pattern '^(T20Ok|T20Expected|T20FarRepeatOk|T21Result|T22[AX]Ok|T1[2-6]Result|T25Result)' | ForEach-Object Line
'== switched off by VelocityCore=0'
$latin=[Text.Encoding]::GetEncoding(28591); $base=$latin.GetString([IO.File]::ReadAllBytes("$w\build\census-work\SYSTEM.INI"))
[IO.File]::WriteAllBytes("$o\SYSTEM-off.INI",$latin.GetBytes($base.Replace("DebugOutput=1`r`n","DebugOutput=1`r`nVelocityCore=0`r`n")))
& $c put -Source "$o\SYSTEM-off.INI" -Destination 'C:\WINDOWS\SYSTEM.INI' @h | Out-Null
Game 'offv'
& $c put -Source "$w\build\census-work\SYSTEM.INI" -Destination 'C:\WINDOWS\SYSTEM.INI' @h | Out-Null
