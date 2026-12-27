# Velocity9x family manifest: VBE tier-0.
#
# The chip-agnostic package. Its 16-bit table supplies no hardware hooks at
# all, so every one of them takes the VBE default: 4F02h sets the mode, 4F01h
# reports where the linear framebuffer landed, 4F00h reports how much memory
# the card has, and the CPU does the drawing. Nothing in it names a chip.
#
# That is also what it costs. There is no acceleration, and there is no card
# this package is *tuned* for - a card that deserves better gets its own family
# later and keeps this one as the fallback it started on.
#
# Known limit: the S3 ViRGE/DX BIOS ignores the generic linear-framebuffer bit,
# so this package cannot drive one. It refuses at stage 3 rather than rendering
# incorrectly, which is the documented behaviour, not a bug to fix here.
@{
    SchemaVersion = 1
    Id = 'vbe'
    DisplayName = 'VBE tier-0 (generic VESA)'
    Description = 'Chip-agnostic VBE 2.0+ backend: BIOS mode set, linear framebuffer from 4F01h, VRAM from 4F00h, no acceleration.'

    Chips = @(
        @{
            # The generic VGA-class adapter: no PCI id of its own (ClassOnly,
            # scripts\lib\family.ps1). This family reaches every card through
            # its PCI\CC_0300 model below. Until 2026-12-15 this entry was
            # QEMU's std-vga, 1234:1111 (SUBSYS 1AF4:1100), which moved to the
            # vm family with its DISPI mode set (docs\plans\vm-family.md); the
            # entry stays for the mode table, symbols and strings.
            Id = 'generic'
            Name = 'Generic VGA-class adapter'
            VendorId = '0000'
            DeviceId = '0000'
            ClassOnly = $true
            # The user-visible name. The tier is chip-agnostic, so the name
            # carries no chip: it is what Display Properties, Device Manager
            # and SYSTEM.INI show on whatever card the driver is installed on.
            DeviceDesc = 'Velocity9x VBE-generic display'
            Adapter = 'Generic VESA VBE linear framebuffer'
            ClockDetector = 'vbe-generic-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'none'
            Direct3D = 'not-advertised'
            # No engine, by definition of the tier. The 32-bit HAL resolves no
            # ops table for this type and every blit falls to blt_cpu.c.
            EngineType = 'NONE'
            EngineCaps = @()
            # A declared floor, not a measurement: the driver learns the real
            # size from 4F00h at run time and clamps it to what it maps. This
            # value is what the host mode-agreement check lays the modes out
            # against, so it must be enough for the largest of them (1024x768
            # at 16 bpp is 1.5 MiB) and honest about the smallest card claimed.
            VideoMemoryBytes = 4194304

            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            # No required instructions, and this is a decision rather than an
            # omission.
            #
            # A family's Required patterns become every other family's
            # Forbidden patterns, and the audit scans the whole image. The only
            # instructions that would identify tier-0 are the 4F00h and 4F01h
            # calls - and those live in src\display16\hw\vbe16.c, which every
            # family links, so they appear in the S3 and Matrox images too.
            # Claiming them here would fail those two families' audits while
            # proving nothing about this one.
            #
            # Identity is carried instead by the map symbol below, the family
            # dispatch symbol, and the INF hardware-id set equality. Same
            # reasoning as the Trio64 chip in the s3 manifest.
            #
            # Do not add patterns here without first moving the code they
            # match out of shared objects.
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            Objects = @('vbe_hw16')
            MapSymbols = @('v9x_vbe_device')
        }
    )

    # The host-testable policy backend; see the s3 manifest for the shape.
    # It emits no registry row: the family's one chip is ClassOnly, so the
    # registry answers for no id here, and cards reach this package through
    # the PCI\CC_0300 model or Have Disk, not by the registry guessing.
    Backend = @{
        Getter = 'v9x_vbe_generic_backend'
        Header = 'velocity9x/vbe_generic.h'
        Sources = @(
            'src\chipsets\generic\vbe\vbe_backend.c'
        )
    }

    Build = @{
        # No chipset modules at all beyond the generic pair - that absence is
        # the family.
        Sources = @(
            @{ Name = 'build'; Path = 'src\common\build.c' }
            @{ Name = 'log'; Path = 'src\common\log.c' }
            @{ Name = 'mode'; Path = 'src\common\mode.c' }
            @{ Name = 'resources'; Path = 'src\common\resources.c' }
            @{ Name = 'vbe_parse'; Path = 'src\common\vbe_parse.c' }
            @{ Name = 'vbe_modes'; Path = 'src\common\vbe_modes.c' }
            @{ Name = 'edid'; Path = 'src\common\edid.c' }
            @{ Name = 'mtrr'; Path = 'src\common\mtrr.c' }
            # The PAT write-combining decision behind vbe_hw16.c's fallback,
            # for when the BIOS's MTRRs refuse the MTRR route.
            @{ Name = 'pat'; Path = 'src\common\pat.c' }
            # The screen shadow: GDI draws into system memory and what it
            # draws is copied to the write-combined frame buffer, so GDI's
            # reads stop crossing the bus (docs\plans\vbe-shadow-
            # framebuffer.md). shadow is the host-tested rectangle
            # arithmetic, shadow16 the state and the copies.
            @{ Name = 'shadow'; Path = 'src\common\shadow.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'shadow16'; Path = 'src\display16\shadow16.c'; CodeSegment = 'LEAFCODE' }
            # 16 bpp modes on a card whose BIOS has none, drawn in system
            # memory and converted to a 32 bpp screen
            # (docs\plans\nvidia-ga102-rtx3080.md, Phase 2).
            @{ Name = 'convert16'; Path = 'src\common\convert16.c'; CodeSegment = 'LEAFCODE' }
            # GDI's cursor kept for the HAL to draw into flipped pages
            # (velocity9x\flip_cursor.h). The three in LEAFCODE, as on ati and
            # nvidia, since the cursor took _TEXT 286 bytes past its budget.
            @{ Name = 'flip_cursor'; Path = 'src\common\flip_cursor.c'; CodeSegment = 'LEAFCODE' }
            # The Direct3D back-end decision behind [Velocity9x] Direct3D.
            # Pure policy, host-tested; dd16.c resolves it at Enable and every
            # family publishes the result as Direct3DMode= whether or not it
            # has a DirectDraw HAL to apply it to.
            @{ Name = 'd3dmode'; Path = 'src\common\d3dmode.c' }
            @{ Name = 'vsync'; Path = 'src\common\vsync.c' }
            @{ Name = 'modes16'; Path = 'src\display16\modes16.c' }
            # The debug output switch (velocity9x\debug_switch.h).
            @{ Name = 'debug16'; Path = 'src\display16\debug16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'vbe_hw16'; Path = 'src\chipsets\generic\vbe\vbe_hw16.c' }
            @{ Name = 'vbe16'; Path = 'src\display16\hw\vbe16.c' }
            @{ Name = 'enable16'; Path = 'src\display16\enable16.c' }
            @{ Name = 'display_component'; Path = 'src\display16\display_component.c' }
            @{ Name = 'loader'; Path = 'src\display16\loader.c' }
            # The palette load, in LEAFCODE (velocity9x\leaf16.h): _TEXT
            # passed its budget by 67 bytes when the VBE 4F09h route went in.
            @{ Name = 'palette16'; Path = 'src\display16\palette16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'ddi'; Path = 'src\display16\ddi.c' }
            @{ Name = 'sswitch16'; Path = 'src\display16\sswitch16.c'; CodeSegment = 'SSWCODE' }
            @{ Name = 'dd16'; Path = 'src\display16\dd16.c' }
            # Ordinal 1. Every family links it, and three of the four take its
            # decline branch on every blit for ever - see the header comment in
            # src\display16\gdi_accel.c. Last in the list so it links after the
            # runtime symbols it calls are declared.
            @{ Name = 'gdi_accel'; Path = 'src\display16\gdi_accel.c' }
        )
        # An absent [Velocity9x] Direct3D key means the CPU rasterizer on this
        # family, where every other family reads it as the chip's own engine.
        #
        # Tier-0 is the package for cards this driver has never been told
        # about, and none of them has a 3D backend here by definition - the
        # resolve turns a HARDWARE request into NONE. So the choice this
        # default makes is not "hardware or software", it is "software or
        # nothing at all", and nothing at all is a poor default for the one
        # package whose whole premise is serving a card it cannot accelerate.
        #
        # What it costs: Direct3D is advertised on machines whose owner did
        # not ask for it, and the rasterizer is slow - no period-machine
        # measurement exists (docs\decisions\2026-09-12-vbe-defaults-to-the
        # -software-rasterizer.md). It is a settings-page entry away from off,
        # and the page now preselects correctly because ddi.c publishes this
        # number as V9XHW.INI Direct3DDefault=.
        #
        # It also does nothing at the family's own default depth: the software
        # engine is 16 bpp only and this family's INF DefaultMode is 8,640,480.
        # A fresh install therefore has to reach a 16 bpp mode before the
        # setting changes anything, which is the same condition the opt-in
        # route always had.
        # V9X_DURABLE_TRAIL: temporary, branch ati-rs690 only, as in the ati
        # manifest (docs\issues\2026-11-04-rs690-ati-build-black-screen-at-boot.md).
        # V9X_SCREEN_SHADOW: the screen shadow above, in ddi.c, dd16.c,
        # runtime.asm and the cursor thunks. The ati family has it too, for
        # its chips whose GDI has no engine; the others read the screen
        # through an engine or have not been measured.
        # V9X_CONVERT_16BPP: the converted 16 bpp modes. This family and
        # nvidia, whose engine for the RTX 3080 stands aside in them. And
        # the copied modes, whose flips are shown by copying (hw16.h).
        Defines = @('V9X_D3D_DEFAULT_REQUEST=2', 'V9X_DURABLE_TRAIL',
                    'V9X_SCREEN_SHADOW', 'V9X_CONVERT_16BPP')
        # V9X_PAT_ROUTE: runtime.asm's PAT verbs, for vbe_hw16.c's
        # write-combining fallback. Only the families with a PAT fallback
        # carry them: every byte counts against a full _TEXT elsewhere.
        RuntimeDefines = @('V9X_DURABLE_TRAIL', 'V9X_PAT_ROUTE',
                           'V9X_SCREEN_SHADOW', 'V9X_CONVERT_16BPP')
        SkeletonOutput = 'build\win16-ddi-vbe'
        PackageOutput = 'build\win98se-vbe'
        VmStageDirectory = 'build\vm-probe\VBE'
    }

    Audit = @{
        # Nothing family-wide either, for the reason given on the chip above.
        RequiredInstructions = @()
        ForbiddenInstructions = @()
        RequiredMapSymbols = @()
        DispatchSymbol = 'v9x_hw16'
        BackendSymbols = @('v9x_vbe_device')
    }

    Inf = @{
        Provider = 'Velocity9x Project'
        Manufacturer = 'Velocity9x'
        DiskName = 'Velocity9x Windows 98SE driver-stage disk'
        ModelsSection = 'Velocity9x.Models'
        DefaultMode = '8,640,480'
        # Indexed by build-active-package.ps1 -ForceModeIndex, so entries must
        # not be reordered. These resolutions are QEMU-shaped defaults in a
        # chip-agnostic family: on real panel hardware (the GMA 950 netbook's
        # 1024x576 panel) the runtime table prunes the ones the card cannot
        # scan, which is the designed behaviour, not a mismatch to fix.
        ForcedModes = @('8,640,480', '8,800,600', '8,1024,768',
                        '16,640,480', '16,800,600', '16,1024,768')
        # A second models line, the route onto every VBE 2.0+ card the family
        # does not name - before it existed, the netbook install worked only
        # by forcing the QEMU model onto the Intel IGD.
        #
        # It carries the VGA-compatible-controller class code as a *compatible*
        # id, not a hardware id. Three things follow, and the first two are why
        # this stopped being Have-Disk-only on 2026-08-28:
        #
        #   - Windows binds it without Have Disk when nothing better claims the
        #     device, which is the whole point of a tier-0 generic driver.
        #   - It matches PCI class 0300 only. On the Acer NAV50 the Pineview
        #     IGD presents a second function at class 038000, and forcing the
        #     id-less model onto both was the duplicate devnode of
        #     docs\decisions\2026-08-28-pineview-vbe-mode-list.md finding 3.
        #     A class-code match cannot reach function 1.
        #   - A real driver matching PCI\VEN_&DEV_ outranks a compatible id, so
        #     this never displaces a vendor driver; it is the fallback, not the
        #     default. That ranking is the reason the earlier refusal to claim
        #     anything broader than one tested id no longer applies - the claim
        #     is "I will drive this if no one else will", which is true.
        #
        # This is not the s3 family's rejected *PNP0913: that id makes a claim
        # about specific S3 chips this driver has no code for, where CC_0300
        # claims exactly what the VBE tier does - any VGA-class adapter, through
        # its BIOS. Reported by CentaurHauls, who hit the Have-Disk route on a
        # NAV50.
        #
        # VideoMemoryBytes is the budget the derived manual mode list is
        # pruned against (Get-V9xFamilyManualSelectModes). 2 MiB keeps every
        # declared mode (largest is 1024x768x16 at 1.5 MiB) while staying
        # honest about small VBE cards. Note the declared modes carry QEMU
        # VBE mode numbers; on other BIOSes the runtime scan supplies the
        # real numbers, so a mismatch there is by design.
        ManualSelect = @{
            Description = 'Velocity9x VBE-generic display (any VESA VBE 2.0+ adapter)'
            VideoMemoryBytes = 2097152
            CompatibleId = 'PCI\CC_0300'
        }
    }

    Package = @{
        ModesSummary = '640x480, 800x600, 1024x768 at 8/16 bpp and 60 Hz'
        HalDescription = 'V9XHAL.DLL (vidmem + flip, CPU blits only)'
        # The package's Status line (MANIFEST.TXT, the release README's
        # Tested column): what the latest release check measured, and its
        # record. Changed only together with a new record.
        TestedStatus = 'Supported, on other evidence: release probes pass on an HD 4600 (2026-11-21, 0.61.0 tree); no other card run'
        CheckRecord = 'docs/decisions/2026-11-21-1.0-baseline-checks.md'
    }

    Floppy = @{
        Include = $true
        Folder = 'VBE'
        Order = 2
        # No exact id since 2026-12-15 (1234:1111 is the vm family's), only
        # PCI\CC_0300 as a compatible id on the model line above. The class code is not the wildcard this comment used to refuse:
        # a compatible id ranks below every hardware-id match, so Windows binds
        # it only where no vendor driver claims the device. See the ManualSelect
        # comment for the ranking argument and for the duplicate devnode it
        # also fixes.
        #
        # Either route only works because this family sets pci_match_optional:
        # until 2026-08-16 the driver carried a second allowlist of its own and
        # refused at stage 1 on any card the family did not name, whatever the
        # INF said. See docs\issues\2026-08-16-tier0-defects-deferred.md D3.
        HardwareIdHint = 'any VGA-class adapter via PCI\CC_0300'
        # Installed files that ride a third disk, as ATI's, Matrox's and
        # S3's do: disk 1 went 11,655 bytes over when the shared Direct3D
        # core gained two texture stages (Michael, 2026-10-24: third VBE
        # disk). The update checker, which nothing needs to boot or draw.
        # GLIDE3X.DLL joined it with hardware T&L step 4, which left disk 1
        # 9,080 bytes free with step 6's HAL still to come (2026-10-27).
        # V9XTRACE.EXE and ATI3DCIF.DLL joined it when the Carrizo graphics
        # microcode in the shared HAL put disk 1 57,011 bytes over (Michael,
        # 2026-10-28: "third disks for all"): the trace tool rides disk 3 in
        # every other family, and no 3DCIF title needs its DLL to start.
        ThirdDisk = @('V9XUPD.EXE', 'GLIDE3X.DLL', 'V9XTRACE.EXE',
                      'ATI3DCIF.DLL')
    }

    Vm = @{
        Emulator = 'qemu'
        Controller = 'std-vga'
        Bios = ''
        Profile = 'Win98SE-QEMU-StdVGA'
        Port = 9872
        ReferenceProfile = ''
        ReferencePort = 0
        Modes = @('640x480x8', '800x600x8', '1024x768x8',
                  '640x480x16', '800x600x16', '1024x768x16')
    }
}

