# Pixie on 3DCIF, Quake 2 full screen, and Half-Life on Direct3D.
$c='C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'; $h=@{Host='10.0.1.254';ConnectTimeoutSeconds=30}; $o=$PSScriptRoot; $w='C:\everything\velocity9x-wt\softqueue'
function J([string]$v,[hashtable]$a=@{}){ $r=& $c $v @a @h -Json 2>$null | Select-Object -Last 1; if($r){ try{ return ($r|ConvertFrom-Json) }catch{} }; $null }
function Counts { ((J 'cat' @{RemotePath='C:\V9XDIAG\V9XVC.INI'}).Text -split "`r?`n" | Where-Object {$_ -match '^(Running|Shared|SharedTriangles|Small|Unreachable|StorageBytes|Lost)='}) -join ' ' }
$dll='C:\3DCIF\PIXIE\ATI3DCIF.DLL'; $keep="$o\pixie-ATI3DCIF-before.DLL"
if (-not (Test-Path $keep)) { & $c get -Source $dll -Destination $keep @h | Out-Null }
$was=(J 'hash' @{Path=$dll}).Sha256
if ($was -ne (Get-FileHash $keep).Hash) { throw 'backup of the DLL does not match' }
& $c put -Source "$w\build\vbe-gl\ATI3DCIF.DLL" -Destination $dll @h | Out-Null
$old=(J 'hash' @{Path='C:\V9XDIAG\V9XVC.INI'}).Sha256
$null=J 'exec' @{Application='C:\3DCIF\PIXIE\PIXIE.EXE';WorkingDirectory='C:\3DCIF\PIXIE';Detach=$true}
Start-Sleep 14; foreach($i in 0,1){ $null=J 'screenshot' @{OutFile="$o\pixie-$i.png"} }
$null=J 'input' @{Sequence='key ESCAPE'}; Start-Sleep 5
"pixie left running: $([bool]@((J 'ps').Processes | Where-Object { $_.Name -match 'PIXIE' }).Count)"
"pixie report new: $((J 'hash' @{Path='C:\V9XDIAG\V9XVC.INI'}).Sha256 -ne $old)  $(Counts)"
& $c put -Source $keep -Destination $dll @h | Out-Null
"pixie DLL back: $((J 'hash' @{Path=$dll}).Sha256 -eq $was)"
$null=J 'display' @{Restore=$true}
& "$o\q2full.ps1" -Tag 'gl-full' -Driver opengl32
$null=J 'display' @{Restore=$true}
& "$o\still.ps1" -Tag 'hl-after' -Demos 2
