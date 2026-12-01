# V9XCURSQ /peek on M-KCC008: once on the desktop, once with AoM's menu up
# and the pointer parked mid-screen. Prints the [FlipCursor] section each time.
$x = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$r = @{ Relay = 'M-KCC008'; ConnectTimeoutSeconds = 120 }
$aom = 'C:\Program Files\Microsoft Games\Age of Mythology'

function Show-Peek([string]$Label) {
    $null = & $x exec -Application 'C:\V9XDIAG\V9XCURSQ.EXE' -Arguments '/peek' -WorkingDirectory 'C:\V9XDIAG' -Detach @r -Json
    $null = & $x wait-file -Path 'C:\NOSUCH.TXT' -WaitSeconds 6 @r 2>&1
    "--- $Label"
    $lines = & $x cat -Path 'C:\V9XDIAG\V9XCURSQ.INI' @r 2>&1
    $on = $false
    foreach ($line in $lines) {
        if ("$line" -match '^\[') { $on = ("$line" -eq '[FlipCursor]') }
        if ($on) { "$line" }
    }
}

$null = & $x put -Source 'C:\everything\velocity9x\.claude\worktrees\rel120\build\cursq-probe\V9XCURSQ.EXE' -Destination 'C:\V9XDIAG\V9XCURSQ.EXE' @r -Json
Show-Peek 'desktop'
$null = & $x exec -Application "$aom\aom.exe" -WorkingDirectory $aom -Detach @r -Json
$null = & $x wait-file -Path 'C:\NOSUCH.TXT' -WaitSeconds 45 @r 2>&1
$null = & $x input -Window 'Age of Mythology' -Sequence 'move 500,380; delay 300; move 512,384' @r -Json 2>&1
Show-Peek 'aom'
$null = & $x kill -Name 'AOM.EXE' @r -Json 2>&1
