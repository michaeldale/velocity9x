# Quake 2's demo1 map, windowed 640x480, through OpenGL or Glide: the spawn
# view, then timerefresh (128 frames turning on the spot) three times.
# -Profile runs it under V9XPROF. config.cfg is put back afterwards.
param([string]$Tag, [ValidateSet('opengl32','3dfxgl')][string]$Driver, [int]$Limit = 40, [int]$Times = 3, [switch]$Profile)
$c='C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'; $h=@{Host='10.0.1.254';ConnectTimeoutSeconds=30}; $o=$PSScriptRoot
function J([string]$v,[hashtable]$a=@{}){ $r=& $c $v @a @h -Json 2>$null | Select-Object -Last 1; if($r){ try{ return ($r|ConvertFrom-Json) }catch{} }; $null }
function Hash([string]$p){ (J 'hash' @{Path=$p}).Sha256 }
function Log { ((J 'cat' @{RemotePath='C:\Q2Demo\baseq2\qconsole.log'}).Text) -split "`r?`n" }
$cfg="$o\q2-config-before.cfg"
if (-not (Test-Path $cfg)) { throw 'no saved config.cfg' }
$report=Hash 'C:\V9XDIAG\V9XVC.INI'; $prof=Hash 'C:\V9XDIAG\V9XPROF.TXT'; $old=Hash 'C:\Q2Demo\baseq2\qconsole.log'
$args2="+set vid_ref gl +set gl_driver $Driver +set gl_mode 3 +set vid_fullscreen 0 +set gl_swapinterval 0 +set s_initsound 0 +set logfile 2 +set cheats 1 +set crosshair 0 +map demo1"
$app='C:\Q2Demo\quake2.exe'; $cmd=$args2
if ($Profile) { $app='C:\V9XPROF.EXE'; $cmd="C:\Q2Demo\quake2.exe $args2" }
"== $Tag $Driver $(Get-Date -Format HH:mm:ss)"
$null=J 'exec' @{Application=$app;Arguments=$cmd;WorkingDirectory='C:\Q2Demo';Detach=$true}
Start-Sleep 6
$end=(Get-Date).AddSeconds(40)
do { Start-Sleep 2; $text=Log } while (-not ($text -match '^Map: demo1') -and (Get-Date) -lt $end)
if (-not ($text -match '^Map: demo1')) { 'MAP NOT ENTERED'; $text | Select-Object -Last 8 }
Start-Sleep 8
$null=J 'screenshot' @{OutFile="$o\$Tag-q2.png"}
$null=J 'input' @{Window='Quake 2';Sequence='type `; delay 700; type notarget; key ENTER; delay 300'}
foreach ($i in 1..$Times) {
    $null=J 'input' @{Window='Quake 2';Sequence='type timerefresh; key ENTER'}
    $end=(Get-Date).AddSeconds($Limit)
    do { Start-Sleep 2; $text=Log; $n=@($text -match 'seconds \(').Count } while ($n -lt $i -and (Get-Date) -lt $end)
}
$text -match 'seconds \(|^GL_RENDERER|ERROR'
$null=J 'screenshot' @{OutFile="$o\$Tag-q2-after.png"}
$null=J 'input' @{Window='Quake 2';Sequence='type quit; key ENTER'}; Start-Sleep 5
if (@((J 'ps').Processes | Where-Object { $_.Name -match 'QUAKE2' }).Count) { "still running, killed=$((J 'kill' @{Name='QUAKE2.EXE'}).Success)"; Start-Sleep 2 }
$now=Hash 'C:\V9XDIAG\V9XVC.INI'
if ($now -and $now -ne $report) { ((J 'cat' @{RemotePath='C:\V9XDIAG\V9XVC.INI'}).Text -split "`r?`n" | Where-Object {$_ -match '^(Reason|Workers|Running|Shared|SharedTriangles|SpareBatches|SpareLate|Small|Unreachable|StorageBytes|StorageFull|Lost|LostResult)='}) -join ' ' } else { 'no new sharing report' }
if ($Profile) {
    Start-Sleep 3
    if ((Hash 'C:\V9XDIAG\V9XPROF.TXT') -eq $prof) { 'PROFILE NOT NEW' } else {
        foreach($x in 'TXT','BIN'){ & $c get -Source "C:\V9XDIAG\V9XPROF.$x" -Destination "$o\$Tag-V9XPROF.$x" @h | Out-Null }
        & 'C:\everything\velocity9x-wt\softqueue\scripts\report-profile.ps1' -Text "$o\$Tag-V9XPROF.TXT" -HalMap 'C:\everything\velocity9x-wt\softqueue\build\ddraw-hal\v9xhal.map' -Top 7
    }
}
& $c put -Source $cfg -Destination 'C:\Q2Demo\baseq2\config.cfg' @h | Out-Null
"== done $(Get-Date -Format HH:mm:ss)"
