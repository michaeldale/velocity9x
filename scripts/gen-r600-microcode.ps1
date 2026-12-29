[CmdletBinding()]
param(
    [string]$FirmwareDirectory,
    # The RV610's (HD 2400 Pro) files, fetched 2026-11-15 from the same
    # linux-firmware tree: its PFP is byte-identical to the RV630's (the
    # same SHA-256), its ME is its own.
    [string]$Rv610FirmwareDirectory,
    # The RS780's, which the Mobility HD 4200 (RS880) loads (Linux
    # r600_init_microcode), fetched 2026-12-09 from the same tree: a PFP
    # and an ME of their own.
    [string]$Rs780FirmwareDirectory,
    # The RV730's (HD 4670, R7xx), fetched 2026-12-16 from the same tree:
    # R7xx sizes, the ME one image and not three (rv770_cp_load_microcode).
    [string]$Rv730FirmwareDirectory,
    # The RV710's (Mobility HD 4570, M92), fetched 2026-12-29 from the same
    # tree: its PFP is byte-identical to the RV730's, its ME is its own.
    [string]$Rv710FirmwareDirectory
)

# Generates src\chipsets\ati\r600\r6_cp_microcode.c, the R6xx command
# processor microcode for the HD 2600 XT (RV630) as host-order dword
# arrays, from linux-firmware's radeon/RV630_pfp.bin and RV630_me.bin and
# LICENSE.radeon (fetched 2026-11-13 into build\external\rv630\firmware).
# Each file must match the SHA-256 recorded here, so a regenerated array is
# the one measured.
#
# Sizes are Linux radeon_ucode.h's: the PFP 576 dwords
# (R600_PFP_UCODE_SIZE), the ME three times 1792 (R600_PM4_UCODE_SIZE,
# r600_cp_load_microcode writes R600_PM4_UCODE_SIZE * 3 dwords). The .bin
# files hold big-endian dwords, which r600_cp_load_microcode converts with
# be32_to_cpup; the arrays hold the converted values, written to the data
# ports as they stand.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $FirmwareDirectory) {
    $FirmwareDirectory = Join-Path $repoRoot 'build\external\rv630\firmware'
}

$expected = @{
    'RV630_pfp.bin'  = 'c0f58b75401acef29861a399430ce51681a39771ca30d020de24358dc1909246'
    'RV630_me.bin'   = '2a7e310ab6fd2d8c466ddbb394ae0da26303b1da9f924c04d7cbc4f47836e9e0'
    'LICENSE.radeon' = 'fc6223d4bfe9f2f9e2eddc44b9fe5721d0caf49f01cb08d602906add686d8c6f'
}
foreach ($name in $expected.Keys) {
    $path = Join-Path $FirmwareDirectory $name
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Missing $path."
    }
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $expected[$name]) {
        throw "$name has SHA-256 $hash, expected $($expected[$name])."
    }
}

if (-not $Rv610FirmwareDirectory) {
    $Rv610FirmwareDirectory = Join-Path $repoRoot 'build\external\rv610\firmware'
}
$expectedRv610 = @{
    # The RV630's PFP hash: the same image.
    'RV610_pfp.bin' = 'c0f58b75401acef29861a399430ce51681a39771ca30d020de24358dc1909246'
    'RV610_me.bin'  = '566508c94ab890868242298a338e9362e893115a349f8548d26b9280ef9f4b4f'
}
foreach ($name in $expectedRv610.Keys) {
    $path = Join-Path $Rv610FirmwareDirectory $name
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Missing $path."
    }
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $expectedRv610[$name]) {
        throw "$name has SHA-256 $hash, expected $($expectedRv610[$name])."
    }
}

if (-not $Rs780FirmwareDirectory) {
    $Rs780FirmwareDirectory = Join-Path $repoRoot 'build\external\rs780\firmware'
}
$expectedRs780 = @{
    'RS780_pfp.bin' = 'f917ac9a3371e7315c295a2d29dfcc421be6f5aba1320b8b714df23105de9d69'
    'RS780_me.bin'  = 'f366be108b207332d52551693541ee3062467ff495bbe09245b4d084a340609e'
}
foreach ($name in $expectedRs780.Keys) {
    $path = Join-Path $Rs780FirmwareDirectory $name
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Missing $path."
    }
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $expectedRs780[$name]) {
        throw "$name has SHA-256 $hash, expected $($expectedRs780[$name])."
    }
}

if (-not $Rv730FirmwareDirectory) {
    $Rv730FirmwareDirectory = Join-Path $repoRoot 'build\external\rv730'
}
$expectedRv730 = @{
    'RV730_pfp.bin' = '7fd6822683b36a31173b42faa12a1cf2ab99b90db6bbca5fa8ca72ecedc833d5'
    'RV730_me.bin'  = '8e8434837a357e183bb7d6ec6b055bf3b99d83ce3bffb076acf575f49d6ef15c'
}
foreach ($name in $expectedRv730.Keys) {
    $path = Join-Path $Rv730FirmwareDirectory $name
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Missing $path."
    }
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $expectedRv730[$name]) {
        throw "$name has SHA-256 $hash, expected $($expectedRv730[$name])."
    }
}

if (-not $Rv710FirmwareDirectory) {
    $Rv710FirmwareDirectory = Join-Path $repoRoot 'build\external\rv710'
}
$expectedRv710 = @{
    # The RV730's PFP hash: the same image.
    'RV710_pfp.bin' = '7fd6822683b36a31173b42faa12a1cf2ab99b90db6bbca5fa8ca72ecedc833d5'
    'RV710_me.bin'  = '91f43071fd815b2d89722338923b6dc7e201752a2cab28d33b3b5152d251aa13'
}
foreach ($name in $expectedRv710.Keys) {
    $path = Join-Path $Rv710FirmwareDirectory $name
    if (-not (Test-Path -LiteralPath $path)) {
        throw "Missing $path."
    }
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($hash -ne $expectedRv710[$name]) {
        throw "$name has SHA-256 $hash, expected $($expectedRv710[$name])."
    }
}

function Format-V9xMicrocode {
    param([string]$Path, [int]$Dwords, [string]$Symbol)
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -ne $Dwords * 4) {
        throw "$Path is $($bytes.Length) bytes, expected $($Dwords * 4)."
    }
    $lines = @("const v9x_u32 $Symbol[$Dwords] = {")
    for ($row = 0; $row -lt $Dwords; $row += 4) {
        $cells = @()
        for ($column = 0; $column -lt 4 -and $row + $column -lt $Dwords; ++$column) {
            $at = ($row + $column) * 4
            $value = ([uint32]$bytes[$at] -shl 24) -bor ([uint32]$bytes[$at + 1] -shl 16) -bor
                     ([uint32]$bytes[$at + 2] -shl 8) -bor [uint32]$bytes[$at + 3]
            $cells += ('0x{0:x8}ul' -f $value)
        }
        $separator = if ($row + 4 -lt $Dwords) { ',' } else { '' }
        $lines += '    ' + ($cells -join ', ') + $separator
    }
    $lines += '};'
    return $lines
}

$license = Get-Content -LiteralPath (Join-Path $FirmwareDirectory 'LICENSE.radeon')
$output = @(
    '/*',
    ' * The ATI R6xx command processor microcode for the HD 2600 XT (RV630):',
    ' * the PFP (576 dwords) and ME (5376 dwords, three times',
    ' * R600_PM4_UCODE_SIZE) images Linux r600_cp_load_microcode writes to',
    ' * CP_PFP_UCODE_DATA and CP_ME_RAM_DATA, as host-order dwords.',
    ' *',
    ' * Generated by scripts\gen-r600-microcode.ps1 from linux-firmware''s',
    ' * radeon/RV630_pfp.bin (SHA-256',
    " * $($expected['RV630_pfp.bin']))",
    ' * and radeon/RV630_me.bin (SHA-256',
    " * $($expected['RV630_me.bin'])),",
    ' * measured loading and running on M-NZHWBR''s HD 2600 XT',
    ' * (docs\decisions\2026-11-13-rv630-cp-ring-test.md).',
    ' *',
    ' * The HD 2400 Pro (RV610) takes the same PFP (radeon/RV610_pfp.bin has',
    ' * the RV630''s SHA-256) and its own ME, radeon/RV610_me.bin (SHA-256',
    " * $($expectedRv610['RV610_me.bin'])).",
    ' *',
    ' * The Mobility HD 4200 (RS880) takes the RS780''s PFP and ME,',
    ' * radeon/RS780_pfp.bin (SHA-256',
    " * $($expectedRs780['RS780_pfp.bin']))",
    ' * and radeon/RS780_me.bin (SHA-256',
    " * $($expectedRs780['RS780_me.bin'])),",
    ' * measured drawing on M-08VNTK',
    ' * (docs\decisions\2026-12-09-rs880-hd4200-survey.md).',
    ' *',
    ' * The HD 4670 (RV730, R7xx) takes its own, radeon/RV730_pfp.bin',
    ' * (848 dwords, SHA-256',
    " * $($expectedRv730['RV730_pfp.bin']))",
    ' * and radeon/RV730_me.bin (1360 dwords, SHA-256',
    " * $($expectedRv730['RV730_me.bin'])).",
    ' *',
    ' * The Mobility HD 4570 (M92, an RV710) takes the same PFP',
    ' * (radeon/RV710_pfp.bin has the RV730''s SHA-256) and its own ME,',
    ' * radeon/RV710_me.bin (SHA-256',
    " * $($expectedRv710['RV710_me.bin'])).",
    ' * Do not edit: regenerate from the .bin files.',
    ' *',
    ' * linux-firmware WHENCE: "Licence: Redistributable. See LICENSE.radeon',
    ' * for details." LICENSE.radeon, reproduced as its redistribution terms',
    ' * require:',
    ' *'
)
foreach ($line in $license) {
    $output += (' * ' + $line).TrimEnd()
}
$output += @(
    ' */',
    '#include "velocity9x/r6_cp_microcode.h"',
    ''
)
$output += Format-V9xMicrocode -Path (Join-Path $FirmwareDirectory 'RV630_pfp.bin') -Dwords 576 -Symbol 'v9x_r6_rv630_pfp_microcode'
$output += ''
$output += Format-V9xMicrocode -Path (Join-Path $FirmwareDirectory 'RV630_me.bin') -Dwords 5376 -Symbol 'v9x_r6_rv630_me_microcode'
$output += ''
$output += Format-V9xMicrocode -Path (Join-Path $Rv610FirmwareDirectory 'RV610_me.bin') -Dwords 5376 -Symbol 'v9x_r6_rv610_me_microcode'
$output += ''
$output += Format-V9xMicrocode -Path (Join-Path $Rs780FirmwareDirectory 'RS780_pfp.bin') -Dwords 576 -Symbol 'v9x_r6_rs780_pfp_microcode'
$output += ''
$output += Format-V9xMicrocode -Path (Join-Path $Rs780FirmwareDirectory 'RS780_me.bin') -Dwords 5376 -Symbol 'v9x_r6_rs780_me_microcode'
$output += ''
$output += Format-V9xMicrocode -Path (Join-Path $Rv730FirmwareDirectory 'RV730_pfp.bin') -Dwords 848 -Symbol 'v9x_r7_rv730_pfp_microcode'
$output += ''
$output += Format-V9xMicrocode -Path (Join-Path $Rv730FirmwareDirectory 'RV730_me.bin') -Dwords 1360 -Symbol 'v9x_r7_rv730_me_microcode'
$output += ''
$output += Format-V9xMicrocode -Path (Join-Path $Rv710FirmwareDirectory 'RV710_me.bin') -Dwords 1360 -Symbol 'v9x_r7_rv710_me_microcode'

$target = Join-Path $repoRoot 'src\chipsets\ati\r600\r6_cp_microcode.c'
[IO.File]::WriteAllText($target, (($output -join "`r`n") + "`r`n"), [Text.Encoding]::ASCII)
Write-Output "Wrote $target."
