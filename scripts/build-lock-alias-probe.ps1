[CmdletBinding()]
param([string]$OutputDirectory)

# V9XALIAS.EXE, which mapping of the card's memory a texture is written
# through (tools\diag\lock_alias_win32.c). DDRAW.DLL, D3D8.DLL and D3D9.DLL
# are loaded at run time. It needs PFRM.VXD beside it on the PC
# (build-page-frames.ps1). A measuring tool, not part of any package.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $repoRoot 'build\lock-alias-probe' }
$output = [IO.Path]::GetFullPath($OutputDirectory)
$watcomRoot = if ($env:WATCOM) { $env:WATCOM } else { 'C:\WATCOM' }
$env:WATCOM = $watcomRoot
$env:PATH = "$(Join-Path $watcomRoot 'binnt64');$env:PATH"
$env:INCLUDE = "$(Join-Path $watcomRoot 'h');$(Join-Path $watcomRoot 'h\nt')"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$exe = Join-Path $output 'V9XALIAS.EXE'
& (Join-Path $watcomRoot 'binnt64\wcl386.exe') '-bt=nt' '-l=nt' '-zq' '-wx' `
    '-we' '-s' "-i=$(Join-Path $repoRoot 'include')" `
    "-fo=$(Join-Path $output 'v9xalias.obj')" "-fe=$exe" `
    (Join-Path $repoRoot 'tools\diag\lock_alias_win32.c')
if ($LASTEXITCODE -ne 0) { throw 'V9XALIAS.EXE did not build.' }
Write-Output "Built lock alias probe: $exe"
