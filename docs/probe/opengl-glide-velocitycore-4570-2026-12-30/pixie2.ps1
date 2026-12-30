# Pixie on this build without VelocityCore; the PC is restored after.
$env:V9X_AGENT_CTL='C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$c=$env:V9X_AGENT_CTL; $h=@{Host='10.0.1.254';ConnectTimeoutSeconds=30}; $o=$PSScriptRoot; $w='C:\everything\velocity9x-wt\softqueue'
function J([string]$v,[hashtable]$a=@{}){ $r=& $c $v @a @h -Json 2>$null | Select-Object -Last 1; if($r){ try{ return ($r|ConvertFrom-Json) }catch{} }; $null }
"pixie running before: $([bool]@((J 'ps').Processes | Where-Object { $_.Name -match 'PIXIE' }).Count)"
$null=J 'kill' @{Name='PIXIE.EXE'}
& "$w\docs\probe\soft-queue-census-4570\run.ps1" -Step install -Address 10.0.1.254 -Package "$w\build\vbe-gl"
$dll='C:\3DCIF\PIXIE\ATI3DCIF.DLL'; $keep="$o\pixie-ATI3DCIF-before.DLL"
& $c put -Source "$w\build\vbe-gl\ATI3DCIF.DLL" -Destination $dll @h | Out-Null
"VELCORE there: $((J 'stat' @{Path='C:\WINDOWS\SYSTEM\VELCORE.VXD'}).Exists)"
$null=J 'exec' @{Application='C:\3DCIF\PIXIE\PIXIE.EXE';WorkingDirectory='C:\3DCIF\PIXIE';Detach=$true}
Start-Sleep 10; foreach($i in 0..3){ $null=J 'screenshot' @{OutFile="$o\pixie-off$i.png"}; Start-Sleep 3 }
$null=J 'input' @{Sequence='key ESCAPE'}; Start-Sleep 4
& $c put -Source $keep -Destination $dll @h | Out-Null
"pixie DLL back: $((J 'hash' @{Path=$dll}).Sha256 -eq (Get-FileHash $keep).Hash)"
& "$w\docs\probe\soft-queue-census-4570\run.ps1" -Step restore -Address 10.0.1.254
