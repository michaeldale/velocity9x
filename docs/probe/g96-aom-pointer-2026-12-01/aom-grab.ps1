param([string]$Tag)
# AoM's menu on M-KCC008 with the pointer parked mid-screen, V9XTRACE
# grabbing six frames five flips apart (odd, so both pages of a two-page
# chain are sampled), then the grabs fetched into <scratch>\<Tag>.
$x = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$r = @{ Relay = 'M-KCC008'; ConnectTimeoutSeconds = 120 }
$out = Join-Path 'C:\Users\michael\AppData\Local\Temp\claude\d0f9ac92ab0a27f1\01813cd9-7995-4858-a9d3-b5c9055c615e\scratchpad\aom-cursor' $Tag
New-Item -ItemType Directory -Force $out | Out-Null
$aom = 'C:\Program Files\Microsoft Games\Age of Mythology'

$null = & $x kill -Name 'AOM.EXE' @r -Json 2>&1
$null = & $x exec -Application "$aom\aom.exe" -WorkingDirectory $aom -Detach @r -Json
$null = & $x wait-file -Path 'C:\NOSUCH.TXT' -WaitSeconds 45 @r 2>&1
$null = & $x input -Window 'Age of Mythology' -Sequence 'move 500,380; delay 300; move 512,384' @r -Json 2>&1
$null = & $x exec -Application 'C:\WINDOWS\SYSTEM\V9XTRACE.EXE' -Arguments '-grab:5x6' -WorkingDirectory 'C:\WINDOWS\SYSTEM' -Detach @r -Json
$null = & $x wait-file -Path 'C:\NOSUCH.TXT' -WaitSeconds 30 @r 2>&1
$null = & $x kill -Name 'AOM.EXE' @r -Json 2>&1
$null = & $x wait-file -Path 'C:\NOSUCH.TXT' -WaitSeconds 8 @r 2>&1
foreach ($i in 0..5) {
    $null = & $x get -Source "C:\V9XDIAG\V9XGRAB$i.BMP" -Destination (Join-Path $out "V9XGRAB$i.BMP") @r -Json 2>&1
}
$null = & $x get -Source 'C:\V9XDIAG\V9XSNAL.TXT' -Destination (Join-Path $out 'V9XSNAL.TXT') @r -Json 2>&1
Get-ChildItem $out | ForEach-Object { "$($_.Name) $($_.Length) $($_.LastWriteTime.ToString('HH:mm:ss'))" }
