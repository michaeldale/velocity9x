[CmdletBinding()]
param(
    [string]$BuildId,
    [string]$DdkRoot = "C:\98DDK",
    # -1 means "use the family's DefaultMode". Any other value indexes the
    # family's Inf.ForcedModes, so the upper bound is that array's length and
    # is checked against the manifest once it is loaded rather than restated
    # here - a literal range silently went wrong whenever a family gained or
    # lost a forced mode.
    [int]$ForceModeIndex = -1,
    # Boot tracing is on by default: the driver records the furthest lifecycle
    # stage it reached in C:\V9XDIAG\V9XBOOT.INI, which the settings page reports and
    # the install guide asks testers to send in. -BootTrace is still accepted
    # so existing invocations keep working. Use -NoBootTrace to omit it.
    [switch]$BootTrace,
    [switch]$NoBootTrace,
    # Family manifest id under packaging\families.
    [string]$Family = 's3',
    # Build the mini-VDD with the set-and-ask-again mode sweep assembled in.
    # An experiment, not a shipping default: it drives 4F02h into the real
    # video BIOS at Device_Init. Pass it only for a package aimed at a machine
    # someone can recover. See build-minivdd-skeleton.ps1 -ModeSweep.
    [switch]$ModeSweep,
    # Differential builds for the full-screen DOS box hang. Experiments aimed
    # at one machine someone can recover; see build-minivdd-skeleton.ps1 and
    # docs\issues\2026-08-28-dos-box-entry-hang-gma950.md.
    [switch]$VgaReturn,
    [switch]$NoDpms,
    [switch]$NoScreenSwitch,
    # Trace the DOS-box round trip from the display driver, which can write a
    # file where the mini-VDD cannot. The instrument, not another elimination.
    [switch]$DosBoxTrace,
    # Trace the same round trip from the mini-VDD, over COM1. Needs a guest or
    # machine whose serial port is being captured - and it does not work: see
    # docs\decisions\2026-08-28-dos-box-exit-ninth-dot.md. -ScreenSwitchQuiet is
    # the same hooks with the writes assembled out, which is what says whether
    # the hooks or the writes were responsible.
    [switch]$ScreenSwitchTrace,
    [switch]$ScreenSwitchQuiet,
    # Trace the two VESA hooks, which every build installs already, so this adds
    # no dispatch entry. They are the only callbacks of ours that might still be
    # reached on the DOS-box path.
    [switch]$VesaTrace,
    # Advertise monitor D0-D3 from the mini-VDD; an instrument for the Stand By
    # issue, see build-minivdd-skeleton.ps1.
    [switch]$MonitorPowerTrial,
    # The caller has already run build-shared-components.ps1 with this
    # BuildId; build-all-packages.ps1 does, once for every family.
    [switch]$SkipShared
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot "lib\family.ps1")
. (Join-Path $PSScriptRoot "lib\inf.ps1")

$familyManifest = Import-V9xFamily -RepoRoot $repoRoot -Id $Family
if ($familyManifest.Inf.Generate -eq $false) {
    throw ("Family $Family installs by guarded file replacement and has no " +
           "INF package; build it with its own packaging script.")
}
$outputDir = Join-Path $repoRoot $familyManifest.Build.PackageOutput

# Before anything is compiled: the index has to be one this family has, and
# build-win16-ddi-skeleton.ps1 is handed it further down.
$forcedModes = @($familyManifest.Inf.ForcedModes)
if ($ForceModeIndex -lt -1 -or $ForceModeIndex -ge $forcedModes.Count) {
    throw ("-ForceModeIndex must be -1 (the family default) or an index into " +
           "family $Family's $($forcedModes.Count) forced modes " +
           "(0..$($forcedModes.Count - 1)); got $ForceModeIndex.")
}

. (Join-Path $PSScriptRoot "common.ps1")
$ProductVersion = Get-V9xProductVersion -RepoRoot $repoRoot
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback "phase3-matrix-local"
}
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') {
    throw "BuildId may contain only letters, digits, dot, underscore, plus, and hyphen."
}

$traceEnabled = -not $NoBootTrace
& (Join-Path $PSScriptRoot "build-win16-ddi-skeleton.ps1") `
    -BuildId $BuildId -DdkRoot $DdkRoot -ForceModeIndex $ForceModeIndex `
    -BootTrace:$traceEnabled -Family $Family -DosBoxTrace:$DosBoxTrace
$miniVddVbeCollect = ($familyManifest.Build.MiniVddVbeCollect -ne $false)
& (Join-Path $PSScriptRoot "build-minivdd-skeleton.ps1") `
    -BuildId $BuildId -DdkRoot $DdkRoot -Family $Family `
    -DisableVbeCollect:(-not $miniVddVbeCollect) -ModeSweep:$ModeSweep `
    -VgaReturn:$VgaReturn -NoDpms:$NoDpms -NoScreenSwitch:$NoScreenSwitch `
    -ScreenSwitchTrace:$ScreenSwitchTrace -ScreenSwitchQuiet:$ScreenSwitchQuiet `
    -VesaTrace:$VesaTrace -MonitorPowerTrial:$MonitorPowerTrial
& (Join-Path $PSScriptRoot "build-settings.ps1") -BuildId $BuildId `
    -ModesSummary $familyManifest.Package.ModesSummary
& (Join-Path $PSScriptRoot "build-settings-page.ps1") -BuildId $BuildId `
    -ModesSummary $familyManifest.Package.ModesSummary
if (-not $SkipShared) {
    & (Join-Path $PSScriptRoot "build-shared-components.ps1") `
        -BuildId $BuildId -DdkRoot $DdkRoot
}

$installSource = Join-Path $repoRoot "packaging\win98se\INSTALL.TXT"
$recoverSource = Join-Path $repoRoot "packaging\win98se\RECOVER.TXT"
$firstBootSource = Join-Path $repoRoot "packaging\win98se\FIRSTBOOT.TXT"
$noticesSource = Join-Path $repoRoot "packaging\win98se\NOTICES.TXT"
$normalRepairSource = Join-Path $repoRoot "packaging\win98se\V9XFIX.BAT"
$deploySource = Join-Path $repoRoot "packaging\win98se\V9XCOPY.BAT"

# The INF is now generated from the family manifest rather than rewritten out
# of packaging\win98se\velocity9x.inf, so a family can carry more than one
# chip. The checked-in INF is retired at phase 8.
$defaultMode = if ($ForceModeIndex -ge 0) {
    $forcedModes[$ForceModeIndex]
} else {
    $familyManifest.Inf.DefaultMode
}
$infLines = @(New-V9xInfText -Family $familyManifest -DefaultMode $defaultMode)
Assert-V9xInf -Lines $infLines -Family $familyManifest -DefaultMode $defaultMode
$expectedHardwareIds = @(Get-V9xFamilyHardwareIds -Family $familyManifest)
# "only" stops being true once the INF carries an ID-less manual-select model,
# which is the whole point of one: it installs where no PCI ID matches.
$manualTargetNote = if ($familyManifest.Inf.ContainsKey('ManualSelect')) {
    ", or no PCI bus at all via the manual-select model " +
    "`"$($familyManifest.Inf.ManualSelect.Description)`""
} else {
    " only"
}

New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
Remove-Item -LiteralPath (Join-Path $outputDir "V9XFIX.INF") -Force `
    -ErrorAction SilentlyContinue
Copy-Item -LiteralPath (Join-Path $repoRoot (Join-Path `
        $familyManifest.Build.SkeletonOutput "v9xdisp.drv")) `
    -Destination (Join-Path $outputDir "V9XDISP.DRV") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\minivdd32\v9xmini.vxd") `
    -Destination (Join-Path $outputDir "V9XMINI.VXD") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\settings\v9xset.exe") `
    -Destination (Join-Path $outputDir "V9XSET.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\settings-page\v9xsetp.dll") `
    -Destination (Join-Path $outputDir "V9XSETP.DLL") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\ddraw-hal\v9xhal.dll") `
    -Destination (Join-Path $outputDir "V9XHAL.DLL") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\opengl\v9xgl.dll") `
    -Destination (Join-Path $outputDir "V9XGL.DLL") -Force
# A family whose card has its own Glide ships neither DLL; a copy left in the
# output folder by an earlier build is removed so the file-set check below
# sees what this build made.
$shipsGlide = Test-V9xFamilyShipsGlide -Family $familyManifest
foreach ($glideFile in @("GLIDE2X.DLL", "GLIDE3X.DLL")) {
    Remove-Item -LiteralPath (Join-Path $outputDir $glideFile) -Force `
        -ErrorAction SilentlyContinue
}
if ($shipsGlide) {
    Copy-Item -LiteralPath (Join-Path $repoRoot "build\glide\glide2x.dll") `
        -Destination (Join-Path $outputDir "GLIDE2X.DLL") -Force
    Copy-Item -LiteralPath (Join-Path $repoRoot "build\glide3\glide3x.dll") `
        -Destination (Join-Path $outputDir "GLIDE3X.DLL") -Force
}
# ATI3DCIF.DLL, the 3DCIF interface ATI's Rage titles load, over the same
# render interface (docs\plans\ati-3dcif-wrapper.md, Phase 5). Every family
# carries it: the interface is not ATI's alone under Velocity9x.
Copy-Item -LiteralPath (Join-Path $repoRoot "build\cif\ATI3DCIF.DLL") `
    -Destination (Join-Path $outputDir "ATI3DCIF.DLL") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\gdi-smoke\v9xgdi.exe") `
    -Destination (Join-Path $outputDir "V9XGDI.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\palette-smoke\v9xpal.exe") `
    -Destination (Join-Path $outputDir "V9XPAL.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\mode-switch\v9xmsw.exe") `
    -Destination (Join-Path $outputDir "V9XMSW.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\power-cycle\v9xpwr.exe") `
    -Destination (Join-Path $outputDir "V9XPWR.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\ddraw-probe\v9xddp.exe") `
    -Destination (Join-Path $outputDir "V9XDDP.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\trace-dump\v9xtrace.exe") `
    -Destination (Join-Path $outputDir "V9XTRACE.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\update\v9xupd.exe") `
    -Destination (Join-Path $outputDir "V9XUPD.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\window-list\v9xwnd.exe") `
    -Destination (Join-Path $outputDir "V9XWND.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\vxd-probe\v9xprobe.vxd") `
    -Destination (Join-Path $outputDir "V9XPROBE.VXD") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\win16-loader-probe\v9x16ld.exe") `
    -Destination (Join-Path $outputDir "V9X16LD.EXE") -Force
Copy-Item -LiteralPath (Join-Path $repoRoot "build\driver-stage-probe\v9xstage.exe") `
    -Destination (Join-Path $outputDir "V9XSTAGE.EXE") -Force
Set-Content -LiteralPath (Join-Path $outputDir "VELOCITY9X.INF") `
    -Value $infLines -Encoding Ascii
# Every model the INF offers must be one V9XUPD.EXE can apply itself
# (src\common\update_inf.c), or an installed user's update would be
# refused for a reason only this build could have caught.
& (Join-Path $repoRoot "build\release-tools\v9xinfplan.exe") `
    (Join-Path $outputDir "VELOCITY9X.INF") | Out-Null
if ($LASTEXITCODE -ne 0) {
    throw ("The generated INF has a model V9XUPD.EXE cannot apply; " +
           "v9xinfplan printed why above.")
}
# INSTALL.TXT is a template: the family summary, the model-selection step and
# the after-first-boot mode wording all come from the manifest, so one file
# cannot describe another family's package (the vbe package shipped S3
# wording for two weeks before this).
$familySummaryLines = @(
    ("This package serves the {0} family." -f $familyManifest.DisplayName)
    $familyManifest.Description
    ("Hardware: {0}." -f $familyManifest.Floppy.HardwareIdHint)
)
$pciChips = @(Get-V9xFamilyPciChips -Family $familyManifest)
$modelLines = @('6. Select the model matching the fitted card:')
foreach ($chip in $pciChips) {
    $modelLines += ('   "{0}"' -f $chip.DeviceDesc)
}
if ($pciChips.Count -eq 0 -and $familyManifest.Inf.ContainsKey('ManualSelect')) {
    # A family whose only chip is ClassOnly (the vbe tier) has one model.
    $modelLines = @(
        ('6. Select "{0}".' -f $familyManifest.Inf.ManualSelect.Description)
        '   It names no card: it is offered for any VGA-class display adapter,'
        '   and the driver identifies the card itself at boot.'
    )
} elseif ($familyManifest.Inf.ContainsKey('ManualSelect')) {
    $modelLines += @(
        ('   On a machine with no PCI bus at all, none of those can match,')
        ('   because there is no PCI device for Windows to match them')
        ('   against. Pick "{0}" instead. It carries' -f
            $familyManifest.Inf.ManualSelect.Description)
        ('   no hardware ID, so it is offered for any display device and it')
        ('   is yours to choose correctly; the driver identifies the chip')
        ('   itself at boot.')
    )
}
$defaultModeParts = $defaultMode -split ','
$defaultModeText = '{0}x{1}x{2}' -f $defaultModeParts[1], $defaultModeParts[2],
    $defaultModeParts[0]
$modesLines = @(
    ("The first boot uses the mode set in the registry, or {0} if none is" -f
        $defaultModeText)
    'set. Display Properties, Settings, then offers:'
    $familyManifest.Package.ModesSummary
)
if ($miniVddVbeCollect) {
    $modesLines += @(
        ''
        'The driver also reads the modes the card''s video BIOS reports. After'
        'the first boot it adds the ones it can use to that list, so a capable'
        'card offers more than the modes above. Where the panel''s EDID can be'
        'read, it picks the fallback mode; it never overrides a mode you chose.'
    )
}
# The Glide paragraph follows Package.GlideWrappers, so a 3dfx package does not
# describe DLLs it does not carry.
$glideLines = if ($shipsGlide) {
    @(
        'GLIDE2X.DLL is a Glide 2 driver for games written for 3dfx Voodoo cards,'
        'drawing through the same engine. The INF copies it to SYSTEM unless a newer'
        'GLIDE2X.DLL is there already, as a Voodoo card''s own is; that one is kept.'
        'It has been run on the Intel GMA 950, and its probe on the HD 4600.'
        'GLIDE3X.DLL is the Glide 3 driver (Diablo II, Rollcage), over the same'
        'engine and copied under the same rule: a newer GLIDE3X.DLL, such as a'
        'Voodoo3''s own, is kept. It has been run on the ATI Rage XL and the Intel'
        'GMA 950.'
    )
} else {
    @(
        'This package installs no Glide driver: Glide games keep using the'
        'GLIDE2X.DLL and GLIDE3X.DLL installed for the card.'
    )
}
$glideLines += @(
    ''
    'ATI3DCIF.DLL is ATI''s 3D Rage interface (3DCIF), which games and demos'
    'written for ATI Rage cards load, drawing through the same engine. The INF'
    'copies it to SYSTEM over any ATI3DCIF.DLL already there: ATI''s own talks'
    'to ATI''s driver and cannot run on this one. A game that carries its own'
    'copy in its folder loads that first; rename it to use this one. It has'
    'been run with ATI''s SDK demos on the Rage IIC, the Rage XL and the Intel'
    'GMA 950. It is not supported on the Intel HD Graphics 4600: draws with a'
    'depth buffer are refused there.'
)
# What only one family's owners must do, such as files they fetch themselves
# (Package.InstallNotes, optional). Nothing, not an empty line, without it.
$familyNoteLines = @()
if ($familyManifest.Package.ContainsKey('InstallNotes')) {
    $familyNoteLines = @('') + @($familyManifest.Package.InstallNotes)
}
$installLines = Get-Content -LiteralPath $installSource | ForEach-Object {
    switch ($_) {
        '@FAMILY_SUMMARY@' { $familySummaryLines }
        '@MODEL_SELECTION@' { $modelLines }
        '@MODES_AFTER_FIRST_BOOT@' { $modesLines }
        '@GLIDE@' { $glideLines }
        '@FAMILY_NOTES@' { $familyNoteLines }
        default { $_ -replace '@DEFAULT_MODE@', $defaultModeText }
    }
}
Set-Content -LiteralPath (Join-Path $outputDir "INSTALL.TXT") `
    -Value $installLines -Encoding Ascii
Copy-Item -LiteralPath $recoverSource `
    -Destination (Join-Path $outputDir "RECOVER.TXT") -Force
Copy-Item -LiteralPath $firstBootSource `
    -Destination (Join-Path $outputDir "FIRSTBOOT.TXT") -Force
# The third-party licences whose terms travel with the binaries: the Rage
# 128 CCE microcode in V9XHAL.DLL is MIT and needs its notice shipped.
Copy-Item -LiteralPath $noticesSource `
    -Destination (Join-Path $outputDir "NOTICES.TXT") -Force
$normalRepairLines = Get-Content -LiteralPath $normalRepairSource
Set-Content -LiteralPath (Join-Path $outputDir "V9XFIX.BAT") `
    -Value $normalRepairLines -Encoding Ascii
$deployLines = Get-Content -LiteralPath $deploySource
Set-Content -LiteralPath (Join-Path $outputDir "V9XCOPY.BAT") `
    -Value $deployLines -Encoding Ascii

# The Intel family ships its own arm batch with this build's id and the
# canonical command CRC stamped in, so a Phase 4 round trip is one boot and
# needs no host-side arming step. Every machine-side gate is unchanged: the
# driver rechecks the build id, re-derives the CRC, and consumes the token
# once. Other families have no Phase 4 path and get no arm batch.
if ($familyManifest.Id -eq 'intel-gma') {
    $armSource = Join-Path $repoRoot "packaging\win98se\V9XARM.BAT"
    $armFacts = & (Join-Path $PSScriptRoot "check-intel-ring-plan.ps1") `
        -ComputeArm -Json | ConvertFrom-Json
    $armToken = 'p4-{0:yyyyMMdd}-{1}' -f (Get-Date), $BuildId
    $armLines = @(Get-Content -LiteralPath $armSource | ForEach-Object {
        $_.Replace('@@BUILDID@@', $BuildId).
           Replace('@@ARMCRC@@', $armFacts.ArmExecutionCrc).
           Replace('@@TOKEN@@', $armToken)
    })
    if (@($armLines | Where-Object { $_ -match '@@' }).Count -ne 0) {
        throw "V9XARM.BAT still contains an unsubstituted placeholder."
    }
    Set-Content -LiteralPath (Join-Path $outputDir "V9XARM.BAT") `
        -Value $armLines -Encoding Ascii

    # The Phase 5 armer on the same terms, so a colour or geometry experiment
    # is V9XCOPY then V9XARM5 in DOS rather than a host step with a build id
    # typed by hand. The CRCs come from the generated table, so they cannot be
    # stale relative to the binaries beside them - a stale combined CRC is
    # exactly what the arm gate caught after the S6 fix.
    #
    # The errata gate is enforced HERE, at package build, where the decision
    # record lives. Nothing on the stick can bypass it: without a decision on
    # record the file is never produced.
    $phase5Glob = Join-Path $repoRoot 'docs\decisions\*-intel-phase5-errata-gate*.md'
    if (@(Get-ChildItem -Path $phase5Glob -ErrorAction SilentlyContinue).Count -eq 0) {
        throw ('No Phase 5 errata-gate decision in docs\decisions, so ' +
               'V9XARM5.BAT will not be produced. An armed Phase 5 boot ' +
               'drives the GPU with 3D packets and the Phase 4 decision ' +
               'explicitly does not cover it.')
    }
    $gen5 = Import-PowerShellDataFile -LiteralPath (Join-Path $repoRoot 'scripts\data\intel-3d-stream.psd1')
    $arm5Source = Join-Path $repoRoot 'packaging\win98se\V9XARM5.BAT'
    $arm5Token = 'p5-{0:yyyyMMdd}-{1}' -f (Get-Date), $BuildId
    $arm5Lines = @(Get-Content -LiteralPath $arm5Source | ForEach-Object {
        $_.Replace('@@BUILDID@@', $BuildId).
           Replace('@@COMBINEDCRC@@', $gen5.Combinedcrc).
           Replace('@@P4CRC@@', $gen5.P4Crc).
           Replace('@@P5CRC@@', $gen5.P5crc).
           Replace('@@TOKEN@@', $arm5Token)
    })
    if (@($arm5Lines | Where-Object { $_ -match '@@' }).Count -ne 0) {
        throw 'V9XARM5.BAT still contains an unsubstituted placeholder.'
    }
    Set-Content -LiteralPath (Join-Path $outputDir 'V9XARM5.BAT') -Value $arm5Lines -Encoding Ascii

    # The Phase 6 armer, on the same terms and one gate further.
    #
    # Five draws in one boot is a DIFFERENT risk assessment from one, taken in
    # the 2026-09-16 amendment to the Phase 5 errata decision. The Phase 5
    # gate above does not cover it, so this file is produced only when that
    # amendment is on record - and the check looks for the amendment's own
    # text rather than merely for the file, because the file existed before
    # the amendment was written to it.
    $phase5Doc = @(Get-ChildItem -Path $phase5Glob -ErrorAction SilentlyContinue)
    $amended = $false
    foreach ($doc in $phase5Doc) {
        if ((Get-Content -LiteralPath $doc.FullName -Raw) -match
                '(?m)^## Amendment, 2026-09-16') {
            $amended = $true
        }
    }
    if (-not $amended) {
        throw ('The Phase 5 errata decision carries no 2026-09-16 five-draw ' +
               'amendment, so V9XARM6.BAT will not be produced. The Phase 5 ' +
               'decision authorises ONE draw per boot and says so explicitly; ' +
               'a Phase 6 boot performs one per scene. The check is on the ' +
               'amendment rather than on a scene count because the count ' +
               'changes with the table and the authorisation does not.')
    }
    $arm6Source = Join-Path $repoRoot 'packaging\win98se\V9XARM6.BAT'
    $arm6Token = 'p6-{0:yyyyMMdd}-{1}' -f (Get-Date), $BuildId
    $arm6Lines = @(Get-Content -LiteralPath $arm6Source | ForEach-Object {
        $_.Replace('@@BUILDID@@', $BuildId).
           Replace('@@SCENEARMCRC@@', $gen5.SceneArmCrc).
           Replace('@@P4CRC@@', $gen5.P4Crc).
           Replace('@@SCENECRC@@', $gen5.SceneCombinedCrc).
           Replace('@@TOKEN@@', $arm6Token)
    })
    if (@($arm6Lines | Where-Object { $_ -match '@@' }).Count -ne 0) {
        throw 'V9XARM6.BAT still contains an unsubstituted placeholder.'
    }
    Set-Content -LiteralPath (Join-Path $outputDir 'V9XARM6.BAT') -Value $arm6Lines -Encoding Ascii

    # The runtime Direct3D permission switch, on the same terms as the armers
    # above and behind its own authorisation.
    #
    # Sustained 3D is a third risk assessment, distinct from one draw per boot
    # and from five: it removes the draw bound, the combined-CRC gate and the
    # one-shot token altogether, and it is the amendment of 2026-09-16 that
    # takes it. Produced only when that amendment is on record, and the check
    # is on the amendment's own heading rather than on the file existing,
    # because the file predates it.
    #
    # No placeholders: this carries no build id, no token and no CRC. It sets
    # a retained permission rather than arming a run, so there is nothing in
    # it that could go stale relative to the binaries beside it - which is
    # also why it is copied verbatim and checked for that.
    $sustained = $false
    foreach ($doc in $phase5Doc) {
        if ((Get-Content -LiteralPath $doc.FullName -Raw) -match
                '(?m)^## Amendment, 2026-09-16: sustained 3D work is authorised') {
            $sustained = $true
        }
    }
    if (-not $sustained) {
        throw ('The Phase 5 errata decision carries no 2026-09-16 ' +
               'sustained-3D amendment, so V9X3D.BAT will not be produced. ' +
               'Every armed boot runs a stream this project generated and ' +
               'checked; the runtime path runs whatever an application ' +
               'builds, and that is the authorisation that covers it.')
    }
    $switchSource = Join-Path $repoRoot 'packaging\win98se\V9X3D.BAT'
    $switchLines = @(Get-Content -LiteralPath $switchSource)
    if (@($switchLines | Where-Object { $_ -match '@@' }).Count -ne 0) {
        throw 'V9X3D.BAT carries a placeholder, which it must not.'
    }
    Set-Content -LiteralPath (Join-Path $outputDir 'V9X3D.BAT') -Value $switchLines -Encoding Ascii
}

# The Status line says what a release check measured on this package and
# where it is recorded, from the family's own manifest, so that changing the
# claim means editing that manifest beside a record. It used to be one
# literal for every family, which understated some and could never be
# right (docs\issues\2026-08-30-package-status-string-is-hardcoded.md).
$testedStatus = [string]$familyManifest.Package.TestedStatus
$checkRecords = @($familyManifest.Package.CheckRecord | Where-Object { $_ })
if (-not $testedStatus -or $checkRecords.Count -eq 0) {
    throw "Family '$($familyManifest.Id)' has no Package.TestedStatus or Package.CheckRecord."
}
foreach ($record in $checkRecords) {
    if (-not (Test-Path -LiteralPath (Join-Path $repoRoot $record) -PathType Leaf)) {
        throw "Family '$($familyManifest.Id)': CheckRecord '$record' does not exist."
    }
}

$manifest = @(
    "Velocity9x active display bring-up package",
    "Version: $ProductVersion",
    "Build: $BuildId",
    "Target: Windows 98SE, $($expectedHardwareIds -join ', ')$manualTargetNote",
    "Modes: $($familyManifest.Package.ModesSummary)",
    "Forced diagnostic mode index: $ForceModeIndex (-1 means registry-selected)",
    "Boot trace: $traceEnabled (writes C:\V9XDIAG\V9XBOOT.INI)",
    "Rendering: Windows DIB Engine plus DirectDraw HAL",
    "Mini-VDD callbacks: D0-only caps + guarded VESA DPMS + Win98 power state",
    "Settings: read-only bring-up status, report, and recovery shortcut",
    "Display Properties: read-only Velocity9x tab via V9XSETP.DLL",
    "GDI test: on-screen primitives, blits, and tolerant pixel readback",
    "Palette test: 8-bit reserved-entry animation and screen readback",
    "Mode switching: live same-depth via ReEnable; depth change needs restart",
    "DirectDraw HAL: $($familyManifest.Package.HalDescription)",
    "OpenGL: V9XGL.DLL, an OpenGL 1.1 ICD registered under OpenGLDrivers (16-bit desktops the engine can draw)"
) + @(if ($shipsGlide) {
    "Glide: GLIDE2X.DLL, Glide 2.x over the same engine; never copied over a newer GLIDE2X.DLL, such as a 3dfx card's"
    "Glide 3: GLIDE3X.DLL, Glide 3.x over the same engine; never copied over a newer GLIDE3X.DLL, such as a Voodoo3's"
} else {
    "Glide: not included; the card keeps the GLIDE2X.DLL and GLIDE3X.DLL installed for it"
}) + @(
    "3DCIF: ATI3DCIF.DLL, ATI's 3D Rage interface over the same engine; replaces ATI's own, which cannot run on this driver",
    "Mode-switch test: V9XMSW.EXE (/set:WxHxB, /cycle:N, /depth:N, /cursor)",
    "Monitor-power test: V9XPWR.EXE (D3 off, then D0 wake)",
    "DirectDraw probe: V9XDDP.EXE (flip timing and mode honesty)",
    "HAL trace: driver writes C:\V9XDIAG\V9XTRACE.INI on faults; V9XTRACE.EXE writes live snapshots C:\V9XDIAG\V9XSNAP.INI, V9XSNA1-7.INI, with builds, card, installed files and programs",
    "Window inventory: V9XWND.EXE writes GDI-free C:\V9XDIAG\V9XWND.INI",
    "Reports: V9XUPD.EXE /REPORT (Send report... on the Advanced tab) runs V9XTRACE.EXE and sends C:\V9XDIAG files to michaeldale.com.au on request; both are installed in the system directory",
    "Preflight: V9XSTAGE.EXE (no mode change and no installation)",
    "Status: $testedStatus. Record: $($checkRecords -join ', ')",
    "",
    "Read FIRSTBOOT.TXT, INSTALL.TXT, and RECOVER.TXT before selecting the INF."
)
Set-Content -LiteralPath (Join-Path $outputDir "MANIFEST.TXT") `
    -Encoding Ascii -Value $manifest

$hashLines = Get-ChildItem -LiteralPath $outputDir -File |
    Where-Object { $_.Name -ne "SHA256.TXT" } |
    Sort-Object Name |
    ForEach-Object {
        $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash
        "$hash  $($_.Name)"
    }
Set-Content -LiteralPath (Join-Path $outputDir "SHA256.TXT") `
    -Encoding Ascii -Value $hashLines

$expectedPackageFiles = @(
    "ATI3DCIF.DLL",
    "FIRSTBOOT.TXT", "INSTALL.TXT", "MANIFEST.TXT", "NOTICES.TXT",
    "RECOVER.TXT", "SHA256.TXT",
    "V9X16LD.EXE", "V9XCOPY.BAT", "V9XDDP.EXE", "V9XDISP.DRV",
    "V9XFIX.BAT", "V9XHAL.DLL", "V9XGL.DLL",
    "V9XGDI.EXE", "V9XMSW.EXE", "V9XPAL.EXE", "V9XPWR.EXE",
    "V9XMINI.VXD", "V9XPROBE.VXD",
    "V9XSET.EXE", "V9XSETP.DLL", "V9XSTAGE.EXE", "V9XTRACE.EXE",
    "V9XUPD.EXE", "V9XWND.EXE",
    "VELOCITY9X.INF"
)
if ($shipsGlide) {
    $expectedPackageFiles += "GLIDE2X.DLL"
    $expectedPackageFiles += "GLIDE3X.DLL"
}
if ($familyManifest.Id -eq 'intel-gma') {
    $expectedPackageFiles += "V9XARM.BAT"
    $expectedPackageFiles += "V9XARM5.BAT"
    $expectedPackageFiles += "V9XARM6.BAT"
    $expectedPackageFiles += "V9X3D.BAT"
}
$actualPackageFiles = @(Get-ChildItem -LiteralPath $outputDir -File |
    ForEach-Object { $_.Name } | Sort-Object)
$unexpectedPackageFiles = @($actualPackageFiles |
    Where-Object { $_ -notin $expectedPackageFiles })
$missingPackageFiles = @($expectedPackageFiles |
    Where-Object { $_ -notin $actualPackageFiles })
if ($unexpectedPackageFiles.Count -ne 0 -or $missingPackageFiles.Count -ne 0) {
    throw "Active package file-set mismatch. Missing: $($missingPackageFiles -join ', '); unexpected: $($unexpectedPackageFiles -join ', ')"
}

$vmStageDir = Join-Path $repoRoot $familyManifest.Build.VmStageDirectory
New-Item -ItemType Directory -Force -Path $vmStageDir | Out-Null
Remove-Item -LiteralPath (Join-Path $vmStageDir "V9XFIX.INF") -Force `
    -ErrorAction SilentlyContinue
Get-ChildItem -LiteralPath $outputDir -File | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $vmStageDir -Force
}

Write-Output "Built host-audited active package: $outputDir"
Write-Output "Staged for the currently mounted folder CD: $vmStageDir"
Write-Output "Guest activation remains blocked on a cold VM disk/NVR backup."
