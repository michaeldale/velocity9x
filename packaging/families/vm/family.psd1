# Velocity9x family manifest: virtual display adapters.
#
# docs\plans\vm-family.md, Phase 1. One family for the adapters a virtual
# machine presents: VMware's SVGA II (also QEMU's -vga vmware and
# VirtualBox's VMSVGA) and QEMU's -vga std (1234:1111, moved here from the
# vbe family on 2026-12-15). VirtualBox's own 80EE:BEEF is left out until it
# is measured (plan Phase 4; Michael, 2026-12-15), so it stays on vbe's
# PCI\CC_0300 fallback. VMSVGA shares VMware's id and still binds here,
# unmeasured. The mode is set
# from the adapter's registers, not VBE (src\chipsets\vm\vm_hw16.c), so the
# list reaches sizes no virtual BIOS offers, such as 1366x768. GDI and
# DirectDraw fills and copies are the CPU's; Direct3D, OpenGL and Glide are
# the host's through SVGA3D where VMware offers it (Phase 5).
@{
    SchemaVersion = 1
    Id = 'vm'
    DisplayName = 'Virtual machine adapters'
    Description = 'VMware SVGA II and QEMU standard VGA adapters: register mode set (SVGA II or Bochs DISPI) at any listed size, CPU 2D drawing; 3D by the host on VMware (SVGA3D).'

    Chips = @(
        @{
            Id = 'svga2'
            Name = 'VMware SVGA II'
            VendorId = '15AD'
            DeviceId = '0405'
            DeviceDesc = 'Velocity9x VMware SVGA II'
            Adapter = 'VMware SVGA II'
            ClockDetector = 'vm-unavailable-v1'
            ModeSwitching = 'vm-registers'
            Acceleration = 'none'
            # The word stays: SVGA3D is found at each start, and QEMU's -vga
            # vmware has this id without it. vm_hw16.c then grants the D3D
            # cap, as Oland's hook does.
            Direct3D = 'not-advertised'
            # Flips by DISPI's offsets where the adapter decodes DISPI (QEMU
            # -vga vmware); VMware's has none, and the driver's descriptor
            # then answers NONE (vm_hw16.c).
            EngineType = 'VM_DISPI'
            EngineCaps = @('FLIP')
            # VMware's default svga.vramSize and QEMU's 16 MiB, both measured
            # in Phase 0. The driver reads the real size from the adapter.
            VideoMemoryBytes = 16777216
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0300' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0301' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0302' }
                @{ BitsPerPixel = 8; Width = 1152; Height = 864; RefreshRate = 60; VbeMode = '0303' }
                @{ BitsPerPixel = 8; Width = 1280; Height = 720; RefreshRate = 60; VbeMode = '0304' }
                @{ BitsPerPixel = 8; Width = 1280; Height = 800; RefreshRate = 60; VbeMode = '0305' }
                @{ BitsPerPixel = 8; Width = 1280; Height = 1024; RefreshRate = 60; VbeMode = '0306' }
                @{ BitsPerPixel = 8; Width = 1366; Height = 768; RefreshRate = 60; VbeMode = '030E' }
                @{ BitsPerPixel = 8; Width = 1440; Height = 900; RefreshRate = 60; VbeMode = '0307' }
                @{ BitsPerPixel = 8; Width = 1600; Height = 900; RefreshRate = 60; VbeMode = '0308' }
                @{ BitsPerPixel = 8; Width = 1600; Height = 1200; RefreshRate = 60; VbeMode = '0309' }
                @{ BitsPerPixel = 8; Width = 1680; Height = 1050; RefreshRate = 60; VbeMode = '030A' }
                @{ BitsPerPixel = 8; Width = 1920; Height = 1080; RefreshRate = 60; VbeMode = '030B' }
                @{ BitsPerPixel = 8; Width = 1920; Height = 1200; RefreshRate = 60; VbeMode = '030C' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '030D' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0310' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0311' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0312' }
                @{ BitsPerPixel = 16; Width = 1152; Height = 864; RefreshRate = 60; VbeMode = '0313' }
                @{ BitsPerPixel = 16; Width = 1280; Height = 720; RefreshRate = 60; VbeMode = '0314' }
                @{ BitsPerPixel = 16; Width = 1280; Height = 800; RefreshRate = 60; VbeMode = '0315' }
                @{ BitsPerPixel = 16; Width = 1280; Height = 1024; RefreshRate = 60; VbeMode = '0316' }
                @{ BitsPerPixel = 16; Width = 1366; Height = 768; RefreshRate = 60; VbeMode = '0317' }
                @{ BitsPerPixel = 16; Width = 1440; Height = 900; RefreshRate = 60; VbeMode = '0318' }
                @{ BitsPerPixel = 16; Width = 1600; Height = 900; RefreshRate = 60; VbeMode = '0319' }
                @{ BitsPerPixel = 16; Width = 1600; Height = 1200; RefreshRate = 60; VbeMode = '031A' }
                @{ BitsPerPixel = 16; Width = 1680; Height = 1050; RefreshRate = 60; VbeMode = '031B' }
                @{ BitsPerPixel = 16; Width = 1920; Height = 1080; RefreshRate = 60; VbeMode = '031C' }
                @{ BitsPerPixel = 16; Width = 1920; Height = 1200; RefreshRate = 60; VbeMode = '031D' }
                @{ BitsPerPixel = 32; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0320' }
                @{ BitsPerPixel = 32; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0321' }
                @{ BitsPerPixel = 32; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0322' }
                @{ BitsPerPixel = 32; Width = 1152; Height = 864; RefreshRate = 60; VbeMode = '0323' }
                @{ BitsPerPixel = 32; Width = 1280; Height = 720; RefreshRate = 60; VbeMode = '0324' }
                @{ BitsPerPixel = 32; Width = 1280; Height = 800; RefreshRate = 60; VbeMode = '0325' }
                @{ BitsPerPixel = 32; Width = 1280; Height = 1024; RefreshRate = 60; VbeMode = '0326' }
                @{ BitsPerPixel = 32; Width = 1366; Height = 768; RefreshRate = 60; VbeMode = '0327' }
                @{ BitsPerPixel = 32; Width = 1440; Height = 900; RefreshRate = 60; VbeMode = '0328' }
                @{ BitsPerPixel = 32; Width = 1600; Height = 900; RefreshRate = 60; VbeMode = '0329' }
                @{ BitsPerPixel = 32; Width = 1600; Height = 1200; RefreshRate = 60; VbeMode = '032A' }
                @{ BitsPerPixel = 32; Width = 1680; Height = 1050; RefreshRate = 60; VbeMode = '032B' }
                @{ BitsPerPixel = 32; Width = 1920; Height = 1080; RefreshRate = 60; VbeMode = '032C' }
                @{ BitsPerPixel = 32; Width = 1920; Height = 1200; RefreshRate = 60; VbeMode = '032D' }
            )
            # No required patterns: nothing in the image is unique to this
            # chip that another family's audit could be asked to forbid.
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            Objects = @('vm_hw16')
            MapSymbols = @('v9x_vm_svga2_device')
        }
        @{
            # QEMU -vga std, the vbe family's one named card until
            # 2026-12-15. DISPI only (Phase 0: B0C5, 16 MiB, no I/O BAR).
            Id = 'bochs'
            Name = 'QEMU/Bochs standard VGA'
            VendorId = '1234'
            DeviceId = '1111'
            # QEMU stamps its std-vga with the Red Hat subsystem 1af4:1100 on
            # every observed host (QEMU 4.2 and 11.1 on Windows, UTM/QEMU on
            # macOS). Win98 Have Disk matches HardwareIDs, which carry it.
            SubsystemId = '11001AF4'
            DeviceDesc = 'Velocity9x QEMU standard VGA'
            Adapter = 'QEMU/Bochs standard VGA'
            ClockDetector = 'vm-unavailable-v1'
            ModeSwitching = 'vm-registers'
            Acceleration = 'none'
            Direct3D = 'not-advertised'
            EngineType = 'VM_DISPI'
            EngineCaps = @('FLIP')
            VideoMemoryBytes = 16777216
            Modes = @(
                @{ BitsPerPixel = 8; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0300' }
                @{ BitsPerPixel = 8; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0301' }
                @{ BitsPerPixel = 8; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0302' }
                @{ BitsPerPixel = 8; Width = 1152; Height = 864; RefreshRate = 60; VbeMode = '0303' }
                @{ BitsPerPixel = 8; Width = 1280; Height = 720; RefreshRate = 60; VbeMode = '0304' }
                @{ BitsPerPixel = 8; Width = 1280; Height = 800; RefreshRate = 60; VbeMode = '0305' }
                @{ BitsPerPixel = 8; Width = 1280; Height = 1024; RefreshRate = 60; VbeMode = '0306' }
                @{ BitsPerPixel = 8; Width = 1366; Height = 768; RefreshRate = 60; VbeMode = '030E' }
                @{ BitsPerPixel = 8; Width = 1440; Height = 900; RefreshRate = 60; VbeMode = '0307' }
                @{ BitsPerPixel = 8; Width = 1600; Height = 900; RefreshRate = 60; VbeMode = '0308' }
                @{ BitsPerPixel = 8; Width = 1600; Height = 1200; RefreshRate = 60; VbeMode = '0309' }
                @{ BitsPerPixel = 8; Width = 1680; Height = 1050; RefreshRate = 60; VbeMode = '030A' }
                @{ BitsPerPixel = 8; Width = 1920; Height = 1080; RefreshRate = 60; VbeMode = '030B' }
                @{ BitsPerPixel = 8; Width = 1920; Height = 1200; RefreshRate = 60; VbeMode = '030C' }
                @{ BitsPerPixel = 8; Width = 640; Height = 400; RefreshRate = 60; VbeMode = '030D' }
                @{ BitsPerPixel = 16; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0310' }
                @{ BitsPerPixel = 16; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0311' }
                @{ BitsPerPixel = 16; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0312' }
                @{ BitsPerPixel = 16; Width = 1152; Height = 864; RefreshRate = 60; VbeMode = '0313' }
                @{ BitsPerPixel = 16; Width = 1280; Height = 720; RefreshRate = 60; VbeMode = '0314' }
                @{ BitsPerPixel = 16; Width = 1280; Height = 800; RefreshRate = 60; VbeMode = '0315' }
                @{ BitsPerPixel = 16; Width = 1280; Height = 1024; RefreshRate = 60; VbeMode = '0316' }
                @{ BitsPerPixel = 16; Width = 1366; Height = 768; RefreshRate = 60; VbeMode = '0317' }
                @{ BitsPerPixel = 16; Width = 1440; Height = 900; RefreshRate = 60; VbeMode = '0318' }
                @{ BitsPerPixel = 16; Width = 1600; Height = 900; RefreshRate = 60; VbeMode = '0319' }
                @{ BitsPerPixel = 16; Width = 1600; Height = 1200; RefreshRate = 60; VbeMode = '031A' }
                @{ BitsPerPixel = 16; Width = 1680; Height = 1050; RefreshRate = 60; VbeMode = '031B' }
                @{ BitsPerPixel = 16; Width = 1920; Height = 1080; RefreshRate = 60; VbeMode = '031C' }
                @{ BitsPerPixel = 16; Width = 1920; Height = 1200; RefreshRate = 60; VbeMode = '031D' }
                @{ BitsPerPixel = 32; Width = 640; Height = 480; RefreshRate = 60; VbeMode = '0320' }
                @{ BitsPerPixel = 32; Width = 800; Height = 600; RefreshRate = 60; VbeMode = '0321' }
                @{ BitsPerPixel = 32; Width = 1024; Height = 768; RefreshRate = 60; VbeMode = '0322' }
                @{ BitsPerPixel = 32; Width = 1152; Height = 864; RefreshRate = 60; VbeMode = '0323' }
                @{ BitsPerPixel = 32; Width = 1280; Height = 720; RefreshRate = 60; VbeMode = '0324' }
                @{ BitsPerPixel = 32; Width = 1280; Height = 800; RefreshRate = 60; VbeMode = '0325' }
                @{ BitsPerPixel = 32; Width = 1280; Height = 1024; RefreshRate = 60; VbeMode = '0326' }
                @{ BitsPerPixel = 32; Width = 1366; Height = 768; RefreshRate = 60; VbeMode = '0327' }
                @{ BitsPerPixel = 32; Width = 1440; Height = 900; RefreshRate = 60; VbeMode = '0328' }
                @{ BitsPerPixel = 32; Width = 1600; Height = 900; RefreshRate = 60; VbeMode = '0329' }
                @{ BitsPerPixel = 32; Width = 1600; Height = 1200; RefreshRate = 60; VbeMode = '032A' }
                @{ BitsPerPixel = 32; Width = 1680; Height = 1050; RefreshRate = 60; VbeMode = '032B' }
                @{ BitsPerPixel = 32; Width = 1920; Height = 1080; RefreshRate = 60; VbeMode = '032C' }
                @{ BitsPerPixel = 32; Width = 1920; Height = 1200; RefreshRate = 60; VbeMode = '032D' }
            )
            Audit = @{
                Required = @()
                Forbidden = @()
            }
            Objects = @('vm_hw16')
            MapSymbols = @('v9x_vm_bochs_device')
        }
    )

    Backend = @{
        Getter = 'v9x_vm_backend'
        Header = 'velocity9x/vm.h'
        Sources = @(
            'src\chipsets\vm\vm_backend.c'
            'src\chipsets\vm\vm_policy.c'
        )
    }

    Build = @{
        # The family reads its own aperture and memory size (vm_hw16.c), and
        # its mode list is its own, so the boot-time VBE collection has
        # nothing to add.
        MiniVddVbeCollect = $false
        Sources = @(
            @{ Name = 'build'; Path = 'src\common\build.c' }
            @{ Name = 'log'; Path = 'src\common\log.c' }
            @{ Name = 'mode'; Path = 'src\common\mode.c' }
            @{ Name = 'resources'; Path = 'src\common\resources.c' }
            # In LEAFCODE, as in the ati, intel-gma and nvidia families, since
            # the SVGA3D detection took _TEXT 145 bytes past its budget
            # (velocity9x\leaf16.h). Their entries are V9X_LEAF_FAR.
            @{ Name = 'vbe_parse'; Path = 'src\common\vbe_parse.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'vbe_modes'; Path = 'src\common\vbe_modes.c' }
            @{ Name = 'edid'; Path = 'src\common\edid.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'mtrr'; Path = 'src\common\mtrr.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'flip_cursor'; Path = 'src\common\flip_cursor.c' }
            @{ Name = 'd3dmode'; Path = 'src\common\d3dmode.c' }
            @{ Name = 'vsync'; Path = 'src\common\vsync.c' }
            @{ Name = 'modes16'; Path = 'src\display16\modes16.c' }
            # The debug output switch (velocity9x\debug_switch.h).
            @{ Name = 'debug16'; Path = 'src\display16\debug16.c'; CodeSegment = 'LEAFCODE' }
            @{ Name = 'vm_policy'; Path = 'src\chipsets\vm\vm_policy.c' }
            @{ Name = 'vm_hw16'; Path = 'src\chipsets\vm\vm_hw16.c' }
            @{ Name = 'vbe16'; Path = 'src\display16\hw\vbe16.c' }
            @{ Name = 'enable16'; Path = 'src\display16\enable16.c' }
            @{ Name = 'display_component'; Path = 'src\display16\display_component.c' }
            @{ Name = 'loader'; Path = 'src\display16\loader.c' }
            @{ Name = 'palette16'; Path = 'src\display16\palette16.c' }
            @{ Name = 'ddi'; Path = 'src\display16\ddi.c' }
            @{ Name = 'sswitch16'; Path = 'src\display16\sswitch16.c'; CodeSegment = 'SSWCODE' }
            @{ Name = 'dd16'; Path = 'src\display16\dd16.c' }
            @{ Name = 'gdi_accel'; Path = 'src\display16\gdi_accel.c' }
        )
        # The software rasteriser by default, as on the vbe family, but
        # SVGA3D where VMware offers it (V9X_D3D_PREFER_CHIP, dd16.c).
        # V9X_HW16_SET_MODE: the set_mode hook.
        # V9X_HW_CURSOR: SetCursor and MoveCursor are vm_hw16.c's (the host
        # cursor through cursor bypass 3).
        # V9X_VM_FAMILY: the texture heap outside the frame buffer (dd16.c).
        Defines = @('V9X_D3D_DEFAULT_REQUEST=2', 'V9X_D3D_PREFER_CHIP',
                    'V9X_HW16_SET_MODE', 'V9X_HW_CURSOR', 'V9X_VM_FAMILY')
        RuntimeDefines = @('V9X_VM_FAMILY', 'V9X_HW_CURSOR')
        SkeletonOutput = 'build\win16-ddi-vm'
        PackageOutput = 'build\win98se-vm'
        VmStageDirectory = 'build\vm-probe\VM'
    }

    Audit = @{
        RequiredInstructions = @()
        ForbiddenInstructions = @()
        RequiredMapSymbols = @()
        DispatchSymbol = 'v9x_hw16'
        BackendSymbols = @('v9x_vm_svga2_device', 'v9x_vm_bochs_device')
    }

    Inf = @{
        Provider = 'Velocity9x Project'
        Manufacturer = 'Velocity9x'
        DiskName = 'Velocity9x Windows 98SE driver-stage disk'
        ModelsSection = 'Velocity9x.Models'
        DefaultMode = '16,1024,768'
        ForcedModes = @('8,640,480', '8,800,600', '8,1024,768',
                        '16,640,480', '16,800,600', '16,1024,768',
                        '16,1366,768', '32,1024,768', '32,1920,1080')
    }

    Package = @{
        ModesSummary = '640x480 to 1920x1200 (incl. 1366x768) at 8/16/32 bpp'
        HalDescription = 'V9XHAL.DLL (vidmem, CPU blits; Direct3D on VMware SVGA3D)'
        TestedStatus = 'VMware Workstation 26: release probes passing with 3D (2026-12-16). QEMU 11 -vga std and -vga vmware: probes passing, no 3D (2026-12-16). VirtualBox not run'
        CheckRecord = @(
            'docs/decisions/2026-12-16-vm-3dmark03.md'
            'docs/decisions/2026-12-16-vm-qemu-recheck.md'
        )
    }

    # Not on the floppy set: a virtual machine takes the package from a
    # shared folder or an ISO.
    Floppy = @{
        Include = $false
        Folder = ''
        HardwareIdHint = 'PCI 15AD:0405 (VMware, QEMU -vga vmware, VirtualBox VMSVGA) or 1234:1111 (QEMU -vga std)'
    }

    # The guests are recorded in the plan; the mode-matrix runner joins in
    # Phase 6 (release), with one target per host.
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
