# Poll the 4570's windows once a minute until 3DMark 99's display window is
# gone (run over) or the agent stops answering (a freeze). Max 30 minutes.
param([string]$Log)
$c = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$t = '10.0.1.254'
$seenDisplay = $false
$misses = 0
$deadline = (Get-Date).AddMinutes(30)
while ((Get-Date) -lt $deadline) {
    Start-Sleep -Seconds 45
    $stamp = (Get-Date).ToUniversalTime().ToString('HH:mm:ss')
    $w = $null
    try { $w = & $c -Target $t windows -Json 2>$null | Out-String | ConvertFrom-Json } catch {}
    if (-not $w) {
        $misses++
        Add-Content $Log "$stamp no answer ($misses)"
        if ($misses -ge 4) { Add-Content $Log "$stamp agent silent 4 times: freeze"; break }
        continue
    }
    $misses = 0
    $titles = @($w.Windows | Where-Object { $_.Title } | ForEach-Object { $_.Title })
    Add-Content $Log ("$stamp up : " + ($titles -join ' | '))
    if ($titles -contains '3DMark - Display Window') { $seenDisplay = $true; continue }
    if ($seenDisplay) { Add-Content $Log "$stamp display window gone, run over"; break }
}
