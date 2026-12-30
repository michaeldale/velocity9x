param([string]$Tag, [string]$Width = '1024', [string]$Height = '768', [int]$Load = 62, [int]$Window = 20, [string[]]$Set = @())
# Far Cry's level under V9XPROF on W9QI0DAD, standing where it starts: two
# driver snapshots $Window s apart for frames and draws, a frame, then the
# profile. -Set 'name=value' changes other systemcfg.lua settings.
$ErrorActionPreference = 'Stop'
$x = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$c = @{ Target = '10.0.1.172'; ConnectTimeoutSeconds = 60 }
$d = 'C:\everything\velocity9x-wt\hd5450\build\farcry-demo'
$r = 'C:\Program Files\Ubisoft\Crytek\Far Cry Demo'
$out = "$d\prof-$Tag"; New-Item -ItemType Directory -Force $out | Out-Null
$i = & $x @c info -Json | Select-Object -Last 1 | ConvertFrom-Json
if ($i.ComputerName -ne 'W9QI0DAD') { throw 'wrong pc' }
$text = [IO.File]::ReadAllText("$d\systemcfg-new.lua")
$pairs = @("r_Width=$Width", "r_Height=$Height") + $Set
foreach ($p in $pairs) {
    $n, $v = $p -split '=', 2
    if ($text -notmatch "(?m)^$n = ""[^""]*""") { throw "no setting $n" }
    $text = $text -replace "(?m)^$n = ""[^""]*""", "$n = ""$v"""
}
[IO.File]::WriteAllText("$out\systemcfg.lua", $text, [Text.Encoding]::ASCII)
$null = & $x @c put -Source "$out\systemcfg.lua" -Destination "$r\systemcfg.lua"
$null = & $x @c put -Source "$d\..\profile-probe\V9XPROF.EXE" -Destination 'C:\V9XREL\V9XPROF.EXE'
$t0 = Get-Date
$null = & $x @c exec -Application 'C:\V9XREL\V9XPROF.EXE' -Arguments """$r\FarCry.exe"" map fort" -WorkingDirectory $r -Detach
"boot $($i.BootCounter), profiler started $LASTEXITCODE"
Start-Sleep $Load
function Snap([string]$n) {
    $null = & $x @c exec -Application 'C:\V9XREL\V9XTRACE.EXE' -Arguments '' -WorkingDirectory 'C:\V9XREL' -WaitForExit -WaitSeconds 40
    $f = "$out\$n.ini"
    $null = & $x @c get -Source 'C:\V9XDIAG\V9XSNA7.INI' -Destination $f
    $null = & $x @c get -Source 'C:\V9XDIAG\FCD.TXT' -Destination "$out\$n.fcd" 2>$null
    $h = @{}
    foreach ($l in Get-Content -LiteralPath $f) { $k, $v = $l -split '=', 2; if ($v) { $h[$k] = $v } }
    $h
}
$a = Snap 'a'; Start-Sleep $Window; $b = Snap 'b'
$ms = [double]$b.DumpUptimeMs - [double]$a.DumpUptimeMs
$fr = [double]$b.FlipHandled - [double]$a.FlipHandled
$from = ((Get-Date) - $t0).TotalMilliseconds
"mode $($b.ModeWidth)x$($b.ModeHeight)x$($b.ModeBpp): $fr flips in $ms ms = {0:N1} fps" -f (1000 * $fr / $ms)
foreach ($k in $b.Keys | Sort-Object) {
    $p = 0.0; $q = 0.0
    if ([double]::TryParse($a[$k], [ref]$p) -and [double]::TryParse($b[$k], [ref]$q) -and $q -ne $p -and $k -notmatch 'Uptime|Tick|Last') {
        '  {0} +{1} = {2:N1} a frame' -f $k, ($q - $p), (($q - $p) / [math]::Max(1, $fr))
    }
}
"about {0:N0} ms after the start" -f $from
& "$d\..\dx9-step1\bench\look.ps1" -Out "$out\frame"
$null = & $x @c kill -Name FARCRY.EXE
Start-Sleep 5
foreach ($e in 'TXT', 'BIN', 'STK') { $null = & $x @c get -Source "C:\V9XDIAG\V9XPROF.$e" -Destination "$out\V9XPROF.$e"; "got $e $LASTEXITCODE $((Get-Item "$out\V9XPROF.$e").Length)" }
