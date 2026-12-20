[CmdletBinding()]
param(
    [string]$BuildId,
    [string]$OutputDirectory
)

# Builds V9XD9TR's d3d9.dll (tools\diag\d3d9_trace_proxy_win32.c): a proxy
# a game loads from its own folder in place of the system's d3d9.dll, which
# logs what the game asks of Direct3D 9 and the runtime's answers to
# C:\V9XDIAG\V9XD9TR.LOG. A measuring tool, not part of any package: copy
# it next to the game for one run and remove it after.
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'common.ps1')
if (-not $BuildId) { $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback 'd3d9tr-local' }
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') { throw 'Invalid BuildId.' }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $repoRoot 'build\d3d9-trace' }
$output = [IO.Path]::GetFullPath($OutputDirectory)
$watcomRoot = if ($env:WATCOM) { $env:WATCOM } else { 'C:\WATCOM' }
$compiler = Join-Path $watcomRoot 'binnt64\wcc386.exe'
$linker = Join-Path $watcomRoot 'binnt64\wlink.exe'
$dumper = Join-Path $watcomRoot 'binnt64\wdump.exe'
$env:WATCOM = $watcomRoot
$env:INCLUDE = "$(Join-Path $watcomRoot 'h');$(Join-Path $watcomRoot 'h\nt')"
New-Item -ItemType Directory -Force -Path $output | Out-Null

$source = Join-Path $repoRoot 'tools\diag\d3d9_trace_proxy_win32.c'
$object = Join-Path $output 'd3d9tr.obj'
& $compiler '-bt=nt' '-bd' '-zq' '-wx' '-we' '-zl' '-s' '-ox' `
    "-i=$(Join-Path $repoRoot 'include')" `
    "-dV9X_BUILD_ID=`"$BuildId`"" "-fo=$object" $source
if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $source" }

$dll = Join-Path $output 'd3d9.dll'
$linkFile = Join-Path $output 'd3d9tr.lnk'
# The real d3d9.dll's names, each the proxy's decorated symbol.
$exports = [ordered]@{
    'Direct3DCreate9'          = '_V9xTraceCreate9@4'
    'D3DPERF_BeginEvent'       = '_V9xTraceBeginEvent@8'
    'D3DPERF_EndEvent'         = '_V9xTraceEndEvent@0'
    'D3DPERF_GetStatus'        = '_V9xTraceGetStatus@0'
    'D3DPERF_QueryRepeatFrame' = '_V9xTraceQueryRepeatFrame@0'
    'D3DPERF_SetMarker'        = '_V9xTraceSetMarker@8'
    'D3DPERF_SetOptions'       = '_V9xTraceSetOptions@4'
    'D3DPERF_SetRegion'        = '_V9xTraceSetRegion@8'
}
$lines = @('format windows nt dll', 'runtime windows=4.0', 'option quiet',
    'option nodefaultlibs', "option start='_V9xTraceEntry@12'",
    "alias '__DLLstart_'='_V9xTraceEntry@12'",
    "option modname='D3D9'", "name '$dll'", "file '$object'")
$lines += $exports.Keys | ForEach-Object { "export $_='$($exports[$_])'" }
$lines += @(
    "library '$(Join-Path $watcomRoot 'lib386\nt\kernel32.lib')'",
    "library '$(Join-Path $watcomRoot 'lib386\nt\user32.lib')'")
Set-Content -LiteralPath $linkFile -Value $lines -Encoding Ascii
& $linker "@$linkFile"
if ($LASTEXITCODE -ne 0) { throw 'd3d9 trace proxy link failed.' }

$dump = (@(& $dumper -e $dll 2>&1)) -join "`n"
$imports = @([regex]::Matches($dump, 'DLL name = <([^>]+)>') |
    ForEach-Object { $_.Groups[1].Value.ToUpperInvariant() } | Sort-Object -Unique)
if (@($imports | Where-Object { $_ -notin @('KERNEL32.DLL', 'USER32.DLL') }).Count) {
    throw "Unexpected imports: $($imports -join ', ')"
}
foreach ($name in $exports.Keys) {
    if (-not $dump.Contains($name)) { throw "The proxy does not export $name" }
}
Write-Output "Built d3d9 trace proxy: $dll ($BuildId)"
