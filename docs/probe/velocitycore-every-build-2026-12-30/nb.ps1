# Netbook: Half-Life mwd5 full screen at 640x480 under several settings, in turn, no restart between.
param([string[]]$Runs = @('off','default','low','off','default'), [int]$Limit = 200)
$c='C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'; $h=@{Host='10.0.1.6';ConnectTimeoutSeconds=40}; $o=$PSScriptRoot; $w='C:\everything\velocity9x-wt\softqueue'
function J([string]$v,[hashtable]$a=@{}){ $r=& $c $v @a @h -Json 2>$null | Select-Object -Last 1; if($r){ try{ return ($r|ConvertFrom-Json) }catch{} }; $null }
$latin=[Text.Encoding]::GetEncoding(28591); $base=$latin.GetString([IO.File]::ReadAllBytes("$w\build\census-work\SYSTEM.INI"))
$lines=@{ off='VelocityCore=0'; default=''; low="VelocityCoreMinPixels=100`r`nVelocityCoreMinTrianglePixels=16" }
foreach($run in $Runs){
    $t=$base; if($lines[$run]){ $t=$base.Replace("DebugOutput=1`r`n","DebugOutput=1`r`n$($lines[$run])`r`n") }
    [IO.File]::WriteAllBytes("$o\nb-SYSTEM.INI",$latin.GetBytes($t)); & $c put -Source "$o\nb-SYSTEM.INI" -Destination 'C:\WINDOWS\SYSTEM.INI' @h | Out-Null
    $null=J 'exec' @{Application='C:\Sierra\Half-Life\hl.exe';Arguments='-d3d -full -w 640 -h 480 -console -condebug';WorkingDirectory='C:\Sierra\Half-Life';Detach=$true}
    $null=J 'wait-window' @{Title='Half-Life';WaitSeconds=60}; Start-Sleep 22
    $null=J 'input' @{Sequence='move 103,192; click left'}; Start-Sleep 14
    $null=J 'input' @{Sequence='type timedemo mwd5; key ENTER'}
    $began=Get-Date; $fps=''
    while(-not $fps -and ((Get-Date)-$began).TotalSeconds -lt $Limit){ Start-Sleep 8; $x=(J 'cat' @{RemotePath='C:\Sierra\Half-Life\valve\qconsole.log';Tail=8}).Text; if($x -match '(\d+ frames [\d.]+ seconds [\d.]+ fps)'){ $fps=$Matches[1] } }
    "$run`: $fps"
    $null=J 'exec' @{Application='C:\V9XDIAG\WCLOSE.EXE';Arguments='HL.EXE';WorkingDirectory='C:\V9XDIAG';TimeoutSeconds=25}; $null=J 'wait-process' @{Name='HL.EXE';WaitSeconds=30}; Start-Sleep 4
    $v=(J 'cat' @{RemotePath='C:\V9XDIAG\V9XVC.INI'}).Text; "   report: "+(($v -split "`r?`n" | Where-Object {$_ -match '^(Workers|Running|Shared|SharedTriangles|Small|Unreachable|Lost)='}) -join ' ')
}
& $c put -Source "$w\build\census-work\SYSTEM.INI" -Destination 'C:\WINDOWS\SYSTEM.INI' @h | Out-Null
