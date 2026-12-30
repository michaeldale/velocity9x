param([string]$Tag, [string]$Width = '1024', [string]$Height = '768', [int]$Window = 20)
# Far Cry under V9XPROF on W9QI0DAD, landed where walk.ps1 leaves the boat
# and standing still: a frame before and after, and two driver snapshots
# $Window s apart between them.
$ErrorActionPreference = 'Stop'
$x = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$c = @{ Target = '10.0.1.172'; ConnectTimeoutSeconds = 60 }
$d = 'C:\everything\velocity9x-wt\hd5450\build\farcry-demo'
$r = 'C:\Program Files\Ubisoft\Crytek\Far Cry Demo'
$out = "$d\prof-$Tag"; New-Item -ItemType Directory -Force $out | Out-Null
$i = & $x @c info -Json | Select-Object -Last 1 | ConvertFrom-Json
if ($i.ComputerName -ne 'W9QI0DAD') { throw 'wrong pc' }
$text = [IO.File]::ReadAllText("$d\systemcfg-new.lua")
$text = $text -replace '(?m)^r_Width = "[^"]*"', "r_Width = ""$Width""" -replace '(?m)^r_Height = "[^"]*"', "r_Height = ""$Height"""
[IO.File]::WriteAllText("$out\systemcfg.lua", $text, [Text.Encoding]::ASCII)
$null = & $x @c put -Source "$out\systemcfg.lua" -Destination "$r\systemcfg.lua"
$null = & $x @c put -Source "$d\gamecfg-new.lua" -Destination "$r\gamecfg.lua"
function I([string]$s, [int]$w = 1) { $null = & $x @c input -Sequence $s; if ($LASTEXITCODE) { "input failed: $s" }; Start-Sleep $w }
function Snap([string]$n) {
    $null = & $x @c exec -Application 'C:\V9XREL\V9XTRACE.EXE' -Arguments '' -WorkingDirectory 'C:\V9XREL' -WaitForExit -WaitSeconds 40
    $s = @((& $x @c cat 'C:\V9XDIAG\V9XSNAL.TXT' -Json | Select-Object -Last 1 | ConvertFrom-Json).Text -split "`r?`n" | Where-Object { $_ -match '^C:' })[0].Trim()
    $null = $s
    $null = & $x @c get -Source $s -Destination "$out\$n.ini"
    $h = @{}
    foreach ($l in Get-Content -LiteralPath "$out\$n.ini") { $k, $v = $l -split '=', 2; if ($v) { $h[$k] = $v } }
    $h
}
$null = & $x @c kill -Name FARCRY.EXE 2>$null; Start-Sleep 4
$t0 = [Diagnostics.Stopwatch]::StartNew()
$null = & $x @c exec -Application 'C:\V9XREL\V9XPROF.EXE' -Arguments """$r\FarCry.exe"" map fort" -WorkingDirectory $r -Detach
Start-Sleep 64
I 'down right' 13
I 'up right'
I 'click middle' 3
& "$d\..\dx9-step1\bench\look.ps1" -Out "$out\before"
Start-Sleep 3
$a = Snap 'a'; $ta = $t0.ElapsedMilliseconds
Start-Sleep $Window
$tb = $t0.ElapsedMilliseconds; $b = Snap 'b'
$ms = [double]$b.DumpUptimeMs - [double]$a.DumpUptimeMs
$fr = [double]$b.FlipHandled - [double]$a.FlipHandled
"mode $($b.ModeWidth)x$($b.ModeHeight)x$($b.ModeBpp): $fr flips in $ms ms = {0:N1} fps" -f (1000 * $fr / $ms)
foreach ($k in 'Dp2Records', 'Dp2Calls', 'TextureHandleSets', 'Dp2States', 'Dp2StageStates', 'CountLock', 'CountCreateSurface', 'Dp2Clear2Calls') {
    '  {0} {1:N1} a frame' -f $k, (([double]$b[$k] - [double]$a[$k]) / [math]::Max(1, $fr))
}
"window $ta $tb"
& "$d\..\dx9-step1\bench\look.ps1" -Out "$out\after"
$null = & $x @c kill -Name FARCRY.EXE
Start-Sleep 5
foreach ($e in 'TXT', 'BIN') { $null = & $x @c get -Source "C:\V9XDIAG\V9XPROF.$e" -Destination "$out\V9XPROF.$e"; "got $e $((Get-Item "$out\V9XPROF.$e").Length)" }
foreach ($n in 'gamecfg', 'systemcfg') {
    $null = & $x @c put -Source "$d\$n-original.lua" -Destination "$r\$n.lua"
    "restored $n $((& $x @c hash "$r\$n.lua" -Source "$d\$n-original.lua" -Json | Select-Object -Last 1 | ConvertFrom-Json).Matches)"
}
