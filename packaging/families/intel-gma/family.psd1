@{
    SchemaVersion = 1
    Id = 'intel-gma'
    DisplayName = 'Intel GMA and HD Graphics'
    Description = 'Intel GMA 950 on 945GSE, GMA 900 on 915GM, GMA 3100 on G33/G31 and GMA 3150 on Pineview: VBE display; hardware Direct3D, ring page flips, DirectDraw blits and GDI screen copies on the Gen3 engine, and a hardware cursor. GMA X3100 on GM965: VBE display; DirectDraw blits on the ring. HD Graphics on Ironlake: VBE display; DirectDraw blits on the ring, page flips on plane A, Direct3D on the Gen4 engine. HD Graphics 4600 (Haswell): VBE display; hardware Direct3D and OpenGL on the render engine, page flips on plane A, DirectDraw blits on the BCS ring. HD Graphics 4000 (Ivy Bridge): VBE display; hardware Direct3D on the render engine, page flips on plane A, DirectDraw blits on the BCS ring.'

    Chips = @(
        @{
            Id = 'gma950-945gse'
            Name = 'Intel GMA 950 (945GSE)'
            VendorId = '8086'
            DeviceId = '27AE'
            DeviceDesc = 'Velocity9x Intel GMA 950 (945GSE)'
            Adapter = 'Intel GMA 950 (945GSE)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            # DirectDraw fill and copy on the Gen3 blitter, flips through the
            # ring (eng_i9xx.c, 2026-09-25). Was 'none' until 2026-10-04.
            Acceleration = 'directdraw-fill-blt'
            # The settings page's notion of "this card has an engine", which
            # is a different question from whether this boot may run it. It
            # said 'not-advertised' for the first hours of the capability
            # existing, four lines above EngineCaps claiming D3D, and the
            # page believed it: no Hardware entry on the one card the engine
            # was written for. check-tree now refuses the disagreement.
            Direct3D = 'hardware-gen3'
            # Claimed from 2026-09-16, under the sustained-3D amendment to
            # the errata gate. The descriptor the driver actually publishes
            # comes from the chip's fill_engine_descriptor, which claims it
            # only when both apertures AND the ring came up; this is the
            # manifest agreeing with that rather than a second authority.
            EngineType = 'INTEL_GEN3'
            # D3D alone. Engine-only ownership leaves the display to the
            # VBIOS, so no 2D capability is claimed - nothing here has
            # driven a blit outside the armed diagnostic.
            EngineCaps = @('D3D')
            VideoMemoryBytes = 4194304
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_gma950_device')

            # The other 945s: the laptop 945GM/GMS and 940GML/943GML, and the
            # desktop 945G/GZ/GC. i915 and Mesa treat all three ids alike.
            # From the Linux tables, no survey, not run anywhere:
            # docs\decisions\2026-12-15-eleven-sibling-ids-claimed-unrun.md.
            Aliases = @(
                @{ DeviceId = '27A2'
                   Name = 'Intel GMA 950 (945GM)'
                   DeviceDesc = 'Velocity9x Intel GMA 950 (945GM)' }
                @{ DeviceId = '2772'
                   Name = 'Intel GMA 950 (945G)'
                   DeviceDesc = 'Velocity9x Intel GMA 950 (945G)' }
            )
        }
        @{
            # The 915GM's GMA 900, from 0.13.0. Claimed on a DOS survey of a
            # Lenovo 3000 C100 sent with GitHub issue 3; no 915 has run this
            # driver. The descriptor is the 945's plus the stacked mip layout
            # bit: docs\decisions\2026-10-08-intel-915gm-gma900-support.md.
            Id = 'gma900-915gm'
            Name = 'Intel GMA 900 (915GM)'
            VendorId = '8086'
            DeviceId = '2592'
            DeviceDesc = 'Velocity9x Intel GMA 900 (915GM)'
            Adapter = 'Intel GMA 900 (915GM)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen3'
            EngineType = 'INTEL_GEN3'
            EngineCaps = @('D3D')
            VideoMemoryBytes = 4194304
            # The family's table, which the driver's own must equal. The
            # 1024x576 rows are the netbook's OEM modes and this BIOS does not
            # describe them; the runtime VBE scan hides them and offers the
            # BIOS's 1024x768 instead.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_gma900_device')

            # The desktop GMA 900 (915G, 915GV, 910GL): the 915GM's BAR
            # layout, stolen size and VBE size on the DOS survey sent with
            # GitHub issue 56. Not run anywhere:
            # docs\decisions\2026-12-15-915gv-gma900-2582-alias.md.
            Aliases = @(
                @{ DeviceId = '2582'
                   Name = 'Intel GMA 900 (915G/915GV)'
                   DeviceDesc = 'Velocity9x Intel GMA 900 (915G/915GV)' }
            )
        }
        @{
            # Pineview's GMA 3150 (Atom N4xx/N5xx). The 945's descriptor and
            # mip layout, plus I9XX_NO_FW_BLC: its watermarks are DSPFW1/3,
            # never FW_BLC. Tier-0 measured on TOMMO33, the engine not run:
            # docs\decisions\2026-10-20-pineview-tommo33-tier0.md.
            Id = 'gma3150-pineview'
            Name = 'Intel GMA 3150 (Pineview)'
            VendorId = '8086'
            DeviceId = 'A011'
            DeviceDesc = 'Velocity9x Intel GMA 3150 (Pineview)'
            Adapter = 'Intel GMA 3150 (Pineview)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen3'
            EngineType = 'INTEL_GEN3'
            EngineCaps = @('D3D')
            VideoMemoryBytes = 4194304
            # The family's table, which the driver's own must equal. TOMMO33's
            # BIOS describes 0160-0162 as 1024x600, not the netbook's 1024x576.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_gma3150_device')
        }
        @{
            # The G33/G31's GMA 3100 (Gen3), unmeasured: the 945's
            # descriptor unchanged. From one DOS survey (a G31 + ICH7 board);
            # nothing has run on one:
            # docs\decisions\2026-10-26-g33-gma3100-from-a-survey.md.
            Id = 'gma3100-g33'
            Name = 'Intel GMA 3100 (G33/G31)'
            VendorId = '8086'
            DeviceId = '29C2'
            DeviceDesc = 'Velocity9x Intel GMA 3100 (G33/G31)'
            Adapter = 'Intel GMA 3100 (G33/G31)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen3'
            EngineType = 'INTEL_GEN3'
            EngineCaps = @('D3D')
            VideoMemoryBytes = 4194304
            # The family's table, which the driver's own must equal. The
            # surveyed BIOS lists 0160-0168 undescribed; the runtime scan
            # publishes the modes it finds.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_g33_gma3100_device')
        }
        @{
            # The GM965's GMA X3100 (Gen4), from 0.23.0: the 945's ring and
            # blits with the GTT found in BAR0, Direct3D on the Gen4 engine
            # (d3d_g4.c; Gen4 has no Gen3 3D command set), and register flips
            # through DSPSURF and DSPLINOFF. TOMMOHP:
            # docs\decisions\2026-10-21-gm965-direct3d.md.
            Id = 'gma-x3100-gm965'
            Name = 'Intel GMA X3100 (GM965)'
            VendorId = '8086'
            DeviceId = '2A02'
            DeviceDesc = 'Velocity9x Intel GMA X3100 (GM965)'
            Adapter = 'Intel GMA X3100 (GM965)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen4'
            EngineType = 'INTEL_GEN3'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            VideoMemoryBytes = 4194304
            # The family's table, which the driver's own must equal. TOMMOHP's
            # BIOS describes 0160-0165 as 1024x768; the runtime scan publishes
            # the modes it finds.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_gm965_device')
        }
        @{
            # The G45's GMA X4500 (G4x), unmeasured: the GM965's path with
            # the GTT at BAR0 + 2 MiB and G4x's two 3D encodings. From the
            # issue 3 DOS surveys; nothing has run on one:
            # docs\decisions\2026-10-23-g4x-gma4500-from-surveys.md.
            Id = 'gma-x4500-g45'
            Name = 'Intel GMA X4500 (G45)'
            VendorId = '8086'
            DeviceId = '2E22'
            DeviceDesc = 'Velocity9x Intel GMA X4500 (G45)'
            Adapter = 'Intel GMA X4500 (G45)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen4'
            EngineType = 'INTEL_GEN3'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            VideoMemoryBytes = 4194304
            # The family's table, which the driver's own must equal. The
            # surveyed BIOS describes neither 1024x576 row; the runtime scan
            # publishes the modes it finds.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_g45_x4500_device')

            # The G41's GMA X4500: the same G4x GT and BAR form, from one
            # DOS survey (GitHub issue 34); nothing has run on one:
            # docs\decisions\2026-11-28-g41-gma-x4500-from-a-survey.md.
            Aliases = @(
                @{ DeviceId = '2E32'
                   Name = 'Intel GMA X4500 (G41)'
                   DeviceDesc = 'Velocity9x Intel GMA X4500 (G41)' }
            )
        }
        @{
            # The Q45's GMA 4500 (G4x), unmeasured, as the G45 above.
            Id = 'gma-4500-q45'
            Name = 'Intel GMA 4500 (Q45)'
            VendorId = '8086'
            DeviceId = '2E12'
            DeviceDesc = 'Velocity9x Intel GMA 4500 (Q45)'
            Adapter = 'Intel GMA 4500 (Q45)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen4'
            EngineType = 'INTEL_GEN3'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            VideoMemoryBytes = 4194304
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_q45_gma4500_device')
        }
        @{
            # The GM45's GMA 4500MHD (G4x mobile; the GS45 and GL40 share
            # the id), unmeasured, as the G45 above. From an HP t5740's DOS
            # survey (GitHub issue 22); nothing has run on one:
            # docs\decisions\2026-11-04-gm45-gl40-from-a-survey.md.
            Id = 'gma-4500mhd-gm45'
            Name = 'Intel GMA 4500MHD (GM45)'
            VendorId = '8086'
            DeviceId = '2A42'
            DeviceDesc = 'Velocity9x Intel GMA 4500MHD (GM45)'
            Adapter = 'Intel GMA 4500MHD (GM45)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen4'
            EngineType = 'INTEL_GEN3'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            VideoMemoryBytes = 4194304
            # The family's table, which the driver's own must equal. The
            # surveyed BIOS describes 0160-0162 as 1280x800, as TOMMOHP's
            # mobile BIOS has its own panel mode there; the runtime scan
            # publishes the modes it finds.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_gm45_gma4500mhd_device')
        }
        @{
            # Ironlake desktop HD Graphics (Gen5): the 945's ring and blits,
            # with the GTT at BAR0 + 2 MiB, and register flips through DSPSURF
            # and DSPLINOFF with the Gen3 display registers it lacks skipped
            # (I9XX_GEN5); Direct3D on the Gen4 engine with its Gen5
            # encodings. No ring flips.
            # Measured read-only on W9QI2F4F:
            # docs\decisions\2026-10-22-ironlake-gen5-read-only-mmio.md.
            Id = 'hd-ironlake'
            Name = 'Intel HD Graphics (Ironlake)'
            VendorId = '8086'
            DeviceId = '0042'
            DeviceDesc = 'Velocity9x Intel HD Graphics (Ironlake)'
            Adapter = 'Intel HD Graphics (Ironlake)'
            ClockDetector = 'intel-gen3-mmio-fingerprint-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen5'
            EngineType = 'INTEL_GEN3'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            VideoMemoryBytes = 4194304
            # The family's table, which the driver's own must equal. This
            # BIOS describes neither 1024x576 row; the runtime scan publishes
            # the modes it finds.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('gma950_hw16')
            MapSymbols = @('v9x_ilk_hd_device')

            # Ironlake mobile (Arrandale): the same GT, BARs and GGC behind
            # an LVDS panel, from one DOS survey (GitHub issue 28); nothing
            # has run on one:
            # docs\decisions\2026-11-19-ironlake-mobile-0046-from-a-survey.md.
            Aliases = @(
                @{ DeviceId = '0046'
                   Name = 'Intel HD Graphics (Ironlake mobile)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics (Ironlake mobile)' }
            )
        }
        @{
            # Haswell GT2 desktop, from 0.19.0. Gen7.5 shares no Gen3 path:
            # its own hw16 device (hsw_hw16.c), its own mini-VDD verbs
            # (HSW_ENGINE_OPEN/CLOSE) and engine type, and every family-wide
            # Gen3 hook asks v9x_intel_is_gen7 first. DirectDraw fills and
            # copies on the BCS ring, measured as B1 on the i5-4570:
            # docs\decisions\2026-10-17-haswell-phase-b1-bcs-ring.md.
            Id = 'hd4600-hsw'
            Name = 'Intel HD Graphics 4600 (Haswell)'
            VendorId = '8086'
            DeviceId = '0412'
            DeviceDesc = 'Velocity9x Intel HD Graphics 4600 (Haswell)'
            Adapter = 'Intel HD Graphics 4600 (Haswell)'
            ClockDetector = 'none'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen75'
            EngineType = 'INTEL_GEN75'
            # FLIP: plane A's base (Phase F3, measured by V9XHSWMM /flip).
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            VideoMemoryBytes = 4194304
            # The family's table; this VBIOS describes neither 1024x576 row
            # and the runtime scan publishes its own modes instead.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('hsw_hw16')
            MapSymbols = @('v9x_hsw_hd4600_device')

            # Haswell GT2 desktop as HD Graphics 4400: the 0412's silicon
            # family and the same BAR layout, GGC encoding and VBE layout
            # on its DOS survey. Not run anywhere:
            # docs\decisions\2026-10-23-haswell-hd4400-041e-alias.md.
            # And Haswell GT2 mobile, the HD 4600 in a laptop: a VOGONS user
            # ran 1.6.0 on a Dell Precision M4800 with only this id added;
            # not run here: docs\decisions\2026-12-13-haswell-mobile-0416-
            # alias.md.
            # And Haswell GT1 in the low-power parts, from one DOS survey
            # (GitHub issue 80), with its own vertex thread limit; not run:
            # docs\decisions\2026-12-23-haswell-ult-gt1-0a0e.md.
            Aliases = @(
                @{ DeviceId = '041E'
                   Name = 'Intel HD Graphics 4400 (Haswell)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics 4400 (Haswell)' }
                @{ DeviceId = '0416'
                   Name = 'Intel HD Graphics 4600 (Haswell mobile)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics 4600 (Haswell mobile)' }
                @{ DeviceId = '0A0E'
                   Name = 'Intel HD Graphics (Haswell ULT GT1)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics (Haswell ULT GT1)' }
            )
        }
        @{
            # Ivy Bridge GT2 desktop on the Haswell path: its BCS ring and
            # blits (the same BAR layout, GTT and ring registers), with Ivy
            # Bridge's MT forcewake (acknowledge 130040h, i915's
            # reset-then-wait); flips through plane A with the rest of the
            # offset in PRI_LINOFF; Direct3D on the same builders with
            # Gen7's SURFACE_STATE DW7, 3DSTATE_PS DW4 and IVB-only
            # PIPE_CONTROLs. CAP_GEN7_IVB tells the HAL. Measured on
            # W9QI4E14: docs\plans\intel-ivybridge-gen7.md.
            Id = 'hd4000-ivb'
            Name = 'Intel HD Graphics 4000 (Ivy Bridge)'
            VendorId = '8086'
            DeviceId = '0162'
            DeviceDesc = 'Velocity9x Intel HD Graphics 4000 (Ivy Bridge)'
            Adapter = 'Intel HD Graphics 4000 (Ivy Bridge)'
            ClockDetector = 'none'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen7'
            EngineType = 'INTEL_GEN75'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            VideoMemoryBytes = 4194304
            # The family's table; this VBIOS describes neither 1024x576 row
            # and the runtime scan publishes its own modes instead.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('hsw_hw16')
            MapSymbols = @('v9x_ivb_hd4000_device')

            # Ivy Bridge GT2 mobile: the same GT and open, behind an LVDS
            # panel. Tier 0 passed at 1366x768 on W9QI75E0; this path has
            # not run there yet: docs\plans\intel-ivybridge-mobile-0166.md.
            Aliases = @(
                @{ DeviceId = '0166'
                   Name = 'Intel HD Graphics 4000 (Ivy Bridge mobile)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics 4000 (Ivy Bridge mobile)' }
                # Ivy Bridge GT1 desktop: the same open and forcewake, its
                # 3D threads capped to GT1's by the PCI id. From one DOS
                # survey (GitHub issue 29); not run:
                # docs\decisions\2026-11-20-ivybridge-gt1-hd2500.md.
                @{ DeviceId = '0152'
                   Name = 'Intel HD Graphics 2500 (Ivy Bridge)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics 2500 (Ivy Bridge)' }
                # The same GT1 behind a laptop's panel. From one DOS survey
                # (report V9X-9AZES8); not run:
                # docs\decisions\2026-12-31-ivybridge-gt1-mobile-0156.md.
                @{ DeviceId = '0156'
                   Name = 'Intel HD Graphics (Ivy Bridge GT1 mobile)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics (Ivy Bridge GT1 mobile)' }
            )
        }
        @{
            # Sandy Bridge GT2 desktop on the Haswell path for 2D: its BCS
            # ring and blits, with Gen6's forcewake (i915's FORCEWAKE and
            # FORCEWAKE_ACK, chip 2 of HSW_ENGINE_OPEN), and flips through
            # plane A and DSPLINOFF as on Ivy Bridge. Direct3D through the
            # Gen6 builders (CAP_GEN6_SNB), in progress on M-NZHWBR:
            # docs\plans\intel-sandybridge-direct3d.md.
            Id = 'hd3000-snb'
            Name = 'Intel HD Graphics 3000 (Sandy Bridge)'
            VendorId = '8086'
            DeviceId = '0112'
            DeviceDesc = 'Velocity9x Intel HD Graphics 3000 (Sandy Bridge)'
            Adapter = 'Intel HD Graphics 3000 (Sandy Bridge)'
            ClockDetector = 'none'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-blt'
            Direct3D = 'hardware-gen6'
            EngineType = 'INTEL_GEN75'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            VideoMemoryBytes = 4194304
            # The family's table; this VBIOS describes neither 1024x576 row
            # and the runtime scan publishes its own modes instead.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0160' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 576; RefreshRate = 60; VbeMode = '0161' }
            )
            Audit = @{ Required = @(); Forbidden = @() }
            Objects = @('hsw_hw16')
            MapSymbols = @('v9x_snb_hd3000_device')

            # The other Sandy Bridge GT2 desktop id, which i915 lists with
            # 0112 (INTEL_SNB_D_GT2_IDS) and Mesa gives the same GT2
            # limits. Not surveyed and not run:
            # docs\decisions\2026-11-20-bus-siblings-claimed-unrun.md.
            Aliases = @(
                @{ DeviceId = '0122'
                   Name = 'Intel HD Graphics 3000 (Sandy Bridge 0122)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics 3000 (Sandy Bridge 0122)' }
                # Mobile GT2, behind an LVDS panel (GitHub issue 96). Not run:
                # docs\decisions\2026-12-29-hd3000-mobile-0126-claimed-unrun.md.
                @{ DeviceId = '0126'
                   Name = 'Intel HD Graphics 3000 (Sandy Bridge mobile)'
                   DeviceDesc = 'Velocity9x Intel HD Graphics 3000 (Sandy Bridge mobile)' }
            )
        }
    )

    Backend = @{
        Getter = 'v9x_intel_gma_backend'
        Header = 'velocity9x/intel_gma.h'
        Sources = @('src\chipsets\intel\intel_backend.c')
    }

    Build = @{
        Sources = @(
            @{ Name = 'build'; Path = 'src\common\build.c' }
            @{ Name = 'log'; Path = 'src\common\log.c' }
            @{ Name = 'mode'; Path = 'src\common\mode.c' }
            # In LEAFCODE with vsync.c below, as in the ati family, since the
            # HD 3000's 0122 row took _TEXT a byte past its budget; nothing
            # in this image calls it.
            @{ Name = 'resources'; Path = 'src\common\resources.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE since the one-display guard in ddi.c took _TEXT
            # 435 bytes past its budget (leaf16.h).
            @{ Name = 'vbe_parse'; Path = 'src\common\vbe_parse.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE since the Display= report (modes16.c, ddi.c) took
            # _TEXT past its budget (velocity9x\leaf16.h), as on ati.
            @{ Name = 'vbe_modes'; Path = 'src\common\vbe_modes.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE, as in the ati and nvidia families, since the
            # Haswell GDI path (GitHub PR 54) took _TEXT 689 bytes past its
            # budget (2026-12-15). Its entry is V9X_LEAF_FAR (edid.h).
            @{ Name = 'edid'; Path = 'src\common\edid.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE, as in the ati family, since the Gen3-5 PAT fallback
            # (gma950_hw16.c) took _TEXT 679 bytes past its budget.
            @{ Name = 'mtrr'; Path = 'src\common\mtrr.c'; CodeSegment = 'LEAFCODE' }
            # The panel-mode slot plan and the module that runs it at Enable
            # (velocity9x\vbios_panel.h); LEAFCODE, as I9XXCODE is full.
            @{ Name = 'vbios_panel'; Path = 'src\common\vbios_panel.c'; CodeSegment = 'LEAFCODE' }
            # Built-in panel controls (docs\plans\panel-controls.md): the
            # chip-neutral profile and display glue, then the Haswell backend
            # and its register window. LEAFCODE; the _TEXT callers' calls
            # are far (panel16.h, velocity9x\intel_hsw_mmio16.h).
            @{ Name = 'panel_profile'; Path = 'src\common\panel_profile.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'panel16'; Path = 'src\display16\panel16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'gm45_panel'; Path = 'src\chipsets\intel\gm45_panel.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'hsw_panel'; Path = 'src\chipsets\intel\hsw\hsw_panel.c'; CodeSegment = 'LEAFCODE' }
            # The gamma ramp's palette, through the same accessors.
            @{ Name = 'hsw_gamma'; Path = 'src\chipsets\intel\hsw\hsw_gamma.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'intel_hsw_mmio16'; Path = 'src\display16\intel_hsw_mmio16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'intel_panel16'; Path = 'src\display16\intel_panel16.c'; CodeSegment = 'LEAFCODE' }
            # The after_mode_set hook: Haswell's scanout back to the desktop
            # origin after DOS (GitHub PR 55). LEAFCODE, as the panel's.
            @{ Name = 'intel_scanout16'; Path = 'src\display16\intel_scanout16.c'; CodeSegment = 'LEAFCODE' }
            # The Gen3 texture pool's policy and the module that applies it at
            # Enable (docs\plans\intel-gen3-system-memory-textures.md); they
            # call each other near, so they share LEAFCODE.
            @{ Name = 'i9xx_pool'; Path = 'src\common\i9xx_pool.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'intel_pool16'; Path = 'src\display16\intel_pool16.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE, as in the ati and nvidia families, since the GMA
            # 900's desktop row left _TEXT 5 bytes short of its budget and
            # the 945G and 945GM rows had no room (2026-12-15).
            @{ Name = 'pat'; Path = 'src\common\pat.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE, as in the ati family, since PR 32's Gen3 GDI copies
            # and cursor, merged onto 1.0's main, took _TEXT 21 bytes past
            # its budget (2026-11-28).
            @{ Name = 'd3dmode'; Path = 'src\common\d3dmode.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'vsync'; Path = 'src\common\vsync.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'i9xx_mmio'; Path = 'src\chipsets\intel\i9xx_mmio.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_gtt'; Path = 'src\chipsets\intel\i9xx_gtt.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_ring'; Path = 'src\chipsets\intel\i9xx_ring.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_arm'; Path = 'src\chipsets\intel\i9xx_arm.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_float'; Path = 'src\chipsets\intel\i9xx_float.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_3d'; Path = 'src\chipsets\intel\i9xx_3d.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_fragprog'; Path = 'src\chipsets\intel\i9xx_fragprog.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_vertex'; Path = 'src\chipsets\intel\i9xx_vertex.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_3d_stream'; Path = 'src\chipsets\intel\i9xx_3d_stream.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_scene'; Path = 'src\chipsets\intel\i9xx_scene.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_texture'; Path = 'src\chipsets\intel\i9xx_texture.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_3d_decode'; Path = 'src\chipsets\intel\i9xx_3d_decode.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'i9xx_chain'; Path = 'src\chipsets\intel\i9xx_chain.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'modes16'; Path = 'src\display16\modes16.c' }
            # The debug output switch (velocity9x\debug_switch.h).
            @{ Name = 'debug16'; Path = 'src\display16\debug16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'intel_diag16'; Path = 'src\display16\intel_diag16.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'intel_gtt16'; Path = 'src\display16\intel_gtt16.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'intel_event16'; Path = 'src\display16\intel_event16.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'intel_ring16'; Path = 'src\display16\intel_ring16.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'intel_exec16'; Path = 'src\display16\intel_exec16.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'intel_boot16'; Path = 'src\display16\intel_boot16.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'intel_3d16'; Path = 'src\display16\intel_3d16.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'intel_str16'; Path = 'src\display16\intel_str16.c'; CodeSegment = 'I9XXCODE' }
            @{ Name = 'gma950_hw16'; Path = 'src\chipsets\intel\gma950\gma950_hw16.c' }
            @{ Name = 'hsw_hw16'; Path = 'src\chipsets\intel\hsw\hsw_hw16.c' }
            # Its own segment, out of _TEXT's budget; its seven calls are far
            # (velocity9x\intel_hsw.h).
            @{ Name = 'hsw_config'; Path = 'src\chipsets\intel\hsw_config.c'; CodeSegment = 'HSWCODE' }
            @{ Name = 'intel_hw16'; Path = 'src\chipsets\intel\intel_hw16.c' }
            @{ Name = 'intel_bridge16'; Path = 'src\display16\intel_bridge16.c' }
            @{ Name = 'vbe16'; Path = 'src\display16\hw\vbe16.c' }
            @{ Name = 'enable16'; Path = 'src\display16\enable16.c' }
            @{ Name = 'display_component'; Path = 'src\display16\display_component.c' }
            @{ Name = 'loader'; Path = 'src\display16\loader.c' }
            # The palette load, in LEAFCODE as on ati, nvidia and vbe: the
            # Haswell engine arena took _TEXT 11 bytes past its budget
            # (2026-12-22).
            @{ Name = 'palette16'; Path = 'src\display16\palette16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'ddi'; Path = 'src\display16\ddi.c' }
            @{ Name = 'sswitch16'; Path = 'src\display16\sswitch16.c'; CodeSegment = 'SSWCODE' }
            @{ Name = 'dd16'; Path = 'src\display16\dd16.c' }
            @{ Name = 'gdi_accel'; Path = 'src\display16\gdi_accel.c' }
            # GDI screen-to-screen copies on the Gen3 blitter
            # (docs\plans\gen3-gdi-blitter.md): the band plan and stream, the
            # 2D packets and decoder the HAL's blits use, the breadcrumb
            # builder, and gdi_accel.c's arm that submits them. LEAFCODE, as
            # _TEXT and I9XXCODE are full; they call each other near and
            # multiply 16-bit only (leaf16.h).
            @{ Name = 'i9xx_blt'; Path = 'src\chipsets\intel\i9xx_blt.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'i9xx_flip'; Path = 'src\chipsets\intel\i9xx_flip.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'i9xx_gdi'; Path = 'src\chipsets\intel\i9xx_gdi.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'gdi_gen3'; Path = 'src\display16\gdi_gen3.c'; CodeSegment = 'LEAFCODE' }
            # Haswell GDI (GitHub PR 54): the shared blitter packets and the
            # module that submits them on the HAL's BCS ring. LEAFCODE.
            @{ Name = 'hsw_blt_pack'; Path = 'src\chipsets\intel\hsw_blt_pack.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'gdi_hsw'; Path = 'src\display16\gdi_hsw.c'; CodeSegment = 'LEAFCODE' }
            # The Gen3 hardware cursor (docs\plans\gen3-hardware-cursor.md):
            # its policy and the module that applies it, LEAFCODE likewise.
            @{ Name = 'i9xx_cursor'; Path = 'src\chipsets\intel\i9xx_cursor.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'cursor16'; Path = 'src\display16\cursor16.c'; CodeSegment = 'LEAFCODE' }
        )
        Defines = @('V9X_INTEL_GMA_FAMILY', 'V9X_I9XX_FIRST_WRITE_EXECUTOR',
                    # The panel_controls hook (hw16.h) and its callers.
                    'V9X_HW16_PANEL_CONTROLS',
                    # The after_mode_set hook (hw16.h): intel_scanout16.c.
                    'V9X_HW16_AFTER_MODE_SET',
                    # load_gamma reaches its registers itself (ddi.c).
                    'V9X_GAMMA_OWN_WINDOW',
                    # The SetCursor/MoveCursor entries are cursor16.c's.
                    'V9X_HW_CURSOR',
                    # Phase 5's sequencer and its submit path. Both are now
                    # family-derived, exactly as Phase 4's executor is,
                    # because the 2026-09-15 errata-gate decision covers a
                    # Phase 5 draw. Nothing here arms anything: a run still
                    # needs IntelArmPhase=5, the combined CRC and the
                    # one-shot token transfer.
                    'V9X_I9XX_PHASE5_EXECUTOR',
                    'V9X_I9XX_PHASE5_SUBMIT')
        # V9X_PAT_ROUTE: runtime.asm's PAT verbs (hsw_hw16.c). V9X_HW_CURSOR:
        # the cursor thunks (dib_thunks.asm, runtime.asm).
        RuntimeDefines = @('V9X_INTEL_GMA_FAMILY', 'V9X_PAT_ROUTE',
                           'V9X_HW_CURSOR')
        SkeletonOutput = 'build\win16-ddi-intel-gma'
        PackageOutput = 'build\win98se-intel-gma'
        VmStageDirectory = 'build\vm-probe\INTELGMA'
    }

    Audit = @{
        RequiredInstructions = @()
        ForbiddenInstructions = @()
        RequiredMapSymbols = @()
        DispatchSymbol = 'v9x_hw16'
        BackendSymbols = @('v9x_gma950_device')
    }

    Inf = @{
        Provider = 'Velocity9x Project'
        Manufacturer = 'Velocity9x'
        DiskName = 'Velocity9x Intel GMA driver-stage disk'
        ModelsSection = 'Velocity9x.Models'
        DefaultMode = '8,640,480'
        ForcedModes = @('8,640,480', '8,1024,576',
                        '16,640,480', '16,1024,576')
    }

    Package = @{
        ModesSummary = '640x480 and native 1024x576 at 8/16 bpp and 60 Hz'
        HalDescription = 'V9XHAL.DLL (vidmem + flips, engine blits, Gen3 and Haswell Direct3D)'
        # The package's Status line (MANIFEST.TXT, the release README's
        # Tested column): what the latest release check measured, and its
        # record. Changed only together with a new record.
        TestedStatus = 'Supported: GMA 950, HD 4600, HD 3000 0112, GMA X3100 and GMA 4500MHD, release probes passing (2026-11-21 to 23, 0.61.0 tree); GMA 900 too (2026-11-26, a second 915GM); GMA 3150 (2026-10-20) and HD 4000 mobile (2026-11-05) on their last run, not run for 1.0; Ironlake 0042 and HD 4000 0162 on their last run, the cards gone; G45, Q45, HD 2500 and Ironlake mobile 0046 from field reports. Recognised, not run: GMA 950 27A2 (945GM) and 2772 (945G), GMA 900 desktop 2582, GMA 3100, HD 3000 0122, G41 2E32'
        CheckRecord = @(
            'docs/decisions/2026-11-21-1.0-baseline-checks.md'
            'docs/decisions/2026-11-23-1.0-b1-b3-b12-checks.md'
            'docs/decisions/2026-11-26-gma900-m8z30st-release-probes.md'
        )
    }

    Floppy = @{
        # The four established packages already fill the 1.44 MB aggregate
        # transfer image. Intel is built and staged as its own physical-only
        # package; adding it here would make every run-checks fail on capacity.
        Include = $false
        Folder = 'INTELGMA'
        Order = 4
        HardwareIdHint = 'PCI 8086:27AE, 8086:27A2, 8086:2772, 8086:2592, 8086:2582, 8086:A011, 8086:29C2, 8086:2A02, 8086:2E22, 8086:2E32, 8086:2E12, 8086:2A42, 8086:0042, 8086:0046, 8086:0412, 8086:041E, 8086:0416, 8086:0A0E, 8086:0162, 8086:0166, 8086:0152, 8086:0156, 8086:0112, 8086:0122 or 8086:0126 exactly'
    }

    Vm = @{
        Emulator = 'none'
        Controller = ''
        Bios = ''
        Profile = ''
        Port = 0
        ReferenceProfile = ''
        ReferencePort = 0
        Modes = @()
    }
}
