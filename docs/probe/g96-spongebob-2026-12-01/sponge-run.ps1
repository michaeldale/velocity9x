param([string]$Tag, [int]$StartSeconds = 40)
# SpongeBob: Operation Krabby Patty on M-KCC008: start it, read the display
# mode while it runs, V9XTRACE snapshot with grabs, fetch the results.
$x = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$r = @{ Relay = 'M-KCC008'; ConnectTimeoutSeconds = 120 }
$out = Join-Path 'C:\Users\michael\AppData\Local\Temp\claude\d0f9ac92ab0a27f1\01813cd9-7995-4858-a9d3-b5c9055c615e\scratchpad\sponge' $Tag
New-Item -ItemType Directory -Force $out | Out-Null
$dir = 'C:\Program Files\THQ\SpongeBob SquarePants\Operation Krabby Patty'

$null = & $x kill -Name 'SPONGEBOB.EXE' @r -Json 2>&1
$null = & $x exec -Application "$dir\SpongeBob.exe" -WorkingDirectory $dir -Detach @r -Json
$null = & $x wait-file -Path 'C:\NOSUCH.TXT' -WaitSeconds $StartSeconds @r 2>&1
'--- display'
& $x display @r 2>&1 | Out-String
'--- windows'
& $x windows @r 2>&1 | Out-String
$null = & $x exec -Application 'C:\WINDOWS\SYSTEM\V9XTRACE.EXE' -Arguments '-grab:3x2' -WorkingDirectory 'C:\WINDOWS\SYSTEM' -Detach @r -Json
$null = & $x wait-file -Path 'C:\NOSUCH.TXT' -WaitSeconds 20 @r 2>&1
$null = & $x kill -Name 'SPONGEBOB.EXE' @r -Json 2>&1
$null = & $x wait-file -Path 'C:\NOSUCH.TXT' -WaitSeconds 6 @r 2>&1
$null = & $x get -Source 'C:\V9XDIAG\V9XSNAL.TXT' -Destination (Join-Path $out 'V9XSNAL.TXT') @r -Json 2>&1
$snap = (Get-Content (Join-Path $out 'V9XSNAL.TXT') -ErrorAction SilentlyContinue | Select-Object -First 1)
if ($snap) {
    $null = & $x get -Source $snap.Trim() -Destination (Join-Path $out 'V9XSNA.INI') @r -Json 2>&1
}
foreach ($i in 0..1) {
    $null = & $x get -Source "C:\V9XDIAG\V9XGRAB$i.BMP" -Destination (Join-Path $out "V9XGRAB$i.BMP") @r -Json 2>&1
}
Get-ChildItem $out | ForEach-Object { "$($_.Name) $($_.Length) $($_.LastWriteTime.ToString('HH:mm:ss'))" }
