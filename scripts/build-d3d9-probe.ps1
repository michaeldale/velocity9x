[CmdletBinding()]
param([string]$BuildId = 'd3d9-probe-local')

# V9XD9.EXE, the Direct3D 9 test program (tools\diag\d3d9_probe_win32.c;
# step 7 of docs\plans\directx9c-shader-model-3.md). Imports KERNEL32 and
# USER32 only: D3D9.DLL is loaded at run time.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot 'build\d3d9-probe'
. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lib\diag-tool.ps1')
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') {
    throw 'Invalid BuildId.'
}
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$source = Join-Path $repoRoot 'tools\diag\d3d9_probe_win32.c'
$exe = Join-Path $outputDir 'V9XD9.EXE'
$obj = Join-Path $outputDir 'v9xd9.obj'
$map = Join-Path $outputDir 'v9xd9.map'
$lnk = Join-Path $outputDir 'v9xd9.lnk'
$libraries = @('kernel32.lib', 'user32.lib')
$toolchain = Get-V9xDiagToolchain -Target Win32 -LibraryNames $libraries
$env:WATCOM = $toolchain.WatcomRoot
$env:INCLUDE = "$(Join-Path $toolchain.WatcomRoot 'h');$(Join-Path $toolchain.WatcomRoot 'h\nt')"
$build = Invoke-V9xDiagToolBuild -Target Win32 -OutputDir $outputDir `
    -Source $source -Executable $exe -Object $obj -MapFile $map `
    -LinkFile $lnk -LibraryNames $libraries `
    -CompileArguments @('-bt=nt', '-zq', '-wx', '-zl', '-s',
        "-i=$(Join-Path $repoRoot 'include')",
        "-dV9X_BUILD_ID=`"$BuildId`"", "-fo=$obj", $source) `
    -LinkOptions @("option start='_V9xD3d9ProbeEntry@0'", 'option stack=65536')
foreach ($name in @('LoadLibraryA', 'GetProcAddress', 'FlushFileBuffers',
                    'CreateWindowExA')) {
    if ($build.DumpText -notmatch "(?m)\s$([regex]::Escape($name))\s*$") {
        throw "V9XD9.EXE is missing import $name."
    }
}
$dllNames = [regex]::Matches($build.DumpText, 'DLL name = <([^>]+)>') |
    ForEach-Object { $_.Groups[1].Value.ToUpperInvariant() } |
    Sort-Object -Unique
if (@($dllNames | Where-Object { $_ -notin @('KERNEL32.DLL', 'USER32.DLL') }).Count -ne 0) {
    throw "V9XD9.EXE imports an unexpected DLL: $($dllNames -join ', ')"
}
Write-Output "Built Direct3D 9 probe: $exe"
