[CmdletBinding()]
param()

# The Shader Model 3.0 EffectEdit effects (tools\diag\sm3-effects), compiled
# as fx_2_0 by the Windows SDK's fxc.exe into build\sm3-effects: the whole
# effect, assembly passes included, must compile. Today's fxc cannot list
# an fx_2_0 effect, so each HLSL entry (VS, and PS where the pass's pixel
# shader is HLSL) is also compiled alone with a listing, to read the
# vs_3_0/ps_3_0 instructions it chose. EffectEdit compiles the .fx itself
# with the Summer 2004 compiler, which can choose differently; the
# assembly passes are the same tokens under either.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$sourceDir = Join-Path $repoRoot 'tools\diag\sm3-effects'
$outputDir = Join-Path $repoRoot 'build\sm3-effects'
$kits = 'C:\Program Files (x86)\Windows Kits\10\bin'

$fxc = Get-ChildItem -LiteralPath $kits -Directory -ErrorAction Stop |
    Sort-Object Name -Descending |
    ForEach-Object { Join-Path $_.FullName 'x64\fxc.exe' } |
    Where-Object { Test-Path -LiteralPath $_ } |
    Select-Object -First 1
if (-not $fxc) {
    throw "fxc.exe not found under $kits"
}
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null

$failed = 0
foreach ($effect in Get-ChildItem -LiteralPath $sourceDir -Filter '*.fx') {
    $base = Join-Path $outputDir $effect.BaseName
    $text = Get-Content -LiteralPath $effect.FullName -Raw
    & $fxc /nologo /T fx_2_0 "/Fo$base.fxo" $effect.FullName | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "FAIL $($effect.Name) (fx_2_0)"
        $failed++
        continue
    }
    $entries = @(@{ Entry = 'VS'; Target = 'vs_3_0' })
    if ($text -match 'float4\s+PS\s*\(') {
        $entries += @{ Entry = 'PS'; Target = 'ps_3_0' }
    }
    foreach ($e in $entries) {
        $listing = "$base.$($e.Entry.ToLower()).asm"
        & $fxc /nologo /T $e.Target /E $e.Entry "/Fc$listing" $effect.FullName |
            Out-Null
        if ($LASTEXITCODE -ne 0) {
            Write-Host "FAIL $($effect.Name) ($($e.Target) $($e.Entry))"
            $failed++
        }
    }
    Write-Host "Compiled $($effect.Name) -> $base.*"
}
if ($failed -ne 0) {
    throw "$failed effect(s) did not compile"
}
