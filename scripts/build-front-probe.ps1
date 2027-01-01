[CmdletBinding()]
param([string]$OutputDirectory)

# V9XFRNT.EXE, the Direct3D 8 GetFrontBuffer probe
# (tools\diag\d3d8_front_win32.c). D3D8.DLL and DDRAW.DLL are loaded at run
# time. A measuring tool, not part of any package.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $repoRoot 'build\front-probe' }
$output = [IO.Path]::GetFullPath($OutputDirectory)
$watcomRoot = if ($env:WATCOM) { $env:WATCOM } else { 'C:\WATCOM' }
$env:WATCOM = $watcomRoot
$env:PATH = "$(Join-Path $watcomRoot 'binnt64');$env:PATH"
$env:INCLUDE = "$(Join-Path $watcomRoot 'h');$(Join-Path $watcomRoot 'h\nt')"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$exe = Join-Path $output 'V9XFRNT.EXE'
& (Join-Path $watcomRoot 'binnt64\wcl386.exe') '-bt=nt' '-l=nt' '-zq' '-wx' `
    '-we' '-s' "-i=$(Join-Path $repoRoot 'include')" `
    "-fo=$(Join-Path $output 'v9xfrnt.obj')" "-fe=$exe" `
    (Join-Path $repoRoot 'tools\diag\d3d8_front_win32.c')
if ($LASTEXITCODE -ne 0) { throw 'V9XFRNT.EXE did not build.' }
Write-Output "Built front buffer probe: $exe"
