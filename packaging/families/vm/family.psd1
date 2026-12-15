# Velocity9x family manifest: virtual display adapters.
#
# docs\plans\vm-family.md, Phase 1. One family for the adapters a virtual
# machine presents: VMware's SVGA II (also QEMU's -vga vmware and
# VirtualBox's VMSVGA), VirtualBox's own 80EE:BEEF and QEMU's -vga std
# (1234:1111, moved here from the vbe family on 2026-12-15). The mode is set
# from the adapter's registers, not VBE (src\chipsets\vm\vm_hw16.c), so the
# list reaches sizes no virtual BIOS offers, such as 1366x768. Drawing is
# the CPU's for now: Phase 2 adds the SVGA II FIFO's copies, Phase 5 its 3D.
@{
    SchemaVersion = 1
    Id = 'vm'
    DisplayName = 'Virtual machine adapters'
    Description = 'VMware SVGA II, VirtualBox and QEMU standard VGA adapters: register mode set (SVGA II or Bochs DISPI) at any listed size, CPU drawing.'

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
            Id = 'vbox'
            Name = 'VirtualBox Graphics Adapter'
            VendorId = '80EE'
            DeviceId = 'BEEF'
            DeviceDesc = 'Velocity9x VirtualBox Graphics Adapter'
            Adapter = 'VirtualBox Graphics Adapter'
            ClockDetector = 'vm-unavailable-v1'
            ModeSwitching = 'vm-registers'
            Acceleration = 'none'
            Direct3D = 'not-advertised'
            EngineType = 'VM_DISPI'
            EngineCaps = @('FLIP')
            # Not measured: VirtualBox is plan Phase 4.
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
            MapSymbols = @('v9x_vm_vbox_device')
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
            @{ Name = 'vbe_parse'; Path = 'src\common\vbe_parse.c' }
            @{ Name = 'vbe_modes'; Path = 'src\common\vbe_modes.c' }
            @{ Name = 'edid'; Path = 'src\common\edid.c' }
            @{ Name = 'mtrr'; Path = 'src\common\mtrr.c' }
            @{ Name = 'flip_cursor'; Path = 'src\common\flip_cursor.c' }
            @{ Name = 'd3dmode'; Path = 'src\common\d3dmode.c' }
            @{ Name = 'vsync'; Path = 'src\common\vsync.c' }
            @{ Name = 'modes16'; Path = 'src\display16\modes16.c' }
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
        # The software rasteriser by default, as on the vbe family: there is
        # no 3D engine until Phase 5. V9X_HW16_SET_MODE: the set_mode hook.
        # V9X_HW_CURSOR: SetCursor and MoveCursor are vm_hw16.c's (the host
        # cursor through cursor bypass 3).
        Defines = @('V9X_D3D_DEFAULT_REQUEST=2', 'V9X_HW16_SET_MODE',
                    'V9X_HW_CURSOR')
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
        BackendSymbols = @('v9x_vm_svga2_device', 'v9x_vm_vbox_device',
                           'v9x_vm_bochs_device')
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
        HalDescription = 'V9XHAL.DLL (vidmem, CPU blits only)'
        TestedStatus = 'In development: vm family Phase 1 (docs/plans/vm-family.md)'
        CheckRecord = 'docs/decisions/2026-12-14-vm-phase0-survey.md'
    }

    # Not on the floppy set: a virtual machine takes the package from a
    # shared folder or an ISO.
    Floppy = @{
        Include = $false
        Folder = ''
        HardwareIdHint = 'PCI 15AD:0405 (VMware, QEMU -vga vmware, VirtualBox VMSVGA), 80EE:BEEF (VirtualBox) or 1234:1111 (QEMU -vga std)'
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
