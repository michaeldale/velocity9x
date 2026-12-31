# Velocity9x family manifest: ATI Mach64 / Rage.
#
# One binary, two chips, dispatched at run time by PCI id - the shape the s3
# family proved at phase 8. The chips are three years apart deliberately: the
# Mach64 VT2 (1996) is what 86Box can emulate, and the Rage Mobility-M (1999)
# is the physical target. One binary serves both because the Mach64 GUI
# register set is common across GX, CT, VT and Rage, so what the emulated part
# proves about the command stream is true of the real one.
#
# What the emulated part proves NOTHING about is timing, memory sizing or the
# LCD panel. 86Box's engine can never be observed busy, its MEM_CNTL is a
# scratch register unconnected to the configured VRAM, and it has no panel
# registers at all. See docs\decisions\2026-08-16-ati-mach64-hardware-audit.md.
#
# This is tier-0: every hw16 hook is NULL, so the VBE 4F02h mode set programs
# the card, 4F01h reports where the framebuffer landed, and the CPU draws.
# EngineType and EngineCaps below say exactly that, and change only when
# src\display32\engines\eng_mach64.c exists and has been measured.
@{
    SchemaVersion = 1
    Id = 'ati'
    DisplayName = 'ATI Mach64 / Rage'
    Description = 'ATI Mach64 VT2, Rage Mobility-M, 3D Rage IIC, Rage 128 Pro, Radeon HD 5450, Radeon HD 7470, Radeon HD 5770, Radeon HD 5570, Radeon HD 7570, Radeon HD 7660D, Radeon R7E (Carrizo) and Radeon R3E (Mullins), dispatched at run time by PCI id, plus bound-but-unvalidated aliases of each: Mach64 VT3/VT4, the Rage II class and the Rage Pro class.'

    Chips = @(
        @{
            Id = 'mach64-vt2'
            Name = 'ATI Mach64 VT2 264VT2'
            VendorId = '1002'
            DeviceId = '5654'
            DeviceDesc = 'Velocity9x ATI Mach64 VT2'
            Adapter = 'ATI Mach64 VT2 264VT2'
            ClockDetector = 'ati-mach64-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'none'
            Direct3D = 'not-advertised'
            EngineType = 'NONE'
            EngineCaps = @()
            # A declared floor for the mode-layout check, not a measurement.
            # Deliberately NOT derived from VBE 4F00h: the Rage Mobility's BIOS
            # reports 512 KiB on a panel running 1024x768x16, which is 1.5 MiB
            # of visible pixels on its own. The driver learns the real size at
            # run time; this number is only what every advertised mode has to
            # lay out against.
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

            Objects = @('vt2_hw16')

            # No required instructions, and this is a decision rather than an
            # omission.
            #
            # A family's Required patterns become every OTHER family's
            # Forbidden patterns, and the audit scans the whole image. At
            # tier-0 this chip owns no register sequence at all: its PCI
            # identity, its VBE mode numbers and the linear-framebuffer flag
            # are data in this object, stamped into DGROUP by ddi.c, so no
            # instruction signature could find them. The 4F00h/4F01h calls that
            # do produce instructions live in shared src\display16\hw\vbe16.c
            # and appear in the s3, matrox and vbe images too - claiming
            # them here would fail those three builds while proving nothing
            # about this one. Same reasoning as the vbe family.
            #
            # Identity is carried by MapSymbols below, Audit.DispatchSymbol,
            # and the generated INF's hardware-id set equality.
            #
            # When eng_mach64.c lands: move the code producing a signature into
            # this family's own object FIRST, then anchor the immediate
            # (or\s+al,8\b, never or\s+al,8) - an unanchored pattern also
            # matches longer immediates and convicts a different family.
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_mach64_vt2_device')

            # The VT3 and VT4: the VT2's 2D engine and video, no 3D engine,
            # bound to this chip's tier-0 path (VBE modes, CPU drawing).
            # Ids from ATI's MACXW4 INF list (Michael, 2026-10-03); neither
            # part has run anywhere.
            Aliases = @(
                @{ DeviceId = '5655'
                   Name = 'ATI Mach64 VT3 264VT3'
                   DeviceDesc = 'Velocity9x ATI Mach64 VT3' }
                @{ DeviceId = '5656'
                   Name = 'ATI Mach64 VT4 264VT4'
                   DeviceDesc = 'Velocity9x ATI Mach64 VT4' }
            )
        }
        @{
            Id = 'rage-mobility-m'
            Name = 'ATI Rage Mobility-M AGP'
            VendorId = '1002'
            DeviceId = '4C4D'
            # The Gateway Solo 2150's HardwareID leads with SUBSYS_2150107B;
            # Have Disk matched it with the qualified id first (2026-09-28).
            SubsystemId = '2150107B'
            DeviceDesc = 'Velocity9x ATI Rage Mobility-M'
            Adapter = 'ATI Rage Mobility-M AGP'
            ClockDetector = 'ati-mach64-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # The Mach64 engine behind BAR2: Direct3D (d3d_mach64.c), and the
            # Phase 2 fill for DirectDraw colour and depth fills, which the
            # HAL routes by engine type. Screen copy still declines.
            Acceleration = 'directdraw-fill'
            Direct3D = 'hardware-mach64'
            EngineType = 'ATI_MACH64'
            EngineCaps = @('D3D')
            VideoMemoryBytes = 4194304

            # Every row confirmed present with a linear framebuffer in this
            # card's own BIOS mode list, and every row present in the panel's
            # per-mode timing table - including 640x400, which the plan had
            # flagged as doubtful.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('mobility_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_rage_mobility_device')

            # The Rage Pro class - Rage Pro, LT Pro, XL, XC and the other
            # Mobility parts - bound to this chip's Mach64 3D engine path:
            # the Mobility-M is a Rage Pro core, and its setup engine,
            # register window and VTB+ FIFO are what these parts share.
            # Bound at Michael's request (2026-10-03) from ATI's MACXW4 INF
            # list; none has run anywhere, so each is "not validated" in the
            # INF. eng_mach64.c accepts their CONFIG_CHIP_ID as the Rage Pro
            # class (v9x_m64_chip_class) before it drives the engine.
            Aliases = @(
                @{ DeviceId = '4742'
                   Name = 'ATI 3D Rage Pro AGP 2X'
                   DeviceDesc = 'Velocity9x ATI Rage Pro AGP 2X' }
                @{ DeviceId = '4744'
                   Name = 'ATI 3D Rage Pro AGP'
                   DeviceDesc = 'Velocity9x ATI Rage Pro AGP' }
                @{ DeviceId = '4747'
                   Name = 'ATI 3D Rage Pro'
                   DeviceDesc = 'Velocity9x ATI Rage Pro' }
                @{ DeviceId = '4749'
                   Name = 'ATI 3D Rage Pro PCI'
                   DeviceDesc = 'Velocity9x ATI Rage Pro PCI (4749)' }
                @{ DeviceId = '4750'
                   Name = 'ATI 3D Rage Pro PCI'
                   DeviceDesc = 'Velocity9x ATI Rage Pro PCI (4750)' }
                @{ DeviceId = '4751'
                   Name = 'ATI 3D Rage Pro PCI'
                   DeviceDesc = 'Velocity9x ATI Rage Pro PCI (4751)' }
                @{ DeviceId = '474C'
                   Name = 'ATI 3D Rage XC PCI-66'
                   DeviceDesc = 'Velocity9x ATI Rage XC PCI-66' }
                @{ DeviceId = '474D'
                   Name = 'ATI 3D Rage XL AGP'
                   DeviceDesc = 'Velocity9x ATI Rage XL AGP' }
                @{ DeviceId = '474E'
                   Name = 'ATI 3D Rage XC AGP'
                   DeviceDesc = 'Velocity9x ATI Rage XC AGP' }
                @{ DeviceId = '474F'
                   Name = 'ATI 3D Rage XL PCI-66'
                   DeviceDesc = 'Velocity9x ATI Rage XL PCI-66' }
                @{ DeviceId = '4752'
                   Name = 'ATI 3D Rage XL PCI'
                   DeviceDesc = 'Velocity9x ATI Rage XL PCI' }
                @{ DeviceId = '4753'
                   Name = 'ATI 3D Rage XC PCI'
                   DeviceDesc = 'Velocity9x ATI Rage XC PCI' }
                @{ DeviceId = '4C42'
                   Name = 'ATI 3D Rage LT Pro AGP 2X'
                   DeviceDesc = 'Velocity9x ATI Rage LT Pro AGP 2X' }
                @{ DeviceId = '4C44'
                   Name = 'ATI 3D Rage LT Pro AGP'
                   DeviceDesc = 'Velocity9x ATI Rage LT Pro AGP' }
                @{ DeviceId = '4C49'
                   Name = 'ATI 3D Rage LT Pro PCI'
                   DeviceDesc = 'Velocity9x ATI Rage LT Pro PCI (4C49)' }
                @{ DeviceId = '4C50'
                   Name = 'ATI 3D Rage LT Pro PCI'
                   DeviceDesc = 'Velocity9x ATI Rage LT Pro PCI (4C50)' }
                @{ DeviceId = '4C51'
                   Name = 'ATI 3D Rage LT Pro PCI'
                   DeviceDesc = 'Velocity9x ATI Rage LT Pro PCI (4C51)' }
                @{ DeviceId = '4C4E'
                   Name = 'ATI 3D Rage Mobility-L AGP'
                   DeviceDesc = 'Velocity9x ATI Rage Mobility-L AGP' }
                @{ DeviceId = '4C52'
                   Name = 'ATI 3D Rage Mobility P/M PCI'
                   DeviceDesc = 'Velocity9x ATI Rage Mobility P/M PCI' }
                @{ DeviceId = '4C53'
                   Name = 'ATI 3D Rage Mobility-L PCI'
                   DeviceDesc = 'Velocity9x ATI Rage Mobility-L PCI' }
            )
        }
        @{
            Id = 'rage-iic'
            Name = 'ATI 3D Rage IIC AGP'
            VendorId = '1002'
            DeviceId = '4757'
            # A8U4I5's HardwareID leads with SUBSYS_47571002 (inventory,
            # 2026-10-02); qualified first, as for the Gateway.
            SubsystemId = '47571002'
            DeviceDesc = 'Velocity9x ATI 3D Rage IIC'
            Adapter = 'ATI 3D Rage IIC AGP'
            ClockDetector = 'ati-mach64-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # A Rage II-class 264GT2C: the Mobility's register window and 2D
            # engine, no triangle setup engine. The 2D engine serves
            # DirectDraw fill and copy as ATI_RAGE2, a type of its own so
            # d3d_select.c never routes it to d3d_mach64.c. Direct3D is
            # d3d_rage2.c, which sets every triangle up on the CPU from the
            # Phase 1-4 measurements (docs\plans\ati-rage-iic-hardware-3d.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-rage2'
            EngineType = 'ATI_RAGE2'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'VBLANK', 'D3D')
            # MEM_CNTL measured 4 MiB on A8U4I5; 3DMark reported 4074 KB.
            VideoMemoryBytes = 4194304

            # The VESA-standard rows the other two chips carry. NOT yet
            # checked against this BIOS (3.096): the read-only probe could
            # not issue 4F01h. The first enable's V9XMODES.INI settles it.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('rage_iic_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_rage_iic_device')

            # The rest of the Rage II class - Rage II, II+, the other Rage IIC
            # ids, LT and LT-G - bound to this chip's path: the Rage II 3D
            # engine with no setup engine, set up on the CPU (d3d_rage2.c),
            # and the pre-VTB 16-entry FIFO. Bound at Michael's request
            # (2026-10-03) from ATI's MACXW4 INF list; none has run anywhere.
            # The register window is BAR2 on the 264GT2C; a part without one
            # has its engine refused by the mini-VDD's map and stays tier-0.
            Aliases = @(
                @{ DeviceId = '4754'
                   Name = 'ATI 3D Rage II PCI'
                   DeviceDesc = 'Velocity9x ATI Rage II PCI' }
                @{ DeviceId = '4755'
                   Name = 'ATI 3D Rage II+ DVD PCI'
                   DeviceDesc = 'Velocity9x ATI Rage II+ DVD PCI' }
                @{ DeviceId = '4756'
                   Name = 'ATI 3D Rage IIC PCI'
                   DeviceDesc = 'Velocity9x ATI Rage IIC PCI (4756)' }
                @{ DeviceId = '4759'
                   Name = 'ATI 3D Rage IIC PCI'
                   DeviceDesc = 'Velocity9x ATI Rage IIC PCI (4759)' }
                @{ DeviceId = '475A'
                   Name = 'ATI 3D Rage IIC AGP'
                   DeviceDesc = 'Velocity9x ATI Rage IIC AGP' }
                @{ DeviceId = '4C54'
                   Name = 'ATI 3D Rage LT PCI'
                   DeviceDesc = 'Velocity9x ATI Rage LT PCI' }
                @{ DeviceId = '4C47'
                   Name = 'ATI 3D Rage LT-G PCI'
                   DeviceDesc = 'Velocity9x ATI Rage LT-G PCI' }
            )
        }
        @{
            Id = 'rage128'
            Name = 'ATI Rage 128 Pro'
            VendorId = '1002'
            DeviceId = '5046'
            # No SubsystemId: A8U4I5's card reads 0018:1002, and the bare id
            # binds every board built on the chip.
            DeviceDesc = 'Velocity9x ATI Rage 128 Pro'
            Adapter = 'ATI Rage 128 Pro'
            ClockDetector = 'ati-rage128-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # Not a Mach64: a new register file and engine with its own type.
            # DirectDraw fill and copy on the 2D engine, measured byte-exact
            # at 8, 16 and 32 bpp
            # (docs\decisions\2026-10-22-rage128-2d-write-probe.md); the
            # rest is drawn by the CPU (docs\plans\ati-rage128.md).
            Acceleration = 'directdraw-fill-copy'
            # Direct3D through the CCE in PIO mode (d3d_r128.c), its streams
            # measured on silicon in
            # docs\decisions\2026-10-23-rage128-3d-builder-gouraud-z-texture.md.
            Direct3D = 'hardware-rage128-cce'
            EngineType = 'ATI_RAGE128'
            # Flips through CRTC_OFFSET, taken at the blank (r128_scanout.c).
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'VBLANK', 'D3D')
            # The smallest Rage 128 board. The heap sizes from 4F00h, clamped
            # to the family's 16 MiB mapping.
            VideoMemoryBytes = 8388608

            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('rage128_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_rage128_device')
        }
        @{
            Id = 'cedar'
            Name = 'AMD Radeon HD 5450 (Cedar)'
            VendorId = '1002'
            DeviceId = '68F9'
            # No SubsystemId: M-BXMFA8's card reads 010E:1028, and the bare
            # id binds every board built on the chip.
            DeviceDesc = 'Velocity9x AMD Radeon HD 5450 (Cedar)'
            Adapter = 'AMD Radeon HD 5450 (Cedar)'
            ClockDetector = 'ati-evergreen-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # Evergreen has no fixed-function 2D engine. DirectDraw fill and
            # copy go to the async DMA engine as linear runs, its packets
            # measured byte-exact on this card
            # (docs\decisions\2026-10-26-cedar-dma-write-probe.md); the
            # rest is drawn by the CPU (docs\plans\ati-evergreen-cedar.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'not-advertised'
            EngineType = 'ATI_EVERGREEN'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY')
            # What M-BXMFA8's VBE 4F00h reports; the boards carry more. The
            # heap sizes from 4F00h, clamped to the family's 16 MiB mapping.
            VideoMemoryBytes = 16777216

            # The baseline numbers M-BXMFA8's BIOS lists (V9XBOOT.INI,
            # boot 3); the rest come from the runtime VBE scan.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_evergreen_cedar_device')

            # The same Cedar under its later retail id. From Linux's
            # drm_pciids.h, no survey, not run:
            # docs\decisions\2026-12-15-eleven-sibling-ids-claimed-unrun.md.
            Aliases = @(
                @{ DeviceId = '68FA'
                   Name = 'AMD Radeon HD 7350 (Cedar)'
                   DeviceDesc = 'Velocity9x AMD Radeon HD 7350 (Cedar)' }
            )
        }
        @{
            Id = 'caicos'
            Name = 'AMD Radeon HD 7470 (Caicos)'
            VendorId = '1002'
            DeviceId = '6778'
            # No SubsystemId: M-D7TFW4's card reads E145:174B, and the bare
            # id binds every board built on the chip.
            DeviceDesc = 'Velocity9x AMD Radeon HD 7470 (Caicos)'
            Adapter = 'AMD Radeon HD 7470 (Caicos)'
            ClockDetector = 'ati-evergreen-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # A row in Cedar's module (Michael, 2026-10-31). DirectDraw fill
            # and copy on the DMA engine, its packets measured byte-exact on
            # this card with VRAM at GPU F_00000000
            # (docs\decisions\2026-10-31-caicos-dma-write-probe.md). Flips
            # through D1's surface address at the vertical blank
            # (eg_scanout.c, shared with Cedar). Direct3D on the CP with
            # Caicos's own microcode
            # (docs\decisions\2026-10-31-caicos-cp-microcode.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-evergreen-cp'
            EngineType = 'ATI_EVERGREEN'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-D7TFW4's VBE 4F00h reports; the board carries 2 GiB.
            VideoMemoryBytes = 16777216

            # The baseline numbers M-D7TFW4's BIOS lists (V9XBOOT.INI,
            # boot 3, docs\probe\m-d7tfw4-caicos-vbe-2026-10-31); the rest
            # come from the runtime VBE scan.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_evergreen_caicos_device')

            # The same Caicos as the HD 6450, 7450 and R5 230. From Linux's
            # drm_pciids.h, no survey, not run; a GDDR5 board keeps its
            # BIOS's memory clock (eg_clock_apply.c):
            # docs\decisions\2026-12-15-eleven-sibling-ids-claimed-unrun.md.
            Aliases = @(
                @{ DeviceId = '6779'
                   Name = 'AMD Radeon HD 6450 (Caicos)'
                   DeviceDesc = 'Velocity9x AMD Radeon HD 6450 (Caicos)' }
            )
        }
        @{
            Id = 'juniper'
            Name = 'AMD Radeon HD 5770 (Juniper)'
            VendorId = '1002'
            DeviceId = '68B8'
            # No SubsystemId: M-BXMFA8's card reads 2543:1002, and the bare
            # id binds every board built on the chip.
            DeviceDesc = 'Velocity9x AMD Radeon HD 5770 (Juniper)'
            Adapter = 'AMD Radeon HD 5770 (Juniper)'
            ClockDetector = 'ati-evergreen-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # A third row in Cedar's module. The DMA engine's packets and
            # the CP's ring test ran on this card
            # (docs\decisions\2026-11-01-juniper-bring-up.md); Direct3D on
            # the CP with Juniper's microcode and configuration.
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-evergreen-cp'
            EngineType = 'ATI_EVERGREEN'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-BXMFA8's VBE 4F00h reports; the board carries 1 GiB.
            VideoMemoryBytes = 16777216

            # The baseline numbers M-BXMFA8's BIOS lists with this card
            # (V9XBOOT.INI, boot 48, docs\probe\m-bxmfa8-juniper-survey-
            # 2026-10-31); the rest come from the runtime VBE scan.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_evergreen_juniper_device')
        }
        @{
            Id = 'redwood'
            Name = 'AMD Radeon HD 5570 (Redwood)'
            VendorId = '1002'
            DeviceId = '68D9'
            # No SubsystemId: the one known board, GitHub issue 16's,
            # reads 1458:21E0, and the bare id binds every board built on
            # the chip.
            DeviceDesc = 'Velocity9x AMD Radeon HD 5570 (Redwood)'
            Adapter = 'AMD Radeon HD 5570 (Redwood)'
            ClockDetector = 'ati-evergreen-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # A fifth row in Cedar's module, claiming what Juniper's does
            # with Redwood's ME microcode and configuration. Not yet run
            # on a card (docs\decisions\2026-11-07-redwood-row-unmeasured.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-evergreen-cp'
            EngineType = 'ATI_EVERGREEN'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What issue 16's VBE 4F00h reports.
            VideoMemoryBytes = 16777216

            # Baseline modes issue 16's survey lists (V9XSURV.INI
            # [VBEModes]); the rest come from the runtime VBE scan.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_evergreen_redwood_device')
        }
        @{
            Id = 'turks'
            Name = 'AMD Radeon HD 7570 (Turks)'
            VendorId = '1002'
            DeviceId = '675D'
            # No SubsystemId: the one known board, GitHub issue 36's Dell
            # OEM card, reads 1028:2B20, and the bare id binds every board
            # built on the chip.
            DeviceDesc = 'Velocity9x AMD Radeon HD 7570 (Turks)'
            Adapter = 'AMD Radeon HD 7570 (Turks)'
            ClockDetector = 'ati-evergreen-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # A row in Cedar's module with Cedar's hook and claims; the HAL
            # tells Turks by its PCI id for its PFP microcode (its ME is
            # Caicos's) and Redwood's configuration less SMX_SAR_CTL0. Not
            # yet run on a card
            # (docs\decisions\2026-11-28-turks-hd7570-from-a-survey.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-evergreen-cp'
            EngineType = 'ATI_EVERGREEN'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What issue 36's VBE 4F00h reports.
            VideoMemoryBytes = 16777216

            # Baseline modes issue 36's survey lists (V9XSURV.INI
            # [VBEModes]); the rest come from the runtime VBE scan.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_evergreen_turks_device')
        }
        @{
            Id = 'palm'
            Name = 'AMD Radeon HD 6250 (Wrestler)'
            VendorId = '1002'
            DeviceId = '9804'
            # No SubsystemId: the one known machine, GitHub issue 95's
            # Lenovo G475, reads 17AA:397C, and the bare id binds every one
            # built on the chip.
            DeviceDesc = 'Velocity9x AMD Radeon HD 6250 (Wrestler)'
            Adapter = 'AMD Radeon HD 6250 (Wrestler)'
            ClockDetector = 'ati-evergreen-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # A row in Cedar's module with Cedar's hook, claims and
            # configuration; the HAL tells it by its PCI id for its own
            # microcode and for where a Fusion chip keeps its memory's
            # address and size. Not yet run on a chip
            # (docs\decisions\2026-12-28-hd6250-palm-from-a-survey.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-evergreen-cp'
            EngineType = 'ATI_EVERGREEN'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What issue 95's VBE 4F00h reports.
            VideoMemoryBytes = 16777216

            # The baseline modes every Evergreen row carries. Issue 95 gives
            # its BIOS's mode count and largest usable size, 1024x768, not
            # the list; the rest come from the runtime VBE scan.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_evergreen_palm_device')
        }
        @{
            Id = 'trinity'
            Name = 'AMD Radeon HD 7660D (Trinity)'
            VendorId = '1002'
            DeviceId = '9901'
            # No SubsystemId: M-D7TFW4's APU reads 070A:1025, and the bare
            # id binds every board built on the chip.
            DeviceDesc = 'Velocity9x AMD Radeon HD 7660D (Trinity)'
            Adapter = 'AMD Radeon HD 7660D (Trinity)'
            ClockDetector = 'ati-evergreen-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # A fourth row in Cedar's module (Michael, 2026-11-03). The
            # A10-5700's graphics: DirectDraw fill and copy on its first DMA
            # engine, measured byte-exact with the carve-out at GPU
            # F_00000000 (docs\decisions\2026-11-03-trinity-dma-write-
            # probe.md), and flips through D1. Direct3D on the CP with the
            # Aruba microcode through the Cayman module
            # (docs\decisions\2026-11-03-trinity-first-3d-draw.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-evergreen-cp'
            EngineType = 'ATI_EVERGREEN'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-D7TFW4's VBE 4F00h reports; the carve-out is 256 MiB.
            VideoMemoryBytes = 16777216

            # The baseline numbers M-D7TFW4's BIOS lists with this chip
            # (V9XMODES.INI, boot 17, docs\probe\m-d7tfw4-trinity-vbe-
            # 2026-11-03); the rest come from the runtime VBE scan.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_evergreen_trinity_device')
        }
        @{
            Id = 'carrizo'
            Name = 'AMD Radeon R7E (Carrizo)'
            VendorId = '1002'
            DeviceId = '9874'
            # No SubsystemId: M-XP7053's reads 8158:103C, and the bare id
            # binds every board built on the APU.
            DeviceDesc = 'Velocity9x AMD Radeon R7E (Carrizo)'
            Adapter = 'AMD Radeon R7E (Carrizo)'
            ClockDetector = 'ati-vi-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # Every engine on the chip needs AMD microcode first. DirectDraw
            # fill and copy go to SDMA0, its microcode loaded through its own
            # port and its packets measured byte-exact on this chip
            # (docs\decisions\2026-10-28-carrizo-sdma-write-probe.md); the
            # rest is drawn by the CPU (docs\plans\ati-carrizo-gfx8.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'not-advertised'
            EngineType = 'ATI_VI'
            # Flips through D1's surface address, taken at the vertical blank
            # (eg_scanout.c, shared with Cedar's DCE 4).
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP')
            # M-XP7053's VBE 4F00h reports 48 MiB; the heap is clamped to the
            # family's 16 MiB mapping, and this is that mapping.
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c). M-XP7053's BIOS lists no 8 bpp mode, so
            # the runtime scan hides those rows there (V9XMODES.INI, boot 17).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('carrizo_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_vi_carrizo_device')
        }
        @{
            Id = 'mullins'
            Name = 'AMD Radeon R3E (Mullins)'
            VendorId = '1002'
            DeviceId = '9854'
            # No SubsystemId: M-JJN1ZZ's reads 9854:1002, AMD's reference id,
            # and the bare id binds every board built on the APU.
            DeviceDesc = 'Velocity9x AMD Radeon R3E (Mullins)'
            Adapter = 'AMD Radeon R3E (Mullins)'
            ClockDetector = 'ati-cik-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # GCN 2. DirectDraw fill, copy and flips go to SDMA0 through
            # Carrizo's engine with Mullins' microcode and CIK's golden
            # values, measured byte-exact on this chip in the write probe
            # (docs\decisions\2026-11-08-mullins-sdma-write-probe.md). The
            # graphics CP is GFX7, not yet driven: Direct3D stays software
            # (docs\plans\ati-mullins-gfx7.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'not-advertised'
            EngineType = 'ATI_VI'
            # Flips through D1's surface address (eg_scanout.c): DCE 8's first
            # controller sits at Evergreen's offsets. mullins_hw16.c adds the
            # V9X_DD_ENGINE_CAP_VI_MULLINS identity bit.
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP')
            # M-JJN1ZZ's VBE 4F00h reports 16 MiB, the family's mapping.
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c). Whether this BIOS lists 8 bpp modes is
            # not known yet; the runtime scan hides any it does not.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('mullins_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_cik_mullins_device')

            # The same Mullins as the desktop A4-6210's Radeon R3. Claimed
            # on a DOS survey of an ASUS K30DA (GitHub issue 86), not run:
            # docs\decisions\2026-12-24-mullins-9850-a4-6210.md.
            Aliases = @(
                @{ DeviceId = '9850'
                   Name = 'AMD Radeon R3 (Beema)'
                   DeviceDesc = 'Velocity9x AMD Radeon R3 (Beema)' }
            )
        }
        @{
            Id = 'oland'
            Name = 'AMD Radeon Oland XT'
            VendorId = '1002'
            # Read from W9QI0DAD's Dell board (subsystem 1028:2120, 2 GiB,
            # docs\decisions\2026-11-16-oland-first-survey.md). Other Oland
            # ids (6613 for the retail R7 240) are not listed until a card
            # with one is measured. No SubsystemId.
            DeviceId = '6610'
            DeviceDesc = 'Velocity9x AMD Radeon Oland XT'
            Adapter = 'AMD Radeon Oland XT'
            ClockDetector = 'ati-si-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # GCN 1. DirectDraw fill, copy and flips go to SI's async DMA
            # engine through Carrizo's engine type, which oland_hw16.c's
            # V9X_DD_ENGINE_CAP_VI_OLAND bit switches to SI's ring and
            # si_dma.c's packets, measured byte-exact on W9QI0DAD. Direct3D
            # runs on the GFX6 CP (vi_cp.c's Oland mode) when the hook
            # stamps the D3D cap at runtime, as Mullins' row does.
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'not-advertised'
            EngineType = 'ATI_VI'
            # Flips through D1's surface address (eg_scanout.c): DCE 6's
            # first controller sits at Evergreen's offsets.
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP')
            # The family's mapping; the card has 1 to 4 GiB.
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c). This BIOS's modes are not known; the
            # runtime scan hides any it does not list.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('oland_hw16', 'oland_engine16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_si_oland_device')

            # Oland 6611 (HD 8570 / R7 240): the full six-CU die, both RBs
            # and the 6610's 4 KiB row, read by V9XSIMM from M-BXMFA8's
            # Dell board (docs\decisions\2026-11-20-oland-6611-survey.md).
            #
            # FirePro W4100 (Cape Verde), W7000 (Pitcairn) and W9000
            # (Tahiti): GCN 1 on this row's hook and identity, claimed
            # unrun from DOS surveys (GitHub issue 15). The HAL tells them
            # apart by device id, with each chip's microcode and a
            # gpu_init list for two shader engines where the chip has them
            # (docs\decisions\
            # 2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md).
            Aliases = @(
                @{ DeviceId = '6611'
                   Name = 'AMD Radeon Oland 6611'
                   DeviceDesc = 'Velocity9x AMD Radeon Oland 6611' }
                @{ DeviceId = '682C'
                   Name = 'AMD FirePro W4100 (Cape Verde)'
                   DeviceDesc = 'Velocity9x AMD FirePro W4100 (Cape Verde)' }
                @{ DeviceId = '6808'
                   Name = 'AMD FirePro W7000 (Pitcairn)'
                   DeviceDesc = 'Velocity9x AMD FirePro W7000 (Pitcairn)' }
                @{ DeviceId = '6780'
                   Name = 'AMD FirePro W9000 (Tahiti)'
                   DeviceDesc = 'Velocity9x AMD FirePro W9000 (Tahiti)' }
            )
        }
        @{
            Id = 'rs690'
            Name = 'ATI Radeon X1200 (RS690)'
            VendorId = '1002'
            DeviceId = '791F'
            # No SubsystemId: M-GB8KRE's reads 053A:1002, and the bare id
            # binds every board built on the chipset.
            DeviceDesc = 'Velocity9x ATI Radeon X1200 (RS690)'
            Adapter = 'ATI Radeon X1200 (RS690)'
            ClockDetector = 'ati-rs690-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # The Radeon 2D engine, driven by direct register writes with the
            # CP's queues off. DirectDraw fill and copy on it, its builder
            # values measured byte-exact at 8, 16 and 32 bpp on this chip
            # (docs\decisions\2026-11-04-rs690-2d-write-probe.md); the rest
            # is drawn by the CPU (docs\plans\ati-rs690-x1200.md).
            Acceleration = 'directdraw-fill-copy'
            # The R300-class 3D core by register writes, no CP: its state
            # and TL vertices drawn as modelled at 16 and 32 bpp on this chip
            # (docs\decisions\2026-11-05-rs690-z-blend-probe.md).
            Direct3D = 'hardware-rs690-pio'
            EngineType = 'ATI_RS690'
            # FLIP: D1GRPH (docs\decisions\2026-11-05-rs690-flips.md).
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-GB8KRE's VBE 4F00h reports; the carve-out is 128 MiB.
            # The heap is sized at run time from the chip's CONFIG_MEMSIZE
            # and CONFIG_APER_SIZE, 16 to 64 MiB (rs690_memory16.c).
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c); M-GB8KRE's BIOS lists all seven
            # (V9XBOOT.INI, boot 6).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('rs690_hw16', 'rs690_memory', 'rs690_memory16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_rs690_device')
        }
        @{
            Id = 'rv630'
            Name = 'ATI Radeon HD 2600 XT (RV630)'
            VendorId = '1002'
            DeviceId = '9588'
            # No SubsystemId: M-NZHWBR's reads 216C:1458, and the bare id
            # binds every board built on the chip.
            DeviceDesc = 'Velocity9x ATI Radeon HD 2600 XT (RV630)'
            Adapter = 'ATI Radeon HD 2600 XT (RV630)'
            ClockDetector = 'ati-r600-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # R6xx has no 2D engine. DirectDraw fill and copy on the async
            # DMA engine: a seed row the CPU writes, then a COPY a row, by
            # the rules the write probe measured on this card
            # (docs\decisions\2026-11-13-rv630-dma-write-probe.md); the rest
            # is drawn by the CPU (docs\plans\ati-rv630-hd2600xt.md).
            Acceleration = 'directdraw-fill-copy'
            # The R6xx shader core through the CP on AMD's RV630 microcode
            # (d3d_r6.c): its Gouraud, textured and Z16 streams drawn exactly
            # by V9XR63D on this card
            # (docs\decisions\2026-11-13-rv630-gouraud-texture-depth.md).
            Direct3D = 'hardware-r600-cp'
            EngineType = 'ATI_R600'
            # FLIP: D1GRPH, the RS690's sequence (rs690_scanout.c).
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-NZHWBR's VBE 4F00h reports; CONFIG_MEMSIZE says 256 MiB
            # (docs\decisions\2026-11-13-rv630-register-probe.md).
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c); M-NZHWBR's BIOS lists all seven
            # (V9XBOOT.INI, 2026-11-13 audit).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            # Evergreen's module: its hook with the R6xx engine type, there
            # because _TEXT has no room for a module of its own.
            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_r600_rv630_device')
        }
        @{
            Id = 'rv610'
            Name = 'ATI Radeon HD 2400 Pro (RV610)'
            VendorId = '1002'
            DeviceId = '94C3'
            # No SubsystemId: M-NZHWBR's Sapphire board reads E370:174B.
            DeviceDesc = 'Velocity9x ATI Radeon HD 2400 Pro (RV610)'
            Adapter = 'ATI Radeon HD 2400 Pro (RV610)'
            ClockDetector = 'ati-r600-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # The RV630's DMA engine and its rules; the register survey found
            # the same BAR layout and DMA block on this card
            # (docs\decisions\2026-11-15-rv610-hd2400pro-bring-up.md).
            Acceleration = 'directdraw-fill-copy'
            # The R6xx shader core through the CP on its own RV610_me
            # microcode (the PFP is the RV630's), with r600_gpu_init's RV610
            # values and vertex fetch through the texture cache: V9XR63D's
            # solid, Gouraud, textured and Z16 draws exact on this card
            # (docs\decisions\2026-11-15-rv610-hd2400pro-bring-up.md).
            Direct3D = 'hardware-r600-cp'
            EngineType = 'ATI_R600'
            # FLIP: D1GRPH, as on the RV630. The row also stamps the
            # V9X_DD_ENGINE_CAP_R6_RV610 identity bit.
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-NZHWBR's VBE 4F00h reports with this card;
            # CONFIG_MEMSIZE says 256 MiB.
            VideoMemoryBytes = 16777216

            # The family's baseline table; this card's BIOS lists all seven
            # (V9XBOOT.INI, 2026-11-15).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_r600_rv610_device')
        }
        @{
            Id = 'rs880'
            Name = 'ATI Mobility Radeon HD 4200 (RS880M)'
            VendorId = '1002'
            DeviceId = '9712'
            # No SubsystemId: M-08VNTK's Toshiba board reads FDE4:1179.
            DeviceDesc = 'Velocity9x ATI Mobility Radeon HD 4200 (RS880M)'
            Adapter = 'ATI Mobility Radeon HD 4200 (RS880M)'
            ClockDetector = 'ati-r600-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # The RV610's DMA engine and its rules; the register survey found
            # an R6xx register file with one pipe and two SIMDs, BAR2 the
            # register window, 256 MiB of system RAM at GPU C0000000
            # (docs\decisions\2026-12-09-rs880-hd4200-survey.md).
            Acceleration = 'directdraw-fill-copy'
            # The RV610's R6xx path through the CP on the RS780's own PFP and
            # ME (r6_cp.c picks them by PCI id): V9XR63D's solid, Gouraud,
            # textured and Z16 draws exact on this chip
            # (docs\decisions\2026-12-09-rs880-hd4200-survey.md).
            Direct3D = 'hardware-r600-cp'
            EngineType = 'ATI_R600'
            # FLIP: D1GRPH, as on the RV610. The row also stamps the
            # V9X_DD_ENGINE_CAP_R6_RV610 identity bit.
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # Not measured: the VBE's 4F00h figure is read at boot.
            VideoMemoryBytes = 16777216

            # The family's baseline table; this BIOS's list is not yet read.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_r600_rs880_device')
        }
        @{
            Id = 'rv730'
            Name = 'ATI Radeon HD 4670 (RV730)'
            VendorId = '1002'
            DeviceId = '9490'
            # No SubsystemId: M-0Q9BFK's Dell board reads 2542:1028.
            DeviceDesc = 'Velocity9x ATI Radeon HD 4670 (RV730)'
            Adapter = 'ATI Radeon HD 4670 (RV730)'
            ClockDetector = 'ati-r600-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # R7xx, on the R6xx rows' DMA engine with three register
            # differences (r6_dma.h); the survey found BAR2 the register
            # window and 512 MiB at GPU 0
            # (docs\decisions\2026-12-16-rv730-hd4670-survey.md).
            Acceleration = 'directdraw-fill-copy'
            # The R6xx shader core's path through the CP, on the RV730's own
            # microcode, rv770_gpu_init's values and R7xx ALU words
            # (docs\plans\ati-rv730-hd4670.md).
            Direct3D = 'hardware-r600-cp'
            EngineType = 'ATI_R600'
            # FLIP: D1GRPH, which the survey found carrying the VBE mode.
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What this board's VBE 4F00h reports; CONFIG_MEMSIZE says
            # 512 MiB.
            VideoMemoryBytes = 16777216

            # The family's baseline table; this BIOS lists all seven
            # (V9XBOOT.INI, 2026-12-16).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_r700_rv730_device')
        }
        @{
            Id = 'm92'
            Name = 'ATI Mobility Radeon HD 4570 (M92)'
            VendorId = '1002'
            DeviceId = '9553'
            # No SubsystemId: M-ZED3TD's HP laptop reads 3628:103C.
            DeviceDesc = 'Velocity9x ATI Mobility Radeon HD 4570 (M92)'
            Adapter = 'ATI Mobility Radeon HD 4570 (M92)'
            ClockDetector = 'ati-r600-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # An RV710 (Linux drm_pciids.h), so R7xx as the RV730's row
            # above; the survey found BAR2 the register window and
            # 512 MiB at GPU 0
            # (docs\decisions\2026-12-29-m92-mobility-hd4570.md).
            Acceleration = 'directdraw-fill-copy'
            # The RV730's path, with the RV710's ME and rv770_gpu_init's
            # CHIP_RV710 values.
            Direct3D = 'hardware-r600-cp'
            EngineType = 'ATI_R600'
            # FLIP: D1GRPH, which the survey found carrying the VBE mode.
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What this board's VBE 4F00h reports; CONFIG_MEMSIZE says
            # 512 MiB.
            VideoMemoryBytes = 16777216

            # The family's baseline table; this BIOS lists all seven
            # (V9XBOOT.INI, 2026-12-29).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cedar_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_r700_m92_device')
        }
        @{
            Id = 'rv280'
            Name = 'ATI Radeon 9250 (RV280)'
            VendorId = '1002'
            DeviceId = '5960'
            # No SubsystemId: the bare id binds every board. Function 1, the
            # second head (5940, class 0380), is never claimed.
            DeviceDesc = 'Velocity9x ATI Radeon 9250 (RV280)'
            Adapter = 'ATI Radeon 9250 (RV280)'
            ClockDetector = 'ati-rv280-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # VBE modes, GDI in the screen shadow, as the vbe package ran this
            # card on M-HNBJNV. DirectDraw fill and copy on the legacy Radeon
            # 2D engine, the RS690's builder values measured byte-exact at 8,
            # 16 and 32 bpp on this card
            # (docs\decisions\2026-11-15-rv280-2d-write-probe.md); the rest is
            # drawn by the CPU (docs\plans\ati-rv280-radeon-9250.md).
            Acceleration = 'directdraw-fill-copy'
            # The R200 3D engine by register writes, no CP: its state and TL
            # vertices drawn as modelled at 16 and 32 bpp on this card
            # (docs\decisions\2026-11-15-rv280-cull-rhw-fog-probe.md).
            Direct3D = 'hardware-rv280-pio'
            EngineType = 'ATI_RV280'
            # FLIP: CRTC_OFFSET under OFFSET_LOCK, as Linux r100_page_flip
            # (rv280_scanout.c).
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-HNBJNV's VBE 4F00h reports; the card's real memory is
            # read in phase 2 (CONFIG_MEMSIZE).
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c); M-HNBJNV's BIOS lists all seven
            # (V9XBOOT.INI, 2026-11-15).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('rv280_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_rv280_9250_device')

            # The 9200SE: the same RV280, surveyed in the same machine with
            # the same VBE BIOS mode list. Not run under this row.
            # The 9200 (5961, 5962): the same RV280, which Linux binds with
            # the 5960's flags. Not surveyed and not run:
            # docs\decisions\2026-11-20-bus-siblings-claimed-unrun.md.
            Aliases = @(
                @{ DeviceId = '5964'
                   Name = 'ATI Radeon 9200SE (RV280)'
                   DeviceDesc = 'Velocity9x ATI Radeon 9200SE (RV280)' }
                @{ DeviceId = '5961'
                   Name = 'ATI Radeon 9200 (RV280 5961)'
                   DeviceDesc = 'Velocity9x ATI Radeon 9200 (RV280 5961)' }
                @{ DeviceId = '5962'
                   Name = 'ATI Radeon 9200 (RV280 5962)'
                   DeviceDesc = 'Velocity9x ATI Radeon 9200 (RV280 5962)' }
            )
        }
        @{
            Id = 'rv515'
            Name = 'ATI Radeon X1300 (RV515)'
            VendorId = '1002'
            DeviceId = '7146'
            # No SubsystemId: M-5CAPM3's reads 0322:1002, and the bare id
            # binds every board. Function 1, the second head (7166), is never
            # claimed.
            DeviceDesc = 'Velocity9x ATI Radeon X1300 (RV515)'
            Adapter = 'ATI Radeon X1300 (RV515)'
            ClockDetector = 'ati-rv515-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # VBE modes and GDI in the screen shadow, as the vbe package ran
            # this card on M-5CAPM3. DirectDraw fill and copy on the RS690's
            # engine: its builder values measured byte-exact at 8, 16 and 32
            # bpp on this card
            # (docs\decisions\2026-11-21-rv515-2d-write-probe.md); the rest is
            # drawn by the CPU (docs\plans\ati-rv515-x1300.md).
            Acceleration = 'directdraw-fill-copy'
            # The R500 3D core by register writes, no CP: the RS690
            # builder's state through rv515_3d.c's R500 fixup and programs,
            # every TL-state probe passing at 16 and 32 bpp on this card
            # (docs\decisions\2026-11-21-rv515-tl-state.md).
            Direct3D = 'hardware-rv515-pio'
            # The RS690's engine under its own type (engine_abi.h).
            EngineType = 'ATI_RV515'
            # FLIP: D1GRPH, as the RS690's (rs690_scanout.c; Linux gives the
            # RV515 the same rs600_page_flip).
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-5CAPM3's VBE 4F00h reports. The card holds 256 MiB
            # (CONFIG_MEMSIZE, docs\decisions\2026-11-21-rv515-register-probe.md);
            # the heap stays at the family's 16 MiB mapping until phase 6.
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c); M-5CAPM3's BIOS lists all seven
            # (V9XMODES.INI, 2026-11-20).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('rv515_hw16', 'rv515_engine16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_rv515_x1300_device')

            # The Mobility X1300 (7149, M52): the same RV515, which Linux
            # binds with the 7146's flags plus IS_MOBILITY. Surveyed from DOS
            # on a ThinkPad T60, whose VBE lists the seven rows above under
            # the same mode numbers; not run under this row
            # (docs\decisions\2026-12-08-rv515-mobility-7149-survey.md).
            Aliases = @(
                @{ DeviceId = '7149'
                   Name = 'ATI Mobility Radeon X1300 (RV515)'
                   DeviceDesc = 'Velocity9x ATI Mobility Radeon X1300 (RV515)' }
            )
        }
        @{
            Id = 'cezanne'
            Name = 'AMD Radeon Vega (Cezanne)'
            VendorId = '1002'
            DeviceId = '1638'
            # No SubsystemId: the bare id binds every board built on the APU.
            # Renoir 1636 and the other Cezanne ids wait for a machine.
            DeviceDesc = 'Velocity9x AMD Radeon Vega (Cezanne)'
            Adapter = 'AMD Radeon Vega (Cezanne)'
            ClockDetector = 'ati-soc15-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # VBE (ReBIOS) sets modes and GDI draws on the CPU into the
            # screen shadow, as the vbe package runs M-VEYK4N. DirectDraw
            # fill and copy go to SDMA0 once the PSP has loaded the
            # microcode (Phase 3 of
            # docs\plans\ati-cezanne-engine-integration.md, eng_soc15.c);
            # every step ran from the probe V9XRNPS, the backend itself
            # not yet. Flips through DCN 2.1's HUBP0 (soc15_scanout.c),
            # also unrun. No 3D.
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'not-advertised'
            EngineType = 'ATI_SOC15'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP')
            # M-VEYK4N's VBE 4F00h reports 48 MiB; the heap is clamped to the
            # family's 16 MiB mapping, and this is that mapping.
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c). ReBIOS lists no 8 bpp mode, so the
            # runtime scan hides those rows there (the vbe package's
            # V9XMODES.INI on M-VEYK4N, boot 55).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('cezanne_hw16', 'cezanne_engine16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_soc15_cezanne_device')
        }
        @{
            Id = 'rv380'
            Name = 'ATI Radeon X600 (RV380)'
            VendorId = '1002'
            DeviceId = '5B62'
            # No SubsystemId: M-NZHWBR's reads 0602:1002, and the bare id
            # binds every board.
            DeviceDesc = 'Velocity9x ATI Radeon X600 (RV380)'
            Adapter = 'ATI Radeon X600 (RV380)'
            ClockDetector = 'ati-rv380-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # VBE modes and GDI in the screen shadow, as the vbe package ran
            # this card on M-NZHWBR. DirectDraw fill and copy on the RS690's
            # engine (eng_rs690.c): its builder values measured byte-exact
            # at 8, 16 and 32 bpp on this card
            # (docs\decisions\2026-12-08-rv380-x600-survey.md); the rest is
            # drawn by the CPU (docs\plans\ati-rv380-x600.md).
            Acceleration = 'directdraw-fill-copy'
            # The R300-class 3D core by register writes, no CP: the RS690
            # builder's state with one pipe and 32-byte mip rows, all 36 of
            # V9XRS3D's judged tests passing at 16 and 32 bpp on this card
            # (docs\decisions\2026-12-08-rv380-x600-3d-probe.md).
            Direct3D = 'hardware-rv380-pio'
            # The RS690's engine under its own type (engine_abi.h).
            EngineType = 'ATI_RV380'
            # FLIP: CRTC_OFFSET under OFFSET_LOCK, the RV280's path
            # (rv280_scanout.c); Linux gives the PCIe RV380 the same
            # r100_page_flip.
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What M-NZHWBR's VBE 4F00h reports. The card holds 128 MiB
            # (CONFIG_MEMSIZE); the heap stays at the family's 16 MiB
            # mapping.
            VideoMemoryBytes = 16777216

            # The family's baseline table, which every chip must carry row for
            # row (test_hw16_modes.c); M-NZHWBR's BIOS lists all seven
            # (V9XMODES.INI, boot 86, 2026-12-08).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('rv380_hw16')
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_rv380_x600_device')
        }
    )

    # The host-testable policy backend; see the s3 manifest for the shape.
    Backend = @{
        Getter = 'v9x_ati_mach64_backend'
        Header = 'velocity9x/ati_mach64.h'
        Sources = @(
            'src\chipsets\ati\ati_backend.c'
        )
    }

    Build = @{
        # This family has no read_aperture hook, so the mini-VDD's 4F9Ch cache
        # is the only way it can learn where its framebuffer is. The collection
        # therefore has to stay on, and Test-V9xFamilyManifest now enforces
        # that pairing rather than leaving it to a comment.
        #
        # It was $false between the Stage 1 pipeline work and 2026-08-26, on the
        # reasoning that "Stage 1's many-mode BIOS walk rolls out to QEMU VBE
        # first" - a sequencing preference. The consequence was not sequencing:
        # a freshly built package could not enable at all, refusing at stage 3
        # with fail-hardware-aperture and falling back to 4-bpp vga.drv. It went
        # unnoticed because the only guest that would have shown it was running
        # an installed binary from before the change
        # (docs\issues\2026-08-26-ati-package-cannot-enable.md).
        #
        # Verified on Win98SE-Mach64VT2 after restoring it: enable-ok with 22
        # modes cached off a VBE 2.0 BIOS.
        MiniVddVbeCollect = $true
        # Compile order is link order. Reordering changes the image.
        # One object per chip, then the family table that points at both -
        # the split the per-object audit layer needs to tell them apart.
        Sources = @(
            @{ Name = 'build'; Path = 'src\common\build.c' }
            @{ Name = 'log'; Path = 'src\common\log.c' }
            # src\common\mode.c is not linked here: nothing in this image
            # calls it (the backends that do are host-built), its 32-bit
            # multiply and divide keep it out of LEAFCODE, and its 492 bytes
            # of _TEXT made room for the PAT fallback's stub (V9X-5E7GFS).
            # In LEAFCODE with vsync.c below: nothing in this image calls it
            # (the backends that do are host-built), and _TEXT is full.
            @{ Name = 'resources'; Path = 'src\common\resources.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE since the one-display guard in ddi.c took _TEXT
            # 459 bytes past its budget (leaf16.h).
            @{ Name = 'vbe_parse'; Path = 'src\common\vbe_parse.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE since the Mobility X1300's row took _TEXT 27 bytes
            # past its budget (leaf16.h). modes16.c passes it no distrust
            # predicate, which would be a near pointer into _TEXT.
            @{ Name = 'vbe_modes'; Path = 'src\common\vbe_modes.c'; CodeSegment = 'LEAFCODE' }
            # LEAFCODE (velocity9x\leaf16.h): _TEXT passed its budget when
            # the screen shadow went in, so four leaf modules, called from a
            # few places through far entries, have a segment of their own.
            @{ Name = 'edid'; Path = 'src\common\edid.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'mtrr'; Path = 'src\common\mtrr.c'; CodeSegment = 'LEAFCODE' }
            # The PAT plan, for ati_wc16.c's write-combining fallback, which
            # calls it near from LEAFCODE.
            @{ Name = 'pat'; Path = 'src\common\pat.c'; CodeSegment = 'LEAFCODE' }
            # The screen shadow, as the vbe family has it, for the chips whose
            # GDI has no engine: the Evergreen, VI and CIK rows set
            # V9X_HW16_DEVICE.screen_shadow; Mach64 and the Rages keep GDI
            # on the frame buffer and their engines
            # (docs\decisions\2026-11-12-ati-screen-shadow.md).
            @{ Name = 'shadow'; Path = 'src\common\shadow.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'shadow16'; Path = 'src\display16\shadow16.c'; CodeSegment = 'LEAFCODE' }
            # GDI's cursor kept for the HAL to draw into flipped pages
            # (velocity9x\flip_cursor.h); called from shadow16.c, so beside it.
            @{ Name = 'flip_cursor'; Path = 'src\common\flip_cursor.c'; CodeSegment = 'LEAFCODE' }
            # The Direct3D back-end decision behind [Velocity9x] Direct3D.
            # Pure policy, host-tested; dd16.c resolves it at Enable and every
            # family publishes the result as Direct3DMode= whether or not it
            # has a DirectDraw HAL to apply it to. In LEAFCODE here since the
            # R6xx row took _TEXT 49 bytes past its budget (leaf16.h).
            @{ Name = 'd3dmode'; Path = 'src\common\d3dmode.c'; CodeSegment = 'LEAFCODE' }
            # The vsync policy, in LEAFCODE with resources.c since the RV280
            # 9200 and Oland 6611 rows took _TEXT 243 bytes past its budget.
            @{ Name = 'vsync'; Path = 'src\common\vsync.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'modes16'; Path = 'src\display16\modes16.c' }
            # The debug output switch (velocity9x\debug_switch.h).
            @{ Name = 'debug16'; Path = 'src\display16\debug16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'vt2_hw16'; Path = 'src\chipsets\ati\vt2\vt2_hw16.c' }
            @{ Name = 'mobility_hw16'; Path = 'src\chipsets\ati\mobility\mobility_hw16.c' }
            @{ Name = 'rage_iic_hw16'; Path = 'src\chipsets\ati\rageiic\rage_iic_hw16.c' }
            @{ Name = 'rage128_hw16'; Path = 'src\chipsets\ati\rage128\rage128_hw16.c' }
            @{ Name = 'cedar_hw16'; Path = 'src\chipsets\ati\evergreen\cedar_hw16.c' }
            # HDMI audio on the DCE4 rows after each mode set
            # (docs\plans\display-audio-hdmi-dp.md): the sink and timing
            # policy, the register list and its application, all in
            # LEAFCODE (_TEXT has no room; eg_audio16.c calls only
            # runtime.asm's FAR entries).
            @{ Name = 'display_audio'; Path = 'src\common\display_audio.c'; CodeSegment = 'LEAFCODE' }
            # EDID block 1 over the card's DDC lines, for a VBIOS whose
            # 4F15h ignores the block number (the HD 5450's).
            @{ Name = 'atom_ddc'; Path = 'src\common\atom_ddc.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'eg_audio'; Path = 'src\chipsets\ati\evergreen\eg_audio.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'eg_audio16'; Path = 'src\chipsets\ati\evergreen\eg_audio16.c'; CodeSegment = 'LEAFCODE' }
            # The Mobility HD 4200's panel at its own 1366x768: the
            # panel_rows hook and the scanout (rs880_panel16.c).
            @{ Name = 'rs880_panel16'; Path = 'src\chipsets\ati\r600\rs880_panel16.c'; CodeSegment = 'LEAFCODE' }
            # The Cezanne's DP audio: the list (pure) and the hook, which
            # also dispatches the family's after_mode_set.
            @{ Name = 'dcn21_audio'; Path = 'src\chipsets\ati\soc15\dcn21_audio.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'cezanne_audio16'; Path = 'src\chipsets\ati\soc15\cezanne_audio16.c'; CodeSegment = 'LEAFCODE' }
            # The hardware pointer of DCE 4 to 11: the image and its place
            # (pure) and the registers.
            @{ Name = 'dce_cursor'; Path = 'src\chipsets\ati\dce_cursor.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'dce_cursor16'; Path = 'src\chipsets\ati\dce_cursor16.c'; CodeSegment = 'LEAFCODE' }
            # The Cezanne's 256 colours: the table's layout (pure) and the
            # registers.
            @{ Name = 'dcn21_palette'; Path = 'src\chipsets\ati\soc15\dcn21_palette.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'cezanne_palette16'; Path = 'src\chipsets\ati\soc15\cezanne_palette16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'carrizo_hw16'; Path = 'src\chipsets\ati\vi\carrizo_hw16.c' }
            @{ Name = 'mullins_hw16'; Path = 'src\chipsets\ati\cik\mullins_hw16.c' }
            @{ Name = 'oland_hw16'; Path = 'src\chipsets\ati\si\oland_hw16.c' }
            # The Oland row's hook and diagnostics: _TEXT has no room
            # (oland_engine16.c says why only these moved).
            @{ Name = 'oland_engine16'; Path = 'src\chipsets\ati\si\oland_engine16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'rs690_hw16'; Path = 'src\chipsets\ati\rs690\rs690_hw16.c' }
            # How much of its memory the X1200's row maps: the rule (pure)
            # and the register reads, in LEAFCODE for the reason above.
            @{ Name = 'rs690_memory'; Path = 'src\chipsets\ati\rs690\rs690_memory.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'rs690_memory16'; Path = 'src\chipsets\ati\rs690\rs690_memory16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'rv280_hw16'; Path = 'src\chipsets\ati\rv280\rv280_hw16.c' }
            @{ Name = 'rv515_hw16'; Path = 'src\chipsets\ati\rv515\rv515_hw16.c' }
            # The RV515 row's hook body: _TEXT has no room (rv515_engine16.c).
            @{ Name = 'rv515_engine16'; Path = 'src\chipsets\ati\rv515\rv515_engine16.c'; CodeSegment = 'LEAFCODE' }
            # The desktop X1300's monitor at its own size: the AtomBIOS
            # VESA timing patch's planner (pure) and its Enable-time caller,
            # in LEAFCODE with edid.c, which the planner calls near.
            @{ Name = 'atom_vesa'; Path = 'src\common\atom_vesa.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'ati_timing16'; Path = 'src\display16\ati_timing16.c'; CodeSegment = 'LEAFCODE' }
            # The border of a mode the patched BIOS scales: the arithmetic
            # (pure) and the register part.
            @{ Name = 'image_fit'; Path = 'src\common\image_fit.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'dce_fit16'; Path = 'src\chipsets\ati\dce_fit16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'cezanne_hw16'; Path = 'src\chipsets\ati\soc15\cezanne_hw16.c' }
            # The Cezanne row's hook body: _TEXT has no room (cezanne_engine16.c).
            @{ Name = 'cezanne_engine16'; Path = 'src\chipsets\ati\soc15\cezanne_engine16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'rv380_hw16'; Path = 'src\chipsets\ati\rv380\rv380_hw16.c' }
            @{ Name = 'ati_hw16';Path = 'src\chipsets\ati\ati_hw16.c' }
            # The gamma hook's body: _TEXT has no room (ati_gamma16.c).
            @{ Name = 'ati_gamma16'; Path = 'src\chipsets\ati\ati_gamma16.c'; CodeSegment = 'LEAFCODE' }
            # Its register window for a 256-colour row the BIOS lacks.
            @{ Name = 'dce_window16'; Path = 'src\chipsets\ati\dce_window16.c'; CodeSegment = 'LEAFCODE' }
            # The write-combining fallback's body, PAT where the BIOS's MTRRs
            # refuse (V9X-5E7GFS): _TEXT has no room (ati_wc16.c).
            @{ Name = 'ati_wc16'; Path = 'src\chipsets\ati\ati_wc16.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE since the display-audio hook's call sites took
            # _TEXT 65 bytes past its budget (2026-12-02): three INT 10h
            # wrappers, no 32-bit arithmetic, called far from enable16.c
            # (velocity9x\vbe16.h).
            @{ Name = 'vbe16'; Path = 'src\display16\hw\vbe16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'enable16'; Path = 'src\display16\enable16.c' }
            @{ Name = 'display_component'; Path = 'src\display16\display_component.c' }
            @{ Name = 'loader'; Path = 'src\display16\loader.c' }
            # The palette load (palette16.c), in LEAFCODE: _TEXT had about 30
            # bytes left when the VBE 4F09h route went in (leaf16.h).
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
        # Temporary, branch ati-rs690 only: every boot stage committed to
        # C:\V9XDIAG\V9XTRAIL.TXT while the RS690 black screen is open
        # (docs\issues\2026-11-04-rs690-ati-build-black-screen-at-boot.md).
        # V9X_SCREEN_SHADOW: the screen shadow in ddi.c, dd16.c, runtime.asm
        # and the cursor and Output thunks, used only by a chip that sets
        # screen_shadow (above).
        # V9X_HW16_AFTER_MODE_SET: the after_mode_set hook (hw16.h), for HDMI
        # audio on the DCE4 rows (eg_audio16.c). V9X_VBE16_LEAF: vbe16.c's
        # entries far, since it is compiled in LEAFCODE here (vbe16.h).
        # V9X_HW16_PANEL_ROWS: the panel_rows hook (hw16.h), for the
        # Mobility HD 4200's 1366x768 panel (rs880_panel16.c).
        # V9X_HW16_LOAD_PALETTE: the load_palette hook (hw16.h), for the
        # X1200's and X1300's own colour table (ati_gamma16.c).
        # V9X_HW16_LEAVE_MODE: the leave_mode hook (hw16.h), for the
        # Cezanne's way out of 256 colours (cezanne_palette16.c).
        # V9X_DCE_CURSOR: the hardware pointer (dce_cursor16.c) in front of
        # the shadow's (shadow16.c, dib_thunks.asm, dd16.c); V9X_HW_CURSOR:
        # ddi.c's and sswitch16.c's calls to turn it off and on again.
        # V9X_ATI_FAMILY: dd16.c's overlay caps for the Cezanne, compiled
        # here alone (the other families' _TEXT has no room for them).
        Defines = @('V9X_ATI_FAMILY', 'V9X_DURABLE_TRAIL', 'V9X_SCREEN_SHADOW',
                    'V9X_HW16_AFTER_MODE_SET', 'V9X_VBE16_LEAF',
                    'V9X_HW16_PANEL_ROWS', 'V9X_HW16_LOAD_PALETTE',
                    'V9X_HW16_LEAVE_MODE', 'V9X_HW_CURSOR',
                    'V9X_DCE_CURSOR')
        # runtime.asm's BAR2 read and mini-VDD map for the Mobility engine;
        # V9X_PAT_ROUTE_LEAF, its PAT verbs in LEAFCODE, for ati_wc16.c.
        RuntimeDefines = @('V9X_ATI_FAMILY', 'V9X_DURABLE_TRAIL',
                           'V9X_SCREEN_SHADOW', 'V9X_PAT_ROUTE_LEAF',
                           'V9X_DCE_CURSOR')
        SkeletonOutput = 'build\win16-ddi-ati'
        PackageOutput = 'build\win98se-ati'
        VmStageDirectory = 'build\vm-probe\ATI'
    }

    Audit = @{
        RequiredInstructions = @()
        ForbiddenInstructions = @()
        RequiredMapSymbols = @()
        DispatchSymbol = 'v9x_hw16'
        BackendSymbols = @('v9x_mach64_vt2_device', 'v9x_rage_mobility_device',
                           'v9x_rage_iic_device', 'v9x_rage128_device',
                           'v9x_evergreen_cedar_device', 'v9x_evergreen_caicos_device',
                           'v9x_evergreen_juniper_device',
                           'v9x_evergreen_redwood_device',
                           'v9x_evergreen_turks_device',
                           'v9x_evergreen_palm_device',
                           'v9x_evergreen_trinity_device',
                           'v9x_vi_carrizo_device',
                           'v9x_cik_mullins_device',
                           'v9x_si_oland_device')
    }

    Inf = @{
        Provider = 'Velocity9x Project'
        Manufacturer = 'Velocity9x'
        DiskName = 'Velocity9x Windows 98SE driver-stage disk'
        ModelsSection = 'Velocity9x.Models'
        DefaultMode = '8,640,480'
        ForcedModes = @('8,640,480', '8,800,600', '8,1024,768',
                        '16,640,480', '16,800,600', '16,1024,768')
    }

    Package = @{
        ModesSummary = '640x480, 800x600, 1024x768 at 8/16 bpp and 60 Hz'
        HalDescription = 'V9XHAL.DLL (vidmem + flip, CPU blits only)'
        # The package's Status line (MANIFEST.TXT, the release README's
        # Tested column): what the latest release check measured, and its
        # record. Changed only together with a new record.
        TestedStatus = 'Supported: Oland XT 6610 (V9XD32 passes, 2026-11-25), R3E, R7E, HD 7660D, X1200 and X1300, release probes passing (2026-11-21 to 25, 0.61.0 tree); Rage 128 Pro (2026-11-27), Rage XL and Rage IIC (2026-11-26) in A8U4I5 and HD 5450 (2026-11-26), release probes run on the 0.61.0 tree; Radeon 9250 (2026-11-16), HD 7470 (2026-11-23) and Rage Mobility-M on their last run, not run for 1.0; HD 2600 XT and HD 2400 Pro on their last run, the cards gone; HD 5770 from a reporter (GitHub issue 21 open), Oland 6611 on our probes, Mach64 VT2 on 86Box only. Recognised, not run: R3 9850 (A4-6210), HD 7350 68FA, HD 6450 6779, HD 5570, HD 7570, Radeon 9200 5961 and 5962, FirePro W4100, W7000 and W9000'
        CheckRecord = @(
            'docs/decisions/2026-11-21-1.0-baseline-checks.md'
            'docs/decisions/2026-11-23-1.0-b1-b3-b12-checks.md'
            'docs/decisions/2026-11-23-1.0-b1-oland-flipsafety.md'
            'docs/decisions/2026-11-25-t19-specular-saturate-before-fog.md'
        )
    }

    Floppy = @{
        Include = $true
        Folder = 'ATI'
        Order = 3
        HardwareIdHint = 'PCI 1002:5654, 1002:4C4D, 1002:4757, 1002:5046, 1002:68F9, 1002:68FA, 1002:6778, 1002:6779, 1002:68B8, 1002:68D9, 1002:675D, 1002:9804, 1002:9901, 1002:9874, 1002:9854, 1002:9850, 1002:6610, 1002:6611, 1002:682C, 1002:6808, 1002:6780, 1002:7146, 1002:7149, 1002:1638, 1002:5B62, and the Rage II, Rage Pro and VT3/VT4 aliases'
        # Installed files that ride a third disk, which the floppy INF names
        # as a second source disk: disk 1 went 408 bytes over with the
        # Rage 128's indexed primitives (Michael, 2026-10-24: "third disk is
        # fine"). The update checker, which nothing needs to boot or draw.
        # GLIDE3X.DLL joined it when hardware T&L step 4 put disk 1 3,929
        # bytes over (2026-10-27): no Glide 3 title needs it to start. The
        # trace tool joined it the same day, when the Evergreen CP engine
        # and its microcode put disk 1 3,919 bytes over (Michael,
        # 2026-10-27: "v9xtrace on third disk is okay").
        # GLIDE2X.DLL joined it when the Carrizo graphics microcode in the
        # shared HAL put disk 1 about 35 KB over (Michael, 2026-10-28: "third
        # disks for all"): no Glide title needs it to start, and ATI3DCIF.DLL,
        # this family's own 3D API, was too small to make the room.
        ThirdDisk = @('V9XUPD.EXE', 'GLIDE3X.DLL', 'V9XTRACE.EXE',
                      'GLIDE2X.DLL')
    }

    Vm = @{
        Emulator = '86box'
        Controller = 'mach64vt2'
        Bios = ''
        Profile = 'Win98SE-Mach64VT2'
        Port = 9873
        ReferenceProfile = ''
        ReferencePort = 0
        Modes = @('640x480x8', '800x600x8', '1024x768x8',
                  '640x480x16', '800x600x16', '1024x768x16')
        # One entry per chip. 86Box emulates no Rage of any kind - its mach64
        # ROMs stop at the VT2 - so that chip is real hardware only and carries
        # a per-target Emulator of 'none'. The mode matrix will refuse it with
        # an explicit real-hardware error rather than testing the wrong guest.
        #
        # Note this means a green run-checks is NOT a green ati family: half of
        # it has no automated coverage at all.
        Targets = @(
            @{
                ChipId = 'mach64-vt2'
                Profile = 'Win98SE-Mach64VT2'
                Port = 9873
                Controller = 'mach64vt2'
            }
            @{
                ChipId = 'rage-mobility-m'
                Emulator = 'none'
            }
            @{
                ChipId = 'rage-iic'
                Emulator = 'none'
            }
            @{
                ChipId = 'rage128'
                Emulator = 'none'
            }
            @{
                ChipId = 'cedar'
                Emulator = 'none'
            }
            @{
                ChipId = 'caicos'
                Emulator = 'none'
            }
            @{
                ChipId = 'juniper'
                Emulator = 'none'
            }
            @{
                ChipId = 'redwood'
                Emulator = 'none'
            }
            @{
                ChipId = 'turks'
                Emulator = 'none'
            }
            @{
                ChipId = 'palm'
                Emulator = 'none'
            }
            @{
                ChipId = 'trinity'
                Emulator = 'none'
            }
            @{
                ChipId = 'carrizo'
                Emulator = 'none'
            }
            @{
                ChipId = 'mullins'
                Emulator = 'none'
            }
            @{
                ChipId = 'oland'
                Emulator = 'none'
            }
            @{
                ChipId = 'rs690'
                Emulator = 'none'
            }
            @{
                ChipId = 'rv630'
                Emulator = 'none'
            }
            @{
                ChipId = 'rv610'
                Emulator = 'none'
            }
            @{
                ChipId = 'rs880'
                Emulator = 'none'
            }
            @{
                ChipId = 'rv730'
                Emulator = 'none'
            }
            @{
                ChipId = 'm92'
                Emulator = 'none'
            }
            @{
                ChipId = 'rv280'
                Emulator = 'none'
            }
            @{
                ChipId = 'rv515'
                Emulator = 'none'
            }
            @{
                ChipId = 'cezanne'
                Emulator = 'none'
            }
            @{
                ChipId = 'rv380'
                Emulator = 'none'
            }
        )
    }
}

