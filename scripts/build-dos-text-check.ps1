[CmdletBinding()]
param(
    [string]$BuildId
)

# V9XDTXT.EXE: a DOS box's text cells and VGA registers. See
# tools\diag\dos_text_check.c for how to run it.
$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot "build\dos-text-check"

. (Join-Path $PSScriptRoot "common.ps1")
. (Join-Path $PSScriptRoot "lib\diag-tool.ps1")
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback "dos-text-check-local"
}
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') {
    throw "Invalid BuildId"
}

$source = Join-Path $repoRoot "tools\diag\dos_text_check.c"
$exe = Join-Path $outputDir "V9XDTXT.EXE"

Invoke-V9xDiagToolBuild -Target Dos -OutputDir $outputDir `
    -Source $source -Executable $exe `
    -CompileArguments @("-bt=dos", "-ms", "-zq", "-wx",
        "-dV9X_BUILD_ID=`"$BuildId`"", "-fe=$exe", $source) `
    -ToolDescription "DOS text check" | Out-Null

$text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($exe))
if (-not $text.StartsWith("MZ") -or -not $text.Contains($BuildId)) {
    throw "The DOS text check is not an MZ executable carrying $BuildId."
}

Write-Output "Built DOS text check: $exe"
