[CmdletBinding()]
param([string]$BuildId = 'ods-capture-local')

# V9XODS.EXE: runs a program as its debugger and keeps its OutputDebugString
# text (tools\diag\ods_capture_win32.c), for the DirectX 9 debug runtime on
# Windows 9x. Imports KERNEL32 and USER32 only.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot 'build\ods-capture'
. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lib\diag-tool.ps1')
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') {
    throw 'Invalid BuildId.'
}
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$source = Join-Path $repoRoot 'tools\diag\ods_capture_win32.c'
$exe = Join-Path $outputDir 'V9XODS.EXE'
$obj = Join-Path $outputDir 'v9xods.obj'
$map = Join-Path $outputDir 'v9xods.map'
$lnk = Join-Path $outputDir 'v9xods.lnk'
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
    -LinkOptions @("option start='_V9xOdsEntry@0'", 'option stack=65536')
foreach ($name in @('WaitForDebugEvent', 'ReadProcessMemory', 'CreateProcessA')) {
    if ($build.DumpText -notmatch "(?m)\s$([regex]::Escape($name))\s*$") {
        throw "V9XODS.EXE is missing import $name."
    }
}
Write-Output "Built debug-string capture: $exe"
