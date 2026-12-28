[CmdletBinding()]
param(
    [string]$BuildId,
    [string]$OutputDirectory
)

# Builds V9XDD.DLL (tools\diag\ddraw_trace_proxy_win32.c), a stand-in for
# ddraw.dll that logs what a game asks of DirectDraw and Direct3D 3 to 6 and
# the answers to C:\V9XDIAG\V9XDDTR.LOG, and V9XDDTR.EXE
# (tools\diag\ddraw_trace_start_win32.c), which starts a game with it. A
# measuring tool, not part of any package.
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'common.ps1')
if (-not $BuildId) { $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback 'ddtr-local' }
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') { throw 'Invalid BuildId.' }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $repoRoot 'build\ddraw-trace' }
$output = [IO.Path]::GetFullPath($OutputDirectory)
$watcomRoot = if ($env:WATCOM) { $env:WATCOM } else { 'C:\WATCOM' }
$compiler = Join-Path $watcomRoot 'binnt64\wcc386.exe'
$linker = Join-Path $watcomRoot 'binnt64\wlink.exe'
$dumper = Join-Path $watcomRoot 'binnt64\wdump.exe'
$env:WATCOM = $watcomRoot
$env:INCLUDE = "$(Join-Path $watcomRoot 'h');$(Join-Path $watcomRoot 'h\nt')"
New-Item -ItemType Directory -Force -Path $output | Out-Null

$source = Join-Path $repoRoot 'tools\diag\ddraw_trace_proxy_win32.c'
$object = Join-Path $output 'ddtr.obj'
& $compiler '-bt=nt' '-bd' '-zq' '-wx' '-we' '-zl' '-s' '-ox' `
    "-i=$(Join-Path $repoRoot 'include')" `
    "-dV9X_BUILD_ID=`"$BuildId`"" "-fo=$object" $source
if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $source" }

$dll = Join-Path $output 'V9XDD.DLL'
$linkFile = Join-Path $output 'ddtr.lnk'
$exports = [ordered]@{
    'DirectDrawCreate'   = '_V9xDdTraceCreate@12'
    'DirectDrawCreateEx' = '_V9xDdTraceCreateEx@16'
}
# The forwarded names are read from the source's list, so there is one.
$text = Get-Content -LiteralPath $source -Raw
$list = [regex]::Match($text, '(?s)#define T_FORWARDS\(X\)(.*?)#define T_FORWARD_COUNT').Groups[1].Value
foreach ($match in [regex]::Matches($list, 'X\(\d+, (\w+)\)')) {
    $name = $match.Groups[1].Value
    $exports[$name] = "_V9xF_$name@0"
}
if ($exports.Count -ne 34) { throw "Expected 34 exports, found $($exports.Count)." }
$lines = @('format windows nt dll', 'runtime windows=4.0', 'option quiet',
    'option nodefaultlibs', "option start='_V9xDdTraceEntry@12'",
    "alias '__DLLstart_'='_V9xDdTraceEntry@12'",
    "option modname='V9XDD'", "name '$dll'", "file '$object'")
$lines += $exports.Keys | ForEach-Object { "export $_='$($exports[$_])'" }
$lines += @(
    "library '$(Join-Path $watcomRoot 'lib386\nt\kernel32.lib')'",
    "library '$(Join-Path $watcomRoot 'lib386\nt\user32.lib')'")
Set-Content -LiteralPath $linkFile -Value $lines -Encoding Ascii
& $linker "@$linkFile"
if ($LASTEXITCODE -ne 0) { throw 'ddraw trace proxy link failed.' }

$dump = (@(& $dumper -e $dll 2>&1)) -join "`n"
$imports = @([regex]::Matches($dump, 'DLL name = <([^>]+)>') |
    ForEach-Object { $_.Groups[1].Value.ToUpperInvariant() } | Sort-Object -Unique)
if (@($imports | Where-Object { $_ -notin @('KERNEL32.DLL', 'USER32.DLL') }).Count) {
    throw "Unexpected imports: $($imports -join ', ')"
}
foreach ($name in $exports.Keys) {
    if (-not $dump.Contains($name)) { throw "The proxy does not export $name" }
}

$source = Join-Path $repoRoot 'tools\diag\ddraw_trace_start_win32.c'
$object = Join-Path $output 'ddstart.obj'
& $compiler '-bt=nt' '-zq' '-wx' '-we' '-zl' '-s' '-ox' `
    "-i=$(Join-Path $repoRoot 'include')" "-fo=$object" $source
if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $source" }
$exe = Join-Path $output 'V9XDDTR.EXE'
$linkFile = Join-Path $output 'ddstart.lnk'
Set-Content -LiteralPath $linkFile -Encoding Ascii -Value @(
    'format windows nt', 'runtime windows=4.0', 'option quiet',
    'option nodefaultlibs', "option start='_V9xStartEntry@0'",
    "name '$exe'", "file '$object'",
    "library '$(Join-Path $watcomRoot 'lib386\nt\kernel32.lib')'",
    "library '$(Join-Path $watcomRoot 'lib386\nt\user32.lib')'")
& $linker "@$linkFile"
if ($LASTEXITCODE -ne 0) { throw 'V9XDDTR.EXE link failed.' }
Write-Output "Built ddraw trace proxy: $dll ($BuildId)"
