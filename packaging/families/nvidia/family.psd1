# Velocity9x family manifest: NVIDIA.
#
# The RIVA 128 and 128ZX: the VBE 4F02h mode set programs the card and 4F01h
# reports where the framebuffer landed. DirectDraw fill and copy run on the
# 2D engine (NV3) at 8 and 32 bpp, after Linux rivafb's bring-up, which the
# HAL repeats after every mode set; GDI fill and copy run on it too, with
# the same bring-up on the 16-bit side; everything else is drawn by the CPU
# (docs\plans\nvidia-riva128.md, Phases 4 and 6). Direct3D draws on the D3D
# object at 16 bpp, its only depth (docs\plans\nvidia-riva128-d3d.md).
#
# Physical-only: the local 86Box build has no NV3 model.
@{
    SchemaVersion = 1
    Id = 'nvidia'
    DisplayName = 'NVIDIA RIVA 128, GeForce 210, GeForce 9500 GT, GeForce FX 5200, GeForce GT 630 and GeForce RTX 3080'
    Description = 'NVIDIA RIVA 128 and 128ZX (PCI 12D2:0018): VBE mode set, the 2D engine for DirectDraw and GDI fill and copy at 8 and 32 bpp, Direct3D on the 3D engine at 16 bpp, CPU drawing otherwise. GeForce 210 (PCI 10DE:0A65, and the GeForce G210 at 10DE:0A60): VBE mode set, the 2D engine for DirectDraw and GDI fill and copy at 8, 16 and 32 bpp, Direct3D on the 3D engine at 16 and 32 bpp with Z16, CPU drawing otherwise. GeForce 9500 GT (PCI 10DE:0640): VBE mode set, the 2D engine for DirectDraw and GDI fill and copy, page flips, Direct3D on the 3D engine at 16 and 32 bpp with the Z kept at 24 bits, CPU drawing otherwise. GeForce FX 5200 (PCI 10DE:0322): VBE mode set, the 2D engine for DirectDraw and GDI fill and copy, CPU drawing otherwise. GeForce GT 630 (PCI 10DE:0F00): VBE mode set, page flips, CPU drawing, Direct3D included. GeForce RTX 3080 (PCI 10DE:2216): VBE mode set, 16 bpp modes converted to a 32 bpp screen, a copy engine for DirectDraw fill and copy at 8 and 32 bpp, page flips, CPU drawing otherwise.'

    Chips = @(
        @{
            Id = 'riva128'
            Name = 'NVIDIA RIVA 128'
            VendorId = '12D2'
            DeviceId = '0018'
            # No SubsystemId, deliberately: the measured card is an STB
            # board (10B4:222A), and the RIVA 128 shipped on many boards
            # with their own subsystems; the bare id binds any of them.
            DeviceDesc = 'Velocity9x NVIDIA RIVA 128'
            Adapter = 'NVIDIA RIVA 128'
            ClockDetector = 'nvidia-riva128-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # The 2D engine through BAR0's USER area, measured right on the
            # card at 8, 16 and 32 bpp (docs\decisions\2026-11-02-riva128-2d-engine-writes.md);
            # the HAL uses it at 8 and 32 only, because at 16 bpp it sets
            # bit 15 and this BIOS's 16 bpp modes are 5:6:5.
            Acceleration = 'directdraw-fill-copy'
            # The D3D object (class 17h) at 16 bpp, its only depth
            # (docs\plans\nvidia-riva128-d3d.md, step 5).
            Direct3D = 'hardware-nv3'
            EngineType = 'NV3'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'D3D')
            # The measured 128ZX reports 8 MiB through 4F00h, the chip's
            # maximum. Every advertised mode lays out in 4 MiB, so the
            # original RIVA 128's 4 MiB holds them too.
            VideoMemoryBytes = 8388608

            # Every VbeMode is in the measured BIOS's own mode list; see the
            # comment over v9x_nvidia_modes in nvidia_hw16.c.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('riva128_hw16')

            # No required instructions, for the reason the ati manifest gives:
            # at tier-0 this chip owns no register sequence, and identity is
            # carried by MapSymbols, Audit.DispatchSymbol and the INF's
            # hardware-id set.
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_riva128_device')
        }
        @{
            Id = 'gt218'
            Name = 'NVIDIA GeForce 210'
            VendorId = '10DE'
            DeviceId = '0A65'
            # No SubsystemId: the seen card is a Gainward board (10B0:1401)
            # and the GeForce 210 shipped on many boards.
            DeviceDesc = 'Velocity9x NVIDIA GeForce 210'
            Adapter = 'NVIDIA GeForce 210'
            ClockDetector = 'nvidia-gt218-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # The 2D engine, class 502D on one PFIFO channel, measured exact
            # on the card at 8, 16 and 32 bpp by the probe
            # (docs\decisions\2026-11-14-gt218-502d-engine-measurements.md).
            # The HAL engine ran on the card in step 4.4
            # (docs\decisions\2026-11-14-gt218-hal-engine-first-run.md).
            # GDI fill and copy share the HAL's channel
            # (docs\decisions\2026-11-14-gt218-gdi-engine-first-run.md).
            # Direct3D: the Tesla 3D engine on that channel, through tiled
            # shadow targets with Z16
            # (docs\decisions\2026-11-14-gt218-3d-d3d-builders.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-nv50'
            EngineType = 'NV50'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'D3D')
            # What the seen card's VBE reports through 4F00h (224 x 64 KiB),
            # not the card's memory
            # (docs\decisions\2026-11-11-m-bxmfa8-gt218-first-look.md).
            VideoMemoryBytes = 14680064

            # The family's rows; every mode number is in this BIOS's list
            # too, linear, 16 bpp 5:6:5 (boot 81 V9XBOOT.INI).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('gt218_hw16', 'gt218_reserve')

            # No register sequence at tier-0, as for the RIVA 128 row.
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_gt218_device')

            # The GT218's other desktop ids, named so by pci.ids; nothing
            # past the id lists keys on the PCI id, and the mini-VDD refuses
            # a chip whose PMC_BOOT_0 is not A8h. No survey, not run:
            # docs\decisions\2026-12-15-eleven-sibling-ids-claimed-unrun.md.
            Aliases = @(
                @{ DeviceId = '0A62'
                   Name = 'NVIDIA GeForce 205'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 205' }
                @{ DeviceId = '0A63'
                   Name = 'NVIDIA GeForce 310 (0A63)'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 310 (0A63)' }
                @{ DeviceId = '0A66'
                   Name = 'NVIDIA GeForce 310 (0A66)'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 310 (0A66)' }
                @{ DeviceId = '0A67'
                   Name = 'NVIDIA GeForce 315'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 315' }
                @{ DeviceId = '0A7B'
                   Name = 'NVIDIA GeForce 505'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 505' }
                @{ DeviceId = '10C3'
                   Name = 'NVIDIA GeForce 8400 GS Rev. 3'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 8400 GS Rev. 3' }
                @{ DeviceId = '10C5'
                   Name = 'NVIDIA GeForce 405'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 405' }
            )
        }
        @{
            Id = 'gt218-g210'
            Name = 'NVIDIA GeForce G210'
            VendorId = '10DE'
            DeviceId = '0A60'
            # The GeForce 210's GT218 under the id its OEM boards carry; the
            # 0A65 row's hooks with the id changed (gt218_hw16.c). Seen on
            # GitHub 44 (1.3.0), where the package stopped at
            # fail-hardware-present for want of this id; not run on it.
            DeviceDesc = 'Velocity9x NVIDIA GeForce G210'
            Adapter = 'NVIDIA GeForce G210'
            ClockDetector = 'nvidia-gt218-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-nv50'
            EngineType = 'NV50'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'D3D')
            # What GitHub 44's VBE reports through 4F00h (vbe V9XBOOT.INI,
            # mem=224), as on the 0A65 card.
            VideoMemoryBytes = 14680064

            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('gt218_hw16', 'gt218_reserve')

            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_gt218_g210_device')
        }
        @{
            Id = 'g96'
            Name = 'NVIDIA GeForce 9500 GT'
            VendorId = '10DE'
            DeviceId = '0640'
            # No SubsystemId: the seen card reports 0000:0000.
            DeviceDesc = 'Velocity9x NVIDIA GeForce 9500 GT'
            Adapter = 'NVIDIA GeForce 9500 GT'
            ClockDetector = 'nvidia-g96-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # The GT218's channel and 2D engine, on the G96's chipset
            # (docs\plans\nvidia-g96-geforce9500gt.md, Phase 3; probe in
            # docs\decisions\2026-11-28-g96-register-probe.md). Direct3D
            # on NV84_3D (8297h) with the Z as Z24S8, since that class has
            # no Z16 (docs\decisions\2026-11-28-g96-direct3d.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-nv50'
            EngineType = 'NV50'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What the seen card's VBE reports through 4F00h, as on the
            # GT218 (issue 30's vbe V9XBOOT.TXT).
            VideoMemoryBytes = 14680064

            # The family's rows; every mode number is in this BIOS's list
            # (issue 30's vbe V9XBOOT.TXT), 16 bpp 5:6:5.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('gt218_hw16', 'gt218_reserve')

            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_g96_device')
        }
        @{
            Id = 'g92'
            Name = 'NVIDIA GeForce 9800 GT'
            VendorId = '10DE'
            DeviceId = '0605'
            # Not surveyed, not run: the 9500 GT's row on a G92, whose
            # engine code reads the chipset and unit counts from the card
            # (docs\issues\2026-12-25-9800-gt-installed-as-9500-gt.md).
            DeviceDesc = 'Velocity9x NVIDIA GeForce 9800 GT'
            Adapter = 'NVIDIA GeForce 9800 GT'
            ClockDetector = 'nvidia-g92-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-nv50'
            EngineType = 'NV50'
            # FLIP from a GTS 250's BIOS (gt218_hw16.c).
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What the GTS 250's VBE reports through 4F00h, and the G96's.
            VideoMemoryBytes = 14680064

            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('gt218_hw16', 'gt218_reserve')

            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_g92_device')
            # pci.ids gives the first four ids this name; the GTS 250 is the
            # same chip, surveyed by its owner (GitHub issue 100).
            Aliases = @(
                @{ DeviceId = '0601'
                   Name = 'NVIDIA GeForce 9800 GT (0601)'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 9800 GT (0601)' }
                @{ DeviceId = '0614'
                   Name = 'NVIDIA GeForce 9800 GT (0614)'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 9800 GT (0614)' }
                @{ DeviceId = '0414'
                   Name = 'NVIDIA GeForce 9800 GT (0414)'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce 9800 GT (0414)' }
                @{ DeviceId = '0615'
                   Name = 'NVIDIA GeForce GTS 250'
                   DeviceDesc = 'Velocity9x NVIDIA GeForce GTS 250' }
            )
        }
        @{
            Id = 'gf108'
            Name = 'NVIDIA GeForce GT 630'
            VendorId = '10DE'
            DeviceId = '0F00'
            # No SubsystemId: the seen board's reads 0000:0000.
            DeviceDesc = 'Velocity9x NVIDIA GeForce GT 630'
            Adapter = 'NVIDIA GeForce GT 630'
            ClockDetector = 'nvidia-gf108-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # Fermi: DirectDraw's fills and copies on the graphics engine,
            # with nouveau's microcode (eng_gf108.c; NOTICES.TXT), and
            # Direct3D 8 beside them (d3d_gf108.c, docs\plans\
            # nvidia-gf108-gt630.md). Flips go through the GT218's VGA start
            # address (eng_nv50.c), and GDI draws in the screen shadow.
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-fermi-gr'
            EngineType = 'GF100'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What the seen card's VBE reports through 4F00h.
            VideoMemoryBytes = 14680064

            # The family's rows; every mode number is in this BIOS's list
            # (docs\probe\rtx3080-gt630-vbe-2026-12-27\gt630\V9XSURV.INI).
            # Its 32 bpp and 1280-wide modes come from the boot-time merge.
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('gf108_hw16', 'gf108_fb')

            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_gf108_device')
        }
        @{
            Id = 'nv34'
            Name = 'NVIDIA GeForce FX 5200'
            VendorId = '10DE'
            DeviceId = '0322'
            # No SubsystemId: the seen card is an XFX board (1682:203E), and
            # the FX 5200 shipped on many boards, AGP and PCI.
            DeviceDesc = 'Velocity9x NVIDIA GeForce FX 5200'
            Adapter = 'NVIDIA GeForce FX 5200'
            ClockDetector = 'nvidia-nv34-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # The NV04-style 2D engine for DirectDraw fill and copy
            # (eng_nv34.c, after the Phase 4 probe: docs\decisions\
            # 2026-12-06-nv34-2d-engine-writes.md) and GDI fill and copy
            # on the HAL's channel (gdi_accel.c), with no screen shadow and
            # no write-combining: with WC the machine froze (docs\
            # decisions\2026-12-06-nv34-no-shadow-freezes.md). Direct3D on
            # the Rankine 3D engine on the same channel (d3d_nv34.c, Phase 4
            # of docs\plans\nvidia-nv34-3d.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-nv34'
            EngineType = 'NV34'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # For the host matrix only, whose aperture is 64 MiB: the card
            # has 128 MiB (VBE 4F00h and PFB agree) and the row maps all of
            # it (nv34_hw16.c). 16 MiB is a size the matrix can lay out.
            VideoMemoryBytes = 16777216

            # The family's rows; every mode number is in this BIOS's list,
            # linear, 16 bpp 5:6:5 (the vbe package's V9XBOOT.INI).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('nv34_hw16', 'nv34_2d')

            # No register sequence at tier-0.
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_nv34_device')
        }
        @{
            Id = 'ga102'
            Name = 'NVIDIA GeForce RTX 3080'
            VendorId = '10DE'
            DeviceId = '2216'
            # No SubsystemId: the seen board is an EVGA (3842:4885), and the
            # bare id binds any board with this one.
            DeviceDesc = 'Velocity9x NVIDIA GeForce RTX 3080'
            Adapter = 'NVIDIA GeForce RTX 3080'
            ClockDetector = 'nvidia-ga102-unavailable-v1'
            ModeSwitching = 'vbe-lfb'
            # DirectDraw's fills and copies on a copy engine, which needs no
            # firmware (eng_ga102.c). GDI draws in the screen shadow.
            # Flips move the VGA display start, in the mode Windows started
            # in; elsewhere a flip is a copy (hw16.h, SCREEN_SHADOW_COPY).
            # Direct3D is on the graphics engine, once the owner has put
            # NVIDIA's signed files in the Windows folder; without them it
            # is withdrawn at run time
            # (docs\plans\nvidia-ga102-3d.md).
            Acceleration = 'directdraw-fill-copy'
            Direct3D = 'hardware-ampere-gr'
            EngineType = 'GA102'
            EngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'D3D')
            # What the seen card's VBE reports through 4F00h.
            VideoMemoryBytes = 16777216

            # The family's rows. This BIOS has the 8 bpp ones but 640x400 and
            # no 16 bpp mode (docs\probe\rtx3080-gt630-vbe-2026-12-27\
            # rtx3080\V9XBOOT.INI): the boot-time scan hides what is not
            # there, adds the 32 bpp modes, and offers their sizes at 16 bpp,
            # converted (V9X_CONVERT_16BPP below).
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0101' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0103' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0105' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '0100' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0111' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0114' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0117' }
            )

            Objects = @('ga102_hw16', 'ga102_fb', 'ga102_pages16')

            Audit = @{
                Required = @()
                Forbidden = @()
            }
            MapSymbols = @('v9x_ga102_device')
        }
    )

    # The host-testable policy backend; see the s3 manifest for the shape.
    Backend = @{
        Getter = 'v9x_nvidia_backend'
        Header = 'velocity9x/nvidia.h'
        Sources = @(
            'src\chipsets\nvidia\nvidia_backend.c'
        )
    }

    Build = @{
        # No read_aperture hook, so the mini-VDD's 4F9Ch cache is the only way
        # this family learns where its framebuffer is; the collection stays on
        # (see the ati manifest for what happened when it was off).
        MiniVddVbeCollect = $true
        # Compile order is link order. Reordering changes the image.
        Sources = @(
            @{ Name = 'build'; Path = 'src\common\build.c' }
            @{ Name = 'log'; Path = 'src\common\log.c' }
            # No mode.c, which the other families list: nothing in this image
            # calls it, and the RTX 3080's row needed its 1 KiB of _TEXT.
            # In LEAFCODE, as on ati and intel-gma: nothing in this image
            # calls it, and _TEXT went past its budget with the FX 5200's
            # GDI arm (leaf16.h).
            @{ Name = 'resources'; Path = 'src\common\resources.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE since the one-display guard in ddi.c took _TEXT
            # 203 bytes past its budget (leaf16.h).
            @{ Name = 'vbe_parse'; Path = 'src\common\vbe_parse.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE since the Display= report (modes16.c, ddi.c) took
            # _TEXT past its budget (velocity9x\leaf16.h), as on ati.
            @{ Name = 'vbe_modes'; Path = 'src\common\vbe_modes.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE, as on ati, since the screen shadow took _TEXT 1,065
            # bytes past its budget (leaf16.h).
            @{ Name = 'edid'; Path = 'src\common\edid.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'mtrr'; Path = 'src\common\mtrr.c'; CodeSegment = 'LEAFCODE' }
            # The GT 630's 1440x900 (velocity9x\nv_vbios.h), with the records'
            # format and the shadow's locks from atom_vesa.c, beside edid.c,
            # which both call near.
            @{ Name = 'atom_vesa'; Path = 'src\common\atom_vesa.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'nv_vbios'; Path = 'src\common\nv_vbios.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'nvidia_vbios16'; Path = 'src\display16\nvidia_vbios16.c'; CodeSegment = 'LEAFCODE' }
            # The PAT plan, for gt218_hw16.c's write-combining fallback. In
            # LEAFCODE, as on ati, since the FX 5200's text on the engine had
            # no room in _TEXT (v9x_pat_plan_wc is V9X_LEAF_FAR).
            @{ Name = 'pat'; Path = 'src\common\pat.c'; CodeSegment = 'LEAFCODE' }
            # In LEAFCODE, as on intel-gma, since pat.c took _TEXT 287 bytes
            # past its budget.
            @{ Name = 'd3dmode'; Path = 'src\common\d3dmode.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'vsync'; Path = 'src\common\vsync.c'; CodeSegment = 'LEAFCODE' }
            # The screen shadow, as the vbe and ati families have it, for the
            # RIVA 128 at 16 bpp, where its GDI has no engine and every screen
            # read is uncached (riva128_hw16.c, hw16.h
            # V9X_HW16_SCREEN_SHADOW_16BPP). In LEAFCODE, as on ati.
            @{ Name = 'shadow'; Path = 'src\common\shadow.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'shadow16'; Path = 'src\display16\shadow16.c'; CodeSegment = 'LEAFCODE' }
            # 16 bpp modes on a card whose BIOS has none, as in the vbe
            # family: the RTX 3080's (velocity9x\convert16.h).
            @{ Name = 'convert16'; Path = 'src\common\convert16.c'; CodeSegment = 'LEAFCODE' }
            # GDI's cursor kept for the HAL to draw into flipped pages
            # (velocity9x\flip_cursor.h); called from shadow16.c, so beside it.
            @{ Name = 'flip_cursor'; Path = 'src\common\flip_cursor.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'modes16'; Path = 'src\display16\modes16.c' }
            # The debug output switch (velocity9x\debug_switch.h).
            @{ Name = 'debug16'; Path = 'src\display16\debug16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'riva128_hw16'; Path = 'src\chipsets\nvidia\riva128\riva128_hw16.c' }
            @{ Name = 'gt218_hw16'; Path = 'src\chipsets\nvidia\gt218\gt218_hw16.c' }
            # The memory splits are in LEAFCODE since the RTX 3080's row
            # took _TEXT past its budget (leaf16.h).
            @{ Name = 'gt218_reserve'; Path = 'src\chipsets\nvidia\gt218\gt218_reserve.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'gf108_hw16'; Path = 'src\chipsets\nvidia\gf108\gf108_hw16.c' }
            @{ Name = 'gf108_fb'; Path = 'src\chipsets\nvidia\gf108\gf108_fb.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'nv34_hw16'; Path = 'src\chipsets\nvidia\nv34\nv34_hw16.c' }
            @{ Name = 'ga102_hw16'; Path = 'src\chipsets\nvidia\ga102\ga102_hw16.c' }
            @{ Name = 'ga102_fb'; Path = 'src\chipsets\nvidia\ga102\ga102_fb.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'ga102_pages16'; Path = 'src\chipsets\nvidia\ga102\ga102_pages16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'nvidia_hw16'; Path = 'src\chipsets\nvidia\nvidia_hw16.c' }
            # In LEAFCODE, as on ati, since the FX 5200's text on the engine
            # took _TEXT 151 bytes past its budget (2026-12-07): INT 10h
            # wrappers, called far (velocity9x\vbe16.h).
            @{ Name = 'vbe16'; Path = 'src\display16\hw\vbe16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'enable16'; Path = 'src\display16\enable16.c' }
            @{ Name = 'display_component'; Path = 'src\display16\display_component.c' }
            @{ Name = 'loader'; Path = 'src\display16\loader.c' }
            @{ Name = 'palette16'; Path = 'src\display16\palette16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'ddi'; Path = 'src\display16\ddi.c' }
            @{ Name = 'sswitch16'; Path = 'src\display16\sswitch16.c'; CodeSegment = 'SSWCODE' }
            @{ Name = 'dd16'; Path = 'src\display16\dd16.c' }
            # The HAL's 2D builder, for gdi_accel.c's NV3 arm. In LEAFCODE
            # since _TEXT had 16 bytes of its budget left, fewer than a
            # "-dirty" build name takes (leaf16.h).
            @{ Name = 'nv3_2d'; Path = 'src\chipsets\nvidia\nv3_2d.c'; CodeSegment = 'LEAFCODE' }
            # The HAL's NV50 push builders, for gdi_accel.c's GT218 arm, in a
            # segment of their own to keep _TEXT under its budget; every
            # call in is far (velocity9x\nv50_chan.h, V9X_NV50_FAR).
            @{ Name = 'nv50_2d'; Path = 'src\chipsets\nvidia\gt218\nv50_2d.c'; CodeSegment = 'NV50CODE' }
            # The FX 5200's fill and copy builders, for gdi_accel.c's NV34
            # arm, in a segment of their own as nv50_2d's are; every call in
            # is far (velocity9x\nv34_2d.h, V9X_NV34_FAR). The bring-up is
            # not compiled here.
            @{ Name = 'nv34_2d'; Path = 'src\chipsets\nvidia\nv34\nv34_2d.c'; CodeSegment = 'NV34CODE' }
            # gdi_accel.c's NV34 channel test and submission, beside the
            # builders: _TEXT has no room (gdi_nv34.c).
            @{ Name = 'gdi_nv34'; Path = 'src\display16\gdi_nv34.c'; CodeSegment = 'NV34CODE' }
            # Ordinal 1, last so it links after the runtime symbols it calls.
            @{ Name = 'gdi_accel'; Path = 'src\display16\gdi_accel.c' }
        )
        # gdi_accel.c's NV3 fill and copy, compiled into this family only;
        # enable16.c's BAR aperture, which the GT218 row asks for
        # (hw16.h aperture_from_bar). V9X_SCREEN_SHADOW: the screen shadow in
        # ddi.c, dd16.c, runtime.asm and the cursor thunks, used only by a
        # chip that sets screen_shadow (the RIVA 128, at 16 bpp).
        # V9X_VBE16_LEAF: vbe16.c's entries far, since it is compiled in
        # LEAFCODE here (vbe16.h).
        # V9X_CONVERT_16BPP: the converted 16 bpp modes, for the RTX 3080.
        # The boot-time scan offers them only where the BIOS has no 16 bpp
        # mode of its own, so no other row changes. It also builds the
        # copied modes, for a row whose screen_shadow asks for them.
        # V9X_CONVERT_BLOCK_BYTES: up to 256 MiB for those modes' surfaces, as
        # much as eng_ga102_3d.c shows the RTX 3080's engine, and a quarter of
        # the PC's memory at most. In 16 MiB a 1280x1024x32 game had no room
        # for its textures, in 64 Hitman: Blood Money loaded its own again
        # every frame.
        # The chip's Direct3D where a row claims one, the CPU's where none does
        # (the GT 630), as in the vm family (V9X_D3D_PREFER_CHIP, dd16.c).
        Defines = @('V9X_D3D_DEFAULT_REQUEST=2', 'V9X_D3D_PREFER_CHIP',
                    'V9X_NVIDIA_FAMILY', 'V9X_HW16_APERTURE_FROM_BAR',
                    'V9X_SCREEN_SHADOW', 'V9X_VBE16_LEAF',
                    'V9X_CONVERT_16BPP',
                    'V9X_CONVERT_BLOCK_BYTES=0x10000000ul')
        # runtime.asm's BAR0 read and mini-VDD map for the 2D engine;
        # V9X_PAT_ROUTE, its PAT verbs, for gt218_hw16.c's write-combining
        # fallback (the 9500 GT's BIOS leaves no MTRR free).
        RuntimeDefines = @('V9X_NVIDIA_FAMILY', 'V9X_PAT_ROUTE',
                           'V9X_SCREEN_SHADOW', 'V9X_CONVERT_16BPP')
        SkeletonOutput = 'build\win16-ddi-nvidia'
        PackageOutput = 'build\win98se-nvidia'
        VmStageDirectory = 'build\vm-probe\NVIDIA'
    }

    Audit = @{
        RequiredInstructions = @()
        ForbiddenInstructions = @()
        RequiredMapSymbols = @()
        DispatchSymbol = 'v9x_hw16'
        BackendSymbols = @('v9x_riva128_device', 'v9x_gt218_device',
                           'v9x_gt218_g210_device', 'v9x_g96_device',
                           'v9x_g92_device', 'v9x_gf108_device',
                           'v9x_nv34_device', 'v9x_ga102_device')
    }

    Inf = @{
        Provider = 'Velocity9x Project'
        Manufacturer = 'Velocity9x'
        DiskName = 'Velocity9x Windows 98SE driver-stage disk'
        ModelsSection = 'Velocity9x.Models'
        DefaultMode = '8,640,480'
        ForcedModes = @('8,640,480', '8,800,600', '8,1024,768',
                        '16,640,480', '16,800,600', '16,1024,768')
        # The GT218's GDI copies wait for the HAL's NV50 channel; a Run entry
        # brings it up at logon (scripts\lib\inf.ps1, V9xEngineStart). The
        # RIVA 128 row is unaffected: the entry point skips any other engine.
        StartEngineAtLogon = $true
    }

    Package = @{
        ModesSummary = '640x480, 800x600, 1024x768 at 8/16 bpp and 60 Hz'
        HalDescription = 'V9XHAL.DLL (vidmem + flip, engine fill and copy at 8 and 32 bpp, Direct3D at 16 bpp)'
        # INSTALL.TXT's own paragraph for this family. The names and sizes are
        # src\chipsets\nvidia\ga102\ga102_files.c's.
        InstallNotes = @(
            'GEFORCE RTX 3080 ONLY: FIRMWARE FILES FOR DIRECT3D'
            ''
            'The RTX 3080 draws Direct3D only with twelve firmware files signed by'
            'NVIDIA. They are not in this package: their licence, as we read it,'
            'does not let us pass them on for Windows 98. Without them the card does'
            '2D and page flips, and Windows'' own software Direct3D is used. No other'
            'card in this package needs them.'
            ''
            '1. On a PC with a current browser open'
            '   https://gitlab.com/kernel-firmware/linux-firmware/-/tree/main/nvidia/ga102'
            '   and download these files. The size in bytes is after each name:'
            '     acr\ucode_ahesasc.bin  57088     gr\NET_img.bin       146088'
            '     acr\ucode_asb.bin      28672     nvdec\scrubber.bin     8704'
            '     gr\fecs_bl.bin           288     sec2\desc.bin           660'
            '     gr\fecs_sig.bin         2248     sec2\hs_bl_sig.bin     1280'
            '     gr\gpccs_bl.bin          288     sec2\image.bin        99584'
            '     gr\gpccs_sig.bin        2248     sec2\sig.bin           2248'
            '2. Make the folder C:\WINDOWS\V9XGA102 and copy all twelve into it,'
            '   without the subfolders and with their names unchanged.'
            '3. Restart Windows. No setting is needed.'
            ''
            'To check: run a Direct3D game or DxDiag''s Direct3D test, then open'
            'C:\V9XDIAG\V9XGA3D.TXT. "Result=running" means the card draws. If the'
            'file is not there, one of the twelve is missing or has the wrong size.'
        )
        # The package's Status line (MANIFEST.TXT, the release README's
        # Tested column): what the latest release check measured, and its
        # record. Changed only together with a new record.
        TestedStatus = 'Supported: GeForce 210 (GT218), release probes passing (2026-11-25, 0.61.0 tree). Experimental: RIVA 128ZX, with its known V9XD32 and Glide BlendHalf failures (2026-11-21); GeForce 9500 GT (G96), DirectDraw, GDI, flips, Direct3D and OpenGL (V9XGLP, Quake 3 demo), V9XD32 failing only its 16-bit depth-precision check (the Z is 24-bit) (2026-11-28). Recognised, not run: the other GT218 boards (GeForce 205, 310, 315, 405, 505 and 8400 GS Rev. 3) and the GeForce 9800 GT (G92). Run on one card: the GeForce RTX 3080 (GA102), DirectDraw fills and copies, flips, and Direct3D with firmware files its owner fetched, V9XD32, 3DMark 99 and FIFA 2000 (2026-12-28); the GeForce GT 630 (GF108), page flips, DirectDraw copies and the CPU''s Direct3D (2026-12-31)'
        CheckRecord = @(
            'docs/decisions/2026-11-21-1.0-baseline-checks.md'
            'docs/decisions/2026-11-25-gt218-cube-levels-dxt-pool-counters.md'
            'docs/decisions/2026-11-28-g96-2d-engine-first-run.md'
            'docs/decisions/2026-11-28-g96-flips-from-the-vbios.md'
            'docs/decisions/2026-11-28-g96-direct3d.md'
            'docs/decisions/2026-11-28-g96-dxt-decode.md'
        )
    }

    Floppy = @{
        Include = $true
        Folder = 'NVIDIA'
        Order = 8
        HardwareIdHint = 'PCI 12D2:0018, 10DE:0A65, 10DE:0A60, 10DE:0A62, 10DE:0A63, 10DE:0A66, 10DE:0A67, 10DE:0A7B, 10DE:10C3, 10DE:10C5, 10DE:0640, 10DE:0605, 10DE:0601, 10DE:0614, 10DE:0414, 10DE:0F00, 10DE:0322, 10DE:2216'
        # Installed files that ride a third disk, as every other family's do.
        ThirdDisk = @('V9XUPD.EXE', 'V9XTRACE.EXE', 'GLIDE3X.DLL',
                      'ATI3DCIF.DLL')
    }

    # No emulator models this chip, so the VM runner must refuse rather than
    # test something else.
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
