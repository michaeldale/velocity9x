[CmdletBinding()]
param(
    [string]$BuildId,
    [string]$DdkRoot = "C:\98DDK",
    [switch]$DisableVbeCollect,
    # Assemble in the set-and-ask-again mode sweep. Off by default and
    # deliberately so: it issues 4F02h into the real video BIOS at
    # Device_Init, which is a heavier call than the collection's and can hang
    # a boot on a BIOS that does not come back. See V9xMini_Vbe_Sweep in
    # src\minivdd32\loader.asm and
    # docs\decisions6-08-28-pineview-vbe-mode-list.md for what it is for.
    [switch]$ModeSweep,
    # Differential builds for the full-screen DOS box hang,
    # docs\issues\2026-08-28-dos-box-entry-hang-gma950.md. Experiments, not
    # shipping options: neither is in any package the release folder carries.
    #
    # -VgaReturn hooks PRE_HIRES_TO_VGA and sets INT 10h mode 3 there, before
    # the main VDD takes its own route out of the linear-framebuffer mode. It
    # runs the real video BIOS with no timeout and can hang a machine that did
    # not hang before.
    #
    # -NoDpms also removes the S3 sequencer and CRTC writes from an S3-family
    # build. Non-S3 images never assemble those writes, independently of this
    # experimental switch.
    [switch]$VgaReturn,
    [switch]$NoDpms,
    # -NoVramSize leaves out the REGISTER_DISPLAY_DRIVER and GET_TOTAL_VRAM_SIZE
    # dispatch entries, so the main VDD is never told the card's memory size -
    # the state every build before 2026-08-29 shipped in. Differential build for
    # the physical Trio64 desktop-doubling fault; not for shipping.
    [switch]$NoVramSize,
    # -IoTrace traps the 8514/A port file for V86 VMs only, passing every
    # access through at its original width and logging it for the V9XIOTR
    # readout tool. Instrument for the physical Trio64 DOS-box desktop
    # doubling; not for shipping.
    [switch]$IoTrace,
    # -NoShieldAdvFunc removes the ADVFUNC shield, which every build otherwise
    # carries: a V86 VM's write to ADVFUNC_CNTL (4AE8H) is swallowed instead
    # of passed through, because the DOS VM's video BIOS writes 02H there on
    # every windowed DOS box and that write alone drops a Trio64 out of
    # enhanced mode (docs\issues\2026-09-06-dos-box-doubles-the-desktop-on-
    # physical-trio64.md). Differential build for the A/B; not for shipping.
    # With -IoTrace the shield is a branch of the trace handler, so this
    # switch works in both builds.
    [switch]$NoShieldAdvFunc,
    # -NoInt10Guard removes the INT 10h mode-set guard, which every build
    # otherwise carries, trace builds included: a mode set (AH=00h, or
    # AX=4F02h) from a DOS VM that does not own the screen is not run,
    # because the video BIOS's mode set at DOS VM creation reprograms the
    # Windows display through ports the main VDD does not trap
    # (docs\decisions\2026-10-23-a-dos-vm-reprograms-the-gma-through-its-io-bar.md).
    # Differential build for the A/B; not for shipping.
    [switch]$NoInt10Guard,
    # -NoScreenSwitch refuses the full-screen DOS box outright, through
    # CHECK_SCREEN_SWITCH_OK. The DDK's own XGA mini-VDD does this for a
    # driver in a VESA mode, for the reason that applies to tier-0: the
    # hardware state cannot be reliably saved and restored. Unlike the two
    # above, this one is a candidate for shipping if it works.
    [switch]$NoScreenSwitch,
    # -ScreenSwitchTrace installs observer-only hooks on the four HiRes/VGA
    # notifications plus CHECK_SCREEN_SWITCH_OK, each of which writes one serial
    # line and returns. It changes no register of the card and refuses nothing.
    # See the observer bodies in src\minivdd32\loader.asm for why SAVE_REGISTERS
    # is not among them.
    #
    # It also does not work: with it installed the box never reaches full screen
    # and the Win16 side wedges, and no line is emitted
    # (docs\decisions\2026-08-28-dos-box-exit-ninth-dot.md).
    #
    # -ScreenSwitchQuiet is the same five hooks with the serial writes assembled
    # out, which is what separates the two mechanisms that fit that result: a
    # dispatch entry in one of those slots changing the main VDD's path, or the
    # serial write itself deadlocking in that context. The outcome is the whole
    # readout - there is nothing to read but how the round trip behaves - so the
    # Device_Init marker names the variant.
    [switch]$ScreenSwitchTrace,
    [switch]$ScreenSwitchQuiet,
    # -VesaTrace writes one serial line at the entry of each VESA hook. Those
    # two are installed in every build already, so unlike the switches above it
    # adds no dispatch entry - which is the whole point: the screen-switch slots
    # cannot be hooked without breaking the transition, and these two are the
    # only callbacks of ours left that might be reached on that path.
    [switch]$VesaTrace,
    # -MonitorPowerTrial advertises monitor D0-D3 instead of D0 only, to see
    # whether Windows calls SET_MONITOR_POWER_STATE across an APM Stand By.
    # An instrument: the 2026-08-11 decision withholds the low states.
    [switch]$MonitorPowerTrial,
    # Which family's baseline VBE mode numbers become the generated rescue-probe
    # list. The mini-VDD image itself is family-independent apart from this list
    # and the -DisableVbeCollect gate, which is why the parameter is optional:
    # a standalone build (docs\BUILDING.md) gets the generic VBE family's modes
    # and says so, and build-active-package.ps1 passes the family it is packaging.
    [string]$Family = "vbe"
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$outputDir = Join-Path $repoRoot "build\minivdd32"

. (Join-Path $PSScriptRoot "common.ps1")
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback "minivdd-local"
}
if ($BuildId -notmatch '^[A-Za-z0-9._+-]+$') {
    throw "BuildId may contain only letters, digits, dot, underscore, plus, and hyphen."
}

# The VxD stamps its id into nine strings in locked data, so every character
# of the id moves everything after them. On the RS690 (M-GB8KRE) the same
# source booted with an 8-character id and black-screened with the
# 14-character "-dirty" one, in both the vbe and ati families; the mechanism
# is not known (docs\issues\2026-11-04-rs690-ati-build-black-screen-at-boot.md).
# A fixed-width id makes a dirty test build lay out exactly like the clean
# commit it becomes, so what was booted is what ships. Eight characters is
# the width releases already carry. The "-dirty" mark is dropped here only;
# the display driver and HAL still log the full id.
$VxdBuildIdWidth = 8
$vxdBuildId = ($BuildId -replace '-dirty$', '')
if ($vxdBuildId.Length -gt $VxdBuildIdWidth) {
    $vxdBuildId = $vxdBuildId.Substring(0, $VxdBuildIdWidth)
}
$vxdBuildId = $vxdBuildId.PadRight($VxdBuildIdWidth, '_')

$assembler = Join-Path $DdkRoot "bin\win98\ML.EXE"
$linker = Join-Path $DdkRoot "bin\LINK.EXE"
$ddkInclude = Join-Path $DdkRoot "inc\win98"
$requiredInputs = @($assembler, $linker,
                    (Join-Path $ddkInclude "VMM.INC"),
                    (Join-Path $ddkInclude "MINIVDD.INC"))
$missingInputs = @($requiredInputs | Where-Object {
    -not (Test-Path -LiteralPath $_)
})
if ($missingInputs.Count -ne 0) {
    throw "Required Windows 98 DDK inputs are missing: $($missingInputs -join ', ')"
}

New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
$buildInclude = Join-Path $outputDir "V9XBUILD.INC"
$definitionFile = Join-Path $outputDir "v9xmini.def"
$objectPath = Join-Path $outputDir "loader.obj"
$vxdPath = Join-Path $outputDir "v9xmini.vxd"
$mapPath = Join-Path $outputDir "v9xmini.map"
$s3Dpms = ($Family -eq 's3') -and (-not $NoDpms)
# The Mach64's CRTC_GEN_CNTL sync bits, written only by the ati family image
# (V9xMini_Ati_Set_Dpms says why it is a separate proc).
$atiDpms = ($Family -eq 'ati') -and (-not $NoDpms)
$intelMmio = ($Family -eq 'intel-gma')
# The Rage Mobility-M's register BAR map for its Direct3D engine.
$atiMmio = ($Family -eq 'ati')
# The SiS 6326's register BAR map for its 2D engine.
$sisMmio = ($Family -eq 'sis')
# The MGA-2064W's control aperture map for its drawing engine.
$mgaMmio = ($Family -eq 'matrox')
# The VSA-100's 2D register block map for its 2D engine.
$tdfxMmio = ($Family -eq '3dfx')
# The RIVA 128's BAR0 map for its 2D engine.
$nv3Mmio = ($Family -eq 'nvidia')
# The CR91 answer NVIDIA's BIOS needs to write text in a DOS window. The vbe
# family, which runs on any card, first checks that the BIOS is NVIDIA's.
$nvDosText = ($Family -eq 'nvidia') -or ($Family -eq 'vbe')
$nvDosTextAnyCard = ($Family -eq 'vbe')
# The vm family's block of guest RAM for VMware's SVGA3D objects.
$vmPool = ($Family -eq 'vm')

$buildIncludeLines = @(
    "V9xMiniVddBuildId db `"velocity9x:$vxdBuildId`", 0",
    "V9xMiniInitLine db `"V9X-MINI init build=$vxdBuildId`", 13, 10",
    "V9xMiniInitLineLength equ `$ - V9xMiniInitLine",
    "V9xMiniPowerCallbacksLine db `"V9X-MINI power-callbacks-ok callbacks=4 build=$vxdBuildId`", 13, 10",
    "V9xMiniPowerCallbacksLineLength equ `$ - V9xMiniPowerCallbacksLine",
    "V9xMiniDefaultsLine db `"V9X-MINI power-defaults callbacks=0 build=$vxdBuildId`", 13, 10",
    "V9xMiniDefaultsLineLength equ `$ - V9xMiniDefaultsLine",
    "V9xMiniPowerOnLine db `"V9X-MINI monitor-power D0`", 13, 10",
    "V9xMiniPowerOnLineLength equ `$ - V9xMiniPowerOnLine",
    "V9xMiniPowerOffLine db `"V9X-MINI monitor-power low`", 13, 10",
    "V9xMiniPowerOffLineLength equ `$ - V9xMiniPowerOffLine",
    "V9xMiniFailLine db `"V9X-MINI init-fail build=$vxdBuildId`", 13, 10",
    "V9xMiniFailLineLength equ `$ - V9xMiniFailLine",
    "V9xMiniVbeStartLine db `"V9X-MINI vbe-collect start build=$vxdBuildId`", 13, 10",
    "V9xMiniVbeStartLineLength equ `$ - V9xMiniVbeStartLine",
    "V9xMiniVbeDoneLine db `"V9X-MINI vbe-collect done`", 13, 10",
    "V9xMiniVbeDoneLineLength equ `$ - V9xMiniVbeDoneLine",
    "V9xMiniVbeCallLine db `"V9X-MINI vbe-call fn=`"",
    "V9xMiniVbeCallFnHex db `"0000`"",
    "db `" arg=`"",
    "V9xMiniVbeCallArgHex db `"0000`", 13, 10",
    "V9xMiniVbeCallLineLength equ `$ - V9xMiniVbeCallLine",
    "V9xMiniVbeCallRetLine db `"V9X-MINI vbe-call ret=`"",
    "V9xMiniVbeCallRetHex db `"0000`", 13, 10",
    "V9xMiniVbeCallRetLineLength equ `$ - V9xMiniVbeCallRetLine",
    "V9xMiniVbeStatusLine db `"V9X-MINI vbe-status ptr=`"",
    "V9xMiniVbeStatusPtrSegHex db `"0000`"",
    "db `":`"",
    "V9xMiniVbeStatusPtrOffHex db `"0000`"",
    "db `" self=`"",
    "V9xMiniVbeStatusPtrSelfHex db `"0000`"",
    "db `" listed=`"",
    "V9xMiniVbeStatusListedHex db `"0000`"",
    "db `" queried=`"",
    "V9xMiniVbeStatusQueriedHex db `"0000`"",
    "db `" cached=`"",
    "V9xMiniVbeStatusCachedHex db `"0000`"",
    "db `" failed=`"",
    "V9xMiniVbeStatusFailedHex db `"0000`"",
    "db `" overflow=`"",
    "V9xMiniVbeStatusOverflowHex db `"0000`"",
    "db `" probed=`"",
    "V9xMiniVbeStatusProbedHex db `"0000`"",
    "db `" flags=`"",
    "V9xMiniVbeStatusFlagsHex db `"0000`", 13, 10",
    "V9xMiniVbeStatusLineLength equ `$ - V9xMiniVbeStatusLine",
    # The memory-type inspection brackets its MSR reads, so a CPU that claims
    # MTRR support and then faults on RDMSR names the step in a serial capture
    # instead of hanging the boot silently.
    "V9xMiniMtrrReadLine db `"V9X-MINI mtrr-read start`", 13, 10",
    "V9xMiniMtrrReadLineLength equ `$ - V9xMiniMtrrReadLine",
    "V9xMiniMtrrDoneLine db `"V9X-MINI mtrr-read done`", 13, 10",
    "V9xMiniMtrrDoneLineLength equ `$ - V9xMiniMtrrDoneLine",
    # One line when the display driver reaches REGISTER_DISPLAY_DRIVER, which
    # is how a capture says whether the main VDD routed the call at all - it
    # answers the service number either way. Registration-time only, so it
    # costs one line per boot.
    "V9xMiniRegDdLine db `"V9X-MINI regdd-called`", 13, 10",
    "V9xMiniRegDdLineLength equ `$ - V9xMiniRegDdLine",
    # And one when the main VDD first asks for the size. Latched to a single
    # line: a query callback can be called repeatedly and the question is
    # only whether it is ever asked at all.
    "V9xMiniVramAskLine db `"V9X-MINI vram-asked`", 13, 10",
    "V9xMiniVramAskLineLength equ `$ - V9xMiniVramAskLine"
)
if ($DisableVbeCollect) {
    $buildIncludeLines += @(
        "V9xMiniVbeDisabledLine db `"V9X-MINI vbe-collect disabled build=$vxdBuildId`", 13, 10",
        "V9xMiniVbeDisabledLineLength equ `$ - V9xMiniVbeDisabledLine"
    )
}
# The shield's own handler, and so its boot line, exist only in the shipping
# form: the -IoTrace build carries the shield inside the trace handler and
# reports through V9XIOTR instead. The line is a marker below, so it is added
# only when the source references it.
$shieldStandalone = (-not $NoShieldAdvFunc) -and (-not $IoTrace)
if ($shieldStandalone) {
    $buildIncludeLines += @(
        "V9xMiniShieldLine db `"V9X-MINI advfunc-shield on build=$vxdBuildId`", 13, 10",
        "V9xMiniShieldLineLength equ `$ - V9xMiniShieldLine"
    )
}
if (-not $NoInt10Guard) {
    $buildIncludeLines += @(
        "V9xMiniInt10GuardLine db `"V9X-MINI int10-guard on build=$vxdBuildId`", 13, 10",
        "V9xMiniInt10GuardLineLength equ `$ - V9xMiniInt10GuardLine"
    )
}
if ($atiDpms) {
    $buildIncludeLines += @(
        "V9xMiniAtiDpmsFoundLine db `"V9X-MINI ati-dpms mach64 build=$vxdBuildId`", 13, 10",
        "V9xMiniAtiDpmsFoundLineLength equ `$ - V9xMiniAtiDpmsFoundLine",
        "V9xMiniAtiDpmsNoneLine db `"V9X-MINI ati-dpms none build=$vxdBuildId`", 13, 10",
        "V9xMiniAtiDpmsNoneLineLength equ `$ - V9xMiniAtiDpmsNoneLine"
    )
}
if (-not $s3Dpms) {
    $buildIncludeLines += @(
        "V9xMiniDpmsDisabledLine db `"V9X-MINI dpms-guarded family=$Family build=$vxdBuildId`", 13, 10",
        "V9xMiniDpmsDisabledLineLength equ `$ - V9xMiniDpmsDisabledLine"
    )
}
if ($intelMmio) {
    $buildIncludeLines += @(
        "V9xMiniIntelMmioLine db `"V9X-MINI intel-mmio read-only family=$Family build=$vxdBuildId`", 13, 10",
        "V9xMiniIntelMmioLineLength equ `$ - V9xMiniIntelMmioLine"
    )
}
if ($VesaTrace) {
    $buildIncludeLines += @(
        "V9xMiniVesaEntryLine db `"V9X-MINI vesa-support-entry ax=0000 bx=0000`", 13, 10",
        "V9xMiniVesaEntryLineLength equ `$ - V9xMiniVesaEntryLine",
        "V9xMiniVesaEntryAxAt equ V9xMiniVesaEntryLine + 31",
        "V9xMiniVesaEntryBxAt equ V9xMiniVesaEntryLine + 39",
        "V9xMiniVesaPostLine db `"V9X-MINI vesa-post-entry dx=0000 bx=0000`", 13, 10",
        "V9xMiniVesaPostLineLength equ `$ - V9xMiniVesaPostLine",
        "V9xMiniVesaPostDxAt equ V9xMiniVesaPostLine + 28",
        "V9xMiniVesaPostBxAt equ V9xMiniVesaPostLine + 36",
        "V9xMiniCapsTraceLine db `"V9X-MINI monitor-caps 0000`", 13, 10",
        "V9xMiniCapsTraceLineLength equ `$ - V9xMiniCapsTraceLine",
        "V9xMiniCapsTraceAt equ V9xMiniCapsTraceLine + 22"
    )
}
if ($ScreenSwitchQuiet) {
    # The quiet variant's hooks write nothing, so this Device_Init line is the
    # only thing that says which image is running.
    $buildIncludeLines += @(
        "V9xMiniSsTraceLine db `"V9X-MINI screen-switch-quiet build=$vxdBuildId`", 13, 10",
        "V9xMiniSsTraceLineLength equ `$ - V9xMiniSsTraceLine"
    )
}
if ($ScreenSwitchTrace) {
    # One line per callback, so the order they arrive in is the order the main
    # VDD called them and a missing line is a step that never happened.
    $buildIncludeLines += @(
        "V9xMiniSsTraceLine db `"V9X-MINI screen-switch-trace build=$vxdBuildId`", 13, 10",
        "V9xMiniSsTraceLineLength equ `$ - V9xMiniSsTraceLine",
        "V9xMiniSsCheckLine db `"V9X-MINI ss check-screen-switch-ok`", 13, 10",
        "V9xMiniSsCheckLineLength equ `$ - V9xMiniSsCheckLine",
        "V9xMiniSsPreToVgaLine db `"V9X-MINI ss pre-hires-to-vga`", 13, 10",
        "V9xMiniSsPreToVgaLineLength equ `$ - V9xMiniSsPreToVgaLine",
        "V9xMiniSsPostToVgaLine db `"V9X-MINI ss post-hires-to-vga`", 13, 10",
        "V9xMiniSsPostToVgaLineLength equ `$ - V9xMiniSsPostToVgaLine",
        "V9xMiniSsPreToHiResLine db `"V9X-MINI ss pre-vga-to-hires`", 13, 10",
        "V9xMiniSsPreToHiResLineLength equ `$ - V9xMiniSsPreToHiResLine",
        "V9xMiniSsPostToHiResLine db `"V9X-MINI ss post-vga-to-hires`", 13, 10",
        "V9xMiniSsPostToHiResLineLength equ `$ - V9xMiniSsPostToHiResLine"
    )
}
Set-Content -LiteralPath $buildInclude -Encoding Ascii -Value $buildIncludeLines

# The baseline rescue-probe list.
#
# The static LFB path needs 4F01h data for the mode it is about to set -
# PhysBasePtr above all - and a panel-filtered or otherwise unhelpful BIOS mode
# list must not be able to take that away. So the modes the family actually
# ships are queried by number regardless of what the list walk produced, and
# cached where indexed enumeration cannot reach them: a rescue probe is not a
# discovered mode (see V9X_VBE_RF_ORIGIN_PROBE in include\asm\V9XMAPI.INC).
#
# Generating the list from the manifest is what lets loader.asm stop carrying a
# hand-written seven-mode table that was only ever right for the families whose
# modes happened to be the standard VESA numbers. The bound comes from the
# shared include rather than from a number repeated here.
$probeInclude = Join-Path $outputDir "V9XPROBE.INC"
$asmContract = Join-Path $repoRoot "include\asm\V9XMAPI.INC"
$probeLimit = 0
foreach ($line in (Get-Content -LiteralPath $asmContract)) {
    if ($line -match '^\s*V9X_VBE_BASELINE_PROBE_MAX\s+EQU\s+([0-9]+)\s*$') {
        $probeLimit = [int]$Matches[1]
    }
}
if ($probeLimit -le 0) {
    throw "V9XMAPI.INC does not define V9X_VBE_BASELINE_PROBE_MAX as a count."
}

if ($DisableVbeCollect) {
    # A build with no collection body must not leave a probe list behind for a
    # later build to pick up out of a stale output directory.
    if (Test-Path -LiteralPath $probeInclude) {
        Remove-Item -LiteralPath $probeInclude -Force
    }
    $probeSummary = "no probe list (collection assembled out)"
} else {
    . (Join-Path $PSScriptRoot "lib\family.ps1")
    $probeFamily = Import-V9xFamily -RepoRoot $repoRoot -Id $Family
    $probeModes = [System.Collections.Generic.List[string]]::new()
    foreach ($chip in @($probeFamily.Chips)) {
        foreach ($mode in @($chip.Modes)) {
            if (-not $mode.VbeMode) {
                throw ("Family $Family chip $($chip.Id) has a mode with no " +
                       "VbeMode, so no rescue probe can be generated for it.")
            }
            if ($mode.VbeMode -notmatch '^[0-9A-Fa-f]{4}$') {
                throw ("Family $Family chip $($chip.Id) mode VbeMode " +
                       "'$($mode.VbeMode)' is not a four-digit hex number.")
            }
            # Deduplicated across chips as well as within one: two chips in a
            # family usually publish the same standard numbers, and querying a
            # mode twice spends a nested-execution BIOS call for nothing.
            $number = $mode.VbeMode.ToUpperInvariant()
            if (-not $probeModes.Contains($number)) { $probeModes.Add($number) }
        }
    }
    if ($probeModes.Count -eq 0) {
        throw "Family $Family declares no VBE mode numbers to probe."
    }
    if ($probeModes.Count -gt $probeLimit) {
        throw ("Family $Family needs $($probeModes.Count) rescue probes but " +
               "V9X_VBE_BASELINE_PROBE_MAX is $probeLimit. Raise the reserved " +
               "capacity in include\asm\V9XMAPI.INC and vbe_cache.h together, " +
               "or reduce the family's mode list - do not silently truncate.")
    }
    # Ascending, so the generated file is a function of the manifest's contents
    # and not of the order its chips happen to be written in.
    $probeSorted = @($probeModes | Sort-Object)
    Set-Content -LiteralPath $probeInclude -Encoding Ascii -Value @(
        "; Generated by scripts\build-minivdd-skeleton.ps1 from",
        "; packaging\families\$Family\family.psd1. Do not edit.",
        "; Bounded by V9X_VBE_BASELINE_PROBE_MAX = $probeLimit.",
        "V9xVbeProbeCount EQU $($probeSorted.Count)",
        ("V9xVbeProbeList dw " + (($probeSorted | ForEach-Object { $_ + "h" }) -join ", "))
    )
    $probeSummary = "$($probeSorted.Count) rescue probes from family ${Family}: " +
                    ($probeSorted -join ' ')

    # Assert the generated file against the manifest rather than trusting the
    # loop above: this include becomes BIOS calls at boot.
    $probeText = Get-Content -LiteralPath $probeInclude -Raw
    $emitted = @([regex]::Matches($probeText, '([0-9A-F]{4})h') |
                 ForEach-Object { $_.Groups[1].Value })
    $expected = @($probeSorted)
    if ($emitted.Count -ne $expected.Count -or
        @(Compare-Object $emitted $expected -SyncWindow 0).Count -ne 0) {
        throw "The generated rescue-probe list does not match family $Family."
    }
    if (@($emitted | Sort-Object -Unique).Count -ne $emitted.Count) {
        throw "The generated rescue-probe list contains a duplicate mode number."
    }
    # The CRLF matters here: -Raw keeps it, and $ in .NET multiline mode
    # stops before the newline rather than after the carriage return.
    $countPattern = "(?m)^V9xVbeProbeCount EQU " + $expected.Count + "\r?$"
    if ($probeText -notmatch $countPattern) {
        throw "The generated rescue-probe count does not match its list."
    }
}
Set-Content -LiteralPath $definitionFile -Encoding Ascii -Value @(
    "VXD V9XMINI DYNAMIC",
    "DESCRIPTION 'Velocity9x S3 ViRGE mini-VDD with monitor power management'",
    "SEGMENTS",
    "    _LTEXT CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _LDATA CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _TEXT CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _DATA CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    CONST CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _BSS CLASS 'LCODE' PRELOAD NONDISCARDABLE",
    "    _ITEXT CLASS 'ICODE' DISCARDABLE",
    "    _IDATA CLASS 'ICODE' DISCARDABLE",
    "EXPORTS",
    "    V9XMINI_DDB @1"
)

$sourcePath = Join-Path $repoRoot "src\minivdd32\loader.asm"
# include\asm holds V9XMAPI.INC, the mini-VDD API contract this and the 16-bit
# driver both assemble from. $outputDir holds the generated V9XBUILD.INC.
# src\minivdd32 also holds i9xx3d.inc, the Intel arm tables
# rendered from the compiled C builders by gen-intel-3d-stream.ps1.
# Checked in, so this build needs no generator step; run-checks verifies
# it byte for byte against what the builders produce.
$asmIncludeDir = Join-Path $repoRoot "include\asm"
$minivddSourceDir = Join-Path $repoRoot "src\minivdd32"
$assemblerArguments = @(
    "-coff", "-DBLD_COFF", "-W2", "-Zd", "-c", "-Cx",
    "-DMASM6", "-Sg", "-DVGA", "-DVGA31", "-DMINIVDD=1",
    "-I$ddkInclude", "-I$asmIncludeDir", "-I$outputDir", "-I$minivddSourceDir",
    "-Fo$objectPath", $sourcePath
)
if ($DisableVbeCollect) {
    $assemblerArguments = @("-DV9X_NO_VBE_COLLECT") + $assemblerArguments
}
if ($ModeSweep) {
    if ($DisableVbeCollect) {
        throw "-ModeSweep needs the collection: the sweep walks its mode list."
    }
    $assemblerArguments = @("-DV9X_VBE_MODE_SWEEP") + $assemblerArguments
}
if ($VgaReturn) {
    if ($DisableVbeCollect) {
        throw ("-VgaReturn needs the collection: the mode set goes through " +
               "V9xMini_Vbe_Call, which no-ops without the V86 scratch the " +
               "collection allocates.")
    }
    $assemblerArguments = @("-DV9X_VGA_RETURN") + $assemblerArguments
}
if ($s3Dpms) {
    $assemblerArguments = @("-DV9X_S3_DPMS") + $assemblerArguments
}
if ($atiDpms) {
    $assemblerArguments = @("-DV9X_ATI_DPMS") + $assemblerArguments
}
if ($intelMmio) {
    $assemblerArguments = @("-DV9X_INTEL_MMIO_FINGERPRINT") + $assemblerArguments
    $assemblerArguments = @("-DV9X_I9XX_FIRST_WRITE_EXECUTOR") + $assemblerArguments
    # Phase 5's staging and execute arms, derived from the family exactly
    # as the Phase 4 executor above is. It was behind a manual switch while
    # no errata decision covered a 3D draw; the 2026-09-15 decision does,
    # and the unarmed rehearsal boot has to exercise the same binary the
    # armed boot will run, which a manual switch would have prevented.
    $assemblerArguments = @("-DV9X_I9XX_PHASE5_SUBMIT") + $assemblerArguments
}
if ($atiMmio) {
    # The Rage 128's register BAR map for its 2D engine rides with it: same
    # family image, a different chip's window.
    $assemblerArguments = @("-DV9X_ATI_MOBILITY_MMIO", "-DV9X_R128_MMIO") +
        $assemblerArguments
}
if ($sisMmio) {
    $assemblerArguments = @("-DV9X_SIS_MMIO") + $assemblerArguments
}
if ($mgaMmio) {
    $assemblerArguments = @("-DV9X_MGA_MMIO") + $assemblerArguments
}
if ($tdfxMmio) {
    $assemblerArguments = @("-DV9X_TDFX_MMIO") + $assemblerArguments
}
if ($nvDosText) {
    $assemblerArguments = @("-DV9X_NV_DOS_TEXT") + $assemblerArguments
}
if ($nvDosTextAnyCard) {
    $assemblerArguments = @("-DV9X_NV_DOS_TEXT_ANY_CARD") + $assemblerArguments
}
if ($nv3Mmio) {
    $assemblerArguments = @("-DV9X_NV3_MMIO") + $assemblerArguments
}
if ($vmPool) {
    $assemblerArguments = @("-DV9X_VM_POOL") + $assemblerArguments
}
if ($NoVramSize) {
    $assemblerArguments = @("-DV9X_NO_VRAM_SIZE") + $assemblerArguments
}
if ($IoTrace) {
    $assemblerArguments = @("-DV9X_IO_TRACE") + $assemblerArguments
}
if ($NoShieldAdvFunc) {
    $assemblerArguments = @("-DV9X_NO_IO_SHIELD") + $assemblerArguments
}
if ($NoInt10Guard) {
    $assemblerArguments = @("-DV9X_NO_INT10_GUARD") + $assemblerArguments
}
if ($NoScreenSwitch) {
    $assemblerArguments = @("-DV9X_NO_SCREEN_SWITCH") + $assemblerArguments
}
if ($VesaTrace) {
    $assemblerArguments = @("-DV9X_VESA_TRACE") + $assemblerArguments
}
if ($MonitorPowerTrial) {
    $assemblerArguments = @("-DV9X_MONITOR_POWER_TRIAL") + $assemblerArguments
}
if ($ScreenSwitchTrace -or $ScreenSwitchQuiet) {
    # Both of these dispatch a callback the observer hooks also dispatch, and
    # the last write to a table slot wins, so the image would carry one of them
    # silently.
    if ($VgaReturn) {
        throw ("The screen-switch hooks and -VgaReturn both dispatch " +
               "PRE_HIRES_TO_VGA. Build them separately.")
    }
    if ($NoScreenSwitch) {
        throw ("The screen-switch hooks and -NoScreenSwitch both dispatch " +
               "CHECK_SCREEN_SWITCH_OK. Build them separately.")
    }
    if ($ScreenSwitchTrace -and $ScreenSwitchQuiet) {
        throw ("-ScreenSwitchTrace and -ScreenSwitchQuiet are the two variants " +
               "of one experiment: the quiet one is the traced one with the " +
               "writes removed. Pick one.")
    }
    $assemblerArguments = @("-DV9X_SCREEN_SWITCH_HOOKS") + $assemblerArguments
    if ($ScreenSwitchTrace) {
        $assemblerArguments = @("-DV9X_SCREEN_SWITCH_TRACE") + $assemblerArguments
    }
}
& $assembler @assemblerArguments
if ($LASTEXITCODE -ne 0) {
    throw "The Windows 98 DDK assembler failed to build the mini-VDD skeleton."
}

$linkerArguments = @(
    "/VXD", "/NOD", $objectPath, "/IGNORE:4078", "/IGNORE:4039",
    "/OUT:$vxdPath", "/MAP:$mapPath", "/DEF:$definitionFile"
)
& $linker @linkerArguments
if ($LASTEXITCODE -ne 0) {
    throw "The Windows 98 DDK linker failed to create the mini-VDD skeleton."
}

$bytes = [System.IO.File]::ReadAllBytes($vxdPath)
$newHeaderOffset = if ($bytes.Length -ge 64) {
    [System.BitConverter]::ToInt32($bytes, 0x3c)
} else { -1 }
if ($bytes.Length -lt 64 -or $bytes[0] -ne 0x4d -or $bytes[1] -ne 0x5a -or
    $newHeaderOffset -lt 0 -or $newHeaderOffset + 1 -ge $bytes.Length -or
    $bytes[$newHeaderOffset] -ne 0x4c -or
    $bytes[$newHeaderOffset + 1] -ne 0x45) {
    throw "The mini-VDD output is not an MZ/LE image."
}

$imageText = [System.Text.Encoding]::ASCII.GetString($bytes)
foreach ($marker in @("velocity9x:$vxdBuildId", "V9X-MINI init",
                       "V9X-MINI power-callbacks-ok",
                       "V9X-MINI monitor-power D0", "V9XMINI_DDB")) {
    if (-not $imageText.Contains($marker)) {
        throw "The mini-VDD output is missing marker $marker."
    }
}
$disabledMarker = "V9X-MINI vbe-collect disabled"
if ($DisableVbeCollect) {
    if (-not $imageText.Contains($disabledMarker)) {
        throw "The no-collect mini-VDD is missing its disabled marker."
    }
} elseif ($imageText.Contains($disabledMarker)) {
    throw "A default mini-VDD build must not carry the vbe-collect disabled marker."
}
$shieldMarker = "V9X-MINI advfunc-shield on"
if ($shieldStandalone) {
    if (-not $imageText.Contains($shieldMarker)) {
        throw "The mini-VDD is missing its ADVFUNC shield marker."
    }
} elseif ($imageText.Contains($shieldMarker)) {
    throw "A -NoShieldAdvFunc or -IoTrace mini-VDD must not carry the shield marker."
}
$int10GuardMarker = "V9X-MINI int10-guard on"
if (-not $NoInt10Guard) {
    if (-not $imageText.Contains($int10GuardMarker)) {
        throw "The mini-VDD is missing its INT 10h guard marker."
    }
} elseif ($imageText.Contains($int10GuardMarker)) {
    throw "A -NoInt10Guard mini-VDD must not carry the INT 10h guard marker."
}
$sourceText = Get-Content -LiteralPath $sourcePath -Raw
# Every dispatch the source declares, paired with the IFDEF it sits inside.
# The six audited callbacks are unguarded; the nvidia and vbe families ship
# one more, the CR91 answer for windowed DOS boxes. Every other one belongs to an
# experiment or an instrument and may appear only inside that switch's guard,
# because a shipping build that picked one up would install untested behaviour
# on the DOS-box path without anyone asking for it.
#
# Walked line by line rather than matched across the source: two builds now
# dispatch the same callback under different guards, and a pattern that spans
# blocks cannot tell those apart. The set is exact in both directions, so an
# unaudited callback cannot appear without this failing, and neither can a
# dispatch quietly moving out of its guard or changing handler.
$expectedDispatches = @(
    "/VESA_SUPPORT,VESASupport",
    "/VESA_CALL_POST_PROCESSING,VESACallPostProcessing",
    "/SET_MONITOR_POWER_STATE,SetMonitorPowerState",
    "/GET_MONITOR_POWER_STATE_CAPS,GetMonitorPowerStateCaps",
    "!V9X_NO_VRAM_SIZE/REGISTER_DISPLAY_DRIVER,RegisterDisplayDriver",
    "!V9X_NO_VRAM_SIZE/GET_TOTAL_VRAM_SIZE,GetTotalVRAMSize",
    "V9X_NV_DOS_TEXT/VIRTUALIZE_CRTC_IN,NvVirtualCrtcIn",
    "V9X_VGA_RETURN/PRE_HIRES_TO_VGA,PreHiResToVGA",
    "V9X_NO_SCREEN_SWITCH/CHECK_SCREEN_SWITCH_OK,CheckScreenSwitchOK",
    "V9X_SCREEN_SWITCH_HOOKS/CHECK_SCREEN_SWITCH_OK,TraceCheckScreenSwitchOK",
    "V9X_SCREEN_SWITCH_HOOKS/PRE_HIRES_TO_VGA,TracePreHiResToVGA",
    "V9X_SCREEN_SWITCH_HOOKS/POST_HIRES_TO_VGA,TracePostHiResToVGA",
    "V9X_SCREEN_SWITCH_HOOKS/PRE_VGA_TO_HIRES,TracePreVGAToHiRes",
    "V9X_SCREEN_SWITCH_HOOKS/POST_VGA_TO_HIRES,TracePostVGAToHiRes"
)
$foundDispatches = [System.Collections.Generic.List[string]]::new()
$guardStack = [System.Collections.Generic.List[string]]::new()
foreach ($line in ($sourceText -split "`r?`n")) {
    if ($line -match '^\s*IFDEF\s+(\S+)') { $guardStack.Add($Matches[1]); continue }
    if ($line -match '^\s*IFNDEF\s+(\S+)') { $guardStack.Add("!$($Matches[1])"); continue }
    # An ELSE branch keeps the nesting but inverts the condition. Marked rather
    # than resolved: no dispatch belongs in one, and the marker makes a dispatch
    # that appeared there fail the comparison instead of passing as its IFDEF.
    if ($line -match '^\s*ELSE\s*$' -and $guardStack.Count -gt 0) {
        $guardStack[$guardStack.Count - 1] = "ELSE:" + $guardStack[$guardStack.Count - 1]
        continue
    }
    if ($line -match '^\s*ENDIF\b') {
        if ($guardStack.Count -gt 0) { $guardStack.RemoveAt($guardStack.Count - 1) }
        continue
    }
    if ($line -match '^\s*MiniVDDDispatch\s+([A-Z0-9_]+)\s*,\s*(\w+)') {
        $guard = if ($guardStack.Count -eq 0) { "" } else { $guardStack[$guardStack.Count - 1] }
        $foundDispatches.Add("$guard/$($Matches[1]),$($Matches[2])")
    }
}
$dispatchDifference = @(Compare-Object -ReferenceObject @($expectedDispatches | Sort-Object) `
                                       -DifferenceObject @($foundDispatches | Sort-Object))
if ($dispatchDifference.Count -ne 0) {
    throw ("The mini-VDD source does not declare the audited set of dispatch " +
           "entries. Differences (=> unexpected, <= missing): " +
           (($dispatchDifference | ForEach-Object {
               "$($_.SideIndicator) $($_.InputObject)"
           }) -join '; '))
}
$sweepSymbol = ([regex]::Matches(
    (Get-Content -LiteralPath $mapPath -Raw), 'V9xMini_Vbe_Sweep')).Count -gt 0
if ($ModeSweep -ne $sweepSymbol) {
    throw ("The mini-VDD image " + $(if ($sweepSymbol) { "carries" } else { "lacks" }) +
           " the mode sweep, which is not what -ModeSweep asked for.")
}

# Same rule for the two DOS-box experiments: the image has to carry exactly
# what the switch asked for, so a shipping package cannot pick one up by
# accident and an experimental package cannot silently lack it.
$vgaReturnSymbol = ([regex]::Matches(
    (Get-Content -LiteralPath $mapPath -Raw), 'MiniVDD_PreHiResToVGA')).Count -gt 0
if ($VgaReturn -ne $vgaReturnSymbol) {
    throw ("The mini-VDD image " + $(if ($vgaReturnSymbol) { "carries" } else { "lacks" }) +
           " the PRE_HIRES_TO_VGA hook, which is not what -VgaReturn asked for.")
}
$screenSwitchSymbol = ([regex]::Matches(
    (Get-Content -LiteralPath $mapPath -Raw), 'MiniVDD_CheckScreenSwitchOK')).Count -gt 0
if ($NoScreenSwitch -ne $screenSwitchSymbol) {
    throw ("The mini-VDD image " + $(if ($screenSwitchSymbol) { "carries" } else { "lacks" }) +
           " the screen-switch refusal, which is not what -NoScreenSwitch asked for.")
}
# All five observer hooks, not just one: a partial set would read as "that
# callback never fired" for whichever body went missing, which is the exact
# wrong answer from an experiment whose whole output is how the round trip
# behaves. Both variants install all five; only the writes differ.
$screenSwitchHooks = ($ScreenSwitchTrace -or $ScreenSwitchQuiet)
foreach ($observer in @("MiniVDD_TraceCheckScreenSwitchOK",
                        "MiniVDD_TracePreHiResToVGA",
                        "MiniVDD_TracePostHiResToVGA",
                        "MiniVDD_TracePreVGAToHiRes",
                        "MiniVDD_TracePostVGAToHiRes")) {
    $observerSymbol = ([regex]::Matches(
        (Get-Content -LiteralPath $mapPath -Raw), $observer)).Count -gt 0
    if ($screenSwitchHooks -ne $observerSymbol) {
        throw ("The mini-VDD image " + $(if ($observerSymbol) { "carries" } else { "lacks" }) +
               " $observer, which is not what the screen-switch switches asked for.")
    }
}
# Exactly one marker, naming the variant. The per-callback strings are the
# difference between the two, so their presence is asserted too: a quiet build
# that still carried them would be the traced build under the wrong name.
$traceMarker = "V9X-MINI screen-switch-trace"
$quietMarker = "V9X-MINI screen-switch-quiet"
$callbackMarker = "V9X-MINI ss pre-vga-to-hires"
if ($ScreenSwitchTrace -ne $imageText.Contains($traceMarker)) {
    throw ("The mini-VDD image " + $(if ($imageText.Contains($traceMarker)) { "carries" } else { "lacks" }) +
           " the screen-switch-trace marker, which is not what -ScreenSwitchTrace asked for.")
}
if ($ScreenSwitchQuiet -ne $imageText.Contains($quietMarker)) {
    throw ("The mini-VDD image " + $(if ($imageText.Contains($quietMarker)) { "carries" } else { "lacks" }) +
           " the screen-switch-quiet marker, which is not what -ScreenSwitchQuiet asked for.")
}
if ($ScreenSwitchTrace -ne $imageText.Contains($callbackMarker)) {
    throw ("The mini-VDD image " + $(if ($imageText.Contains($callbackMarker)) { "carries" } else { "lacks" }) +
           " the per-callback trace strings, which only -ScreenSwitchTrace asks for.")
}
$vesaTraceMarker = "V9X-MINI vesa-support-entry"
if ($VesaTrace -ne $imageText.Contains($vesaTraceMarker)) {
    throw ("The mini-VDD image " + $(if ($imageText.Contains($vesaTraceMarker)) { "carries" } else { "lacks" }) +
           " the VESA trace strings, which is not what -VesaTrace asked for.")
}
$dpmsDisabledMarker = "V9X-MINI dpms-guarded"
if (-not $s3Dpms) {
    if (-not $imageText.Contains($dpmsDisabledMarker)) {
        throw "The non-S3/no-DPMS mini-VDD is missing its family-guard marker."
    }
} elseif ($imageText.Contains($dpmsDisabledMarker)) {
    throw "An S3 DPMS mini-VDD must not carry the family-guard marker."
}
$intelMmioMarker = "V9X-MINI intel-mmio read-only"
if ($intelMmio -ne $imageText.Contains($intelMmioMarker)) {
    throw ("The mini-VDD image " +
           $(if ($imageText.Contains($intelMmioMarker)) { "carries" } else { "lacks" }) +
           " the Intel MMIO marker, which must match -Family intel-gma.")
}
$mapText = Get-Content -LiteralPath $mapPath -Raw
foreach ($symbol in @("V9xMini_Serial_Write", "V9xMini_Set_Dpms",
                      "MiniVDD_VESASupport",
                      "MiniVDD_VESACallPostProcessing",
                      "MiniVDD_SetMonitorPowerState",
                      "MiniVDD_GetMonitorPowerStateCaps",
                      "MiniVDD_RegisterDisplayDriver",
                      "MiniVDD_GetTotalVRAMSize",
                      "MiniVDD_Dynamic_Init")) {
    if ($mapText -notmatch "(?m)^.*$([regex]::Escape($symbol)).*$") {
        throw "The mini-VDD map is missing symbol $symbol."
    }
}

Write-Output "Built boot-loadable monitor-power mini-VDD candidate: $vxdPath"
Write-Output "  $probeSummary"
