[CmdletBinding()]
param(
    [string]$BuildId
)

# V9XM13.EXE: a DOS program that sets a VGA graphics mode and watches whether
# it keeps it (tools\diag\vga_mode13_dos.c).

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot "build\dos-diag"

. (Join-Path $PSScriptRoot "common.ps1")
. (Join-Path $PSScriptRoot "lib\diag-tool.ps1")
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback "dos-diag-local"
}

$source = Join-Path $repoRoot "tools\diag\vga_mode13_dos.c"
$executable = Join-Path $outputDir "v9xm13.exe"

Invoke-V9xDiagToolBuild -Target Dos -OutputDir $outputDir `
    -Source $source -Executable $executable `
    -CompileArguments @("-bt=dos", "-ms", "-zq", "-wx",
        "-dV9X_BUILD_ID=`"$BuildId`"", "-fe=$executable", $source) `
    -ToolDescription "DOS graphics-mode keeper" | Out-Null

$bytes = [System.IO.File]::ReadAllBytes($executable)
if ($bytes.Length -lt 2 -or $bytes[0] -ne 0x4d -or $bytes[1] -ne 0x5a) {
    throw "The V9XM13 output is not an MZ executable."
}
if (-not [System.Text.Encoding]::ASCII.GetString($bytes).Contains($BuildId)) {
    throw "The V9XM13 output does not contain the build identifier."
}

Write-Output "Built V9XM13: $executable"
