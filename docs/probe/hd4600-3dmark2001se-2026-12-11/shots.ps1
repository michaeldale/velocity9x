# Screenshots of the 4570 every few seconds while a benchmark runs, until a
# window titled like a score dialog appears, the agent stops answering, or
# the time runs out. Each shot is NNN.png in $Out; shots.txt logs time and
# the foreground title.
param([string]$Out, [string]$ScoreTitle = 'Overall Score', [int]$Minutes = 25, [int]$Pause = 4)
$c = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$t = '10.0.1.254'
New-Item -ItemType Directory -Force $Out | Out-Null
$log = Join-Path $Out 'shots.txt'
$deadline = (Get-Date).AddMinutes($Minutes)
$n = 0
$misses = 0
while ((Get-Date) -lt $deadline) {
    $n++
    $file = Join-Path $Out ('{0:D3}.png' -f $n)
    $stamp = (Get-Date).ToUniversalTime().ToString('HH:mm:ss')
    $ok = $false
    try {
        $r = & $c -Target $t screenshot -Destination $file -Json 2>$null | Out-String | ConvertFrom-Json
        $ok = $r.Success
    } catch {}
    $titles = ''
    try {
        $w = & $c -Target $t windows -Json 2>$null | Out-String | ConvertFrom-Json
        $titles = (@($w.Windows | Where-Object { $_.Title } | ForEach-Object { $_.Title }) -join ' | ')
    } catch {}
    if (-not $ok -and -not $titles) {
        $misses++
        Add-Content $log "$stamp $n no answer ($misses)"
        if ($misses -ge 6) { Add-Content $log "$stamp agent silent: stop"; break }
    } else {
        $misses = 0
        Add-Content $log "$stamp $n shot=$ok : $titles"
    }
    if ($titles -match [regex]::Escape($ScoreTitle)) { Add-Content $log "$stamp score dialog: run over"; break }
    if ($Pause -gt 0) { Start-Sleep -Seconds $Pause }
}
