[CmdletBinding()]
param(
    [string]$BuildId
)

# V9XPAGE.EXE: a DOS program that pages the display with VBE 4F07h and
# leaves it paged, as DOS games do (tools\diag\vbe_page_dos.c).

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot "build\dos-diag"

. (Join-Path $PSScriptRoot "common.ps1")
. (Join-Path $PSScriptRoot "lib\diag-tool.ps1")
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback "dos-diag-local"
}

$source = Join-Path $repoRoot "tools\diag\vbe_page_dos.c"
$executable = Join-Path $outputDir "v9xpage.exe"

Invoke-V9xDiagToolBuild -Target Dos -OutputDir $outputDir `
    -Source $source -Executable $executable `
    -CompileArguments @("-bt=dos", "-ms", "-zq", "-wx",
        "-dV9X_BUILD_ID=`"$BuildId`"", "-fe=$executable", $source) `
    -ToolDescription "DOS VBE display-start pager" | Out-Null

$bytes = [System.IO.File]::ReadAllBytes($executable)
if ($bytes.Length -lt 2 -or $bytes[0] -ne 0x4d -or $bytes[1] -ne 0x5a) {
    throw "The V9XPAGE output is not an MZ executable."
}
if (-not [System.Text.Encoding]::ASCII.GetString($bytes).Contains($BuildId)) {
    throw "The V9XPAGE output does not contain the build identifier."
}

Write-Output "Built V9XPAGE: $executable"
