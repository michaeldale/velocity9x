# VelocityCore on, then off by SYSTEM.INI: Quake 2's spawn view frozen, eight
# grabs each on OpenGL and Glide, and the OpenGL and Glide probes' reports.
$c='C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'; $h=@{Host='10.0.1.254';ConnectTimeoutSeconds=30}; $o=$PSScriptRoot; $w='C:\everything\velocity9x-wt\softqueue'
function J([string]$v,[hashtable]$a=@{}){ $r=& $c $v @a @h -Json 2>$null | Select-Object -Last 1; if($r){ try{ return ($r|ConvertFrom-Json) }catch{} }; $null }
function Side([string]$side) {
    foreach ($p in 'V9XGLP','V9XGLIDP') {
        $r=J 'exec' @{Application="C:\V9XREL\$p.EXE";WorkingDirectory='C:\V9XREL';WaitForExit=$true;WaitSeconds=60}
        & $c get -Source "C:\V9XDIAG\$p.INI" -Destination "$o\$side-$p.INI" @h | Out-Null; "$side $p exit=$($r.ExitCode)"
    }
    foreach ($d in 'opengl32','3dfxgl') {
        $a="+set vid_ref gl +set gl_driver $d +set gl_mode 3 +set vid_fullscreen 0 +set gl_swapinterval 0 +set s_initsound 0 +set logfile 2 +set crosshair 0 +set hand 2 +map demo1"
        $null=J 'exec' @{Application='C:\Q2Demo\quake2.exe';Arguments=$a;WorkingDirectory='C:\Q2Demo';Detach=$true}
        Start-Sleep 18
        $null=J 'input' @{Window='Quake 2';Sequence='type `; delay 700; type notarget; key ENTER; delay 200; type pause; key ENTER; delay 200; type `; delay 1500'}
        foreach ($i in 0..5) { & $c screenshot -OutFile "$o\$side-$d-$i.png" @h | Out-Null }
        $null=J 'kill' @{Name='QUAKE2.EXE'}; Start-Sleep 2
        $null=J 'display' @{Restore=$true}
    }
}
$old=(J 'hash' @{Path='C:\V9XDIAG\V9XVC.INI'}).Sha256
Side 'on'
"report new after on: $((J 'hash' @{Path='C:\V9XDIAG\V9XVC.INI'}).Sha256 -ne $old)"
$latin=[Text.Encoding]::GetEncoding(28591); $base=$latin.GetString([IO.File]::ReadAllBytes("$w\build\census-work\SYSTEM.INI"))
[IO.File]::WriteAllBytes("$o\SYSTEM-off.INI",$latin.GetBytes($base.Replace("DebugOutput=1`r`n","DebugOutput=1`r`nVelocityCore=0`r`n")))
& $c put -Source "$o\SYSTEM-off.INI" -Destination 'C:\WINDOWS\SYSTEM.INI' @h | Out-Null
$old=(J 'hash' @{Path='C:\V9XDIAG\V9XVC.INI'}).Sha256
Side 'off'
"report new after off: $((J 'hash' @{Path='C:\V9XDIAG\V9XVC.INI'}).Sha256 -ne $old)"
& $c put -Source "$w\build\census-work\SYSTEM.INI" -Destination 'C:\WINDOWS\SYSTEM.INI' @h | Out-Null
& $c put -Source "$o\q2-config-before.cfg" -Destination 'C:\Q2Demo\baseq2\config.cfg' @h | Out-Null
