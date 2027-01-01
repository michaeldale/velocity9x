[CmdletBinding()]
param(
    [string]$BuildId,
    [string]$DdkRoot = 'C:\98DDK',
    # Also build the VxD's op executor for this machine and run it against
    # plain memory (tools\diag\gf108_channel_vxdtest.c).
    [switch]$VxdTest,
    # Also run the driver's engine module for this chip against the model of
    # the card (tools\diag\gf108_engine_test.c), and DirectX 9's draws against
    # the model of the shaders (gf108_draw9_test.c).
    [switch]$EngineTest
)

# GFCH.VXD + V9XGFCH.EXE: the GeForce GT 630 (GF108) host channel, copy
# engine and, with /2d, graphics engine probe, Phases 3 and 4 of
# docs\plans\nvidia-gf108-gt630.md. Built as
# build-nv50-channel-probe.ps1 builds the GT218 one; the publisher also
# links the channel builder and, for /selftest, a model of the card.

$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot 'build\gf108-channel-probe'

. (Join-Path $PSScriptRoot 'common.ps1')
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback 'gf108-channel-local'
}
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') {
    throw 'BuildId may contain only letters, digits, dot, underscore, plus, and hyphen.'
}

$assembler = Join-Path $DdkRoot 'bin\win98\ML.EXE'
$vxdLinker = Join-Path $DdkRoot 'bin\LINK.EXE'
$ddkInclude = Join-Path $DdkRoot 'inc\win98'
$required = @($assembler, $vxdLinker, (Join-Path $ddkInclude 'VMM.INC'),
              (Join-Path $ddkInclude 'VWIN32.INC'))
$missing = @($required | Where-Object { -not (Test-Path -LiteralPath $_) })
if ($missing.Count -ne 0) {
    throw "Required Windows 98 DDK inputs are missing: $($missing -join ', ')"
}

$watcomRoot = $env:WATCOM
if (-not $watcomRoot -and (Test-Path -LiteralPath 'C:\WATCOM')) {
    $watcomRoot = 'C:\WATCOM'
}
if (-not $watcomRoot) {
    throw 'Open Watcom was not found. Set WATCOM or install it at C:\WATCOM.'
}
$compiler = Join-Path $watcomRoot 'binnt64\wcc386.exe'
$linker = Join-Path $watcomRoot 'binnt64\wlink.exe'
$dumper = Join-Path $watcomRoot 'binnt64\wdump.exe'
$libraries = @((Join-Path $watcomRoot 'lib386\nt\kernel32.lib'))
$env:WATCOM = $watcomRoot
$env:Path = "$(Join-Path $watcomRoot 'binnt64');$(Join-Path $watcomRoot 'binnt');$env:Path"
$env:INCLUDE = "$(Join-Path $watcomRoot 'h');$(Join-Path $watcomRoot 'h\nt')"
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null

# The VxD.
$definition = Join-Path $outputDir 'gfch.def'
$vxdObject = Join-Path $outputDir 'gf108_channel_probe.obj'
$vxdPath = Join-Path $outputDir 'gfch.vxd'
$vxdMap = Join-Path $outputDir 'gfch.map'
Set-Content -LiteralPath $definition -Encoding Ascii -Value @(
    'VXD GFCH DYNAMIC',
    "DESCRIPTION 'Velocity9x GT 630 copy engine probe'",
    'SEGMENTS',
    "    _LTEXT CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _LDATA CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _TEXT CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _DATA CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    CONST CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _BSS CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    'EXPORTS',
    '    GFCH_DDB @1'
)
$vxdSource = Join-Path $repoRoot 'tools\diag\gf108_channel_probe.asm'
& $assembler '-coff' '-DBLD_COFF' '-W2' '-Zd' '-c' '-Cx' '-DMASM6' '-Sg' `
    "-I$ddkInclude" "-Fo$vxdObject" $vxdSource
if ($LASTEXITCODE -ne 0) {
    throw 'The Windows 98 DDK assembler failed to build GFCH.VXD.'
}
& $vxdLinker '/VXD' '/NOD' $vxdObject '/IGNORE:4078' '/IGNORE:4039' `
    "/OUT:$vxdPath" "/MAP:$vxdMap" "/DEF:$definition"
if ($LASTEXITCODE -ne 0) {
    throw 'The Windows 98 DDK linker failed to create GFCH.VXD.'
}
$vxdBytes = [IO.File]::ReadAllBytes($vxdPath)
$le = if ($vxdBytes.Length -ge 64) { [BitConverter]::ToInt32($vxdBytes, 0x3c) } else { -1 }
if ($le -lt 0 -or $le + 1 -ge $vxdBytes.Length -or
    $vxdBytes[0] -ne 0x4d -or $vxdBytes[1] -ne 0x5a -or
    $vxdBytes[$le] -ne 0x4c -or $vxdBytes[$le + 1] -ne 0x45) {
    throw 'GFCH.VXD is not an MZ/LE image.'
}
if (-not [Text.Encoding]::ASCII.GetString($vxdBytes).Contains('GFCH_DDB')) {
    throw 'GFCH.VXD is missing its exported device descriptor.'
}

if ($VxdTest) {
    $hostObject = Join-Path $outputDir 'gfchhost.obj'
    $testObject = Join-Path $outputDir 'gfchtest.obj'
    $testProgram = Join-Path $outputDir 'gfchtest.exe'
    & $assembler '-coff' '-W2' '-c' '-Cx' '-DMASM6' '-DGF_HOST' `
        "-Fo$hostObject" $vxdSource
    if ($LASTEXITCODE -ne 0) {
        throw 'The assembler failed on the VxD executor for this machine.'
    }
    # Stack calling, so C and the assembly agree on names and arguments.
    & $compiler '-bt=nt' '-3s' '-zq' '-wx' '-we' `
        "-i=$(Join-Path $repoRoot 'include')" "-fo=$testObject" `
        (Join-Path $repoRoot 'tools\diag\gf108_channel_vxdtest.c')
    if ($LASTEXITCODE -ne 0) {
        throw 'Open Watcom failed to compile the VxD executor test.'
    }
    & $linker 'system' 'nt' 'option' 'quiet' 'name' $testProgram `
        'file' $testObject 'file' $hostObject
    if ($LASTEXITCODE -ne 0) {
        throw 'Open Watcom failed to link the VxD executor test.'
    }
    & $testProgram
    if ($LASTEXITCODE -ne 0) {
        throw 'The VxD executor test failed.'
    }
}

if ($EngineTest) {
    $testProgram = Join-Path $outputDir 'gfengine.exe'
    $testObjects = @()
    foreach ($source in @('tools\diag\gf108_engine_test.c',
                          'src\chipsets\nvidia\gf108\gf108_ce_fw.c',
                          'src\chipsets\nvidia\gf108\gf108_chan.c',
                          'src\chipsets\nvidia\gf108\gf108_fb.c',
                          'src\chipsets\nvidia\gf108\gf108_gr.c',
                          'src\chipsets\nvidia\gf108\gf108_gr_lists.c',
                          'src\chipsets\nvidia\gf108\gf108_gr_fw.c',
                          'src\chipsets\nvidia\gf108\gf108_2d.c',
                          'src\chipsets\nvidia\gf108\gf108_clk.c',
                          'src\chipsets\nvidia\gf108\gf108_shader.c',
                          'src\chipsets\nvidia\gf108\gf108_3d.c',
                          'src\chipsets\nvidia\gf108\gf108_d3d.c',
                          'src\chipsets\nvidia\ga102\ga102_chan.c')) {
        $object = Join-Path $outputDir ('test_' +
            [IO.Path]::GetFileNameWithoutExtension($source) + '.obj')
        # Not -we: the model compares addresses with its window's start, 0
        # here.
        & $compiler '-bt=nt' '-bm' '-5r' '-ox' '-zq' `
            "-i=$(Join-Path $repoRoot 'include')" `
            "-i=$(Join-Path $repoRoot 'src\display32')" `
            "-i=$(Join-Path $repoRoot 'src\display32\engines')" `
            "-i=$(Join-Path $repoRoot 'src')" `
            "-fo=$object" (Join-Path $repoRoot $source)
        if ($LASTEXITCODE -ne 0) {
            throw "Open Watcom failed to compile $source for the engine test."
        }
        $testObjects += @('file', $object)
    }
    & $linker 'system' 'nt' 'option' 'quiet' 'name' $testProgram @testObjects
    if ($LASTEXITCODE -ne 0) {
        throw 'Open Watcom failed to link the engine test.'
    }
    & $testProgram
    if ($LASTEXITCODE -ne 0) {
        throw 'The engine test failed.'
    }

    # DirectX 9's draws by d3d_gf108.c, before a channel that is only memory
    # (tools\diag\gf108_draw9_test.c).
    $testProgram = Join-Path $outputDir 'gfdraw9.exe'
    $testObjects = @()
    foreach ($source in @('tools\diag\gf108_draw9_test.c',
                          'tests\host\gf108_sh_sim.c',
                          'src\display32\d3d\d3d_gf108_map.c',
                          'src\display32\d3d\d3d_ffvs.c',
                          'src\display32\d3d\d3d_vs11_sm.c',
                          'src\display32\d3d\d3d_shader9.c',
                          'src\display32\r3d\r3d_tnl.c',
                          'src\chipsets\nvidia\gf108\gf108_gr.c',
                          'src\chipsets\nvidia\gf108\gf108_gr_lists.c',
                          'src\chipsets\nvidia\gf108\gf108_gr_fw.c',
                          'src\chipsets\nvidia\gf108\gf108_2d.c',
                          'src\chipsets\nvidia\gf108\gf108_shader.c',
                          'src\chipsets\nvidia\gf108\gf108_3d.c',
                          'src\chipsets\nvidia\gf108\gf108_d3d.c',
                          'src\chipsets\nvidia\gf108\gf108_ps11.c',
                          'src\chipsets\nvidia\gf108\gf108_vs.c')) {
        $object = Join-Path $outputDir ('draw9_' +
            [IO.Path]::GetFileNameWithoutExtension($source) + '.obj')
        & $compiler '-bt=nt' '-5r' '-ox' '-zq' '-wx' '-we' `
            "-i=$(Join-Path $repoRoot 'include')" `
            "-i=$(Join-Path $repoRoot 'src\display32')" `
            "-i=$(Join-Path $repoRoot 'src\display32\d3d')" `
            "-i=$(Join-Path $repoRoot 'src\display32\r3d')" `
            "-i=$(Join-Path $repoRoot 'src')" `
            "-i=$(Join-Path $repoRoot 'tests\host')" `
            "-fo=$object" (Join-Path $repoRoot $source)
        if ($LASTEXITCODE -ne 0) {
            throw "Open Watcom failed to compile $source for the draw test."
        }
        $testObjects += @('file', $object)
    }
    & $linker 'system' 'nt' 'option' 'quiet' 'name' $testProgram @testObjects
    if ($LASTEXITCODE -ne 0) {
        throw 'Open Watcom failed to link the draw test.'
    }
    & $testProgram
    if ($LASTEXITCODE -ne 0) {
        throw 'The draw test failed.'
    }
}

# The publisher.
$sources = @(
    (Join-Path $repoRoot 'tools\diag\gf108_channel_probe_win32.c'),
    (Join-Path $repoRoot 'tools\diag\gf108_channel_model.c'),
    (Join-Path $repoRoot 'src\chipsets\nvidia\gf108\gf108_ce_fw.c'),
    (Join-Path $repoRoot 'src\chipsets\nvidia\gf108\gf108_chan.c'),
    (Join-Path $repoRoot 'src\chipsets\nvidia\gf108\gf108_gr.c'),
    (Join-Path $repoRoot 'src\chipsets\nvidia\gf108\gf108_gr_lists.c'),
    (Join-Path $repoRoot 'src\chipsets\nvidia\gf108\gf108_gr_fw.c'),
    (Join-Path $repoRoot 'src\chipsets\nvidia\gf108\gf108_2d.c'),
    (Join-Path $repoRoot 'src\chipsets\nvidia\ga102\ga102_chan.c')
)
$objects = @()
foreach ($source in $sources) {
    $object = Join-Path $outputDir ([IO.Path]::GetFileNameWithoutExtension($source) + '.obj')
    & $compiler '-bt=nt' '-zq' '-wx' '-we' '-zl' '-s' `
        "-i=$(Join-Path $repoRoot 'include')" `
        "-dV9X_BUILD_ID=`"$BuildId`"" "-fo=$object" $source
    if ($LASTEXITCODE -ne 0) {
        throw "Open Watcom failed to compile $source."
    }
    $objects += $object
}
$executable = Join-Path $outputDir 'v9xgfch.exe'
$mapFile = Join-Path $outputDir 'v9xgfch.map'
$linkFile = Join-Path $outputDir 'v9xgfch.lnk'
$linkLines = @(
    'format windows nt',
    'runtime windows=4.0',
    'option quiet',
    'option nodefaultlibs',
    "option start='_V9xGf108ChannelEntry@0'",
    'option stack=65536',
    "option map='$mapFile'",
    "name '$executable'"
)
$linkLines += $objects | ForEach-Object { "file '$_'" }
$linkLines += $libraries | ForEach-Object { "library '$_'" }
Set-Content -LiteralPath $linkFile -Encoding Ascii -Value $linkLines
& $linker "@$linkFile"
if ($LASTEXITCODE -ne 0) {
    throw 'Open Watcom failed to link V9XGFCH.EXE.'
}
Add-V9xVersionResource -RepoRoot $repoRoot -WatcomRoot $watcomRoot -Image $executable `
    -BuildId $BuildId -FileDescription 'Velocity9x GT 630 copy engine probe' -Kind app

$dumpText = (@(& $dumper -e $executable 2>&1)) -join "`n"
if ($LASTEXITCODE -ne 0) {
    throw 'Open Watcom could not inspect V9XGFCH.EXE.'
}
$dllNames = [regex]::Matches($dumpText, 'DLL name = <([^>]+)>') |
    ForEach-Object { $_.Groups[1].Value.ToUpperInvariant() } |
    Sort-Object -Unique
$unexpected = @($dllNames | Where-Object { $_ -notin @('KERNEL32.DLL') })
if ($unexpected.Count -ne 0 -or $dumpText -match 'GetCommandLineW|__CHK') {
    throw 'V9XGFCH.EXE contains an incompatible runtime import.'
}

Write-Output "Built GT 630 copy engine probe VxD: $vxdPath"
Write-Output "Built GT 630 copy engine probe publisher: $executable"
