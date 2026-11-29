# Run MTEX on the netbook once per switch set, reading the driver's
# counters with V9XTRCW before and after each, and print the deltas.
param([string[]]$Variants)
$env:V9XSIGN = 'C:\everything\v9x-remote-agent\build\tools\v9xsign.exe'
$c = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$r = @{ Address = '10.0.1.6'; Port = 9869 }
$tmp = 'C:\Users\michael\AppData\Local\Temp\claude\d0f9ac92ab0a27f1\01813cd9-7995-4858-a9d3-b5c9055c615e\scratchpad\croc-nb'
$keys = 'CountCreateSurface', 'TexturePlaced', 'DrawsNoHandle', 'NoHandleWithUv', 'TextureHandleSets'

function Get-Counters {
    & $c exec -Application 'C:\V9XDIAG\V9XTRCW.EXE' -WorkingDirectory 'C:\V9XDIAG' -WaitForExit -WaitSeconds 60 @r -Json | Out-Null
    & $c get -Source 'C:\V9XDIAG\V9XSNA7.INI' -Destination "$tmp\mtex-snap.INI" @r | Out-Null
    $h = @{}
    foreach ($k in $keys) {
        $m = Select-String -LiteralPath "$tmp\mtex-snap.INI" -Pattern "^$k=(\d+)" | Select-Object -First 1
        $h[$k] = if ($m) { [long]$m.Matches[0].Groups[1].Value } else { 0 }
    }
    $h
}

foreach ($v in $Variants) {
    $before = Get-Counters
    $e = & $c exec -Application 'C:\V9XDIAG\MTEX.EXE' -Arguments $v -WorkingDirectory 'C:\V9XDIAG' -WaitForExit -WaitSeconds 120 @r -Json | ConvertFrom-Json
    $after = Get-Counters
    $d = ($keys | ForEach-Object { "{0}+{1}" -f $_, ($after[$_] - $before[$_]) }) -join ' '
    "[{0}] exit={1} {2}" -f $v, $e.ExitCode, $d
}
