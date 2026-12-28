# Builds V9XVCP.EXE, the VelocityCore trial's probe (tools\diag\
# velcore_probe_win32.c). Needs V9X_VELOCITYCORE_ROOT, as the HAL does.
[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot "build\velcore-probe"
$core = $env:V9X_VELOCITYCORE_ROOT
if (-not $core) { throw "Set V9X_VELOCITYCORE_ROOT to the VelocityCore repository." }
$watcom = if ($env:WATCOM) { $env:WATCOM } else { "C:\WATCOM" }
$env:WATCOM = $watcom
$env:Path = "$watcom\binnt64;$watcom\binnt;$env:Path"
$env:INCLUDE = "$watcom\h;$watcom\h\nt"
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$executable = Join-Path $outputDir "V9XVCP.EXE"
Push-Location $outputDir
try {
    # -s: a stack check reads FS, which a worker does not have.
    & (Join-Path $watcom "binnt64\wcl386.exe") "-bt=nt" "-l=nt_win" "-zq" "-wx" "-we" `
        "-s" "-5r" "-i=$(Join-Path $core 'include')" "-fe=$executable" `
        (Join-Path $repoRoot "tools\diag\velcore_probe_win32.c") `
        (Join-Path $core "build\package\velcore.lib")
    if ($LASTEXITCODE -ne 0) { throw "The VelocityCore probe did not build." }
}
finally { Pop-Location }
Write-Output "Built VelocityCore probe: $executable"
