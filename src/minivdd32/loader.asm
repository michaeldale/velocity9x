; Velocity9x first boot-loadable Windows 9x mini-VDD.
;
; This stage verifies the master VDD ABI, installs legacy VESA and Windows 98
; monitor-power callbacks, and emits bounded COM1 diagnostics. S3 builds, and
; ati builds on a Mach64, advertise monitor D0-D3; everything else D0 only.
; The caps callback says why.

; .586p, not .386p, for CPUID and RDMSR in the memory-type inspection below.
; Nothing here executes either instruction without first proving at run time
; that this CPU has it: assembling an opcode and reaching it are different
; questions, and the 386 and early 486 this project still runs on answer the
; second one with an exception.
.586p

; The DDB's SDK version: 400h, Windows 95's VMM, in every build. The 98 DDK's
; VMM.INC defaults DDK_VERSION to 40Ah unless WIN40COMPAT is defined, and
; Windows 95's VXDLDR refuses a 40Ah image as "Not a valid device - possibly
; corrupt" before its init runs (docs\issues\2026-11-28-rv280-windows95-
; code24-minivdd.md). Defining DDK_VERSION here, not WIN40COMPAT, keeps the
; Windows 98 VMM services declared; the one path that calls them asks the
; VMM's version first (V9xMini_Api_R128AgpRing). Windows 98 loads 400h
; devices: every Windows 95 VxD is one.
DDK_VERSION EQU 400h

.xlist
include VMM.INC
include MINIVDD.INC
; DIOCParams, for the Win32 DeviceIoControl channel.
include VWIN32.INC
.list

; The device id, handshake magic, contract version, function numbers, cache
; bounds and packed record layout of the API below. Shared verbatim with
; src\display16\runtime.asm, which is the only other program that knows any of
; these numbers; the include itself says why it is included rather than copied.
include V9XMAPI.INC

; The ADVFUNC shield (a V86 VM's write to 4AE8H is swallowed; see the handler)
; ships in every build unless -NoShieldAdvFunc takes it out. It has two forms
; because Install_IO_Handler admits one handler per port: with -IoTrace the
; trace handler owns 4AE8H and carries the shield as a branch; without it a
; single-port handler of its own is installed. V9X_ADVFUNC_SHIELD selects the
; second form.
IFNDEF V9X_NO_IO_SHIELD
IFNDEF V9X_IO_TRACE
V9X_ADVFUNC_SHIELD equ 1
ENDIF
ENDIF
; The INT 10h mode-set guard (a windowed DOS VM's video BIOS mode set is not
; run; see V9xMini_Int10_Hook) is in every build, trace builds included, and
; -NoInt10Guard takes it out for an A/B.

; Stage 1 deliberately makes fewer no-timeout BIOS calls than the frozen ABI
; maximum permits. QEMU's measured 93-entry list still fits; later rollout can
; raise this toward V9X_VBE_MODE_QUERY_MAX after the guest gate is stable.
V9X_STAGE1_QUERY_MAX EQU 96
; How many modes the set-and-ask-again sweep may try. Each one is a 4F02h into
; the real BIOS, so this is a budget on damage as much as on time: the eighteen
; OEM numbers a Pineview BIOS lists fit inside it with room to spare.
V9X_STAGE1_SWEEP_MAX EQU 32

Declare_Virtual_Device V9XMINI, 1, 0, MiniVDD_Control, \
                       V9XMINI_DEVICE_ID, VDD_Init_Order, , MiniVDD_PM_API,

VxD_LOCKED_DATA_SEG
include V9XBUILD.INC
public V9xMiniVddBuildId

; The cached VBE answers.
;
; 4F00h and 4F01h describe the adapter and its modes, not the mode currently
; programmed, so they are static for the life of the machine and are collected
; once at Device_Init. That is deliberate: it keeps the nested-execution BIOS
; call in init context, where calling the V86 BIOS is the ordinary idiom, and
; leaves the API a table lookup that cannot fault a display driver.
;
; Stage 1 keeps list-derived records separate from the generated baseline
; rescue probes. Indexed enumeration can see only the first cache; by-mode
; lookup searches both so an unusable BIOS list cannot take the static LFB
; path's aperture answer away.
V9xVbeListStage dw V9X_VBE_MODE_LIST_MAX dup (0)
V9xVbeCache     db V9X_VBE_CACHE_BYTES dup (0)
V9xVbeProbeCache db V9X_VBE_PROBE_BYTES dup (0)
; EDID block 0, collected once through 4F15h at init after the mode scan and
; served back in register-only 16-byte chunks. Meaningful only while
; V9X_VBE_ST_EDID_VALID is set in V9xVbeStatus.
V9xVbeEdid      db V9X_VBE_EDID_BYTES dup (0)
; EDID block 1, the first extension (normally CEA-861, where HDMI and its
; audio capabilities are named), read once after block 0 when block 0 counts
; at least one extension. Served as EDID_CHUNK indices 8-15 while
; V9xVbeEdidExtValid is non-zero; the status word has no bit left for it.
V9xVbeEdidExt   db V9X_VBE_EDID_BYTES dup (0)
V9xVbeEdidExtValid db 0

IFNDEF V9X_NO_VBE_COLLECT
include V9XPROBE.INC
ENDIF

V9xVbeListed    dw 0
V9xVbeQueried   dw 0
V9xVbeCached    dw 0
V9xVbeProbed    dw 0
V9xVbeFailed    dw 0
V9xVbeOverflow  dw 0
IFDEF V9X_NO_VBE_COLLECT
V9xVbeStatus    dw V9X_VBE_ST_COLLECT_OFF
ELSE
V9xVbeStatus    dw 0
ENDIF

V9xVbeCtrlValid dw 0
V9xVbeCtrlVer   dw 0
V9xVbeCtrl64K   dw 0
V9xVbeCtrlCaps  dd 0
V9xVbeCtrlOemRev dw 0
V9xVbeListOff   dw 0
V9xVbeListSeg   dw 0
V9xVbeListSelf  dw 0

; The memory-type registers, exactly as read at init.
;
; Read once, for the same reason the VBE answers are: they describe the machine
; rather than any mode, so nothing about them changes later, and reading them
; at init keeps the API a table lookup. Ring 0 decides nothing about them - see
; V9XMAPI.INC and include\velocity9x\mtrr.h for why the rules are elsewhere.
;
; V9xMtrrHigh carries one bit per pair, set when that pair's PHYSBASE had a
; non-zero high dword: the range starts above 4 GiB and cannot reach anything
; a 32-bit driver maps.
V9xMtrrFlags    dw 0
V9xMtrrCount    dw 0
V9xMtrrHigh     dw 0
V9xMtrrCap      dd 0
V9xMtrrDefType  dd 0
V9xMtrrBase     dd V9X_MTRR_RANGE_MAX dup (0)
V9xMtrrMask     dd V9X_MTRR_RANGE_MAX dup (0)

; What the MTRR_WRITE sequence saves and restores around the write
; (V9xMini_Mtrr_Write), and the mask's high half it computed.
V9xMtrrSaveCr0      dd 0
V9xMtrrSaveCr4      dd 0
V9xMtrrSaveDefLo    dd 0
V9xMtrrSaveDefHi    dd 0
V9xMtrrMaskHigh     dd 0
; The request as the client passed it, and the answer handed back.
V9xMtrrReqIndex     dd 0
V9xMtrrReqBase      dd 0
V9xMtrrReqMask      dd 0
V9xMtrrWhy          dd 0
V9xMtrrBackBase     dd 0
V9xMtrrBackMask     dd 0

; PAT_COVER (V9xMini_Pat_Cover): the request, the answer, the page directory
; as mapped once, and where its self-reference puts the page tables. Every
; family: the vbe device takes the PAT route too (GitHub issue 25).
V9xPatReqLinear     dd 0
V9xPatReqBytes      dd 0
V9xPatReqOld        dd 0
V9xPatReqNew        dd 0
V9xPatWhy           dd 0
V9xPatPages         dd 0
V9xPatBackHigh      dd 0
V9xPatPdPhys        dd 0
V9xPatPdLinear      dd 0
V9xPatWindow        dd 0
V9xPatCopy          dd 0
V9xPatSaveCr0       dd 0
V9xPatSaveCr4       dd 0
; The largest physical range PAT_COVER has covered, and the PAT it left: the
; only memory V9xMini_Pat_Alias types. Then its answer.
V9xPatCoverPhys     dd 0
V9xPatCoverBytes    dd 0
V9xPatCoverHigh     dd 0
V9xPatAliasPages    dd 0
V9xPatAliasChanged  dd 0

IFDEF V9X_ATI_MOBILITY_MMIO
; ATI Rage Mobility-M and Rage IIC: the 4 KiB MMIO register BAR, mapped once
; for the engine. CONFIG_CHIP_ID is block 0 +0E0h, and the low word names
; the part (docs\decisions\2026-08-16-ati-mach64-hardware-audit.md; the
; Rage IIC's BAR2 and 4757 measured in
; docs\decisions\2026-10-02-rage-iic-register-survey.md).
V9X_ATI_MMIO_BYTES      equ 00001000h
V9X_ATI_CONFIG_CHIP_ID  equ 000004e0h
V9X_ATI_MOBILITY_ID     equ 00004c4dh
V9X_ATI_RAGE_IIC_ID     equ 00004757h
; Every part whose window this hands over: the Rage IIC and the Rage II class
; bound as its aliases, then the Mobility-M and the Rage Pro class bound as
; its aliases (packaging\families\ati\family.psd1; mach64_engine.c's
; v9x_m64_chip_class sorts them by engine). Only GW and LM measured.
V9X_ATI_CHIP_COUNT      equ 29
V9xAtiChipIds   dw V9X_ATI_RAGE_IIC_ID, 4754h, 4755h, 4756h, 4759h, 475ah
                dw 4c54h, 4c47h
                dw V9X_ATI_MOBILITY_ID, 4742h, 4744h, 4747h, 4749h, 4750h
                dw 4751h, 474ch, 474dh, 474eh, 474fh, 4752h, 4753h, 4c42h
                dw 4c44h, 4c49h, 4c50h, 4c51h, 4c4eh, 4c52h, 4c53h
V9xAtiMmioBase   dd 0
V9xAtiMmioLinear dd 0
ENDIF

IFDEF V9X_ATI_DPMS
; The Mach64 VT2 and its VT3/VT4 aliases, which have no MMIO window above
; and so are not in V9xAtiChipIds; V9xMini_Ati_Find_Crtc checks both lists.
V9X_ATI_VT_COUNT        equ 3
V9xAtiVtIds     dw 5654h, 5655h, 5656h
; The Mach64 CRTC_GEN_CNTL port, block I/O base + 1Ch, or 0 when no Mach64
; with a block I/O BAR was found at Device_Init.
V9xAtiCrtcGenCntlPort dd 0
ENDIF

; V9XMINI_FN_HEADROOM: the memory in front of DirectDraw's mapping. 16 pages
; are four rows of a 4096-pixel, 32 bpp picture. The mapping was 256 MiB on
; both Radeons measured, and a range for it is looked for from that size
; down. One of 16 MiB or more right behind is taken to be the mapping:
; DirectDraw's own heap, which can also land there, reserves 1 MiB.
V9X_HEADROOM_PAGES      equ 10h
V9X_HEADROOM_BYTES      equ V9X_HEADROOM_PAGES * 1000h
V9X_HEADROOM_FIND_MAX   equ 10000h      ; pages, 256 MiB
V9X_HEADROOM_FIND_MIN   equ 1000h       ; pages, 16 MiB
V9X_HEADROOM_MAPPING    equ 01000000h   ; bytes
V9xHeadroomLinear       dd 0
; _PageQuery's answer, a MEMORY_BASIC_INFORMATION; two of its fields.
V9xHeadroomQuery        dd 7 dup (0)
V9X_HEADROOM_Q_BYTES    equ 1ch
V9X_HEADROOM_Q_SIZE     equ 0ch         ; mbi_RegionSize
V9X_HEADROOM_Q_STATE    equ 10h         ; mbi_State
V9X_HEADROOM_COMMITTED  equ 1000h       ; MEM_COMMIT

IFDEF V9X_R128_MMIO
; ATI Rage 128: the 16 KiB register BAR (BAR2, two copies of the 8 KiB
; register file), mapped once for the 2D engine. 0F00h is the register
; file's read-only copy of configuration space, whose low word is the
; vendor (Rage 128 PRO RRG Table 2-1; read on A8U4I5,
; docs\decisions\2026-10-22-rage128-register-probe.md).
V9X_R128_MMIO_BYTES     equ 00004000h
V9X_R128_PCI_COPY       equ 00000f00h
V9X_R128_VENDOR_ATI     equ 1002h
V9xR128MmioBase   dd 0
V9xR128MmioLinear dd 0
; The CCE ring's pages in the chipset's AGP aperture, reserved and
; committed once a boot through the VMM's GART services and never released:
; the card may still hold the address. 64 KiB of ring and one page behind it
; for the wrap mirror (include\velocity9x\r128_ring.h). Write-combined as
; ATI's mini-VDD asks for them - reserve PG_WRITECOMBINED, commit with
; flags 0; VGARTD refuses a write-combined commit - since an uncached ring
; cost 60 cycles a dword, 27% of a 3DMark 2000 run, and this mapping 5.3
; (R128CCE /time, A8U4I5 boot 544). The HAL drains the CPU's
; write-combining buffers before it moves the write pointer.
; Behind the ring and its mirror page, 512 KiB of vertex area for indexed
; primitives (V9X_R128_RING_RESERVE_BYTES in r128_ring.h, which this size
; must match): 17 + 128 pages. The size reported is the whole reservation.
V9X_R128_RING_BYTES     equ 00091000h
V9X_R128_RING_PAGES     equ 145
V9xR128RingLinear dd 0
V9xR128RingBus    dd 0

; ATI Radeon X1200 IGP (RS690): the 64 KiB register BAR (BAR2), mapped once
; for the 2D engine. No configuration copy at 0F00h on this chip, so the
; identity check is CONFIG_MEMSIZE (00F8h, bytes; 08000000h on M-GB8KRE,
; docs\decisions\2026-11-04-rs690-register-probe.md).
V9X_RS690_MMIO_BYTES    equ 00010000h
V9X_RS690_CONFIG_MEMSIZE equ 000000f8h
V9X_RS690_MEMSIZE_MAX   equ 20000000h
V9xRs690MmioBase   dd 0
V9xRs690MmioLinear dd 0

; AMD Evergreen (Cedar): the 128 KiB register BAR and the driver's VRAM
; window, BAR0 + 240 MiB, 4 MiB (V9XMINI_FN_EG_MAP in V9XMAPI.INC): the DMA
; ring, then the CP's ring, shaders and vertex arena (eg_3d.h,
; V9X_EG_WINDOW_*). It ends at 244 MiB, inside the 256 MiB minimum below.
; CONFIG_MEMSIZE is in MiB on Evergreen (Linux evergreen_mc_init); 1024 on
; M-BXMFA8 (docs\decisions\2026-10-26-cedar-register-probe.md). The R6xx
; HD 2600 XT keeps the register at the same offset in bytes (r600_mc_init):
; 10000000h on M-NZHWBR (docs\decisions\2026-11-13-rv630-register-probe.md).
; The HD 6250 (Palm), an Evergreen, counts bytes too: evergreen_mc_init's
; "size in bytes on fusion".
; EG_MAP takes either; the two ranges cannot meet, as a MiB count stays at
; or below 4096 and a byte count at or above 256 MiB. Its register BAR is
; 64 KiB; the 128 KiB mapped here past it is never read.
V9X_EG_MMIO_BYTES       equ 00020000h
V9X_EG_RING_OFFSET      equ 0f000000h
V9X_EG_RING_BYTES       equ 00400000h
V9X_EG_BAR0_ALIGN       equ 0fffffffh
V9X_EG_CONFIG_MEMSIZE   equ 00005428h
V9X_EG_MEMSIZE_MIN_MIB  equ 256
V9X_EG_MEMSIZE_MAX_MIB  equ 4096
V9X_R6_MEMSIZE_MIN      equ 10000000h
V9X_R6_MEMSIZE_MAX      equ 40000000h
V9xEgMmioBase   dd 0
V9xEgMmioLinear dd 0
V9xEgBar0       dd 0
V9xEgRingLinear dd 0

; AMD Carrizo: the 256 KiB register BAR (BAR5) and the driver's window into
; the carve-out, BAR0 + 240 MiB, 4 MiB (V9XMINI_FN_VI_MAP in V9XMAPI.INC):
; the SDMA ring (vi_sdma.h, V9X_VI_RING_WINDOW_*). CONFIG_MEMSIZE is in MiB
; there too; 512 on M-XP7053. Its ceiling is 16384, not Evergreen's 4096:
; the FirePro W9000 (Tahiti) has 6 GiB and the W7000 (Pitcairn) 4 GiB
; (their VBIOS strings, GitHub issue 15). The check is there to refuse a
; window that decodes nothing, which reads FFFFFFFFh, and still does; the
; count is not used for anything else, as the heap and ring windows lie in
; BAR0's first 256 MiB whatever the size.
V9X_VI_MMIO_BYTES       equ 00040000h
V9X_VI_RING_OFFSET      equ 0f000000h
V9X_VI_RING_BYTES       equ 00400000h
V9X_VI_MEMSIZE_MAX_MIB  equ 16384
V9xViMmioBase   dd 0
V9xViMmioLinear dd 0
V9xViBar0       dd 0
V9xViRingLinear dd 0

; AMD Cezanne: the 512 KiB register BAR (BAR5) and the same window as
; Carrizo's (V9XMINI_FN_SOC15_MAP in V9XMAPI.INC). RCC_CONFIG_MEMSIZE, in
; MiB, is NBIO 7's, at 378Ch; 512 on M-VEYK4N.
V9X_SOC15_MMIO_BYTES    equ 00080000h
V9X_SOC15_CONFIG_MEMSIZE equ 0000378ch
V9xSoc15MmioBase   dd 0
V9xSoc15MmioLinear dd 0
V9xSoc15Bar0       dd 0
V9xSoc15RingLinear dd 0
ENDIF

IFDEF V9X_SIS_MMIO
; SiS 6326: the 64 KiB MMIO register window (BAR1), mapped once for the 2D
; engine. 82A8h is the engine's queue-status / command dword
; (docs\specifications\sis6326-registers.md section 5.1).
V9X_SIS_MMIO_BYTES      equ 00010000h
V9X_SIS_2D_CMD_STATUS   equ 000082a8h
V9xSisMmioBase   dd 0
V9xSisMmioLinear dd 0
ENDIF

IFDEF V9X_MGA_MMIO
; Matrox Millennium (MGA-2064W, BAR0) and Millennium II (MGA-2164W, BAR1): the
; 16 KiB control aperture, MGABASE1, mapped once for the drawing engine. 1E14h is STATUS (MGA-1064SG specification p.4-74).
V9X_MGA_MMIO_BYTES      equ 00004000h
V9X_MGA_STATUS          equ 00001e14h
V9xMgaMmioBase   dd 0
V9xMgaMmioLinear dd 0
ENDIF

IFDEF V9X_NV3_MMIO
; NVIDIA RIVA 128 (NV3): BAR0, all 16 MiB, mapped once for the 2D engine
; (V9XMINI_FN_NV3_MMIO_MAP in V9XMAPI.INC). PMC_BOOT_0 is BAR0 + 0, chip in
; bits 19:16 (envytools pmc.rst).
V9X_NV3_MMIO_BYTES      equ 01000000h
V9X_NV3_PMC_BOOT_0      equ 00000000h
V9X_NV3_BOOT_CHIP_MASK  equ 000f0000h
V9X_NV3_BOOT_CHIP_NV3   equ 00030000h
; The same service maps BAR0 for the GT218 (GeForce 210), whose 2D engine
; also needs all 16 MiB (Michael's choice, 2026-11-14: widen this check
; rather than add a second service). From NV10 on PMC_BOOT_0 holds the
; chipset in bits 28:20; A8h is the GT218, 0A8280B1h on M-BXMFA8
; (docs\decisions\2026-11-11-gt218-register-probe.md). That value's bits
; 19:16 are 2, so it cannot pass as chip 3.
V9X_NV50_BOOT_CHIPSET_MASK  equ 1ff00000h
V9X_NV50_BOOT_CHIPSET_GT218 equ 0a800000h
; The G96 (GeForce 9500 GT), 096000C1h on M-Z2T02D
; (docs\decisions\2026-11-28-g96-register-probe.md); bits 19:16 are 0.
V9X_NV50_BOOT_CHIPSET_G96   equ 09600000h
; The G92 (GeForce 9800 GT): nouveau's nv92_chipset; no card read yet, and
; its bits 19:16, which must not read as chip 3, are unknown.
V9X_NV50_BOOT_CHIPSET_G92   equ 09200000h
; The NV34 (GeForce FX 5200), 034200B1h on M-28DFMK, same chipset field
; (docs\decisions\2026-12-06-nv34-register-probe.md); bits 19:16 are 2.
V9X_NV50_BOOT_CHIPSET_NV34  equ 03400000h
; The GF108 (GeForce GT 630), 0C1000A1h on M-WR8B90
; (docs\decisions\2026-12-27-gf108-register-probe.md); bits 19:16 are 0.
; Only its memory size is read through the window.
V9X_NV50_BOOT_CHIPSET_GF108 equ 0c100000h
; The GA102 (GeForce RTX 3080), 0B72000A1h on M-Y594FB, chipset 172h
; (docs\decisions\2026-12-27-ga102-register-probe.md); bits 19:16 are 0.
V9X_NV50_BOOT_CHIPSET_GA102 equ 17200000h
V9xNv3MmioBase   dd 0
V9xNv3MmioLinear dd 0
; The GA102's 3D memory and the buffer its processors read files from
; (V9XMINI_FN_GA102_3D_MAP). The numbers are velocity9x\ga102_start.h's.
V9X_GA102_3D_OFFSET     equ 08000000h
V9X_GA102_3D_BYTES      equ 01100000h    ; V9X_GA102_3D_MAPPED_BYTES
V9X_GA102_BAR1_ALIGN    equ 0fffffffh    ; 256 MiB on M-Y594FB
V9X_GA102_BUFFER_PAGES  equ 50h          ; V9X_GA102_BUFFER_BYTES
V9X_GA102_PAGE_MAX      equ 0fffffh      ; page numbers below 4 GiB
V9X_GA102_RECORD        equ 0f000h
V9X_GA102_RECORD_MAGIC  equ 44334147h
V9X_GA102_PAGES         equ 10000h       ; the page list, and its most entries
V9X_GA102_PAGES_MAX     equ 10000h       ; 256 MiB
V9xGa102Bar1     dd 0
V9xGa102Video    dd 0
V9xGa102Buffer   dd 0
V9xGa102Physical dd 0
ENDIF

IFDEF V9X_VM_POOL
; VMware SVGA3D's block of guest RAM (V9XMINI_FN_VM_POOL in V9XMAPI.INC).
V9X_VM_POOL_BYTES_MAX   equ 08000000h
V9X_VM_POOL_PAGE_MAX    equ 0fffffh      ; page numbers below 4 GiB
V9xVmPoolLinear   dd 0
V9xVmPoolPhysical dd 0
V9xVmPoolBytes    dd 0
V9xVmPoolDemand   dd 32 dup (0)          ; DemandInfoStruc and its reserve
ENDIF

IFDEF V9X_TDFX_MMIO
; 3dfx VSA-100: BAR0's engine registers, mapped once for the 2D and 3D
; engines. The window starts at the 2D block, BAR0 + 100000h (Napalm spec
; section 4), whose offset 0 is the status register's alias (section
; 7.2.1), and runs through the 3D block at + 100000h to the end of TMU0's
; registers (chip field 2, + 800h; section 8 p.81).
V9X_TDFX_2D_OFFSET      equ 00100000h
V9X_TDFX_MMIO_BYTES     equ 00101000h
V9X_TDFX_BAR0_ALIGN     equ 01ffffffh
V9X_TDFX_2D_STATUS      equ 00000000h
V9xTdfxMmioBase   dd 0
V9xTdfxMmioLinear dd 0
; BAR0's first 32 MiB, mapped once for Glide's EXT_HWC GETLINEARADDR.
V9X_TDFX_BAR0_MAP_BYTES equ 02000000h
V9X_TDFX_INIT_STATUS    equ 00000000h
V9xTdfxBar0Base   dd 0
V9xTdfxBar0Linear dd 0
; BAR1's first 32 MiB, the framebuffer from byte 0, mapped once for the same
; call; BAR1 is 128 MiB on every measured board, so 128 MiB aligned.
V9X_TDFX_BAR1_MAP_BYTES equ 02000000h
V9X_TDFX_BAR1_ALIGN     equ 07ffffffh
V9xTdfxBar1Base   dd 0
V9xTdfxBar1Linear dd 0
ENDIF

IFDEF V9X_INTEL_MMIO_FINGERPRINT
; Intel Haswell (Gen7.5) BCS ring, HSW_ENGINE_OPEN/CLOSE. Separate from every
; Gen3 variable below: none of the Gen3 paths runs on Haswell, and nothing
; here runs on Gen3. Values are B1's (docs\decisions\2026-10-17-haswell-
; phase-b1-bcs-ring.md) and must match include\velocity9x\intel_hsw.h.
V9X_HSW_MMIO_BYTES      equ 00200000h
V9X_HSW_GTT_OFFSET      equ 00200000h
V9X_HSW_GTT_BYTES       equ 00200000h
V9X_HSW_BAR0_ALIGN      equ 003fffffh
; Phase F2: 128 KB, the RCS ring at +2000h (intel_hsw.h has the layout);
; 256 KB since hardware T&L step 4, for the vertex kernels and T&L data.
; Where the reserve sits is the display driver's, passed to HSW_ENGINE_OPEN
; in ESI since 2026-10-20 (docs\plans\intel-haswell-heap-beyond-16-mib.md);
; it was a fixed 1800000h. 320 KB since pixel shaders step 5b, for the PS
; kernel cache at 40000h.
; 2368 KB since 2026-12-17: sixteen render draw slots (intel_hsw_pipe.h).
V9X_HSW_RESERVE_BYTES   equ 00250000h
V9X_HSW_RESERVE_PAGES   equ 592
V9X_HSW_RCS_RING_OFF    equ 2000h
V9X_HSW_RESERVE_ALIGN   equ 0000ffffh
V9X_HSW_STOLEN_RSVD     equ 001082c0h
V9X_HSW_STATUS_OFF      equ 00001000h
V9X_HSW_STOLEN_MASK     equ 0fff00000h
V9X_HSW_PTE_MASK        equ 0fffff7f1h
V9X_HSW_CPU_PATTERN     equ 5a5aa5a5h
V9X_HSW_FW_REQUEST      equ 0000a188h
V9X_HSW_FW_ACK          equ 00130044h
V9X_HSW_FW_SET          equ 00010001h
V9X_HSW_FW_CLEAR        equ 00010000h
V9X_HSW_FW_POLLS        equ 100000
V9X_HSW_BCS_TAIL        equ 00022030h
V9X_HSW_BCS_HEAD        equ 00022034h
V9X_HSW_BCS_START       equ 00022038h
V9X_HSW_BCS_CTL         equ 0002203ch
V9X_HSW_RCS_TAIL        equ 00002030h
V9X_HSW_RCS_HEAD        equ 00002034h
V9X_HSW_RCS_START       equ 00002038h
V9X_HSW_RCS_CTL         equ 0000203ch
V9X_HSW_CTL_ONE_PAGE    equ 00000001h
V9X_HSW_CTL_CHECK       equ 001ff001h
; HDMI audio (HSW PRM Vol 2c). PIPE_DDI_FUNC_CTL_A: bit 31 enable, 30:28 the
; port (0 none, 1-3 DDI B-D), 26:24 the mode (0 HDMI, 1 DVI, 2-3 DisplayPort,
; 4 FDI, the VGA output). AUD_PIN_ELD_CP_VLD: bit 2 is Audio Output Enable A,
; per transcoder and not per port.
V9X_HSW_DDI_FUNC_A      equ 00060400h
V9X_HSW_DDI_FUNC_ROUTE  equ 87000000h   ; enable and mode
V9X_HSW_DDI_FUNC_HDMI   equ 80000000h   ; enabled, HDMI
V9X_HSW_DDI_FUNC_PORT   equ 70000000h
V9X_HSW_AUD_PIN         equ 000650c0h
V9X_HSW_AUD_OUTPUT_A    equ 00000004h
; Ivy Bridge's MT forcewake (V9X_HSW_CHIP_IVYBRIDGE), from i915's Ivy Bridge
; init (intel_uncore.c) as measured on W9QI4E14
; (docs\decisions\2026-10-21-ivybridge-gt-forcewake.md): request A188h as
; on Haswell, acknowledge at 130040h, the legacy request A18Ch cleared and
; every MT thread bit cleared before bit 0 is asked for.
V9X_IVB_FW_ACK          equ 00130040h
V9X_IVB_FW_LEGACY       equ 0000a18ch
V9X_IVB_ECOBUS          equ 0000a180h
V9X_IVB_FW_CLEAR_ALL    equ 0ffff0000h
V9X_IVB_THREAD_STATUS   equ 0013805ch
V9X_IVB_THREAD_MASK     equ 7
; Sandy Bridge's forcewake (V9X_HSW_CHIP_SANDYBRIDGE), i915's Gen6 pair
; (intel_uncore.c, the GRAPHICS_VER == 6 branch): FORCEWAKE A18Ch is the
; request, FORCEWAKE_ACK 130090h the acknowledge, with Ivy Bridge's reset,
; masked values and thread-status wait. Measured on M-NZHWBR
; (docs\decisions\2026-11-19-sandybridge-read-only-mmio.md).
V9X_SNB_FW_REQUEST      equ 0000a18ch
V9X_SNB_FW_ACK          equ 00130090h
V9xHswMmioBase    dd 0
V9xHswMmioLinear  dd 0
V9xHswGttLinear   dd 0
V9xHswRegionBase  dd 0
V9xHswRegionLinear dd 0
V9xHswOpen        dd 0
; The reserve the rings were opened at, and the one the caller asked for.
V9xHswReserveOffset dd 0
V9xHswRequestOffset dd 0
; The chip the open was asked for (EDI), its request and acknowledge
; registers, and whether the acknowledge was set when the open found it (Ivy
; Bridge and Sandy Bridge; the release puts it back).
V9xHswChip        dd 0
V9xHswFwRequest   dd V9X_HSW_FW_REQUEST
V9xHswFwAck       dd V9X_HSW_FW_ACK
V9xHswFwEntryHeld dd 0

; Intel Gen3 Phase 1: one fixed read-only allowlist, captured twice. The BAR is
; supplied from a fresh PCI config read by the display driver on each enable;
; this layer owns the physical mapping and never writes through it.
V9X_I9XX_MMIO_BYTES equ 00080000h
V9xI9xxMmioBase   dd 0
V9xI9xxMmioLinear dd 0
V9xI9xxValid      dw 0
V9xI9xxOffsets dd 00002020h, 00002030h, 00002034h, 00002038h
                dd 0000203ch, 00002080h
                dd 00070008h, 00060000h, 0006000ch, 0006001ch
                dd 00070180h, 00070184h, 00070188h
                dd 00071008h, 00061000h, 0006100ch, 0006101ch
                dd 00071180h, 00071184h, 00071188h
V9xI9xxFirst  dd V9X_I9XX_SNAPSHOT_DWORDS dup (0)
V9xI9xxSecond dd V9X_I9XX_SNAPSHOT_DWORDS dup (0)

; Intel Gen3 Phase 2: BAR3 is a separate 256-KiB, 65536-entry GTT. Keep no
; table copy in the VxD: hash two complete passes, then serve four live PTEs
; per query so the Win16 side can stream the binary artefact.
V9X_I9XX_GTT_BYTES equ 00040000h
V9X_I9XX_GTT_CHUNKS equ V9X_I9XX_GTT_ENTRY_COUNT / V9X_I9XX_GTT_CHUNK_DWORDS
V9xI9xxGttBase    dd 0
V9xI9xxGttLinear  dd 0
V9xI9xxGttHashA   dd 0
V9xI9xxGttHashB   dd 0
V9xI9xxGttValid   dw 0

; Phase 3 retains a bounded chronological journal in locked VxD storage.
; Once full it stops rather than overwriting the cold-boot baseline; Dropped
; makes an incomplete matrix impossible to mistake for a complete one.
V9xI9xxEventOffsets dd 00002020h, 00002030h, 00002034h, 00002038h
                     dd 0000203ch, 00002080h
                     dd 00002000h, 00002004h, 00002008h, 0000200ch
                     dd 00002010h, 00002014h, 00002018h, 0000201ch
; Gen4 (GM965): the same eight fence slots, FENCE_REG_965 0-3 lo/hi at 3000h
; (Linux 6.6 i915_reg.h). Neither i915 nor the 965 PRM names 2000h-201Ch on
; that part, so this journal, which also runs from DPMS calls at ring 0,
; does not read them there. Chosen when the GTT the display driver hands
; over is BAR0 + 512 KiB, which is where datasheet 316273 21.1.10 puts the
; Gen4 GTT; on Gen3 the GTT is BAR3, a BAR of its own. Gen5 (Ironlake) is
; chosen too: i915_reg.h has only FENCE_REG_965 at 3000h before
; FENCE_REG_GEN6 at 100000h, and the Gen5 GTT is at BAR0 + 2 MiB (Linux 6.6
; intel-gtt.c, i9xx_setup()).
V9X_I9XX_GEN5_GTT_OFFSET equ 00200000h
V9xI9xxEventOffsetsGen4 dd 00002020h, 00002030h, 00002034h, 00002038h
                         dd 0000203ch, 00002080h
                         dd 00003000h, 00003004h, 00003008h, 0000300ch
                         dd 00003010h, 00003014h, 00003018h, 0000301ch
V9xI9xxGttInBar0    dw 0
V9xI9xxEventRecords dd V9X_I9XX_EVENT_MAX * V9X_I9XX_EVENT_DWORDS dup (0)
V9xI9xxEventCount   dw 0
V9xI9xxEventDropped dw 0
V9xI9xxEventBusy    dw 0
V9xI9xxEventResult  dw 0
V9xI9xxEventKind    dd 0
V9xI9xxEventContext dd 0

; Phase 4 staging has a physical-RAM write path but no register write path.
; The single tested machine's reserve is fixed here; a moved BSM refuses.
V9xI9xxRingLinear   dd 0
; The GMADR base the runtime ring open mapped V9xI9xxRingLinear through.
; Zero when an armed path mapped it, which composes the netbook's constant.
V9xI9xxRingGmadr    dd 0
; The reserve offset the runtime ring open mapped and started the ring at.
; Zero when an armed path mapped it, at V9X_I9XX_RESERVE_OFFSET.
V9xI9xxRingReserve  dd 0

; The read-only reserve hash (API v7). It keeps its OWN mapping, separate
; from the staging one, for two reasons: it must work in a build with no
; executor compiled in at all, and a mapping that is never used to write
; cannot be confused with one that is. Mapped once, on first use.
V9xI9xxHashLinear   dd 0

; Phase 5 staging state. TWO counters and two ring regions, so a Phase 4
; dword can never land in a Phase 5 slot, and the two streams cannot
; overlap in the ring even if a counter were wrong.
V9xI9xxP5Staged     dw 0
V9xI9xxStagePhase   dd 0
; Which phase the CURRENT execute call belongs to, derived from its step
; number. Staging was made phase-aware - two tables, two counters, two ring
; regions - and execute was not: it checked Phase 4's staged count and Phase
; 4's CRC whatever step it was given, so a Phase 5 step could only ever refuse
; with failure 6. Measured on the netbook 2026-09-15.
V9xI9xxExecPhase    dd 0
; Phase 6 scene staging and execution.
;
; ONE staged counter, not one per scene, because scenes are staged and
; executed strictly one at a time. What replaces the per-phase counter as the
; safety property is V9xI9xxSceneStagedFor: the counter records WHICH scene it
; belongs to, and execute refuses unless the scene it was asked for is the one
; that was staged. A count alone would let scene 2 execute against scene 3's
; staging if a caller skipped a step.
;
; Both start at -1 rather than 0, so "nothing staged" is distinguishable from
; "scene 0 staged". Zero would have made a missing select look like a valid
; one, which is the class of defect the phase selector already exists for.
V9xI9xxSceneStagedFor dd 0ffffffffh
V9xI9xxSceneStaged  dd 0
V9xI9xxExecScene    dd 0ffffffffh
V9xI9xxStageTable   dd 0
V9xI9xxStageBound   dd 0
V9xI9xxStageRingOff dd 0
V9xI9xxHashFail     dd 0
V9xI9xxHashPassA    dd 0
V9xI9xxHashPassB    dd 0
V9xI9xxRingStaged   dw 0
V9xI9xxRingResult   dw 0
; The Intel Phase 4 and Phase 5 arm tables, their CRCs and the reserve
; offsets, rendered from the compiled C builders in src\chipsets\intel by
; scripts\gen-intel-3d-stream.ps1. It is included HERE rather than with
; the contract includes at the top because it emits data and must land in
; this segment. Hand-maintained copies of these numbers drifted three ways
; at the Phase 5 layout move; this is the fix.
include i9xx3d.inc

; The reserve's physical address is the GMADR base plus the GENERATED
; offset. The base is a PCI BAR value measured on the one tested machine
; and cannot come from the C builders; the offset can and does, so the two
; halves cannot drift apart. Every ARMED path that maps the reserve composes
; it here rather than spelling a literal; the runtime ring open adds the same
; offset to the GMADR its caller read, since the base is not the same on a
; 915GM.
V9X_I9XX_GMADR_BASE         EQU 0d0000000h
V9X_I9XX_RESERVE_PHYS       EQU V9X_I9XX_GMADR_BASE + V9X_I9XX_RESERVE_OFFSET
V9X_I9XX_RESERVE_BYTES_TOTAL EQU 000100000h
V9X_I9XX_RESERVE_DWORDS     EQU V9X_I9XX_RESERVE_BYTES_TOTAL / 4
; Phase 5 stages its stream 4 KiB into the ring, clear of the ten dwords
; Phase 4 stages at offset zero. Disjoint regions as well as disjoint
; tables and counters: three independent reasons the two streams cannot
; be confused, because one is not enough for something that feeds a GPU
; command parser.
V9X_I9XX_P5_RING_OFFSET     EQU 000001000h

; Every existing reference keeps working through this alias, and the
; table itself has exactly one definition.
V9xI9xxRingExpected EQU V9xI9xxPhase4Table
V9xI9xxRingDiagOffsets dd 00002088h, 0000208ch, 00002090h
                        dd 000020c8h, 000020b0h, 000020b4h, 000020b8h
                        dd 0000203ch, 00002038h
V9xI9xxRingStep     dw 0
V9xI9xxRingPoison   dw 0
V9xI9xxRingBusy     dw 0
V9xI9xxRingWant     dd 0
V9xI9xxRingHead     dd 0
V9xI9xxRingTail     dd 0
V9xI9xxRingStartMs  dd 0
V9xI9xxRingElapsed  dd 0
V9xI9xxRingPolls    dd 0
V9xI9xxRingFailure  dd 0
V9xI9xxRingStageFail dd 0
V9xI9xxRingStageRead dd 0
V9xI9xxRingExecStep dd 0
V9xI9xxRingExecCrc  dd 0
ENDIF

; Real-mode segment of the V86 scratch the BIOS fills in, or 0 if it could not
; be had. Allocated at init and never freed.
V9xVbeBufSeg    dw 0
; The client BX for the next V9xMini_Vbe_Call. Parked here because EBX is
; taken by Get_Cur_VM_Handle inside the call itself.
V9xVbeCallBx    dw 0
; The client DX for the next V9xMini_Vbe_Call: zero for every call but the
; 4F15h read of EDID block 1, which names the block there (VBE/DDC 1.1,
; function 01h: DX = block number). Put back to zero after that one call.
V9xVbeCallDx    dw 0
; The client BX the last V9xMini_Vbe_Call came back with. 4F03h returns the
; current mode there and nothing else uses it, which is how the sweep learns
; the mode it has to put back.
V9xVbeCallRetBx dw 0
; The sweep's own state. Declared whether or not the sweep is assembled in, so
; the data segment does not change shape between the two builds.
V9xVbeSwept     dw 0
V9xVbeEntryMode dw 0
; The card's total video memory, as the display driver reported it through
; VDD_REGISTER_DISPLAY_DRIVER_INFO, and 0 until it does.
;
; This is the only route by which a chip-agnostic mini-VDD can know the size:
; it cannot read it off an unknown chip, and the driver above it already
; establishes it from 4F00h or from a family's own hook before it registers.
; GET_TOTAL_VRAM_SIZE hands it to the main VDD, which is what lets the VDD
; reserve an off-screen area for itself - measured as reserving nothing at all
; while these two callbacks were missing. See
; docs\decisions\2026-08-29-dos-box-exit-tier0.md.
V9xTotalVramBytes dd 0
; One-shot latch for the size query's trace line.
V9xVramAsked    dw 0

; INT 10h mode sets the guard has kept from the video BIOS since boot. Read
; out by the -IoTrace readout; nothing else reports it.
V9xInt10GuardCount dd 0
; Of those, how many ran later, once their VM owned the CRTC.
V9xInt10DeferredCount dd 0
; Each VM's deferred mode set, in its control block: a word, the AX to run or
; 0 for none, then the BIOS data area's mode byte as it was when the set was
; skipped, then 1 while V9xMini_Int10_Focus_Event is scheduled for the VM.
; _Allocate_Device_CB_Area's offset; 0 = no block, no deferral.
V9X_INT10_CB_BDA_MODE equ 2
V9X_INT10_CB_EVENT    equ 3
IFDEF V9X_INTEL_MMIO_FINGERPRINT
; Per-VM state for the observed page sequence. VMM zeroes this on VM creation.
HDF_LENGTH  equ 4
HDF_EXPECT  equ 5
HDF_PENDING equ 6
HDF_LIVE    equ 7
HDF_NESTED  equ 8
HDF_PAGES   equ 9
HDF_FRAME   equ 12
V9X_INT10_CB_BYTES equ 16
ELSE
V9X_INT10_CB_BYTES equ 4
ENDIF
V9xInt10CbOffset dd 0
IFDEF V9X_NV_DOS_TEXT
; 1 when the video BIOS is NVIDIA's, so that a full-screen DOS box needs its
; font loaded again on every trip; see V9xMini_Nv_Load_Font.
V9xNvDosText    db 0
ENDIF

IFDEF V9X_INTEL_MMIO_FINGERPRINT
; 1 when 00:02.0 is a G4x part (GM45 2A42, G45 2E22, Q45 2E12, G41 2E32):
; its ring is brought up by V9xMini_I9xx_Ring_Open's stopped, checked and
; retried sequence (GitHub PR 77, docs\decisions\
; 2026-12-22-gm45-ring-head-reset.md). Set by the INT 10h guard's PCI read,
; so a -NoInt10Guard diagnostic build brings every ring up the plain way.
V9xGm45RingTarget db 0
; Standard 8-bit packed-pixel VBE modes on Haswell.
; Each Pipe A source-size value is (width - 1) << 16 | (height - 1).
V9xHswDosTarget db 0
align 4
HDF_MODES equ 4
V9xHswDosPipeSize dd 027f01dfh, 031f0257h, 03ff02ffh, 04ff03ffh
V9xHswDosModeValid dd 0                  ; bit per validated ModeInfoBlock
V9xHswDosModeInfo db (HDF_MODES * 256) dup (0)
V9xHswDosDisplay dd 0       ; BAR0 + 60000h, Pipe A and primary plane A
V9xHswDosFlips dd 0
V9xHswDosWaits dd 0
V9xHswDosCompleted dd 0
ENDIF
IFDEF V9X_IO_TRACE
; -IoTrace also finds the display adapter and traps its I/O BARs: the first
; PCI function of class 030000h (VGA-compatible) with I/O decoding on. Bus 0
; to 15 covers an IGD, an AGP card behind its bridge, and a PCIe card a few
; bridges down; six BARs per PCI 2.1 type-0 header. That is how a DOS VM's
; video BIOS was caught reprogramming an Intel display through its I/O BAR
; (docs\decisions\2026-10-23-a-dos-vm-reprograms-the-gma-through-its-io-
; bar.md), and how the same is looked for on another chip.
;
; Keep these contiguous and in this order: the readout copies them as one
; block after the trace's own four counters.
V9X_ADAPTER_BUS_MAX equ 16
V9X_IOBAR_MAX       equ 6
V9X_ADAPTER_DWORDS  equ 5 + 2 * V9X_IOBAR_MAX
V9xAdapterPciAddr dd 0         ; config address of the adapter, 0 = none found
V9xIoBarCount    dd 0          ; I/O BARs recorded below
V9xIoBarBase     dd V9X_IOBAR_MAX dup (0)
V9xIoBarSize     dd V9X_IOBAR_MAX dup (0)
V9xIoBarIntelPair dd 0         ; an Intel IGD's MMIO_INDEX/MMIO_DATA pair, or 0
V9xIoBarGuardCopy dd 0         ; V9xInt10GuardCount at the readout
V9xIoBarDeferredCopy dd 0      ; V9xInt10DeferredCount at the readout
; -IoTrace: port I/O traps on the 8514/A register file, V86 VMs only.
;
; Instrument for docs\issues\2026-09-06-dos-box-doubles-the-desktop-on-
; physical-trio64.md. A windowed DOS box on a physical Trio64 rewrites the
; visible framebuffer at twice its stride, more readily once the engine ports
; have been touched from ring 3. The only actors with the framebuffer in reach
; are the DOS VM's real video BIOS, whose non-VGA port writes the main VDD does
; not trap, and the main VDD itself at ring 0. Trapping the engine ports for
; V86 VMs and logging every access - value, direction, width, VM - says which:
; a log with the BIOS driving the engine names the first, an empty log across
; a doubling names the second. Every access is passed through unchanged, in
; its original width, so the trace does not alter what it observes.
;
; The System VM is exempted with Disable_Local_Trapping at Sys_VM_Init, so the
; display driver's own port I/O never enters the handler. Ring-0 I/O is never
; trapped by the VMM at all, which is why an empty log is informative.
;
; Every port of the display adapter's I/O BARs is trapped as well (see the
; adapter record above), for the DOS-VM display fault on Intel GMA. 4096
; entries: one BIOS mode set is hundreds of index/data pairs.
V9X_IOTRACE_ENTRIES equ 4096
V9X_IOTRACE_PORTS   equ 21
; Ports trapped per I/O BAR at most. GMA's is 8, Mach64 and Rage 128's 256.
V9X_IOTRACE_BAR_PORTS_MAX equ 256
; The readout header: these four, then the adapter record.
V9X_IOTRACE_COUNTER_DWORDS equ 4
V9xIoTraceCount  dd 0          ; accesses seen, including those not logged
V9xIoTraceNext   dd 0          ; next log slot, saturates at ENTRIES
V9xIoTraceInstalled dd 0       ; ports whose handler installed
V9xIoTraceSysVmOff dd 0        ; ports whose System-VM trapping was disabled
; Three dwords per entry: VM handle; type in the high word and port in the
; low; the value written, or the value read back.
V9xIoTraceLog    dd V9X_IOTRACE_ENTRIES * 3 dup (0)
; The 8514/A register file at its ..E8H stride, plus the two pixel transfer
; ports. Word ports; the handler passes any width through.
V9xIoTracePorts  dw 042e8h, 046e8h, 04ae8h, 082e8h, 086e8h, 08ae8h, 08ee8h
                 dw 092e8h, 096e8h, 09ae8h, 09ee8h, 0a2e8h, 0a6e8h, 0aae8h
                 dw 0aee8h, 0b2e8h, 0b6e8h, 0bae8h, 0bee8h, 0e2e8h, 0e2eah
ENDIF
IFDEF V9X_ADVFUNC_SHIELD
; V86 writes to ADVFUNC_CNTL swallowed since boot. Not read out by anything
; yet; the -IoTrace build's log is the instrument that counts them.
V9xAdvFuncShieldCount dd 0
ENDIF

; The Intel panel-mode patch (V9xMini_Vbios_Patch): the SYSTEM.INI records the
; 16-bit driver planned (include\velocity9x\vbios_panel.h), as parsed, and the
; serial line for each outcome. VbiosPanelPatch carries the 18-byte
; descriptor; VbiosPanelHeader, written for a blank slot only, the slot's
; 8-byte header in the same layout. V9xVbiosLen is the byte count of the one
; being applied; V9xVbiosApplied says whether it went in (or was there).
V9X_VBIOS_MAX_BYTES    equ 26           ; the longest record's bytes
V9xVbiosSection  db 'Velocity9x', 0
; SYSTEM.INI's [Velocity9x] DebugOutput (include\velocity9x\debug_switch.h):
; 0 silences V9xMini_Serial_Write. Read first thing in Dynamic_Init, which
; is before the first line is sent.
V9xDebugKey      db 'DebugOutput', 0
                 align 4
V9xDebugOutput   dd 1
V9xVbiosKey      db 'VbiosPanelPatch', 0
V9xVbiosHeaderKey db 'VbiosPanelHeader', 0
V9xVbiosTimingKey db 'VbiosTimingPatch', 0
V9xVbiosDtdKey   db 'VbiosTimingDtd', 0
V9xVbiosLimitKey db 'VbiosTimingLimit', 0
V9xVbiosEdidKey  db 'VbiosEdidPatch', 0
V9xVbiosModesKey db 'VbiosPanelModes', 0
; nv_vbios.h's five, in the order they are written.
V9xVbiosNvPitch8Key db 'VbiosNvPitch8', 0
V9xVbiosNvPitch16Key db 'VbiosNvPitch16', 0
V9xVbiosNvPitch32Key db 'VbiosNvPitch32', 0
V9xVbiosNvCrtcKey db 'VbiosNvCrtc', 0
V9xVbiosNvSizeKey db 'VbiosNvSize', 0
V9xVbiosLen      dd 0
V9xVbiosApplied  dd 0
V9xVbiosSlotMode dd 0                        ; its first VBE number, 0 for none
V9xVbiosOffset   dd 0
V9xVbiosPam      dd 0
V9xVbiosRw       dd 0
V9xVbiosSavedPam dd 0
; The AMD write's saved state (V9xMini_Vbios_Amd_Write).
V9xVbiosAmdOk    dd 0
V9xVbiosAmdCr0   dd 0
V9xVbiosAmdSysLow dd 0
V9xVbiosAmdSysHigh dd 0
V9xVbiosAmdFixLow dd 0
V9xVbiosAmdFixHigh dd 0
V9xVbiosOld      db V9X_VBIOS_MAX_BYTES dup (0)
V9xVbiosNew      db V9X_VBIOS_MAX_BYTES dup (0)
V9xVbiosAppliedLine db 'V9X-MINI vbios panel patch applied', 13, 10
V9xVbiosAppliedLineLength equ $ - V9xVbiosAppliedLine
V9xVbiosAlreadyLine db 'V9X-MINI vbios panel patch already present', 13, 10
V9xVbiosAlreadyLineLength equ $ - V9xVbiosAlreadyLine
V9xVbiosMismatchLine db 'V9X-MINI vbios panel patch refused: bytes differ', 13, 10
V9xVbiosMismatchLineLength equ $ - V9xVbiosMismatchLine
V9xVbiosBadLine db 'V9X-MINI vbios panel patch refused: record', 13, 10
V9xVbiosBadLineLength equ $ - V9xVbiosBadLine
V9xVbiosReadbackLine db 'V9X-MINI vbios panel patch failed: read back', 13, 10
V9xVbiosReadbackLineLength equ $ - V9xVbiosReadbackLine

IFDEF V9X_INTEL_MMIO_FINGERPRINT
; The Gen3 texture pool (V9XMINI_FN_I9XX_POOL_* in V9XMAPI.INC). The page
; table copy is the pool's frames in the order their PTEs are written, so
; aperture page i is allocation page i (measured, Phase 2 record).
V9X_I9XX_POOL_DEVICE   equ 27ae8086h     ; the gate: MICHAEL-NETBOOK's 945GSE
V9X_I9XX_POOL_DEVICE_945GM equ 27a28086h ; and the 945GM, as it
V9X_I9XX_POOL_DEVICE_945G equ 27728086h  ; and the desktop 945G, as it
V9X_I9XX_POOL_DEVICE_GM965 equ 2a028086h ; and every GM965
V9X_I9XX_POOL_DEVICE_GMA900 equ 25928086h ; and the 915GM, GTT in BAR3
V9X_I9XX_POOL_DEVICE_GMA900G equ 25828086h ; and the desktop 915G/915GV, as it
V9X_I9XX_POOL_DEVICE_G33 equ 29c28086h   ; and the G33/G31, GTT in BAR3
V9X_I9XX_POOL_DEVICE_PNV equ 0a0118086h  ; and Pineview, GTT in BAR3
; Haswell, gated to the i5-4570 (Dell subsystem 1028:05A4) by decision 3 of
; docs\plans\intel-haswell-system-memory-textures.md. Its GTT is
; V9xHswGttLinear, mapped by HSW_ENGINE_OPEN; its pool entries are junk
; (Phase 0), so every one is saved and a failed map puts each back; and the
; GTT's own stolen block, up to 2 MiB below BDSM, is refused as a page.
V9X_I9XX_POOL_DEVICE_HSW equ 04128086h
V9X_I9XX_POOL_SUBSYS_HSW equ 05a41028h
; And the mobile HD 4600 of the Dell Precision M4800 (1028:05CC), 64 MiB
; stolen, its pool at GMADR 64 MiB (2026-12-22). From a running Windows
; there _PageAllocate would not give more than about 2,048 fixed pages in
; one call (V9XG3PL), so the pool is taken in pieces: the frames are what
; the GTT needs, and the CPU writes the pool through the aperture, never
; its own mapping.
V9X_I9XX_POOL_DEVICE_HSW_M equ 04168086h
V9X_I9XX_POOL_SUBSYS_HSW_M equ 05cc1028h
V9X_I9XX_POOL_CHUNK    equ 1024
V9X_I9XX_POOL_CHUNK_MIN equ 64
V9X_I9XX_POOL_CHUNKS   equ V9X_I9XX_POOL_PAGE_MAX / V9X_I9XX_POOL_CHUNK_MIN
V9X_I9XX_POOL_CFG_SUBSYS equ 8000102ch   ; 00:02.0, register 2Ch
V9X_I9XX_POOL_GSM_MAX  equ 00200000h
V9X_I9XX_POOL_FRAME    equ 0fffff000h
V9X_I9XX_POOL_CFG_ADDR equ 0cf8h         ; PCI configuration mechanism 1
V9X_I9XX_POOL_CFG_DATA equ 0cfch
V9X_I9XX_POOL_CFG_IGD  equ 80001000h     ; 00:02.0, register 0
V9xI9xxPoolPages   dd V9X_I9XX_POOL_PAGE_MAX dup (0)
V9xI9xxPoolDemand  dd 32 dup (0)         ; DemandInfoStruc and its reserve
V9xI9xxPoolState   dd 0                  ; 0 none, 1 allocated, 2 mapped
V9xI9xxPoolHandles dd V9X_I9XX_POOL_CHUNKS dup (0) ; each piece's
V9xI9xxPoolChunks  dd 0                  ; pieces allocated
V9xI9xxPoolChunkPages dd 0               ; the piece size being asked
V9xI9xxPoolTake    dd 0                  ; this piece's pages
V9xI9xxPoolGot     dd 0                  ; pages taken when a piece failed
V9xI9xxPoolFlags   dd 0                  ; _PageAllocate's, fixed then locked
V9xI9xxPoolLocked  dd 0                  ; pages taken locked, not fixed
V9xI9xxPoolFirst   dd 0
V9xI9xxPoolCount   dd 0
V9xI9xxPoolSaved   dd 0
V9xI9xxPoolSavedAll dd V9X_I9XX_POOL_PAGE_MAX dup (0) ; every entry as found
V9xI9xxPoolGtt     dd 0                  ; the GTT the pool's entries are in
V9xI9xxPoolGen7    dd 0                  ; 1 on Haswell
V9xI9xxPoolJunk    dd 0                  ; 1 where the BIOS leaves the entries unset
V9xI9xxPoolBad     dd 0
ENDIF
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

IFDEF V9X_IO_TRACE
; The trapped-port handler. VMM entry: EAX = data for an output, EBX = the VM,
; ECX = the I/O type, EDX = the port, EBP -> the client registers. Exit: EAX =
; the value for an input. String and repeated forms go back to Simulate_IO,
; which breaks them into single accesses that re-enter here, so the log sees
; every word of a REP OUTSW at its true width.
BeginProc V9xMini_IoTrace_Handler
    test    ecx, STRING_IO OR REP_IO
    jz      short V9xMini_IoTrace_Single
    VMMJmp  Simulate_IO

V9xMini_IoTrace_Single:
    push    esi
    push    edi
    ; The System VM is not what this watches, and Disable_Local_Trapping at
    ; Sys_VM_Init was measured not to take (SysVmOff=0 with Installed=21), so
    ; it is told apart here instead: its accesses pass through unlogged.
    push    ebx
    push    eax
    VMMcall Get_Sys_VM_Handle
    mov     edi, ebx
    pop     eax
    pop     ebx
    cmp     edi, ebx
    je      V9xMini_IoTrace_Passthrough
IFNDEF V9X_NO_IO_SHIELD
    ; The ADVFUNC shield, trace form: a V86 VM's write to ADVFUNC_CNTL (4AE8H)
    ; is swallowed. -NoShieldAdvFunc restores the pass-through for an A/B.
    ; Measured 2026-09-06 on A8U4I5: the DOS VM's video BIOS writes 02H there
    ; and nothing else on the engine file, and that single write drops the
    ; Trio64 out of enhanced mode - after which the same framebuffer bytes are
    ; addressed as VGA planes by CPU and CRTC alike, which is the "doubled
    ; desktop", and an in-flight CPU-data engine command never completes,
    ; which is the BARRY hang. The VM's BIOS believes its write landed; the
    ; hardware stays in the mode the display driver set. Reads still return the
    ; real register. Logged like everything else, so the count says how often
    ; the shield fired.
    cmp     dx, 04ae8h
    jne     short V9xMini_IoTrace_Not_AdvFunc
    test    ecx, OUTPUT
    jz      short V9xMini_IoTrace_Perform
    jmp     short V9xMini_IoTrace_Log
V9xMini_IoTrace_Not_AdvFunc:
ENDIF
V9xMini_IoTrace_Perform:
    mov     edi, ecx
    and     edi, 018h                   ; width field: 0 byte, 8 word, 10h dword
    test    ecx, OUTPUT
    jnz     short V9xMini_IoTrace_Out
    cmp     edi, WORD_INPUT
    je      short V9xMini_IoTrace_InW
    cmp     edi, DWORD_INPUT
    je      short V9xMini_IoTrace_InD
    in      al, dx
    jmp     short V9xMini_IoTrace_Log
V9xMini_IoTrace_InW:
    in      ax, dx
    jmp     short V9xMini_IoTrace_Log
V9xMini_IoTrace_InD:
    in      eax, dx
    jmp     short V9xMini_IoTrace_Log

V9xMini_IoTrace_Out:
    cmp     edi, WORD_OUTPUT AND 018h
    je      short V9xMini_IoTrace_OutW
    cmp     edi, DWORD_OUTPUT AND 018h
    je      short V9xMini_IoTrace_OutD
    out     dx, al
    jmp     short V9xMini_IoTrace_Log
V9xMini_IoTrace_OutW:
    out     dx, ax
    jmp     short V9xMini_IoTrace_Log
V9xMini_IoTrace_OutD:
    out     dx, eax

V9xMini_IoTrace_Log:
    inc     V9xIoTraceCount
    mov     edi, V9xIoTraceNext
    cmp     edi, V9X_IOTRACE_ENTRIES
    jae     short V9xMini_IoTrace_Done
    inc     V9xIoTraceNext
    lea     edi, [edi + edi * 2]        ; entry * 3 dwords
    shl     edi, 2
    add     edi, OFFSET32 V9xIoTraceLog
    mov     [edi], ebx
    mov     esi, ecx
    shl     esi, 16
    mov     si, dx
    mov     [edi + 4], esi
    mov     [edi + 8], eax

V9xMini_IoTrace_Done:
    pop     edi
    pop     esi
    ret

    ; System VM: the access at its width, nothing recorded.
V9xMini_IoTrace_Passthrough:
    mov     edi, ecx
    and     edi, 018h
    test    ecx, OUTPUT
    jnz     short V9xMini_IoTrace_PassOut
    cmp     edi, 8
    je      short V9xMini_IoTrace_PassInW
    cmp     edi, 010h
    je      short V9xMini_IoTrace_PassInD
    in      al, dx
    jmp     short V9xMini_IoTrace_Done
V9xMini_IoTrace_PassInW:
    in      ax, dx
    jmp     short V9xMini_IoTrace_Done
V9xMini_IoTrace_PassInD:
    in      eax, dx
    jmp     short V9xMini_IoTrace_Done
V9xMini_IoTrace_PassOut:
    cmp     edi, 8
    je      short V9xMini_IoTrace_PassOutW
    cmp     edi, 010h
    je      short V9xMini_IoTrace_PassOutD
    out     dx, al
    jmp     short V9xMini_IoTrace_Done
V9xMini_IoTrace_PassOutW:
    out     dx, ax
    jmp     short V9xMini_IoTrace_Done
V9xMini_IoTrace_PassOutD:
    out     dx, eax
    jmp     short V9xMini_IoTrace_Done
EndProc V9xMini_IoTrace_Handler

; Sys_VM_Init: EBX = the System VM. Turn the traps off for it alone, so the
; display driver's ring-3 port I/O runs at full speed and never appears here.
BeginProc MiniVDD_Sys_VM_Init
    pushad
    mov     esi, OFFSET32 V9xIoTracePorts
    mov     ecx, V9X_IOTRACE_PORTS
V9xMini_IoTrace_SysVm_Next:
    movzx   edx, word ptr [esi]
    VMMcall Disable_Local_Trapping
    jc      short V9xMini_IoTrace_SysVm_Skip
    inc     V9xIoTraceSysVmOff
V9xMini_IoTrace_SysVm_Skip:
    add     esi, 2
    dec     ecx
    jnz     short V9xMini_IoTrace_SysVm_Next
    popad
    clc
    ret
EndProc MiniVDD_Sys_VM_Init

ENDIF

; The Win32 channel. CreateFile("\\.\V9XMINI") reaches this statically loaded
; device by name. Every build types DirectDraw's mapping (V9X_PAT_DIOC_ALIAS
; in V9XMAPI.INC); in a trace build code 1 copies the header and the log into
; the caller's buffer and code 2 clears the log. ESI -> DIOCParams.
V9X_IOTRACE_DIOC_READ  equ 1
V9X_IOTRACE_DIOC_RESET equ 2
BeginProc MiniVDD_W32_DeviceIoControl
    ; Near jumps: the read path below is longer than a short jump reaches.
    cmp     ecx, DIOC_OPEN
    je      V9xMini_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      V9xMini_Dioc_Ok
    cmp     ecx, V9X_PAT_DIOC_ALIAS
    je      V9xMini_Dioc_Alias
IFDEF V9X_IO_TRACE
    cmp     ecx, V9X_IOTRACE_DIOC_RESET
    je      V9xMini_Dioc_Reset
    cmp     ecx, V9X_IOTRACE_DIOC_READ
    jne     V9xMini_Dioc_Fail

    pushad
    mov     ebp, esi                    ; DIOCParams
    mov     edi, [ebp.lpvOutBuffer]
    mov     ecx, [ebp.cbOutBuffer]
    xor     edx, edx                    ; bytes returned
    test    edi, edi
    jz      short V9xMini_Dioc_Read_Done
    ; Header: count, logged, installed, sys-vm-off, then the adapter record.
    ; Then the log, as many whole bytes of it as the buffer has room for.
    cmp     ecx, (V9X_IOTRACE_COUNTER_DWORDS + V9X_ADAPTER_DWORDS) * 4
    jb      short V9xMini_Dioc_Read_Done
    push    ecx
    mov     eax, V9xInt10GuardCount
    mov     V9xIoBarGuardCopy, eax
    mov     eax, V9xInt10DeferredCount
    mov     V9xIoBarDeferredCopy, eax
    cld
    mov     esi, OFFSET32 V9xIoTraceCount
    mov     ecx, V9X_IOTRACE_COUNTER_DWORDS
    rep     movsd
    mov     esi, OFFSET32 V9xAdapterPciAddr
    mov     ecx, V9X_ADAPTER_DWORDS
    rep     movsd
    pop     ecx
    sub     ecx, (V9X_IOTRACE_COUNTER_DWORDS + V9X_ADAPTER_DWORDS) * 4
    mov     edx, (V9X_IOTRACE_COUNTER_DWORDS + V9X_ADAPTER_DWORDS) * 4
    mov     eax, V9xIoTraceNext
    lea     eax, [eax + eax * 2]
    shl     eax, 2                      ; bytes of log in use
    cmp     ecx, eax
    jb      short V9xMini_Dioc_Read_Copy
    mov     ecx, eax
V9xMini_Dioc_Read_Copy:
    add     edx, ecx
    shr     ecx, 2
    mov     esi, OFFSET32 V9xIoTraceLog
    cld
    rep     movsd
V9xMini_Dioc_Read_Done:
    mov     eax, [ebp.lpcbBytesReturned]
    test    eax, eax
    jz      short V9xMini_Dioc_Read_Exit
    mov     [eax], edx
V9xMini_Dioc_Read_Exit:
    popad
    xor     eax, eax
    ret

V9xMini_Dioc_Reset:
    mov     V9xIoTraceCount, 0
    mov     V9xIoTraceNext, 0
ELSE
    jmp     V9xMini_Dioc_Fail
ENDIF
V9xMini_Dioc_Ok:
    xor     eax, eax
    ret

V9xMini_Dioc_Alias:
    cmp     [esi.cbInBuffer], 8
    jb      short V9xMini_Dioc_Fail
    cmp     [esi.cbOutBuffer], 12
    jb      short V9xMini_Dioc_Fail
    cmp     [esi.lpvInBuffer], 0
    je      short V9xMini_Dioc_Fail
    cmp     [esi.lpvOutBuffer], 0
    je      short V9xMini_Dioc_Fail
    pushad
    mov     edx, [esi.lpvInBuffer]
    mov     eax, [edx]
    mov     V9xPatReqLinear, eax
    mov     eax, [edx+4]
    mov     V9xPatReqBytes, eax
    call    V9xMini_Pat_Alias
    mov     edx, [esi.lpvOutBuffer]
    mov     eax, V9xPatWhy
    mov     [edx], eax
    mov     eax, V9xPatAliasPages
    mov     [edx+4], eax
    mov     eax, V9xPatAliasChanged
    mov     [edx+8], eax
    mov     eax, [esi.lpcbBytesReturned]
    test    eax, eax
    jz      short V9xMini_Dioc_Alias_Exit
    mov     dword ptr [eax], 12
V9xMini_Dioc_Alias_Exit:
    popad
    xor     eax, eax
    ret

V9xMini_Dioc_Fail:
    mov     eax, 1
    ret
EndProc MiniVDD_W32_DeviceIoControl

IFDEF V9X_IO_TRACE

; Trap every port of the adapter's I/O BARs with the trace handler, up to
; V9X_IOTRACE_BAR_PORTS_MAX per BAR. After V9xMini_Find_Adapter.
BeginProc V9xMini_IoTrace_Bars
    pushad
    xor     ebx, ebx                    ; BAR index

V9xMini_IoTrace_Bar:
    cmp     ebx, V9xIoBarCount
    jae     short V9xMini_IoTrace_Bars_Done
    mov     edx, V9xIoBarBase[ebx * 4]
    mov     ecx, V9xIoBarSize[ebx * 4]
    cmp     ecx, V9X_IOTRACE_BAR_PORTS_MAX
    jbe     short V9xMini_IoTrace_Port
    mov     ecx, V9X_IOTRACE_BAR_PORTS_MAX

V9xMini_IoTrace_Port:
    mov     esi, OFFSET32 V9xMini_IoTrace_Handler
    VMMcall Install_IO_Handler
    jc      short V9xMini_IoTrace_Port_Skip
    inc     V9xIoTraceInstalled
V9xMini_IoTrace_Port_Skip:
    inc     edx
    dec     ecx
    jnz     short V9xMini_IoTrace_Port
    inc     ebx
    jmp     short V9xMini_IoTrace_Bar

V9xMini_IoTrace_Bars_Done:
    popad
    ret
EndProc V9xMini_IoTrace_Bars

; PCI configuration mechanism 1 (PCI Local Bus 2.1, 3.7.4.1). Ring 0 at
; Device_Init, before anything else on the machine is walking config space.
V9X_PCI_CONFIG_ADDRESS equ 0cf8h
V9X_PCI_CONFIG_DATA    equ 0cfch
V9X_PCI_ENABLE         equ 80000000h
V9X_PCI_REG_COMMAND    equ 04h
V9X_PCI_REG_CLASS      equ 08h
V9X_PCI_REG_BAR0       equ 10h
V9X_PCI_CMD_IO         equ 1
V9X_PCI_CLASS_VGA      equ 030000h      ; display, VGA-compatible, prog-if 0
V9X_PCI_BAR_IO         equ 1
V9X_PCI_BAR_TYPE_MASK  equ 6
V9X_PCI_BAR_MEM64      equ 4            ; memory BAR type bits 2:1 = 10b
V9X_PCI_VENDOR_INTEL   equ 8086h

; An Intel IGD's I/O BAR: MMIO_INDEX at +0, MMIO_DATA at +4. "All
; graphics device registers are ... indirectly accessible via the MMIO_INDEX
; and MMIO_DATA I/O registers" (G45 PRM vol. 1a, 5.1.3); the 945G's is at D2:F0
; 14h (945G datasheet 307502). The offsets are the ones the GMA 950's own
; video BIOS was measured using.
V9X_INTEL_MMIO_PAIR_PORTS equ 8

; EAX = config address. Returns EAX = the dword there.
BeginProc V9xMini_Pci_Read
    push    edx
    mov     dx, V9X_PCI_CONFIG_ADDRESS
    out     dx, eax
    mov     dx, V9X_PCI_CONFIG_DATA
    in      eax, dx
    pop     edx
    ret
EndProc V9xMini_Pci_Read

; EAX = config address, ECX = the dword to write.
BeginProc V9xMini_Pci_Write
    push    edx
    mov     dx, V9X_PCI_CONFIG_ADDRESS
    out     dx, eax
    mov     eax, ecx
    mov     dx, V9X_PCI_CONFIG_DATA
    out     dx, eax
    pop     edx
    ret
EndProc V9xMini_Pci_Write

; Find the display adapter and record its I/O BARs (see the record's data
; comment). Device_Init only: BAR sizing moves the range for two config
; cycles, which is safe only while nothing is using the card. Sets
; V9xIoBarIntelPair when the adapter is an Intel IGD.
BeginProc V9xMini_Find_Adapter
    pushad
    mov     ebx, V9X_PCI_ENABLE

V9xMini_Adapter_Scan:
    mov     eax, ebx
    call    V9xMini_Pci_Read
    cmp     ax, 0ffffh
    je      short V9xMini_Adapter_Scan_Next
    lea     eax, [ebx + V9X_PCI_REG_CLASS]
    call    V9xMini_Pci_Read
    shr     eax, 8
    cmp     eax, V9X_PCI_CLASS_VGA
    jne     short V9xMini_Adapter_Scan_Next
    lea     eax, [ebx + V9X_PCI_REG_COMMAND]
    call    V9xMini_Pci_Read
    test    al, V9X_PCI_CMD_IO
    jnz     short V9xMini_Adapter_Found

    ; Every function of every device: an absent one reads FFFFh.
V9xMini_Adapter_Scan_Next:
    add     ebx, 100h
    cmp     ebx, V9X_PCI_ENABLE + (V9X_ADAPTER_BUS_MAX shl 16)
    jb      short V9xMini_Adapter_Scan
    jmp     V9xMini_Adapter_Done

V9xMini_Adapter_Found:
    mov     V9xAdapterPciAddr, ebx
    xor     esi, esi                    ; BAR index

V9xMini_Adapter_Bar:
    lea     eax, [ebx + esi * 4 + V9X_PCI_REG_BAR0]
    call    V9xMini_Pci_Read
    test    al, V9X_PCI_BAR_IO
    jnz     short V9xMini_Adapter_Bar_Io
    ; A 64-bit memory BAR's high dword is the next slot, not a BAR.
    and     al, V9X_PCI_BAR_TYPE_MASK
    cmp     al, V9X_PCI_BAR_MEM64
    jne     V9xMini_Adapter_Bar_Next
    inc     esi
    jmp     V9xMini_Adapter_Bar_Next

    ; Size it the standard way: all ones, read the mask back, restore. I/O
    ; decode is 16 bits on x86, so only the low word is used.
V9xMini_Adapter_Bar_Io:
    mov     edi, eax                    ; the BAR as programmed
    pushfd
    cli
    lea     eax, [ebx + esi * 4 + V9X_PCI_REG_BAR0]
    mov     ecx, 0ffffffffh
    call    V9xMini_Pci_Write
    lea     eax, [ebx + esi * 4 + V9X_PCI_REG_BAR0]
    call    V9xMini_Pci_Read
    mov     edx, eax
    lea     eax, [ebx + esi * 4 + V9X_PCI_REG_BAR0]
    mov     ecx, edi
    call    V9xMini_Pci_Write
    popfd
    not     edx
    and     edx, 0fffch
    add     edx, 4                      ; size in ports
    and     edi, 0fffch                 ; base port
    jz      short V9xMini_Adapter_Bar_Next

    mov     ecx, V9xIoBarCount
    mov     V9xIoBarBase[ecx * 4], edi
    mov     V9xIoBarSize[ecx * 4], edx
    inc     V9xIoBarCount

    ; Intel's index/data pair, so the readout can name the register behind
    ; each data access: the vendor id is the low word of dword 0, and the
    ; pair is the start of the first I/O BAR of at least 8 ports (the
    ; HD 4600's is 64).
    cmp     V9xIoBarIntelPair, 0
    jne     short V9xMini_Adapter_Bar_Next
    cmp     edx, V9X_INTEL_MMIO_PAIR_PORTS
    jb      short V9xMini_Adapter_Bar_Next
    mov     eax, ebx
    call    V9xMini_Pci_Read
    cmp     ax, V9X_PCI_VENDOR_INTEL
    jne     short V9xMini_Adapter_Bar_Next
    mov     V9xIoBarIntelPair, edi

V9xMini_Adapter_Bar_Next:
    inc     esi
    cmp     esi, V9X_IOBAR_MAX
    jb      V9xMini_Adapter_Bar

V9xMini_Adapter_Done:
    popad
    ret
EndProc V9xMini_Find_Adapter

ENDIF

IFDEF V9X_INTEL_MMIO_FINGERPRINT
; AX = VBE mode. On success EAX indexes the four standard mode records.
BeginProc V9xMini_Hsw_Dos_ModeIndex
    sub     eax, 101h
    cmp     eax, 2 * (HDF_MODES - 1)
    ja      short HswDosUnsupportedMode
    shr     eax, 1                       ; odd differences are unsupported
    ret
HswDosUnsupportedMode:
    stc
    ret
EndProc V9xMini_Hsw_Dos_ModeIndex

ENDIF

IFDEF V9X_NV_DOS_TEXT
; VIRTUALIZE_CRTC_IN: a CRTC data read by a VM whose VGA is virtual. EBX = the
; VM, ECX = the register index, EDX = the data port. Carry set: AL is the
; answer; clear: the main VDD answers. EBX, ECX and EDX are preserved
; (Win98 DDK, src\display\vdd\s3v\S3MINI.ASM, MiniVDD_VirtualCRTCIn, which
; answers its own BIOS's extended registers here for the same reason).
;
; Why: NVIDIA's BIOS keeps the text height in CR91 bits 2:1 (0 = 200 lines,
; 1 = 350, 2 = 400) and looks the current mode up by it before every text
; call. The main VDD keeps no CR91 for a windowed DOS box, so the lookup finds
; no mode: AH=0Eh and 09h then write nothing and AH=08h returns AX as it came,
; whose AH, 08h, DOS takes for the screen's colour. A DOS prompt was dark
; grey, with the last letter of each string missing (GeForce RTX 3080,
; docs\issues\2026-12-27-rtx3080-dos-window-and-full-screen-dos.md). The code
; is at C000:17C5 in that card's BIOS and C000:1B65 in the GT 630's.
;
; A windowed box is always the VDD's 400-line text mode, as the guard below
; holds its mode sets back, so the answer is a constant.
V9X_NV_CR_TEXT_LINES     equ 91h
V9X_NV_CR_TEXT_LINES_400 equ 04h

BeginProc MiniVDD_NvVirtualCrtcIn
    cmp     cl, V9X_NV_CR_TEXT_LINES
    jne     short V9xMini_Nv_Crtc_Default
    mov     al, V9X_NV_CR_TEXT_LINES_400
    stc
    ret
V9xMini_Nv_Crtc_Default:
    clc
    ret
EndProc MiniVDD_NvVirtualCrtcIn

IFDEF V9X_NV_DOS_TEXT_ANY_CARD
; The vbe family runs on every maker's cards, and CR91 is NVIDIA's own, so it
; asks whose video BIOS this is. Carry set: NVIDIA's. The registers are kept.
;
; The BIOS itself is asked, not PCI: it is the one that reads CR91, and with
; two cards PCI does not say which one's BIOS is at C0000h. The image starts
; 55h AAh and has at 18h the offset of its PCI data structure, "PCIR" and
; then the vendor ID (PCI Firmware Specification 3.0, 5.1.1 and 5.1.2).
V9X_VBIOS_PHYSICAL       equ 000c0000h
V9X_VBIOS_BYTES          equ 00008000h
V9X_ROM_SIGNATURE        equ 0aa55h
V9X_ROM_PCIR_POINTER     equ 18h
V9X_ROM_PCIR_SIGNATURE   equ 52494350h  ; "PCIR"
V9X_ROM_PCIR_VENDOR      equ 04h
V9X_PCI_VENDOR_NVIDIA    equ 10deh

BeginProc V9xMini_Nv_Bios_Present
    pushad
    mov     eax, V9X_VBIOS_PHYSICAL
    VMMcall _MapPhysToLinear,<eax,V9X_VBIOS_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Nv_Bios_No
    cmp     word ptr [eax], V9X_ROM_SIGNATURE
    jne     short V9xMini_Nv_Bios_No
    movzx   ecx, word ptr [eax + V9X_ROM_PCIR_POINTER]
    cmp     ecx, V9X_VBIOS_BYTES - 8    ; stay inside the mapping
    ja      short V9xMini_Nv_Bios_No
    cmp     dword ptr [eax + ecx], V9X_ROM_PCIR_SIGNATURE
    jne     short V9xMini_Nv_Bios_No
    cmp     word ptr [eax + ecx + V9X_ROM_PCIR_VENDOR], V9X_PCI_VENDOR_NVIDIA
    jne     short V9xMini_Nv_Bios_No
    popad
    stc
    ret
V9xMini_Nv_Bios_No:
    popad
    clc
    ret
EndProc V9xMini_Nv_Bios_Present
ENDIF
ENDIF

IFNDEF V9X_NO_INT10_GUARD
; The INT 10h mode-set guard. Hook_V86_Int_Chain procedure: EAX = 10h, EBX =
; the current VM, EBP -> its client registers. Carry set: not serviced, pass
; it on; carry clear: serviced here, and the VM resumes after its INT.
;
; Why: when Windows creates a DOS VM, windowed or not, the main VDD runs the
; video BIOS's mode set (INT 10h AX=0003h) inside it (the Win3.1 DDK VDD's
; VDD_State_VM_Init does exactly this, through Exec_Int, and Exec_Int goes
; through this chain: "the system calls the hook procedure whenever ... a
; virtual device calls the Simulate_Int service", DDK Hook_V86_Int_Chain).
; The VDD virtualizes the standard VGA ports for that VM and nothing else, so
; a BIOS that reaches its chip through anything else reprograms the display
; Windows is showing. Measured on Intel GMA 950 and HD 4600: the VGA plane
; on, the desktop plane off, the pipe at 720x400
; (docs\decisions\2026-10-23-a-dos-vm-reprograms-the-gma-through-its-io-
; bar.md). Virtualizing those ports instead was tried and does not
; generalize: the HD 4600's BIOS waits on state bits and sideband handshakes
; that only the hardware answers, and hung the machine.
;
; What: an AH=00h mode set or AX=4F02h VBE mode set from a VM other than the
; System VM, while the System VM owns the CRTC, is not passed to the BIOS.
; The VM's virtual VGA is the VDD's, which starts in text mode, so a windowed
; DOS prompt does not need the BIOS to have run. The approach is vmdisp9x's
; (JHRobotics), which blocks the same calls from windowed VMs. A full-screen
; VM owns the CRTC, so its mode sets run as before, and the System VM's -
; this driver's own, and the VBE collection above - always do. 4F02h answers
; AX=034Fh, "function not supported in the current hardware configuration"
; (VBE 3.0, 4.3), so a VBE program in a window is told no rather than
; believing it switched.
;
; Deferred, not dropped: a skipped AH=00h is remembered in the VM's control
; block, with bit 7 set so the BIOS keeps the VM's text. It runs when the VM
; goes full screen (V9xMini_Int10_Focus_Event below); failing that, the first
; INT 10h the VM makes once it owns the CRTC runs it, nested, before its own
; call. The skipped set is what used to program a
; chip's own text-mode path - the Intel VGA plane - and the VDD issues no
; BIOS mode set at the switch to full screen (HD 4600: no INT 10h and no
; I/O BAR access across Alt+Enter), so without this a full-screen box showed
; the VM's text memory through the desktop's plane. It also loads the text
; font: waiting for the box's first output alone left a full-screen box with
; a cursor and no letters until a key was pressed (docs\issues\2026-12-15-vm-
; dos-box-text-without-glyphs.md).
;
; Not virtualized: what a skipped AH=00h would have done to the VM's own BIOS
; data area and virtual registers, such as clearing the window. A DOS program
; that sets a graphics mode in a window keeps the text mode it had.
V9X_INT10_SET_MODE       equ 00h
V9X_INT10_VBE_SET_MODE   equ 4f02h
V9X_INT10_VBE_REFUSED    equ 034fh
V9X_INT10_NO_CLEAR       equ 80h        ; AL bit 7: keep video memory
V9X_INT10_SET_CURSOR_SHAPE equ 01h
V9X_INT10_SET_CURSOR_POS   equ 02h
; BIOS data area, linear offsets in a VM (IBM PC/AT BIOS data area layout).
V9X_BDA_MODE             equ 449h       ; the mode the BIOS last set
V9X_BDA_CURSOR           equ 450h       ; 8 words, row:column per page
V9X_BDA_CURSOR_SHAPE     equ 460h       ; start and end scan lines
V9X_BDA_ACTIVE_PAGE      equ 462h
V9X_BDA_CHAR_HEIGHT      equ 485h       ; scan lines a character

BeginProc V9xMini_Int10_Hook
    push    ebx
    push    esi
    push    edi
    mov     esi, ebx                    ; the caller
    VMMcall Get_Sys_VM_Handle           ; EBX = the System VM
    cmp     esi, ebx
    je      V9xMini_Int10_Pass
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    ; Experimental read-only counters for the DOS test program.
    cmp     [ebp.Client_AX], 0df43h
    jne     short HswDosCheckQuery
    cmp     [ebp.Client_BX], 742ah
    jne     HswDosPassQuery
    cmp     V9xHswDosModeValid, 0
    je      HswDosPassQuery
    mov     eax, V9xHswDosFlips
    mov     [ebp.Client_ECX], eax
    mov     eax, V9xHswDosWaits
    mov     [ebp.Client_EDX], eax
    mov     eax, V9xHswDosCompleted
    mov     [ebp.Client_EBX], eax
    mov     [ebp.Client_AX], 0d143h
    jmp     HswDosServiced
HswDosCheckQuery:
    cmp     [ebp.Client_AX], 4f01h
    jne     HswDosPassQuery
    cmp     V9xHswDosModeValid, 0
    je      HswDosPassQuery
    ; ES:DI is a real-mode caller's 256-byte ModeInfoBlock. Leave special
    ; addresses and segment-wrapping buffers to the normal BIOS handler.
    movzx   edi, [ebp.Client_DI]
    cmp     edi, 0ff00h
    ja      short HswDosPassQuery
    movzx   eax, [ebp.Client_ES]
    shl     eax, 4
    add     edi, eax
    cmp     edi, 500h
    jb      short HswDosPassQuery
    cmp     edi, 09ff00h
    ja      short HswDosPassQuery
    add     edi, [esi.CB_High_Linear]
    movzx   eax, [ebp.Client_CX]
    call    V9xMini_Hsw_Dos_ModeIndex
    jc      short HswDosPassQuery
    bt      V9xHswDosModeValid, eax
    jnc     short HswDosPassQuery
    shl     eax, 8
    lea     esi, V9xHswDosModeInfo[eax]
    push    ecx
    mov     ecx, 64
    cld
    rep movsd
    pop     ecx
    mov     [ebp.Client_AX], 004fh
HswDosServiced:
    pop     edi
    pop     esi
    pop     ebx
    clc
    ret
HswDosPassQuery:
ENDIF
    push    esi
    VxDCall VDD_Get_VM_Info             ; EDI = CRTC owner, ESI = MemC owner
    pop     esi
    cmp     edi, ebx
    je      V9xMini_Int10_Windowed
    cmp     edi, esi
    jne     V9xMini_Int10_Pass

IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xHswDosModeValid, 0
    je      short HswDosOriginalHook
    mov     edi, V9xInt10CbOffset
    test    edi, edi
    jz      short HswDosOriginalHook
    add     edi, esi
    cmp     byte ptr [edi+HDF_NESTED], 0
    jne     V9xMini_Int10_Pass
    cmp     [ebp.Client_AX], 4f07h
    jne     short HswDosCheckModeChange
    cmp     word ptr [edi], 0            ; defer to an outstanding mode set
    jne     short HswDosClearHistory
    call    V9xMini_Hsw_Dos_Flip
    jnc     HswDosServiced
    jmp     V9xMini_Int10_Pass
HswDosCheckModeChange:
    cmp     [ebp.Client_AX], 4f02h
    je      short HswDosClearHistory
    cmp     [ebp.Client_AX], 4f06h       ; scanline length may change
    je      short HswDosClearHistory
    cmp     [ebp.Client_AH], 0
    jne     short HswDosOriginalHook
HswDosClearHistory:
    mov     byte ptr [edi+HDF_LENGTH], 0
HswDosOriginalHook:
ENDIF
    ; The caller owns the CRTC. Run a mode set deferred from its windowed
    ; life before this call, unless this call is a mode set itself.
    mov     edi, V9xInt10CbOffset
    test    edi, edi
    jz      V9xMini_Int10_Pass
    movzx   eax, word ptr [esi + edi]
    test    eax, eax
    jz      V9xMini_Int10_Pass
    mov     word ptr [esi + edi], 0
    cmp     [ebp.Client_AH], V9X_INT10_SET_MODE
    je      V9xMini_Int10_Pass

    call    V9xMini_Int10_Run_Deferred
    jmp     short V9xMini_Int10_Pass

V9xMini_Int10_Windowed:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     edi, V9xInt10CbOffset
    test    edi, edi
    jz      short HswDosWindowDone
    mov     byte ptr [esi+edi+HDF_LENGTH], 0
HswDosWindowDone:
ENDIF
    cmp     [ebp.Client_AH], V9X_INT10_SET_MODE
    je      short V9xMini_Int10_Defer
    cmp     [ebp.Client_AX], V9X_INT10_VBE_SET_MODE
    jne     short V9xMini_Int10_Pass
    mov     [ebp.Client_AX], V9X_INT10_VBE_REFUSED
    jmp     short V9xMini_Int10_Serviced

    ; AH=00h, so AX is the mode in AL; bit 7 also makes it non-zero.
V9xMini_Int10_Defer:
    mov     edi, V9xInt10CbOffset
    test    edi, edi
    jz      short V9xMini_Int10_Serviced
    movzx   eax, [ebp.Client_AL]
    or      eax, V9X_INT10_NO_CLEAR
    mov     word ptr [esi + edi], ax
    mov     edx, [esi.CB_High_Linear]
    mov     al, [edx + V9X_BDA_MODE]
    mov     [esi + edi + V9X_INT10_CB_BDA_MODE], al

V9xMini_Int10_Serviced:
    inc     V9xInt10GuardCount
    pop     edi
    pop     esi
    pop     ebx
    clc
    ret

V9xMini_Int10_Pass:
    pop     edi
    pop     esi
    pop     ebx
    stc
    ret
EndProc V9xMini_Int10_Hook

; Run the mode set a VM is owed. ESI = the VM, the current one, which owns the
; CRTC; EDI = V9xInt10CbOffset; EAX = the AX to run, already taken out of the
; control block; EBP -> its client registers. Destroys EAX, ECX, EDX, EDI.
BeginProc V9xMini_Int10_Run_Deferred
    ; The set is stale if the BIOS has changed this VM's mode since it was
    ; skipped: a game can reach mode 13h by a route that does not clear the
    ; deferral, and replaying the box's first text mode then threw it back
    ; into text (sdz, GitHub PR 58). The test is for a change, not for a
    ; graphics mode: a game that ends in a window leaves its own mode in the
    ; data area, because the text mode it set was skipped, and that one is
    ; owed.
    mov     edx, [esi.CB_High_Linear]
    mov     cl, [edx + V9X_BDA_MODE]
    cmp     cl, [esi + edi + V9X_INT10_CB_BDA_MODE]
    jne     V9xMini_Int10_Run_Done

    ; A BIOS mode set homes the cursor even with AL bit 7 set, and this one
    ; runs long after DOS put its prompt
    ; somewhere else: the first thing typed in full screen landed at row 0
    ; over the banner, and the next command was appended to it after the
    ; return (Win86SE, 2026-11-10). So the BIOS data area's cursor state is
    ; kept across it - the eight pages' positions (40:50h-40:5Fh), the shape
    ; (40:60h), the active page (40:62h), and 40:63h with them, the CRTC base
    ; the same text mode sets again - and the hardware cursor is put back
    ; with AH=01h and AH=02h, which re-enter this hook and pass.
    mov     edx, [esi.CB_High_Linear]
    push    dword ptr [edx + V9X_BDA_CURSOR + 16]
    push    dword ptr [edx + V9X_BDA_CURSOR + 12]
    push    dword ptr [edx + V9X_BDA_CURSOR + 8]
    push    dword ptr [edx + V9X_BDA_CURSOR + 4]
    push    dword ptr [edx + V9X_BDA_CURSOR]

    ; The nested INT 10h re-enters this hook as a mode set from the CRTC
    ; owner with nothing deferred, and passes.
    Push_Client_State
    push    eax
    VMMcall Begin_Nest_V86_Exec
    pop     eax
    mov     [ebp.Client_AX], ax
    mov     eax, 10h
    VMMcall Exec_Int

    ; Client state was pushed below the saved BDA bytes; reach them past it.
    mov     edx, [esi.CB_High_Linear]
    lea     edi, [esp + SIZE Client_Reg_Struc]
    mov     ecx, [edi]
    mov     [edx + V9X_BDA_CURSOR], ecx
    mov     ecx, [edi + 4]
    mov     [edx + V9X_BDA_CURSOR + 4], ecx
    mov     ecx, [edi + 8]
    mov     [edx + V9X_BDA_CURSOR + 8], ecx
    mov     ecx, [edi + 12]
    mov     [edx + V9X_BDA_CURSOR + 12], ecx
    mov     ecx, [edi + 16]
    mov     [edx + V9X_BDA_CURSOR + 16], ecx

    mov     [ebp.Client_AH], V9X_INT10_SET_CURSOR_SHAPE
    mov     cx, word ptr [edx + V9X_BDA_CURSOR_SHAPE]
    mov     [ebp.Client_CX], cx
    mov     eax, 10h
    VMMcall Exec_Int
    mov     edx, [esi.CB_High_Linear]
    movzx   ecx, byte ptr [edx + V9X_BDA_ACTIVE_PAGE]
    and     ecx, 7
    mov     [ebp.Client_AH], V9X_INT10_SET_CURSOR_POS
    mov     [ebp.Client_BH], cl
    mov     cx, word ptr [edx + V9X_BDA_CURSOR + ecx * 2]
    mov     [ebp.Client_DX], cx
    mov     eax, 10h
    VMMcall Exec_Int
    VMMcall End_Nest_Exec
    Pop_Client_State
    add     esp, 20
    inc     V9xInt10DeferredCount
V9xMini_Int10_Run_Done:
    ret
EndProc V9xMini_Int10_Run_Deferred

IFDEF V9X_NV_DOS_TEXT
; Load the text font of a VM that has just got the screen back. ESI = the VM,
; the current one, which owns the CRTC; EBP -> its client registers. Destroys
; EAX, ECX, EDX, EDI.
;
; Why: on the RTX 3080 the desktop's mode leaves other bytes in the VGA's font
; plane, and the main VDD does not put the font back. The first trip to full
; screen has the held mode set to load it; on the second only 2 of the 94
; letters had any dots, with the text itself and the sequencer and graphics
; registers unchanged. This same BIOS call, made from the DOS box, brought all
; 94 back (docs\issues\2026-12-27-rtx3080-dos-window-and-full-screen-dos.md).
; An HD 4600 keeps its font across the trip, so other makers' cards are left
; alone.
;
; AH=11h with AL below 10h loads a ROM font and leaves the mode, the rows and
; the cursor as they are. The height in the BIOS data area picks the one the
; box was using. A font a program loaded itself is not known here, and is lost
; as it was before.
V9X_INT10_LOAD_8X14      equ 1101h
V9X_INT10_LOAD_8X8       equ 1102h
V9X_INT10_LOAD_8X16      equ 1104h
V9X_LAST_COLOUR_TEXT_MODE equ 3
V9X_MONO_TEXT_MODE       equ 7

BeginProc V9xMini_Nv_Load_Font
    mov     edx, [esi.CB_High_Linear]
    mov     cl, [edx + V9X_BDA_MODE]
    cmp     cl, V9X_LAST_COLOUR_TEXT_MODE
    jbe     short V9xMini_Nv_Font_Height
    cmp     cl, V9X_MONO_TEXT_MODE
    jne     short V9xMini_Nv_Font_Done
V9xMini_Nv_Font_Height:
    mov     cl, [edx + V9X_BDA_CHAR_HEIGHT]
    mov     eax, V9X_INT10_LOAD_8X16
    cmp     cl, 16
    je      short V9xMini_Nv_Font_Load
    mov     eax, V9X_INT10_LOAD_8X14
    cmp     cl, 14
    je      short V9xMini_Nv_Font_Load
    mov     eax, V9X_INT10_LOAD_8X8
    cmp     cl, 8
    jne     short V9xMini_Nv_Font_Done
V9xMini_Nv_Font_Load:
    ; The nested INT 10h re-enters V9xMini_Int10_Hook and passes.
    Push_Client_State
    push    eax
    VMMcall Begin_Nest_V86_Exec
    pop     eax
    mov     [ebp.Client_AX], ax
    mov     [ebp.Client_BX], 0          ; font block 0
    mov     eax, 10h
    VMMcall Exec_Int
    VMMcall End_Nest_Exec
    Pop_Client_State
V9xMini_Nv_Font_Done:
    ret
EndProc V9xMini_Nv_Load_Font
ENDIF

; Set_Device_Focus: EBX = the VM taking the focus, EDX = the device, 0 for all
; of them. A VM owed a mode set may be about to own the display. The switch is
; the main VDD's to make and the BIOS has to run in that VM, so this only
; schedules the event that looks.
V9X_VDD_DEVICE_ID        equ 0ah

BeginProc MiniVDD_Set_Device_Focus
    test    edx, edx
    jz      short V9xMini_Focus_Display
    cmp     edx, V9X_VDD_DEVICE_ID
    jne     short V9xMini_Focus_Done
V9xMini_Focus_Display:
    pushad
    mov     edi, V9xInt10CbOffset
    test    edi, edi
    jz      short V9xMini_Focus_Pop
    cmp     word ptr [ebx + edi], 0
IFDEF V9X_NV_DOS_TEXT
    ; On an NVIDIA card every DOS VM is owed its font too. Never the System
    ; VM: the BIOS call would land on the desktop.
    jne     short V9xMini_Focus_Owed
    cmp     V9xNvDosText, 0
    je      short V9xMini_Focus_Pop
    VMMcall Test_Sys_VM_Handle          ; Z: EBX is the System VM
ENDIF
    je      short V9xMini_Focus_Pop
V9xMini_Focus_Owed:
    cmp     byte ptr [ebx + edi + V9X_INT10_CB_EVENT], 0
    jne     short V9xMini_Focus_Pop
    mov     byte ptr [ebx + edi + V9X_INT10_CB_EVENT], 1
    ; Not inside another nested call, a critical section or a CLI: the event
    ; runs the video BIOS in the VM.
    xor     eax, eax
    mov     ecx, PEF_WAIT_FOR_STI OR PEF_WAIT_NOT_CRIT OR PEF_WAIT_NOT_NESTED_EXEC
    xor     edx, edx
    mov     esi, OFFSET32 V9xMini_Int10_Focus_Event
    xor     edi, edi
    VMMcall Call_Restricted_Event
V9xMini_Focus_Pop:
    popad
V9xMini_Focus_Done:
    clc
    ret
EndProc MiniVDD_Set_Device_Focus

; The event: EBX = the VM, now current, EBP -> its client registers. Does
; nothing for a VM that is still in a window, whose first INT 10h in full
; screen runs the set as before.
BeginProc V9xMini_Int10_Focus_Event
    pushad
    mov     esi, ebx
    mov     edi, V9xInt10CbOffset
    mov     byte ptr [esi + edi + V9X_INT10_CB_EVENT], 0
    cmp     word ptr [esi + edi], 0
IFDEF V9X_NV_DOS_TEXT
    jne     short V9xMini_Focus_Event_Owed
    cmp     V9xNvDosText, 0
ENDIF
    je      short V9xMini_Focus_Event_Done
V9xMini_Focus_Event_Owed:
    push    esi
    VxDCall VDD_Get_VM_Info             ; EDI = CRTC owner
    pop     esi
    cmp     edi, esi
    jne     short V9xMini_Focus_Event_Done

    ; Interrupted inside the video BIOS (segment C000h to C7FFh)? It is not
    ; re-entrant. Leave the set for the VM's next INT 10h.
    test    [ebp.Client_EFlags], VM_MASK
    jz      short V9xMini_Focus_Event_Run
    movzx   eax, [ebp.Client_CS]
    sub     eax, 0c000h
    cmp     eax, 800h
    jb      short V9xMini_Focus_Event_Done
V9xMini_Focus_Event_Run:
    mov     edi, V9xInt10CbOffset
    movzx   eax, word ptr [esi + edi]
IFDEF V9X_NV_DOS_TEXT
    ; The mode set loads the font itself.
    test    eax, eax
    jnz     short V9xMini_Focus_Event_Set
    call    V9xMini_Nv_Load_Font
    jmp     short V9xMini_Focus_Event_Done
V9xMini_Focus_Event_Set:
ENDIF
    mov     word ptr [esi + edi], 0
    call    V9xMini_Int10_Run_Deferred
V9xMini_Focus_Event_Done:
    popad
    ret
EndProc V9xMini_Int10_Focus_Event

IFDEF V9X_INTEL_MMIO_FINGERPRINT
; ESI = fullscreen VM, EDI = private VM data. Carry set chains the original
; request. Recognize a complete ring before predicting its next drawing page.
BeginProc V9xMini_Hsw_Dos_Flip
    pushad
    cmp     [ebp.Client_BX], 1           ; read display start
    je      HswFlipPass
    cmp     [ebp.Client_BX], 0
    jne     HswFlipReset
    cmp     [ebp.Client_CX], 0
    jne     HswFlipReset
    mov     ebx, V9xHswDosDisplay
    test    ebx, ebx
    jz      HswFlipReset
    mov     eax, [ebx+10180h]            ; enabled, indexed 8-bit plane
    and     eax, 0bf000000h
    cmp     eax, 088000000h
    jne     HswFlipReset
    mov     eax, [ebx+1ch]               ; actual source, independent of CFG
    mov     ecx, HDF_MODES
HswFlipFindMode:
    dec     ecx
    js      HswFlipReset
    cmp     eax, V9xHswDosPipeSize[ecx*4]
    jne     short HswFlipFindMode
    bt      V9xHswDosModeValid, ecx
    jnc     HswFlipReset
    shl     ecx, 8
    lea     ecx, V9xHswDosModeInfo[ecx]
    movzx   edx, word ptr [ecx+10h]      ; legacy bytes per scanline
    cmp     edx, [ebx+10188h]
    je      short HswFlipStrideOk
    cmp     V9xVbeCtrlVer, 0300h
    jb      HswFlipReset
    movzx   edx, word ptr [ecx+32h]      ; VBE 3 linear bytes per scanline
    cmp     edx, [ebx+10188h]
    jne     HswFlipReset
HswFlipStrideOk:
    mov     al, [ecx+1dh]
    inc     al                          ; real number of complete pages, 1..8
    cmp     al, 2
    jb      HswFlipReset
    cmp     al, [edi+HDF_PAGES]
    je      short HswFlipSameCount
    mov     [edi+HDF_PAGES], al
    mov     byte ptr [edi+HDF_LENGTH], 0
HswFlipSameCount:
    movzx   ecx, word ptr [ecx+14h]      ; lines per page
    movzx   eax, [ebp.Client_DX]
    xor     edx, edx
    div     ecx
    test    edx, edx
    jnz     HswFlipReset
    movzx   edx, byte ptr [edi+HDF_PAGES]
    cmp     eax, edx
    jae     HswFlipReset
    mov     cl, al                       ; current page index for bit mask
    inc     al
    cmp     al, dl
    jb      short HswFlipNext
    xor     al, al
HswFlipNext:
    cmp     byte ptr [edi+HDF_LENGTH], 0
    je      HswFlipFirst
    cmp     cl, [edi+HDF_EXPECT]
    jne     HswFlipFirst
    mov     [edi+HDF_EXPECT], al
    cmp     [edi+HDF_LENGTH], dl
    jae     short HswFlipTrack
    inc     byte ptr [edi+HDF_LENGTH]
    cmp     [edi+HDF_LENGTH], dl
    jb      HswFlipPass
    ; Learning used the ordinary BIOS path. Any page may still be visible.
    mov     byte ptr [edi+HDF_PENDING], 0ffh
    mov     byte ptr [edi+HDF_LIVE], 0ffh
HswFlipTrack:
    mov     edx, 1
    shl     edx, cl
    push    edx                          ; requested page bit
    mov     eax, [ebx+10040h]            ; pipe A physical frame counter
    cmp     eax, [edi+HDF_FRAME]
    je      short HswFlipBefore
    mov     dl, [edi+HDF_PENDING]
    mov     [edi+HDF_LIVE], dl
HswFlipBefore:
    mov     [edi+HDF_FRAME], eax
    mov     byte ptr [edi+HDF_NESTED], 1
    mov     ebx, esi
    movzx   esi, [ebp.Client_DX]
    Push_Client_State
    VMMcall Begin_Nest_V86_Exec
    mov     [ebp.Client_AX], 4f07h
    mov     [ebp.Client_BX], 80h
    mov     [ebp.Client_CX], 0
    mov     [ebp.Client_DX], si
    mov     eax, 10h
    VMMcall Exec_Int
    movzx   esi, [ebp.Client_AX]
    VMMcall End_Nest_Exec
    Pop_Client_State
    pop     edx
    mov     byte ptr [edi+HDF_NESTED], 0
    cmp     esi, 004fh
    jne     HswFlipReset                 ; original immediate request can run
    mov     [ebp.Client_AX], si
    inc     V9xHswDosFlips
    mov     ebx, V9xHswDosDisplay
    mov     eax, [ebx+10040h]
    cmp     eax, [edi+HDF_FRAME]
    je      short HswFlipArmed
    ; A blank during the BIOS call may have latched either request.
    mov     cl, [edi+HDF_PENDING]
    or      cl, dl
    mov     [edi+HDF_LIVE], cl
HswFlipArmed:
    mov     [edi+HDF_FRAME], eax
    mov     [edi+HDF_PENDING], dl
    mov     cl, [edi+HDF_EXPECT]
    mov     edx, 1
    shl     edx, cl
    test    [edi+HDF_LIVE], dl
    jz      short HswFlipDone
    inc     V9xHswDosWaits
    mov     esi, eax
    rdtsc
    mov     ebp, eax                     ; saved by pushad; client reply is set
    mov     ecx, 262144
HswFlipPoll:
    mov     eax, [ebx+10040h]
    cmp     eax, esi
    jne     short HswFlipAdvanced
    rdtsc
    sub     eax, ebp
    cmp     eax, 220000000
    jae     short HswFlipTimeout
    dec     ecx
    jnz     short HswFlipPoll
HswFlipTimeout:
    mov     byte ptr [edi+HDF_LENGTH], 0 ; reacquire the ring on a stopped pipe
    jmp     short HswFlipDone
HswFlipAdvanced:
    inc     V9xHswDosCompleted
    mov     [edi+HDF_FRAME], eax
    mov     dl, [edi+HDF_PENDING]
    mov     [edi+HDF_LIVE], dl
HswFlipDone:
    popad
    clc
    ret
HswFlipFirst:
    mov     byte ptr [edi+HDF_LENGTH], 1
    mov     [edi+HDF_EXPECT], al
    jmp     short HswFlipPass
HswFlipReset:
    mov     byte ptr [edi+HDF_LENGTH], 0
HswFlipPass:
    popad
    stc
    ret
EndProc V9xMini_Hsw_Dos_Flip
ENDIF
ENDIF

IFDEF V9X_ADVFUNC_SHIELD
; The ADVFUNC shield, shipping form: one trap on 4AE8H, ADVFUNC_CNTL.
;
; Why: a windowed DOS box on a physical Trio64 writes 02H to 4AE8H from its
; V86 VM's video BIOS - the one access that VM makes to the 8514/A file, per
; the -IoTrace log of 2026-09-06 on A8U4I5 - and that write clears ENB EHFC.
; The chip leaves enhanced mode with the desktop still displayed, so CPU and
; CRTC address the same DRAM as VGA planes (the "doubled desktop"), and a
; CPU-data engine command caught mid-transfer never completes (the BARRY
; hang). The system VDD traps the VGA ports for a V86 VM and not this one, so
; the write reaches the hardware unless something else stands in the way.
; docs\issues\2026-09-06-dos-box-doubles-the-desktop-on-physical-trio64.md.
;
; What: the System VM's accesses pass through at their width, so the display
; driver's own writes to 4AE8H (its mode set) land unchanged. Any other VM's
; write is swallowed and counted; its reads still return the real register,
; so a BIOS that reads back sees the display driver's state rather than a
; shadow that disagrees with the hardware. String and repeated forms go back
; to Simulate_IO, which re-enters here one access at a time.
;
; The mini-VDD is one binary for every family, so the trap is installed on
; cards that do not decode 4AE8H too (ati, matrox, vbe). There the write
; would have reached nothing, and swallowing it changes nothing; the one
; card class where it would matter, an 8514/A-compatible driven by its own
; DOS software, is not one this project drives.
;
; VMM entry: EAX = data for an output, EBX = the VM, ECX = the I/O type,
; EDX = the port. Exit: EAX = the value for an input.
BeginProc V9xMini_AdvFunc_Handler
    test    ecx, STRING_IO OR REP_IO
    jz      short V9xMini_AdvFunc_Single
    VMMJmp  Simulate_IO

V9xMini_AdvFunc_Single:
    push    edi
    ; Disable_Local_Trapping for the System VM was measured not to take
    ; (SysVmOff=0 with Installed=21 on the trace build), so the System VM is
    ; told apart by handle on every access instead.
    push    ebx
    push    eax
    VMMcall Get_Sys_VM_Handle
    mov     edi, ebx
    pop     eax
    pop     ebx
    cmp     edi, ebx
    je      short V9xMini_AdvFunc_Perform
    test    ecx, OUTPUT
    jz      short V9xMini_AdvFunc_Perform
    inc     V9xAdvFuncShieldCount
    jmp     short V9xMini_AdvFunc_Done

    ; The access at its width. Bits 3-4 of the type are the width field:
    ; 0 byte, 8 word, 10H dword.
V9xMini_AdvFunc_Perform:
    mov     edi, ecx
    and     edi, 018h
    test    ecx, OUTPUT
    jnz     short V9xMini_AdvFunc_Out
    cmp     edi, 8
    je      short V9xMini_AdvFunc_InW
    cmp     edi, 010h
    je      short V9xMini_AdvFunc_InD
    in      al, dx
    jmp     short V9xMini_AdvFunc_Done
V9xMini_AdvFunc_InW:
    in      ax, dx
    jmp     short V9xMini_AdvFunc_Done
V9xMini_AdvFunc_InD:
    in      eax, dx
    jmp     short V9xMini_AdvFunc_Done
V9xMini_AdvFunc_Out:
    cmp     edi, 8
    je      short V9xMini_AdvFunc_OutW
    cmp     edi, 010h
    je      short V9xMini_AdvFunc_OutD
    out     dx, al
    jmp     short V9xMini_AdvFunc_Done
V9xMini_AdvFunc_OutW:
    out     dx, ax
    jmp     short V9xMini_AdvFunc_Done
V9xMini_AdvFunc_OutD:
    out     dx, eax

V9xMini_AdvFunc_Done:
    pop     edi
    ret
EndProc V9xMini_AdvFunc_Handler
ENDIF

; ESI points to ECX bytes. Preserve all registers and bound every UART wait.
BeginProc V9xMini_Serial_Write
    pushfd
    pushad

    cmp     V9xDebugOutput, 0
    je      short V9xMini_Serial_Done
    mov     dx, 03fbh
    in      al, dx
    cmp     al, 0ffh
    je      short V9xMini_Serial_Done
    mov     ah, al
    and     al, 07fh
    out     dx, al

V9xMini_Serial_Next:
    test    ecx, ecx
    jz      short V9xMini_Serial_Restore
    mov     ebx, 0000ffffh

V9xMini_Serial_Wait:
    mov     dx, 03fdh
    in      al, dx
    test    al, 020h
    jnz     short V9xMini_Serial_Send
    dec     ebx
    jnz     short V9xMini_Serial_Wait
    jmp     short V9xMini_Serial_Restore

V9xMini_Serial_Send:
    mov     al, [esi]
    mov     dx, 03f8h
    out     dx, al
    inc     esi
    dec     ecx
    jmp     short V9xMini_Serial_Next

V9xMini_Serial_Restore:
    mov     dx, 03fbh
    mov     al, ah
    out     dx, al

V9xMini_Serial_Done:
    popad
    popfd
    ret
EndProc V9xMini_Serial_Write

; Receive the display driver's VDD_REGISTER_DISPLAY_DRIVER_INFO call.
;
; MINIVDD routes that PM API service to this callback, function 0, and the
; parameters are whatever the driver and its own mini-VDD agree on - the DDK's
; three samples pass three different things. Ours passes the card's total video
; memory in ECX and nothing else; EAX and EBX are reserved by the contract.
;
; Entry: EBP -> the client register structure. Exit: nothing assumed, and the
; DDK's own handler simply rets.
;
; Values arrive through the client registers, not the live ones: the caller is
; ring-3 display-driver code whose register state the VMM has captured.
BeginProc MiniVDD_RegisterDisplayDriver
    pushfd
    pushad

    mov     eax, [ebp.Client_ECX]
    mov     V9xTotalVramBytes, eax

    ; Says in a capture that the main VDD routed the call here, which its EAX
    ; return does not: it answers the service number whether or not a mini-VDD
    ; handled it. Registration-time, so one line per boot.
    mov     esi, OFFSET32 V9xMiniRegDdLine
    mov     ecx, V9xMiniRegDdLineLength
    call    V9xMini_Serial_Write

    popad
    popfd
    ret
EndProc MiniVDD_RegisterDisplayDriver

; Tell the main VDD how much video memory the card has.
;
; Entry: EBX = the current VM handle, EBP -> its client registers.
; Exit:  CY and ECX = the size on success, NC when it is not known. Everything
;        except ECX is preserved, which is the contract MINIVDD documents and
;        the DDK's s3v mini-VDD implements in three instructions.
;
; Answering NC rather than zero when the driver has not registered yet is
; deliberate: zero is a size, and a VDD that believed it would be worse than a
; VDD that knows it was not told.
BeginProc MiniVDD_GetTotalVRAMSize
    ; Traced for the first few calls rather than once: the first query arrives
    ; before the display driver has reported a size, so what matters is whether
    ; the VDD asks again afterwards. Bounded so a capture stays readable.
    cmp     V9xVramAsked, 4
    jae     short V9xMini_Vram_Answer
    inc     V9xVramAsked
    pushfd
    pushad
    mov     esi, OFFSET32 V9xMiniVramAskLine
    mov     ecx, V9xMiniVramAskLineLength
    call    V9xMini_Serial_Write
    popad
    popfd

V9xMini_Vram_Answer:
    mov     ecx, V9xTotalVramBytes
    test    ecx, ecx
    jz      short V9xMini_Vram_Unknown
    stc
    ret
V9xMini_Vram_Unknown:
    clc
    ret
EndProc MiniVDD_GetTotalVRAMSize

; Update the S3 DPMS state without changing the active video mode.
;
; CL contains the S3 SR0D DPMS bits: bit 4 disables horizontal sync and bit 6
; disables vertical sync.  Windows power states map to 00h (D0), 10h (D1),
; 40h (D2), and 50h (D3).  The routine also clears CR56[2:1], the alternate
; S3 DPMS controls, and clears SR01[5] on wake in case the BIOS used the
; generic VGA screen-off bit.  All registers and flags are preserved.
;
; This is a positive family gate: only an S3 package build defines
; V9X_S3_DPMS.  The generic VBE mini-VDD runs on unknown silicon, including
; Intel, where these indexes do not name the registers above.  Keeping the
; body out of every non-S3 image makes an accidental foreign-register write
; impossible even if one of the four callers is reached.
BeginProc V9xMini_Set_Dpms
IFNDEF V9X_S3_DPMS
    ; A bare ret satisfies the documented contract by construction.
    ret
ELSE
    pushfd
    pushad

    ; Save and unlock the extended sequencer registers.
    mov     dx, 03c4h
    in      al, dx
    mov     bl, al
    mov     al, 08h
    out     dx, al
    inc     dx
    in      al, dx
    mov     bh, al
    mov     al, 06h
    out     dx, al

    ; Program SR0D horizontal/vertical sync suppression.
    dec     dx
    mov     al, 0dh
    out     dx, al
    inc     dx
    in      al, dx
    and     al, 0afh
    or      al, cl
    out     dx, al

    ; D0 must also undo the generic VGA sequencer screen-off bit.
    test    cl, cl
    jnz     short V9xMini_Dpms_Seq_Restore
    dec     dx
    mov     al, 01h
    out     dx, al
    inc     dx
    in      al, dx
    and     al, 0dfh
    out     dx, al

V9xMini_Dpms_Seq_Restore:
    ; Restore the sequencer extension lock and caller's index.
    dec     dx
    mov     al, 08h
    out     dx, al
    inc     dx
    mov     al, bh
    out     dx, al
    dec     dx
    mov     al, bl
    out     dx, al

    ; On wake, clear CR56[2:1].  Some S3 BIOSes use these alternate DPMS
    ; controls in addition to SR0D.  Select the mono/color CRTC from 3CCh.
    test    cl, cl
    jnz     short V9xMini_Dpms_Done
    mov     dx, 03cch
    in      al, dx
    test    al, 01h
    jz      short V9xMini_Dpms_Mono
    mov     dx, 03d4h
    jmp     short V9xMini_Dpms_Crtc_Selected
V9xMini_Dpms_Mono:
    mov     dx, 03b4h
V9xMini_Dpms_Crtc_Selected:
    in      al, dx
    mov     bl, al

    ; Save CR38/CR39, unlock S3 system registers, clear CR56 DPMS bits,
    ; then restore the locks and the caller's CRTC index.
    mov     al, 38h
    out     dx, al
    inc     dx
    in      al, dx
    mov     bh, al
    dec     dx
    mov     al, 39h
    out     dx, al
    inc     dx
    in      al, dx
    mov     ch, al
    dec     dx
    mov     al, 38h
    out     dx, al
    inc     dx
    mov     al, 48h
    out     dx, al
    dec     dx
    mov     al, 39h
    out     dx, al
    inc     dx
    mov     al, 0a5h
    out     dx, al
    dec     dx
    mov     al, 56h
    out     dx, al
    inc     dx
    in      al, dx
    and     al, 0f9h
    out     dx, al
    dec     dx
    mov     al, 39h
    out     dx, al
    inc     dx
    mov     al, ch
    out     dx, al
    dec     dx
    mov     al, 38h
    out     dx, al
    inc     dx
    mov     al, bh
    out     dx, al
    dec     dx
    mov     al, bl
    out     dx, al

V9xMini_Dpms_Done:
    popad
    popfd
    ret
ENDIF
EndProc V9xMini_Set_Dpms

IFDEF V9X_ATI_DPMS
; The Mach64's monitor power, for the ati family only: V9xMini_Set_Dpms stays a
; bare ret outside S3 builds, so its callers call this beside it, and the VESA
; post hook calls it with D0 after every 4F02h mode set.
;
; CRTC_GEN_CNTL bit 2 disables horizontal sync and bit 3 vertical sync
; (xf86-video-mach64 atiregs.h; ATIMach64SetDPMSMode in atimach64.c maps
; standby to HSYNC_DIS, suspend to VSYNC_DIS, off to both, and on to
; neither). Reached as a dword at block I/O base + 1Ch: CRTC_GEN_CNTL is
; block index 07h, and atiprobe.c takes block I/O whenever BAR1 is present.
; Without this D0, an APM Stand By left the 86Box Mach64 VT2 dark
; (docs\decisions\2026-11-24-standby-monitor-power-s3-ati.md); later Radeons
; keep their sync controls elsewhere and are not found here.
V9X_M64_BLOCK_CRTC_GEN_CNTL equ 1ch
V9X_M64_CRTC_HSYNC_DIS      equ 04h
V9X_M64_CRTC_VSYNC_DIS      equ 08h
V9X_ATI_PCI_ADDRESS         equ 0cf8h  ; PCI configuration mechanism 1
V9X_ATI_PCI_DATA            equ 0cfch
V9X_ATI_PCI_ENABLE          equ 80000000h
V9X_ATI_PCI_COMMAND         equ 04h
V9X_ATI_PCI_BAR1            equ 14h
V9X_ATI_PCI_BUS_MAX         equ 16     ; bus 0-15, as V9xMini_Find_Adapter
V9X_ATI_VENDOR              equ 1002h

; Entry: CL = the SR0D bits of V9xMini_Set_Dpms (00h D0, 10h D1, 40h D2,
; 50h D3). All registers and flags are preserved.
BeginProc V9xMini_Ati_Set_Dpms
    pushfd
    pushad
    mov     edx, V9xAtiCrtcGenCntlPort
    test    edx, edx
    jz      short V9xMini_Ati_Dpms_Done

    ; SR0D bit 4 (D1, standby) is horizontal sync off, bit 6 (D2, suspend)
    ; vertical sync off; D3 sets both.
    xor     ebx, ebx
    test    cl, 10h
    jz      short V9xMini_Ati_Dpms_V
    or      bl, V9X_M64_CRTC_HSYNC_DIS
V9xMini_Ati_Dpms_V:
    test    cl, 40h
    jz      short V9xMini_Ati_Dpms_Write
    or      bl, V9X_M64_CRTC_VSYNC_DIS
V9xMini_Ati_Dpms_Write:
    in      eax, dx
    and     eax, NOT (V9X_M64_CRTC_HSYNC_DIS OR V9X_M64_CRTC_VSYNC_DIS)
    or      eax, ebx
    out     dx, eax

V9xMini_Ati_Dpms_Done:
    popad
    popfd
    ret
EndProc V9xMini_Ati_Set_Dpms

; Device_Init: find the first Mach64-class function (V9xAtiVtIds or
; V9xAtiChipIds) with I/O decoding on and an I/O BAR1, and record its
; CRTC_GEN_CNTL port. Reads config space only; no BAR sizing. A port that
; reads all ones is not decoding and is not recorded.
BeginProc V9xMini_Ati_Find_Crtc
    pushad
    mov     ebx, V9X_ATI_PCI_ENABLE

V9xMini_Ati_Find_Next_Fn:
    mov     eax, ebx
    mov     dx, V9X_ATI_PCI_ADDRESS
    out     dx, eax
    mov     dx, V9X_ATI_PCI_DATA
    in      eax, dx
    cmp     ax, V9X_ATI_VENDOR
    jne     short V9xMini_Ati_Find_Skip
    shr     eax, 16

    xor     ecx, ecx
V9xMini_Ati_Find_Vt:
    cmp     ax, V9xAtiVtIds[ecx*2]
    je      short V9xMini_Ati_Find_Match
    inc     ecx
    cmp     ecx, V9X_ATI_VT_COUNT
    jb      short V9xMini_Ati_Find_Vt
    xor     ecx, ecx
V9xMini_Ati_Find_Chip:
    cmp     ax, V9xAtiChipIds[ecx*2]
    je      short V9xMini_Ati_Find_Match
    inc     ecx
    cmp     ecx, V9X_ATI_CHIP_COUNT
    jb      short V9xMini_Ati_Find_Chip

V9xMini_Ati_Find_Skip:
    add     ebx, 100h
    cmp     ebx, V9X_ATI_PCI_ENABLE + (V9X_ATI_PCI_BUS_MAX shl 16)
    jb      short V9xMini_Ati_Find_Next_Fn
    jmp     short V9xMini_Ati_Find_None

V9xMini_Ati_Find_Match:
    lea     eax, [ebx + V9X_ATI_PCI_COMMAND]
    mov     dx, V9X_ATI_PCI_ADDRESS
    out     dx, eax
    mov     dx, V9X_ATI_PCI_DATA
    in      eax, dx
    test    al, 1                      ; I/O space decoding
    jz      short V9xMini_Ati_Find_Skip
    lea     eax, [ebx + V9X_ATI_PCI_BAR1]
    mov     dx, V9X_ATI_PCI_ADDRESS
    out     dx, eax
    mov     dx, V9X_ATI_PCI_DATA
    in      eax, dx
    test    al, 1                      ; an I/O BAR
    jz      short V9xMini_Ati_Find_Skip
    and     eax, 0fffch
    jz      short V9xMini_Ati_Find_Skip
    add     eax, V9X_M64_BLOCK_CRTC_GEN_CNTL
    mov     edx, eax
    in      eax, dx
    cmp     eax, 0ffffffffh
    je      short V9xMini_Ati_Find_Skip
    mov     V9xAtiCrtcGenCntlPort, edx
    mov     esi, OFFSET32 V9xMiniAtiDpmsFoundLine
    mov     ecx, V9xMiniAtiDpmsFoundLineLength
    call    V9xMini_Serial_Write
    jmp     short V9xMini_Ati_Find_Done

V9xMini_Ati_Find_None:
    mov     esi, OFFSET32 V9xMiniAtiDpmsNoneLine
    mov     ecx, V9xMiniAtiDpmsNoneLineLength
    call    V9xMini_Serial_Write

V9xMini_Ati_Find_Done:
    popad
    ret
EndProc V9xMini_Ati_Find_Crtc
ENDIF

; Windows 98 DDK SET_MONITOR_POWER_STATE callback.
; Entry: [ESP+4] devnode, [ESP+8] CM_POWERSTATE_D0..D3.
; Exit:  EAX = CR_SUCCESS when handled, CR_DEFAULT for an unknown state.
BeginProc MiniVDD_SetMonitorPowerState
    mov     eax, [esp+8]
    cmp     eax, 00000001h             ; CM_POWERSTATE_D0
    je      short V9xMini_Set_Monitor_D0
    cmp     eax, 00000002h             ; CM_POWERSTATE_D1
    je      short V9xMini_Set_Monitor_D1
    cmp     eax, 00000004h             ; CM_POWERSTATE_D2
    je      short V9xMini_Set_Monitor_D2
    cmp     eax, 00000008h             ; CM_POWERSTATE_D3
    je      short V9xMini_Set_Monitor_D3
    mov     eax, 00000001h             ; CR_DEFAULT
    ret

V9xMini_Set_Monitor_D0:
    xor     ecx, ecx
    call    V9xMini_Set_Dpms
IFDEF V9X_ATI_DPMS
    call    V9xMini_Ati_Set_Dpms
ENDIF
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, V9X_I9XX_EVENT_KIND_DPMS
    xor     ebx, ebx
    call    V9xMini_I9xx_Event_Capture
ENDIF
    mov     esi, OFFSET32 V9xMiniPowerOnLine
    mov     ecx, V9xMiniPowerOnLineLength
    call    V9xMini_Serial_Write
    xor     eax, eax                   ; CR_SUCCESS
    ret
V9xMini_Set_Monitor_D1:
    mov     ecx, 10h
    jmp     short V9xMini_Set_Monitor_Low_Power
V9xMini_Set_Monitor_D2:
    mov     ecx, 40h
    jmp     short V9xMini_Set_Monitor_Low_Power
V9xMini_Set_Monitor_D3:
    mov     ecx, 50h
V9xMini_Set_Monitor_Low_Power:
    call    V9xMini_Set_Dpms
IFDEF V9X_ATI_DPMS
    call    V9xMini_Ati_Set_Dpms
ENDIF
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, V9X_I9XX_EVENT_KIND_DPMS
    movzx   ebx, cx
    call    V9xMini_I9xx_Event_Capture
ENDIF
    mov     esi, OFFSET32 V9xMiniPowerOffLine
    mov     ecx, V9xMiniPowerOffLineLength
    call    V9xMini_Serial_Write
    xor     eax, eax                   ; CR_SUCCESS
    ret
EndProc MiniVDD_SetMonitorPowerState

; Windows 98 DDK GET_MONITOR_POWER_STATE_CAPS callback.
;
; S3 builds advertise D0-D3, because their V9xMini_Set_Dpms has a body: Windows
; then calls SET_MONITOR_POWER_STATE low before an APM Stand By and D0 after
; the resume, and the D0 write clears the SR0D/CR56 sync-disable bits that
; something outside our hooks sets across the suspend. Advertising D0 only
; (2026-08-11) left those bits set and the screen off after Stand By on the
; 86Box ViRGE/DX; D0-D3 brought it back there, and a monitor off/on cycle too
; (docs\decisions\2026-11-24-standby-monitor-power-s3-ati.md).
;
; ati builds advertise D0-D3 when V9xMini_Ati_Find_Crtc found a Mach64 to
; write; on a Radeon, which it does not find, they keep D0 only. With D0-D3
; and no D0 body the 86Box Mach64 VT2 stayed dark (same record).
;
; Every other family keeps D0 only: its Set_Dpms is a bare ret, so a D0 call
; would restore nothing. -MonitorPowerTrial advertises D0-D3 in any family
; but ati, as an instrument.
BeginProc MiniVDD_GetMonitorPowerStateCaps
IFDEF V9X_S3_DPMS
    mov     eax, 0000000fh
ELSEIFDEF V9X_ATI_DPMS
    ; D0-D3 only when a Mach64's CRTC_GEN_CNTL was found to write.
    mov     eax, 00000001h
    cmp     V9xAtiCrtcGenCntlPort, 0
    je      short V9xMini_Caps_Done
    mov     eax, 0000000fh
ELSEIFDEF V9X_MONITOR_POWER_TRIAL
    mov     eax, 0000000fh
ELSE
    mov     eax, 00000001h
ENDIF
V9xMini_Caps_Done:
IFDEF V9X_VESA_TRACE
    ; Which caps Windows was given, and when it asked.
    pushfd
    pushad
    mov     edi, OFFSET32 V9xMiniCapsTraceAt
    call    V9xMini_Vesa_Trace_Hex16
    mov     esi, OFFSET32 V9xMiniCapsTraceLine
    mov     ecx, V9xMiniCapsTraceLineLength
    call    V9xMini_Serial_Write
    popad
    popfd
ENDIF
    ret
EndProc MiniVDD_GetMonitorPowerStateCaps

IFDEF V9X_VESA_TRACE
; AX as four ASCII hex digits at EDI, for the VESA trace lines. Its own copy:
; V9xMini_Hex16 assembles away in builds without the VBE collection.
; Clobbers EAX, EBX, ECX and EDI; the callers save everything.
BeginProc V9xMini_Vesa_Trace_Hex16
    mov     ebx, eax
    mov     ecx, 4
V9xMini_Vesa_Trace_Hex16_Next:
    rol     bx, 4
    mov     al, bl
    and     al, 0Fh
    add     al, '0'
    cmp     al, '9'
    jbe     short V9xMini_Vesa_Trace_Hex16_Store
    add     al, 'a' - '9' - 1
V9xMini_Vesa_Trace_Hex16_Store:
    mov     [edi], al
    inc     edi
    dec     ecx
    jnz     short V9xMini_Vesa_Trace_Hex16_Next
    ret
EndProc V9xMini_Vesa_Trace_Hex16
ENDIF

; Handle VESA DPMS Set Display Power State before the video BIOS sees it.
; Legacy master VDDs use this route when their dispatch table predates the
; Windows 98 4.1 monitor-power entries.  Carry set means fully handled.
; Entry: AX=VESA function, EBP=Client_Reg_Struc (BL=0 query or BL=1 set).
BeginProc MiniVDD_VESASupport
IFDEF V9X_VESA_TRACE
    ; Says whether Windows routes a VESA call through us on the DOS-box round
    ; trip. This hook is already installed and shipping, so the trace touches
    ; no new dispatch slot - which matters, because installing one on a
    ; screen-switch callback breaks the transition outright
    ; (docs\decisions\2026-08-28-dos-box-exit-ninth-dot.md, experiment 3).
    ;
    ; At the top of the proc, before the function test: an insertion here does
    ; not lengthen the short jumps below, because it sits before both the jumps
    ; and their targets. Every call is traced, not just 4F10h - "some VESA call
    ; arrived and it was not the one we handle" is an answer too.
    pushfd
    pushad

    ; The function and BX in the line: "some VESA call arrived" is not
    ; enough to tell a DPMS call from a mode query.
    mov     edi, OFFSET32 V9xMiniVesaEntryAxAt
    call    V9xMini_Vesa_Trace_Hex16
    mov     ax, [ebp.Client_BX]
    mov     edi, OFFSET32 V9xMiniVesaEntryBxAt
    call    V9xMini_Vesa_Trace_Hex16
    mov     esi, OFFSET32 V9xMiniVesaEntryLine
    mov     ecx, V9xMiniVesaEntryLineLength
    call    V9xMini_Serial_Write

    popad
    popfd
ENDIF
    cmp     ax, 4f10h
    jne     short V9xMini_Vesa_Default
    cmp     [ebp.Client_BL], 00h
    je      short V9xMini_Vesa_Query
    cmp     [ebp.Client_BL], 01h
    jne     short V9xMini_Vesa_Default
    push    ecx
    mov     cl, [ebp.Client_BH]
    test    cl, cl
    jz      short V9xMini_Vesa_D0
    cmp     cl, 01h
    je      short V9xMini_Vesa_D1
    cmp     cl, 02h
    je      short V9xMini_Vesa_D2
    cmp     cl, 04h
    je      short V9xMini_Vesa_D3
    pop     ecx
    jmp     short V9xMini_Vesa_Default
V9xMini_Vesa_D0:
    xor     ecx, ecx
    jmp     short V9xMini_Vesa_Apply
V9xMini_Vesa_D1:
    mov     ecx, 10h
    jmp     short V9xMini_Vesa_Apply
V9xMini_Vesa_D2:
    mov     ecx, 40h
    jmp     short V9xMini_Vesa_Apply
V9xMini_Vesa_D3:
    mov     ecx, 50h
V9xMini_Vesa_Apply:
    call    V9xMini_Set_Dpms
IFDEF V9X_ATI_DPMS
    call    V9xMini_Ati_Set_Dpms
ENDIF
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, V9X_I9XX_EVENT_KIND_DPMS
    movzx   ebx, byte ptr [ebp.Client_BH]
    call    V9xMini_I9xx_Event_Capture
ENDIF
    mov     [ebp.Client_AX], 004fh      ; VESA call supported and successful
    pop     ecx
    stc
    ret
V9xMini_Vesa_Query:
    mov     [ebp.Client_BX], 0000h      ; no low-power DPMS states supported
    mov     [ebp.Client_AX], 004fh
    stc
    ret
V9xMini_Vesa_Default:
    clc
    ret
EndProc MiniVDD_VESASupport

; Legacy Win9x master VDDs issue VESA 4F10h directly when the 4.1 monitor-
; power callbacks are unavailable.  The post hook runs after that BIOS call;
; on a Set Display Power State / D0 request, force the S3 DPMS controls back
; on so a BIOS/emulator combination cannot leave the display latched blank.
; Entry: DX = VESA function, EBP = Client_Reg_Struc.  Preserve used registers.
BeginProc MiniVDD_VESACallPostProcessing
IFDEF V9X_VESA_TRACE
    pushfd
    pushad

    mov     ax, dx
    mov     edi, OFFSET32 V9xMiniVesaPostDxAt
    call    V9xMini_Vesa_Trace_Hex16
    mov     ax, [ebp.Client_BX]
    mov     edi, OFFSET32 V9xMiniVesaPostBxAt
    call    V9xMini_Vesa_Trace_Hex16
    mov     esi, OFFSET32 V9xMiniVesaPostLine
    mov     ecx, V9xMiniVesaPostLineLength
    call    V9xMini_Serial_Write

    popad
    popfd
ENDIF
IFDEF V9X_ATI_DPMS
    ; A VBE mode set means the display is wanted on: clear the Mach64's sync
    ; disables after it. Windows re-enables the display through 4F02h after
    ; every APM resume, but called SET_MONITOR_POWER_STATE across Stand By on
    ; one 86Box Mach64 boot in four, and the BIOS mode set leaves the bits as
    ; they are (docs\decisions\2026-11-24-standby-monitor-power-s3-ati.md).
    cmp     dx, 4f02h
    jne     short V9xMini_Vesa_Post_Not_Mode
    push    ecx
    xor     ecx, ecx
    call    V9xMini_Ati_Set_Dpms
    pop     ecx
V9xMini_Vesa_Post_Not_Mode:
ENDIF
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    ; Restore the output bit when a successful BIOS mode set clears it.
    ; The helper refuses until the Haswell MMIO mapping exists.
    cmp     dx, 4f02h
    jne     short V9xMini_Vesa_Post_Not_Hsw_Mode
    cmp     word ptr [ebp.Client_AX], 004fh
    jne     short V9xMini_Vesa_Post_Not_Hsw_Mode
    call    V9xMini_Hsw_Hdmi_Audio
V9xMini_Vesa_Post_Not_Hsw_Mode:
ENDIF
    cmp     dx, 4f10h
    jne     short V9xMini_Vesa_Post_Done
    push    eax
    mov     ax, [ebp.Client_BX]
    cmp     al, 01h                   ; Set Display Power State
    jne     short V9xMini_Vesa_Post_Restore
    test    ah, ah                    ; BH=0 is D0 / monitor on
    jnz     short V9xMini_Vesa_Post_Restore
    push    ecx
    xor     ecx, ecx
    call    V9xMini_Set_Dpms
IFDEF V9X_ATI_DPMS
    call    V9xMini_Ati_Set_Dpms
ENDIF
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, V9X_I9XX_EVENT_KIND_DPMS
    xor     ebx, ebx
    call    V9xMini_I9xx_Event_Capture
ENDIF
    pop     ecx
V9xMini_Vesa_Post_Restore:
    pop     eax
V9xMini_Vesa_Post_Done:
    ret
EndProc MiniVDD_VESACallPostProcessing

IFDEF V9X_INTEL_MMIO_FINGERPRINT
; EAX = current BAR0 physical base. Returns AX=1 after two complete reads.
; Refuses a moved BAR rather than leaking another permanent physical mapping.
BeginProc V9xMini_I9xx_Capture
    pushad
    mov     V9xI9xxValid, 0

    cmp     eax, 01000000h
    jb      V9xMini_I9xx_Capture_Done
    cmp     eax, 0fff80000h
    ja      V9xMini_I9xx_Capture_Done
    test    eax, V9X_I9XX_MMIO_BYTES - 1
    jnz     V9xMini_I9xx_Capture_Done

    cmp     V9xI9xxMmioLinear, 0
    je      short V9xMini_I9xx_Capture_Map
    cmp     eax, V9xI9xxMmioBase
    jne     V9xMini_I9xx_Capture_Done
    jmp     short V9xMini_I9xx_Capture_Read

V9xMini_I9xx_Capture_Map:
    mov     V9xI9xxMmioBase, eax
    VMMcall _MapPhysToLinear,<eax,V9X_I9XX_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_I9xx_Capture_Map_Failed
    mov     V9xI9xxMmioLinear, eax
    jmp     short V9xMini_I9xx_Capture_Read
V9xMini_I9xx_Capture_Map_Failed:
    mov     V9xI9xxMmioBase, 0
    jmp     V9xMini_I9xx_Capture_Done

V9xMini_I9xx_Capture_Read:
    mov     esi, V9xI9xxMmioLinear
    mov     edi, OFFSET32 V9xI9xxOffsets
    mov     edx, OFFSET32 V9xI9xxFirst
    mov     ecx, V9X_I9XX_SNAPSHOT_DWORDS
V9xMini_I9xx_Capture_First:
    mov     ebx, [edi]
    mov     eax, [esi+ebx]
    mov     [edx], eax
    add     edi, 4
    add     edx, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Capture_First

    mov     edi, OFFSET32 V9xI9xxOffsets
    mov     edx, OFFSET32 V9xI9xxSecond
    mov     ecx, V9X_I9XX_SNAPSHOT_DWORDS
V9xMini_I9xx_Capture_Second:
    mov     ebx, [edi]
    mov     eax, [esi+ebx]
    mov     [edx], eax
    add     edi, 4
    add     edx, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Capture_Second
    mov     V9xI9xxValid, 1

V9xMini_I9xx_Capture_Done:
    popad
    movzx   eax, V9xI9xxValid
    ret
EndProc V9xMini_I9xx_Capture

; EAX=value, EDX=FNV-1a state. Returns the updated state in EDX.
BeginProc V9xMini_I9xx_Hash_Dword
    push    ecx
    mov     ecx, 4
V9xMini_I9xx_Hash_Byte:
    movzx   ebx, al
    xor     edx, ebx
    imul    edx, edx, 01000193h
    shr     eax, 8
    loop    V9xMini_I9xx_Hash_Byte
    pop     ecx
    ret
EndProc V9xMini_I9xx_Hash_Dword

; EAX = linear base of the reserve, EBX = byte offset, ECX = dword count.
; Returns the FNV-1a hash in EDX. READ-ONLY: the only memory access is the
; load below, and check-tree.ps1 asserts there are exactly two call sites
; and no store through a register-indirect destination anywhere in it.
BeginProc V9xMini_I9xx_Hash_Range
    push    eax
    push    ebx
    push    ecx
    push    esi
    mov     esi, eax
    add     esi, ebx
    mov     edx, 0811c9dc5h
V9xMini_I9xx_Hash_Range_Next:
    mov     eax, [esi]
    call    V9xMini_I9xx_Hash_Dword
    add     esi, 4
    loop    V9xMini_I9xx_Hash_Range_Next
    pop     esi
    pop     ecx
    pop     ebx
    pop     eax
    ret
EndProc V9xMini_I9xx_Hash_Range

; EAX = current BAR3 physical base. Maps exactly 256 KiB, then hashes two
; complete read-only passes. A moved BAR is refused rather than mapped again.
BeginProc V9xMini_I9xx_Gtt_Capture
    pushad
    mov     V9xI9xxGttValid, 0
    cmp     eax, 01000000h
    jb      V9xMini_I9xx_Gtt_Done
    cmp     eax, 0fffC0000h
    ja      V9xMini_I9xx_Gtt_Done
    test    eax, V9X_I9XX_GTT_BYTES - 1
    jnz     V9xMini_I9xx_Gtt_Done

    cmp     V9xI9xxGttLinear, 0
    je      short V9xMini_I9xx_Gtt_Map
    cmp     eax, V9xI9xxGttBase
    jne     V9xMini_I9xx_Gtt_Done
    jmp     short V9xMini_I9xx_Gtt_Read
V9xMini_I9xx_Gtt_Map:
    mov     V9xI9xxGttBase, eax
    mov     V9xI9xxGttInBar0, 0
    mov     edx, V9xI9xxMmioBase
    test    edx, edx
    jz      short V9xMini_I9xx_Gtt_Map_Window
    add     edx, V9X_I9XX_MMIO_BYTES
    cmp     eax, edx
    je      short V9xMini_I9xx_Gtt_Adjacent
    ; Ironlake: the GTT at BAR0 + 2 MiB, and the same 965 fences.
    add     edx, V9X_I9XX_GEN5_GTT_OFFSET - V9X_I9XX_MMIO_BYTES
    cmp     eax, edx
    jne     short V9xMini_I9xx_Gtt_Map_Window
    jmp     short V9xMini_I9xx_Gtt_In_Bar0
    ; BAR0 + 512 KiB is the GM965's GTT inside its 1 MiB BAR0, but the
    ; 915GM's BIOS places its own BAR3 there too (BAR0 D0000000, BAR3
    ; D0080000, M-8Z30ST, docs\decisions\2026-11-26-gma900-m8z30st-release-
    ; probes.md). A Gen3 GTT is its BAR3, config 1Ch; on Gen4 and Gen5 1Ch
    ; is the 64-bit GMADR's upper half, zero, so it never matches there.
V9xMini_I9xx_Gtt_Adjacent:
    push    eax
    mov     eax, V9X_I9XX_POOL_CFG_IGD + 1Ch
    call    V9xMini_I9xx_Pool_Igd_Config
    and     eax, 0fffffff0h
    mov     edx, eax
    pop     eax
    cmp     eax, edx
    je      short V9xMini_I9xx_Gtt_Map_Window
V9xMini_I9xx_Gtt_In_Bar0:
    mov     V9xI9xxGttInBar0, 1
V9xMini_I9xx_Gtt_Map_Window:
    VMMcall _MapPhysToLinear,<eax,V9X_I9XX_GTT_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_I9xx_Gtt_Map_Failed
    mov     V9xI9xxGttLinear, eax
    jmp     short V9xMini_I9xx_Gtt_Read
V9xMini_I9xx_Gtt_Map_Failed:
    mov     V9xI9xxGttBase, 0
    mov     V9xI9xxGttInBar0, 0
    jmp     V9xMini_I9xx_Gtt_Done

V9xMini_I9xx_Gtt_Read:
    mov     edi, V9xI9xxGttLinear
    mov     edx, 0811c9dc5h
    mov     ecx, V9X_I9XX_GTT_ENTRY_COUNT
V9xMini_I9xx_Gtt_Hash_A:
    mov     eax, [edi]
    call    V9xMini_I9xx_Hash_Dword
    add     edi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Gtt_Hash_A
    mov     V9xI9xxGttHashA, edx

    mov     edi, V9xI9xxGttLinear
    mov     edx, 0811c9dc5h
    mov     ecx, V9X_I9XX_GTT_ENTRY_COUNT
V9xMini_I9xx_Gtt_Hash_B:
    mov     eax, [edi]
    call    V9xMini_I9xx_Hash_Dword
    add     edi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Gtt_Hash_B
    mov     V9xI9xxGttHashB, edx
    mov     V9xI9xxGttValid, 1

V9xMini_I9xx_Gtt_Done:
    popad
    movzx   eax, V9xI9xxGttValid
    ret
EndProc V9xMini_I9xx_Gtt_Capture

; Returns EDX = the event offset table for this part's layout: Gen3's,
; or Gen4's when the GTT lies in BAR0 (see V9xI9xxEventOffsetsGen4).
BeginProc V9xMini_I9xx_Event_Table
    mov     edx, OFFSET32 V9xI9xxEventOffsets
    cmp     V9xI9xxGttInBar0, 0
    je      short V9xMini_I9xx_Event_Table_Done
    mov     edx, OFFSET32 V9xI9xxEventOffsetsGen4
V9xMini_I9xx_Event_Table_Done:
    ret
EndProc V9xMini_I9xx_Event_Table

; EAX=event kind, EBX=event context. Capture only after both Phase 1 mappings
; exist. Every MMIO field is read twice and the full GTT is hashed twice; no
; store targets either mapped aperture. Returns EAX=1 when retained.
BeginProc V9xMini_I9xx_Event_Capture
    cmp     V9xI9xxEventBusy, 0
    jne     V9xMini_I9xx_Event_Drop
    mov     V9xI9xxEventBusy, 1
    mov     V9xI9xxEventResult, 0
    mov     V9xI9xxEventKind, eax
    mov     V9xI9xxEventContext, ebx
    pushad

    cmp     V9xI9xxValid, 0
    je      V9xMini_I9xx_Event_Unavailable_Saved
    cmp     V9xI9xxGttValid, 0
    je      V9xMini_I9xx_Event_Unavailable_Saved
    movzx   eax, V9xI9xxEventCount
    cmp     eax, V9X_I9XX_EVENT_MAX
    jae     V9xMini_I9xx_Event_Drop_Saved
    imul    eax, eax, V9X_I9XX_EVENT_BYTES
    mov     edi, OFFSET32 V9xI9xxEventRecords
    add     edi, eax
    movzx   eax, V9xI9xxEventCount
    inc     eax
    mov     [edi], eax
    mov     eax, V9xI9xxEventKind
    mov     [edi+4], eax
    mov     eax, V9xI9xxEventContext
    mov     [edi+8], eax

    mov     ebp, V9X_I9XX_EVENT_COMPLETE or V9X_I9XX_EVENT_MMIO_STABLE
    mov     esi, V9xI9xxMmioLinear
    call    V9xMini_I9xx_Event_Table
    lea     ebx, [edi+16]
    mov     ecx, 14
V9xMini_I9xx_Event_Mmio_First:
    mov     eax, [edx]
    mov     eax, [esi+eax]
    mov     [ebx], eax
    add     edx, 4
    add     ebx, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Event_Mmio_First

    call    V9xMini_I9xx_Event_Table
    lea     ebx, [edi+16]
    mov     ecx, 14
V9xMini_I9xx_Event_Mmio_Second:
    mov     eax, [edx]
    mov     eax, [esi+eax]
    cmp     eax, [ebx]
    je      short V9xMini_I9xx_Event_Mmio_Same
    and     ebp, 0fffffffdh
V9xMini_I9xx_Event_Mmio_Same:
    add     edx, 4
    add     ebx, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Event_Mmio_Second

    mov     esi, V9xI9xxGttLinear
    mov     edx, 0811c9dc5h
    mov     ecx, V9X_I9XX_GTT_ENTRY_COUNT
V9xMini_I9xx_Event_Gtt_A:
    mov     eax, [esi]
    call    V9xMini_I9xx_Hash_Dword
    add     esi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Event_Gtt_A
    mov     [edi+72], edx

    mov     esi, V9xI9xxGttLinear
    mov     edx, 0811c9dc5h
    mov     ecx, V9X_I9XX_GTT_ENTRY_COUNT
V9xMini_I9xx_Event_Gtt_B:
    mov     eax, [esi]
    call    V9xMini_I9xx_Hash_Dword
    add     esi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Event_Gtt_B
    mov     [edi+76], edx
    cmp     edx, [edi+72]
    jne     short V9xMini_I9xx_Event_Gtt_Compared
    or      ebp, V9X_I9XX_EVENT_GTT_STABLE
V9xMini_I9xx_Event_Gtt_Compared:
    mov     eax, [edi+20]
    and     eax, 001ffff8h
    mov     ebx, [edi+24]
    and     ebx, 001ffff8h
    cmp     eax, ebx
    jne     short V9xMini_I9xx_Event_Ring_Compared
    or      ebp, V9X_I9XX_EVENT_RING_IDLE
V9xMini_I9xx_Event_Ring_Compared:
    test    dword ptr [edi+32], 1
    jnz     short V9xMini_I9xx_Event_Ring_Controlled
    or      ebp, V9X_I9XX_EVENT_RING_DISABLED
V9xMini_I9xx_Event_Ring_Controlled:
    test    dword ptr [edi+16], 1
    jz      short V9xMini_I9xx_Event_Pgtbl_Checked
    or      ebp, V9X_I9XX_EVENT_PGTBL_VALID
V9xMini_I9xx_Event_Pgtbl_Checked:
    mov     [edi+12], ebp
    inc     V9xI9xxEventCount
    mov     V9xI9xxEventResult, 1
    jmp     short V9xMini_I9xx_Event_Done_Saved

V9xMini_I9xx_Event_Drop_Saved:
    inc     V9xI9xxEventDropped
V9xMini_I9xx_Event_Unavailable_Saved:
V9xMini_I9xx_Event_Done_Saved:
    popad
    mov     V9xI9xxEventBusy, 0
    movzx   eax, V9xI9xxEventResult
    ret
V9xMini_I9xx_Event_Drop:
    inc     V9xI9xxEventDropped
    xor     eax, eax
    ret
EndProc V9xMini_I9xx_Event_Capture

; EAX=reserve physical, ECX=next stream index, EDX=dword. Every value is
; checked against the approved ten-dword stream before entering the ring.
; Stage 0 also fills the scratch page with the guard pattern. This does not
; touch MMIO and is reachable only after the 16-bit side persisted intent.
; Every refusal below records why in V9xI9xxRingStageFail, which the API hands
; back in Client_EBX. A bare "the VxD said no" cost an armed boot on
; 2026-09-14: seven conditions, one return value, and no serial port to ask.
BeginProc V9xMini_I9xx_Ring_Stage
    pushad
    mov     V9xI9xxRingResult, 0

    ; Phase selector in ESI. Two phases, TWO TABLES and TWO COUNTERS, so a
    ; Phase 4 dword can never be staged into a Phase 5 slot - and the two
    ; streams occupy disjoint regions of the ring, so they cannot overlap
    ; even if a counter were wrong.
    mov     V9xI9xxRingStageFail, 11
    cmp     esi, 4
    je      V9xMini_I9xx_Ring_Stage_Phase4
    cmp     esi, 6
    je      V9xMini_I9xx_Ring_Stage_Phase6
    cmp     esi, 5
    jne     V9xMini_I9xx_Ring_Stage_Done
IFDEF V9X_I9XX_PHASE5_SUBMIT
    mov     V9xI9xxStageTable, OFFSET32 V9xI9xxPhase5Table
    mov     V9xI9xxStageBound, V9X_I9XX_P5_DWORDS
    mov     V9xI9xxStageRingOff, V9X_I9XX_P5_RING_OFFSET
    movzx   ebx, V9xI9xxP5Staged
    jmp     V9xMini_I9xx_Ring_Stage_Selected
ELSE
    ; Phase 5 staging is compiled out. The verb refuses rather than
    ; silently accepting a dword it would never submit.
    jmp     V9xMini_I9xx_Ring_Stage_Done
ENDIF
IFDEF V9X_I9XX_PHASE5_SUBMIT
; Phase 6: one scene of the generated scene table, selected by EDI.
;
; The table, the bound and the primitive boundary all come from the generated
; directories rather than from constants here, for the reason the executor's
; submission boundaries now do: a number written in two places drifts, and the
; literal 50 that survived the stream shrinking from 66 dwords to 63 is what
; that costs.
;
; Scenes share Phase 5's ring region. They run one at a time and each tears
; the ring down before the next programs it, so reusing the region is what
; keeps the reserve bounded - and the teardown is what makes it safe.
V9xMini_I9xx_Ring_Stage_Phase6:
    mov     V9xI9xxRingStageFail, 12
    cmp     edi, V9X_I9XX_SCENE_COUNT
    jae     V9xMini_I9xx_Ring_Stage_Done
    ; Index zero OPENS a scene; anything else must continue the one already
    ; open. Without this a caller could stage half of scene 2, half of scene
    ; 3, and present a full count to execute.
    cmp     ecx, 0
    jne     short V9xMini_I9xx_Ring_Stage_Phase6_Cont
    mov     V9xI9xxSceneStagedFor, edi
    mov     V9xI9xxSceneStaged, 0
V9xMini_I9xx_Ring_Stage_Phase6_Cont:
    mov     V9xI9xxRingStageFail, 13
    cmp     V9xI9xxSceneStagedFor, edi
    jne     V9xMini_I9xx_Ring_Stage_Done
    mov     ebx, V9xI9xxSceneTables[edi*4]
    mov     V9xI9xxStageTable, ebx
    mov     ebx, V9xI9xxSceneDwords[edi*4]
    mov     V9xI9xxStageBound, ebx
    mov     V9xI9xxStageRingOff, V9X_I9XX_P5_RING_OFFSET
    mov     ebx, V9xI9xxSceneStaged
    jmp     V9xMini_I9xx_Ring_Stage_Selected
ENDIF

V9xMini_I9xx_Ring_Stage_Phase4:
    mov     V9xI9xxStageTable, OFFSET32 V9xI9xxPhase4Table
    mov     V9xI9xxStageBound, V9X_I9XX_P4_DWORDS
    mov     V9xI9xxStageRingOff, 0
    movzx   ebx, V9xI9xxRingStaged
V9xMini_I9xx_Ring_Stage_Selected:
    mov     V9xI9xxStagePhase, esi

    mov     V9xI9xxRingStageFail, 1
    cmp     eax, V9X_I9XX_RESERVE_PHYS
    jne     V9xMini_I9xx_Ring_Stage_Done
    mov     V9xI9xxRingStageFail, 2
    cmp     V9xI9xxMmioBase, 0fe980000h
    jne     V9xMini_I9xx_Ring_Stage_Done
    mov     V9xI9xxRingStageFail, 3
    cmp     V9xI9xxValid, 1
    jne     V9xMini_I9xx_Ring_Stage_Done
    ; Strictly in order, against THIS phase's counter.
    mov     V9xI9xxRingStageFail, 4
    cmp     ecx, ebx
    jne     V9xMini_I9xx_Ring_Stage_Done
    ; Within THIS phase's table.
    mov     V9xI9xxRingStageFail, 5
    cmp     ecx, V9xI9xxStageBound
    jae     V9xMini_I9xx_Ring_Stage_Done
    ; And exactly the dword the generated table says belongs there.
    mov     V9xI9xxRingStageFail, 6
    mov     ebx, V9xI9xxStageTable
    cmp     edx, [ebx+ecx*4]
    jne     V9xMini_I9xx_Ring_Stage_Done

    cmp     ecx, 0
    jne     short V9xMini_I9xx_Ring_Stage_Write
    cmp     V9xI9xxRingLinear, 0
    jne     short V9xMini_I9xx_Ring_Stage_Write
    mov     V9xI9xxRingStageFail, 7
    ; GMADR + the reserve offset, not BSM + it. Measured 2026-09-14: a CPU
    ; access aimed at stolen memory's own physical addresses is not routed,
    ; while the aperture translated by the GTT reaches the same pages. This
    ; window is a device BAR like the two already mapped here.
    mov     eax, V9X_I9XX_RESERVE_PHYS
    VMMcall _MapPhysToLinear,<eax,V9X_I9XX_RESERVE_BYTES_TOTAL,0>
    cmp     eax, 0ffffffffh
    je      V9xMini_I9xx_Ring_Stage_Done
    mov     V9xI9xxRingLinear, eax
    ; The scratch guard belongs to Phase 4 and is written once, on its
    ; first staged dword. Phase 5 never reaches here, because the chain
    ; requires Phase 4 to have run first and the mapping already exists.
    cmp     V9xI9xxStagePhase, 4
    jne     short V9xMini_I9xx_Ring_Stage_Write
    mov     edi, eax
    add     edi, 00011000h     ; scratch at GTT 6C1000
    mov     eax, 0a5a5a5a5h
    mov     ecx, 1024
V9xMini_I9xx_Ring_Stage_Guard:
    mov     [edi], eax
    add     edi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Ring_Stage_Guard
    xor     ecx, ecx
    xor     edx, edx          ; stream word 0 is MI_NOOP
V9xMini_I9xx_Ring_Stage_Write:
    mov     V9xI9xxRingStageFail, 8
    mov     edi, V9xI9xxRingLinear
    cmp     edi, 0
    je      V9xMini_I9xx_Ring_Stage_Done
    ; The single store. Both phases converge here, which is what keeps
    ; "every store lives in one place" true after adding a second stream.
    ; The phase-selected ring offset is what keeps them apart.
    add     edi, V9xI9xxStageRingOff
    mov     [edi+ecx*4], edx
    mov     eax, [edi+ecx*4]
    mov     V9xI9xxRingStageRead, eax
    mov     V9xI9xxRingStageFail, 0
    cmp     eax, edx
    je      short V9xMini_I9xx_Ring_Stage_Ok
    ; Measured 2026-09-14: a ring-0 store to stolen memory through a
    ; _MapPhysToLinear mapping of BSM does not read back. Recorded rather than
    ; fatal, because the bytes the GPU fetches are now written through the
    ; GMADR aperture, which is the CPU's documented path into this memory.
    ; The value check above is what gates the stream; this round trip never
    ; was a security property.
    mov     V9xI9xxRingStageFail, 10
V9xMini_I9xx_Ring_Stage_Ok:
    cmp     V9xI9xxStagePhase, 4
    jne     short V9xMini_I9xx_Ring_Stage_OkP5
    inc     V9xI9xxRingStaged
    jmp     short V9xMini_I9xx_Ring_Stage_OkDone
V9xMini_I9xx_Ring_Stage_OkP5:
IFDEF V9X_I9XX_PHASE5_SUBMIT
    cmp     V9xI9xxStagePhase, 6
    je      short V9xMini_I9xx_Ring_Stage_OkScene
    inc     V9xI9xxP5Staged
    jmp     short V9xMini_I9xx_Ring_Stage_OkDone
V9xMini_I9xx_Ring_Stage_OkScene:
    inc     V9xI9xxSceneStaged
ENDIF
V9xMini_I9xx_Ring_Stage_OkDone:
    mov     V9xI9xxRingResult, 1
V9xMini_I9xx_Ring_Stage_Done:
    popad
    movzx   eax, V9xI9xxRingResult
    ret
EndProc V9xMini_I9xx_Ring_Stage

IFDEF V9X_I9XX_FIRST_WRITE_EXECUTOR
; Poll a submitted tail. Returns EAX=1 only when HEAD reached the exact
; expected byte offset; time and iteration bounds are both mandatory.
BeginProc V9xMini_I9xx_Ring_Wait
    VMMcall Get_System_Time
    mov     V9xI9xxRingStartMs, eax
    mov     V9xI9xxRingPolls, 0
    mov     V9xI9xxRingElapsed, 0
V9xMini_I9xx_Ring_Wait_Next:
    mov     esi, V9xI9xxMmioLinear
    mov     eax, [esi+02034h]
    mov     V9xI9xxRingHead, eax
    mov     ecx, [esi+02030h]
    mov     V9xI9xxRingTail, ecx
    and     eax, V9X_I9XX_RING_HEAD_MASK  ; HEAD_ADDR, not HEAD_WRAP_COUNT
    cmp     eax, V9xI9xxRingWant
    je      short V9xMini_I9xx_Ring_Wait_Success
    inc     V9xI9xxRingPolls
    cmp     V9xI9xxRingPolls, 1000000
    jae     short V9xMini_I9xx_Ring_Wait_Timeout
    VMMcall Get_System_Time
    sub     eax, V9xI9xxRingStartMs
    mov     V9xI9xxRingElapsed, eax
    cmp     eax, 200
    jb      V9xMini_I9xx_Ring_Wait_Next
V9xMini_I9xx_Ring_Wait_Timeout:
    xor     eax, eax
    ret
V9xMini_I9xx_Ring_Wait_Success:
    VMMcall Get_System_Time
    sub     eax, V9xI9xxRingStartMs
    mov     V9xI9xxRingElapsed, eax
    mov     eax, 1
    ret
EndProc V9xMini_I9xx_Ring_Wait

; The only Intel MMIO write procedure. All card-state stores are the five
; reviewed ring registers. No handler retries a failed step, and timeout
; leaves the ring enabled but permanently poisons this session.
; EBX=full execution CRC, ECX=step (5,6,7,8,9,11).
BeginProc V9xMini_I9xx_Ring_Execute
    pushad
    cmp     V9xI9xxRingBusy, 0
    jne     V9xMini_I9xx_Ring_Execute_Busy
    mov     V9xI9xxRingBusy, 1
    mov     V9xI9xxRingResult, 0
    mov     V9xI9xxRingElapsed, 0
    mov     V9xI9xxRingPolls, 0
    mov     V9xI9xxRingExecCrc, ebx
    mov     V9xI9xxRingExecStep, ecx
    ; The phase, from the step. 22-26 are Phase 5's selectors and the driver
    ; already uses the same numbers for IntentStep, so deriving it here keeps
    ; one source rather than adding a second argument that could disagree.
    mov     V9xI9xxExecPhase, 4
    cmp     ecx, 22
    jb      short V9xMini_I9xx_Ring_Execute_PhaseSet
    cmp     ecx, 26
    ja      short V9xMini_I9xx_Ring_Execute_Phase6Step
    mov     V9xI9xxExecPhase, 5
    jmp     short V9xMini_I9xx_Ring_Execute_PhaseSet
V9xMini_I9xx_Ring_Execute_Phase6Step:
    ; Phase 6, steps 32-36. Disjoint from Phase 4's 1-11 and Phase 5's 22-26
    ; for the same reason those are disjoint from each other: a failure code
    ; should name its phase without a cross-reference.
    cmp     ecx, 32
    jb      short V9xMini_I9xx_Ring_Execute_PhaseSet
    cmp     ecx, 36
    ja      short V9xMini_I9xx_Ring_Execute_PhaseSet
    mov     V9xI9xxExecPhase, 6
V9xMini_I9xx_Ring_Execute_PhaseSet:
    ; One code per refusal. Failure 3 used to cover every condition from here
    ; to the step dispatch, which is how S05Failure=3 said nothing on
    ; 2026-09-14 beyond "not today".
    mov     V9xI9xxRingFailure, 4
    cmp     V9xI9xxRingPoison, 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    ; Staged count and expected CRC, both per phase. Failure 5 is the count,
    ; failure 6 the CRC, in either phase - the codes keep their meanings so an
    ; old capture still reads correctly.
    mov     V9xI9xxRingFailure, 5
    cmp     V9xI9xxExecPhase, 6
    je      short V9xMini_I9xx_Ring_Execute_CheckP6
    cmp     V9xI9xxExecPhase, 5
    je      V9xMini_I9xx_Ring_Execute_CheckP5
    cmp     V9xI9xxRingStaged, 10
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 6
    cmp     V9xI9xxRingExecCrc, V9X_I9XX_P4_CRC
    jne     V9xMini_I9xx_Ring_Execute_Done
    jmp     V9xMini_I9xx_Ring_Execute_Gated
IFDEF V9X_I9XX_PHASE5_SUBMIT
; Phase 6: the scene asked for must be the scene that was staged, staged in
; full, and its CRC must be the one generated for THAT scene. Three separate
; refusal codes: "not today" is what cost an armed boot on 2026-09-14.
V9xMini_I9xx_Ring_Execute_CheckP6:
    mov     V9xI9xxRingFailure, 30
    mov     edi, V9xI9xxExecScene
    cmp     edi, V9X_I9XX_SCENE_COUNT
    jae     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 31
    cmp     V9xI9xxSceneStagedFor, edi
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 5
    mov     eax, V9xI9xxSceneDwords[edi*4]
    cmp     V9xI9xxSceneStaged, eax
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 6
    mov     eax, V9xI9xxSceneCrc[edi*4]
    cmp     V9xI9xxRingExecCrc, eax
    jne     V9xMini_I9xx_Ring_Execute_Done
    jmp     short V9xMini_I9xx_Ring_Execute_Gated
ENDIF
V9xMini_I9xx_Ring_Execute_CheckP5:
    movzx   eax, V9xI9xxP5Staged
    cmp     eax, V9X_I9XX_P5_DWORDS
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 6
    cmp     V9xI9xxRingExecCrc, V9X_I9XX_P5_CRC
    jne     V9xMini_I9xx_Ring_Execute_Done
V9xMini_I9xx_Ring_Execute_Gated:
    mov     V9xI9xxRingFailure, 7
    cmp     V9xI9xxMmioBase, 0fe980000h
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 8
    mov     esi, V9xI9xxMmioLinear
    test    esi, esi
    jz      V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 9
    mov     edi, V9xI9xxRingLinear
    test    edi, edi
    jz      V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 10
    mov     ecx, V9xI9xxRingExecStep
    cmp     ecx, 5
    je      V9xMini_I9xx_Ring_Execute_Program
    cmp     ecx, 6
    je      V9xMini_I9xx_Ring_Execute_Probe
    cmp     ecx, 7
    je      V9xMini_I9xx_Ring_Execute_Wrap
    cmp     ecx, 8
    je      V9xMini_I9xx_Ring_Execute_Reprobe
    cmp     ecx, 9
    je      V9xMini_I9xx_Ring_Execute_Blt
    cmp     ecx, 11
    je      V9xMini_I9xx_Ring_Execute_Teardown
IFDEF V9X_I9XX_PHASE5_SUBMIT
    ; Phase 5, steps 22-26. Each number is the SAME number the driver wrote
    ; to IntentStep before asking for it, exactly as Phase 4 aligns S05-S12
    ; with its own selectors. Disjoint from Phase 4's 1-11 so a failure code
    ; names its phase without a cross-reference.
    cmp     ecx, 22
    je      V9xMini_I9xx_Ring_Execute_P5Verify
    cmp     ecx, 23
    je      V9xMini_I9xx_Ring_Execute_P5Program
    cmp     ecx, 24
    je      V9xMini_I9xx_Ring_Execute_P5Probe
    cmp     ecx, 25
    je      V9xMini_I9xx_Ring_Execute_P5Draw
    cmp     ecx, 26
    je      V9xMini_I9xx_Ring_Execute_P5Teardown
    ; Phase 6, one scene per five steps.
    cmp     ecx, 32
    je      V9xMini_I9xx_Ring_Execute_P6Verify
    cmp     ecx, 33
    je      V9xMini_I9xx_Ring_Execute_P6Program
    cmp     ecx, 34
    je      V9xMini_I9xx_Ring_Execute_P6Probe
    cmp     ecx, 35
    je      V9xMini_I9xx_Ring_Execute_P6Draw
    cmp     ecx, 36
    je      V9xMini_I9xx_Ring_Execute_P6Teardown
ENDIF
    jmp     V9xMini_I9xx_Ring_Execute_Done

V9xMini_I9xx_Ring_Execute_Program:
    mov     V9xI9xxRingFailure, 11
    cmp     V9xI9xxRingStep, 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 12
    mov     ecx, 10
    mov     ebx, OFFSET32 V9xI9xxRingExpected
    mov     edx, edi
V9xMini_I9xx_Ring_Execute_CheckStream:
    mov     eax, [ebx]
    cmp     eax, [edx]
    jne     V9xMini_I9xx_Ring_Execute_Done
    add     ebx, 4
    add     edx, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Ring_Execute_CheckStream
    mov     V9xI9xxRingFailure, 13
    cmp     dword ptr [edi+00011000h], 0a5a5a5a5h
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [edi+00011ffch], 0a5a5a5a5h
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 14
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [esi+02038h], 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [esi+0203ch], 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 1
    mov     dword ptr [esi+0203ch], 0
    cmp     dword ptr [esi+0203ch], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02034h], 0
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02030h], 0
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02038h], V9X_I9XX_RING_START
    cmp     dword ptr [esi+02038h], V9X_I9XX_RING_START
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+0203ch], 0000f001h
    mov     eax, [esi+0203ch]
    and     eax, 0fffff7ffh     ; ignore dynamic RING_WAIT status bit 11
    cmp     eax, 0000f001h
    jne     V9xMini_I9xx_Ring_Execute_Poison
    jmp     V9xMini_I9xx_Ring_Execute_Success

V9xMini_I9xx_Ring_Execute_Probe:
    cmp     V9xI9xxRingStep, 5
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02030h], 8
    cmp     dword ptr [esi+02030h], 8
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     V9xI9xxRingWant, 8
    jmp     V9xMini_I9xx_Ring_Execute_Wait

V9xMini_I9xx_Ring_Execute_Wrap:
    cmp     V9xI9xxRingStep, 6
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [esi+02034h], 8
    jne     V9xMini_I9xx_Ring_Execute_Poison
    cmp     dword ptr [esi+02030h], 8
    jne     V9xMini_I9xx_Ring_Execute_Poison
    add     edi, 8
    mov     ecx, 16382
    xor     eax, eax
V9xMini_I9xx_Ring_Execute_Wrap_Fill:
    mov     [edi], eax
    add     edi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Ring_Execute_Wrap_Fill
    mov     dword ptr [esi+02030h], 0
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     V9xI9xxRingWant, 0
    jmp     V9xMini_I9xx_Ring_Execute_Wait

V9xMini_I9xx_Ring_Execute_Reprobe:
    cmp     V9xI9xxRingStep, 7
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     eax, [esi+02034h]
    and     eax, V9X_I9XX_RING_HEAD_MASK
    cmp     eax, 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [edi], 0
    mov     dword ptr [edi+4], 02000000h
    mov     dword ptr [esi+02030h], 8
    cmp     dword ptr [esi+02030h], 8
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     V9xI9xxRingWant, 8
    jmp     V9xMini_I9xx_Ring_Execute_Wait

V9xMini_I9xx_Ring_Execute_Blt:
    cmp     V9xI9xxRingStep, 8
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     eax, [esi+02034h]
    and     eax, V9X_I9XX_RING_HEAD_MASK
    cmp     eax, 8
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     ecx, 8
    mov     ebx, OFFSET32 V9xI9xxRingExpected
    add     ebx, 8
    add     edi, 8
V9xMini_I9xx_Ring_Execute_Blt_Copy:
    mov     eax, [ebx]
    mov     [edi], eax
    add     ebx, 4
    add     edi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Ring_Execute_Blt_Copy
    mov     dword ptr [esi+02030h], 40
    cmp     dword ptr [esi+02030h], 40
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     V9xI9xxRingWant, 40
    jmp     V9xMini_I9xx_Ring_Execute_Wait

V9xMini_I9xx_Ring_Execute_Wait:
    call    V9xMini_I9xx_Ring_Wait
    or      eax, eax
    jz      short V9xMini_I9xx_Ring_Execute_Timeout
    jmp     V9xMini_I9xx_Ring_Execute_Success
V9xMini_I9xx_Ring_Execute_Timeout:
    mov     V9xI9xxRingFailure, 2
    jmp     V9xMini_I9xx_Ring_Execute_Poison

V9xMini_I9xx_Ring_Execute_Teardown:
    cmp     V9xI9xxRingStep, 9
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     eax, [esi+02034h]
    and     eax, V9X_I9XX_RING_HEAD_MASK
    cmp     eax, 40
    jne     V9xMini_I9xx_Ring_Execute_Poison
    cmp     dword ptr [esi+02030h], 40
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+0203ch], 0
    cmp     dword ptr [esi+0203ch], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02034h], 0
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02030h], 0
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02038h], 0
    cmp     dword ptr [esi+02038h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    jmp     V9xMini_I9xx_Ring_Execute_Success


IFDEF V9X_I9XX_PHASE5_SUBMIT
; ---------------------------------------------------------------------
; Phase 5: verify, program, probe, draw, tear down.
;
; The stream comparison is its OWN step (20), not folded into the
; programming step. Phase 4 folded them, which is why S05Failure=12 said
; only "something in step 5" on 2026-09-14.
; ---------------------------------------------------------------------
V9xMini_I9xx_Ring_Execute_P5Verify:
    mov     V9xI9xxRingFailure, 20
    cmp     V9xI9xxP5Staged, V9X_I9XX_P5_DWORDS
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 21
    cmp     V9xI9xxRingExecCrc, V9X_I9XX_P5_CRC
    jne     V9xMini_I9xx_Ring_Execute_Done
    ; Every staged dword must still be the one the generated table says
    ; belongs there. Staging checked it on the way in; this checks it has
    ; not changed since, which is the only thing that makes the armed CRC
    ; a statement about what the GPU will actually fetch.
    mov     V9xI9xxRingFailure, 22
    mov     ecx, V9X_I9XX_P5_DWORDS
    mov     ebx, OFFSET32 V9xI9xxPhase5Table
    mov     edx, edi
    add     edx, V9X_I9XX_P5_RING_OFFSET
V9xMini_I9xx_Ring_Execute_P5Check:
    mov     eax, [ebx]
    cmp     eax, [edx]
    jne     V9xMini_I9xx_Ring_Execute_Done
    add     ebx, 4
    add     edx, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Ring_Execute_P5Check
    ; The in-reserve guards either side of the target, untouched.
    mov     V9xI9xxRingFailure, 23
    cmp     dword ptr [edi+00011000h], 0a5a5a5a5h
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [edi+00011ffch], 0a5a5a5a5h
    jne     V9xMini_I9xx_Ring_Execute_Done
    jmp     V9xMini_I9xx_Ring_Execute_Success

; Phase 6 programs the ring identically - same registers, same order, same
; region. Only the step it must follow differs, so the BODY is shared rather
; than copied: a second copy of a register-programming sequence is the last
; thing this file needs two of.
V9xMini_I9xx_Ring_Execute_P6Program:
    mov     V9xI9xxRingFailure, 24
    cmp     V9xI9xxRingStep, 32
    jne     V9xMini_I9xx_Ring_Execute_Done
    jmp     short V9xMini_I9xx_Ring_Execute_ProgramBody

V9xMini_I9xx_Ring_Execute_P5Program:
    mov     V9xI9xxRingFailure, 24
    cmp     V9xI9xxRingStep, 22
    jne     V9xMini_I9xx_Ring_Execute_Done
V9xMini_I9xx_Ring_Execute_ProgramBody:
    ; Phase 4 tore the ring down, so every register is expected at zero
    ; again. Re-programmed rather than reused: a ring left running across
    ; two phases would make a Phase 5 hang indistinguishable from a Phase 4
    ; one that had not finished.
    mov     V9xI9xxRingFailure, 25
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [esi+02038h], 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [esi+0203ch], 0
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 1
    mov     dword ptr [esi+02038h], V9X_I9XX_RING_START
    cmp     dword ptr [esi+02038h], V9X_I9XX_RING_START
    jne     V9xMini_I9xx_Ring_Execute_Poison
    ; HEAD and TAIL both at the Phase 5 region, so the GPU starts at our
    ; first dword and not at Phase 4's.
    mov     dword ptr [esi+02034h], V9X_I9XX_P5_RING_OFFSET
    cmp     dword ptr [esi+02034h], V9X_I9XX_P5_RING_OFFSET
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02030h], V9X_I9XX_P5_RING_OFFSET
    cmp     dword ptr [esi+02030h], V9X_I9XX_P5_RING_OFFSET
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+0203ch], 0000f001h
    mov     eax, [esi+0203ch]
    and     eax, 0fffff7ffh     ; ignore dynamic RING_WAIT status bit 11
    cmp     eax, 0000f001h
    jne     V9xMini_I9xx_Ring_Execute_Poison
    jmp     V9xMini_I9xx_Ring_Execute_Success

; ---------------------------------------------------------------------
; Phase 6 steps. Every bound comes from the generated scene directories,
; indexed by the scene the caller asked for and the gate above confirmed was
; the one staged.
; ---------------------------------------------------------------------
V9xMini_I9xx_Ring_Execute_P6Verify:
    mov     edi, V9xI9xxExecScene
    mov     V9xI9xxRingFailure, 20
    mov     eax, V9xI9xxSceneDwords[edi*4]
    cmp     V9xI9xxSceneStaged, eax
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 21
    mov     eax, V9xI9xxSceneCrc[edi*4]
    cmp     V9xI9xxRingExecCrc, eax
    jne     V9xMini_I9xx_Ring_Execute_Done
    ; Every staged dword must still be the one the generated table says
    ; belongs there. Staging checked it on the way in; this checks it has not
    ; changed since, which is what makes the armed CRC a statement about what
    ; the GPU will actually fetch.
    mov     V9xI9xxRingFailure, 22
    mov     ecx, V9xI9xxSceneDwords[edi*4]
    mov     ebx, V9xI9xxSceneTables[edi*4]
    mov     edx, V9xI9xxRingLinear
    add     edx, V9X_I9XX_P5_RING_OFFSET
V9xMini_I9xx_Ring_Execute_P6Check:
    mov     eax, [ebx]
    cmp     eax, [edx]
    jne     V9xMini_I9xx_Ring_Execute_Done
    add     ebx, 4
    add     edx, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Ring_Execute_P6Check
    ; The in-reserve guards either side of the target, untouched. Checked
    ; before EVERY scene, not once per boot: a scene that wrote outside its
    ; target must not have its damage attributed to a later one.
    mov     edi, V9xI9xxRingLinear
    mov     V9xI9xxRingFailure, 23
    cmp     dword ptr [edi+00011000h], 0a5a5a5a5h
    jne     V9xMini_I9xx_Ring_Execute_Done
    cmp     dword ptr [edi+00011ffch], 0a5a5a5a5h
    jne     V9xMini_I9xx_Ring_Execute_Done
    jmp     V9xMini_I9xx_Ring_Execute_Success

V9xMini_I9xx_Ring_Execute_P6Probe:
    mov     V9xI9xxRingFailure, 26
    cmp     V9xI9xxRingStep, 33
    jne     V9xMini_I9xx_Ring_Execute_Done
    ; Everything up to but not including the primitive, from the GENERATED
    ; boundary. A drain here and a stall on the draw says the ring is alive
    ; and the state was accepted, and the primitive is what hung.
    mov     edi, V9xI9xxExecScene
    mov     eax, V9xI9xxScenePrim[edi*4]
    shl     eax, 2
    add     eax, V9X_I9XX_P5_RING_OFFSET
    mov     V9xI9xxRingWant, eax
    mov     dword ptr [esi+02030h], eax
    cmp     dword ptr [esi+02030h], eax
    jne     V9xMini_I9xx_Ring_Execute_Poison
    jmp     V9xMini_I9xx_Ring_Execute_Wait

V9xMini_I9xx_Ring_Execute_P6Draw:
    mov     V9xI9xxRingFailure, 27
    cmp     V9xI9xxRingStep, 34
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     edi, V9xI9xxExecScene
    mov     eax, V9xI9xxSceneDwords[edi*4]
    shl     eax, 2
    add     eax, V9X_I9XX_P5_RING_OFFSET
    mov     V9xI9xxRingWant, eax
    mov     dword ptr [esi+02030h], eax
    cmp     dword ptr [esi+02030h], eax
    jne     V9xMini_I9xx_Ring_Execute_Poison
    jmp     V9xMini_I9xx_Ring_Execute_Wait

V9xMini_I9xx_Ring_Execute_P6Teardown:
    mov     V9xI9xxRingFailure, 28
    cmp     V9xI9xxRingStep, 35
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 29
    mov     edi, V9xI9xxExecScene
    mov     ebx, V9xI9xxSceneDwords[edi*4]
    shl     ebx, 2
    add     ebx, V9X_I9XX_P5_RING_OFFSET
    mov     eax, [esi+02034h]
    and     eax, V9X_I9XX_RING_HEAD_MASK
    cmp     eax, ebx
    jne     V9xMini_I9xx_Ring_Execute_Poison
    ; The ring goes back to zero after EVERY scene. That is what lets the
    ; next one program it from a known state, and what makes reusing one ring
    ; region for all five scenes safe.
    mov     dword ptr [esi+0203ch], 0
    cmp     dword ptr [esi+0203ch], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02034h], 0
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02030h], 0
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02038h], 0
    cmp     dword ptr [esi+02038h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    ; The scene is finished: forget which one was staged, so the next scene
    ; must open its own staging run rather than inheriting this one.
    mov     V9xI9xxSceneStagedFor, 0ffffffffh
    mov     V9xI9xxSceneStaged, 0
    jmp     V9xMini_I9xx_Ring_Execute_Success

V9xMini_I9xx_Ring_Execute_P5Probe:
    mov     V9xI9xxRingFailure, 26
    cmp     V9xI9xxRingStep, 23
    jne     V9xMini_I9xx_Ring_Execute_Done
    ; The state block, the shader and the MI probe - everything up to but
    ; not including the primitive. Submitted separately from the draw
    ; precisely so that a drain here and a stall after it says "the ring
    ; is alive and the state was accepted, the PRIMITIVE is what hung".
    ; One submission could not distinguish those.
    ; GENERATED boundary, not a literal. This was 50 - correct for the
    ; 66-dword stream and three dwords INTO the primitive once the depth
    ; BUF_INFO removal shortened it to 63.
    mov     V9xI9xxRingWant, V9X_I9XX_P5_RING_OFFSET + V9X_I9XX_P5_PRIMITIVE * 4
    mov     eax, V9xI9xxRingWant
    mov     dword ptr [esi+02030h], eax
    cmp     dword ptr [esi+02030h], eax
    jne     V9xMini_I9xx_Ring_Execute_Poison
    jmp     V9xMini_I9xx_Ring_Execute_Wait

V9xMini_I9xx_Ring_Execute_P5Draw:
    mov     V9xI9xxRingFailure, 27
    cmp     V9xI9xxRingStep, 24
    jne     V9xMini_I9xx_Ring_Execute_Done
    ; The primitive and its vertices. If this is where it stops, the
    ; packets are wrong rather than the ring being dead - which is the
    ; reproduce-once-then-kill case in the plan.
    ; Generated, for the same reason. This was 66 against a 63-dword
    ; stream, so it drew through three dwords nobody had staged.
    mov     V9xI9xxRingWant, V9X_I9XX_P5_RING_OFFSET + V9X_I9XX_P5_DWORDS * 4
    mov     eax, V9xI9xxRingWant
    mov     dword ptr [esi+02030h], eax
    cmp     dword ptr [esi+02030h], eax
    jne     V9xMini_I9xx_Ring_Execute_Poison
    jmp     V9xMini_I9xx_Ring_Execute_Wait

V9xMini_I9xx_Ring_Execute_P5Teardown:
    mov     V9xI9xxRingFailure, 28
    cmp     V9xI9xxRingStep, 25
    jne     V9xMini_I9xx_Ring_Execute_Done
    mov     V9xI9xxRingFailure, 29
    mov     eax, [esi+02034h]
    and     eax, V9X_I9XX_RING_HEAD_MASK
    cmp     eax, V9X_I9XX_P5_RING_OFFSET + V9X_I9XX_P5_DWORDS * 4
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+0203ch], 0
    cmp     dword ptr [esi+0203ch], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02034h], 0
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02030h], 0
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    mov     dword ptr [esi+02038h], 0
    cmp     dword ptr [esi+02038h], 0
    jne     V9xMini_I9xx_Ring_Execute_Poison
    jmp     V9xMini_I9xx_Ring_Execute_Success
ENDIF

V9xMini_I9xx_Ring_Execute_Poison:
    mov     V9xI9xxRingPoison, 1
    jmp     short V9xMini_I9xx_Ring_Execute_Done
V9xMini_I9xx_Ring_Execute_Success:
    mov     eax, V9xI9xxRingExecStep
    mov     V9xI9xxRingStep, ax
    mov     V9xI9xxRingFailure, 0
    mov     V9xI9xxRingResult, 1
V9xMini_I9xx_Ring_Execute_Done:
    mov     esi, V9xI9xxMmioLinear
    test    esi, esi
    jz      short V9xMini_I9xx_Ring_Execute_NoSnapshot
    mov     eax, [esi+02034h]
    mov     V9xI9xxRingHead, eax
    mov     eax, [esi+02030h]
    mov     V9xI9xxRingTail, eax
V9xMini_I9xx_Ring_Execute_NoSnapshot:
    mov     V9xI9xxRingBusy, 0
    jmp     short V9xMini_I9xx_Ring_Execute_Return
V9xMini_I9xx_Ring_Execute_Busy:
    popad
    xor     eax, eax
    ret
V9xMini_I9xx_Ring_Execute_Return:
    popad
    mov     ebx, V9xI9xxRingHead
    mov     ecx, V9xI9xxRingTail
    mov     edx, V9xI9xxRingElapsed
    mov     esi, V9xI9xxRingPolls
    mov     edi, V9xI9xxRingFailure
    movzx   eax, V9xI9xxRingResult
    ret
EndProc V9xMini_I9xx_Ring_Execute
ENDIF
ENDIF

; Protected-mode API, reached from the 16-bit display driver through
; INT 2Fh AX=1684h BX=V9XMINI_DEVICE_ID.
;
; Entry: EBP = Client_Reg_Struc, client AX = function.
;
; The v1/v2 functions read tables collected at init. The Intel-only v3 capture
; maps a freshly supplied PCI BAR0 and performs two reads of its fixed MMIO
; allowlist; it writes no card state. Nothing here calls the BIOS or allocates.
; An unknown function returns AX=0 rather than failing the call.
BeginProc MiniVDD_PM_API

    movzx   eax, [ebp.Client_AX]

    cmp     ax, V9XMINI_FN_HANDSHAKE
    je      V9xMini_Api_Handshake
    cmp     ax, V9XMINI_FN_CONTROLLER
    je      V9xMini_Api_Controller
    cmp     ax, V9XMINI_FN_MODE_INFO
    je      V9xMini_Api_ModeInfo
    cmp     ax, V9XMINI_FN_STATUS
    je      V9xMini_Api_Status
    cmp     ax, V9XMINI_FN_MODE_AT
    je      V9xMini_Api_ModeAt
    cmp     ax, V9XMINI_FN_MODE_MASKS
    je      V9xMini_Api_ModeMasks
    cmp     ax, V9XMINI_FN_EDID_CHUNK
    je      V9xMini_Api_EdidChunk
    cmp     ax, V9XMINI_FN_MTRR_INFO
    je      V9xMini_Api_MtrrInfo
    cmp     ax, V9XMINI_FN_MTRR_RANGE
    je      V9xMini_Api_MtrrRange
    cmp     ax, V9XMINI_FN_MTRR_WRITE
    je      V9xMini_Api_MtrrWrite
    cmp     ax, V9XMINI_FN_I9XX_CAPTURE
    je      V9xMini_Api_I9xxCapture
    cmp     ax, V9XMINI_FN_I9XX_DWORD
    je      V9xMini_Api_I9xxDword
    cmp     ax, V9XMINI_FN_I9XX_GTT_CAPTURE
    je      V9xMini_Api_I9xxGttCapture
    cmp     ax, V9XMINI_FN_I9XX_GTT_INFO
    je      V9xMini_Api_I9xxGttInfo
    cmp     ax, V9XMINI_FN_I9XX_GTT_CHUNK
    je      V9xMini_Api_I9xxGttChunk
    cmp     ax, V9XMINI_FN_I9XX_EVENT_CAPTURE
    je      V9xMini_Api_I9xxEventCapture
    cmp     ax, V9XMINI_FN_I9XX_EVENT_INFO
    je      V9xMini_Api_I9xxEventInfo
    cmp     ax, V9XMINI_FN_I9XX_EVENT_DWORD
    je      V9xMini_Api_I9xxEventDword
    cmp     ax, V9XMINI_FN_I9XX_RING_STAGE
    je      V9xMini_Api_I9xxRingStage
    cmp     ax, V9XMINI_FN_I9XX_RING_MEMORY
    je      V9xMini_Api_I9xxRingMemory
    cmp     ax, V9XMINI_FN_I9XX_RING_EXECUTE
    je      V9xMini_Api_I9xxRingExecute
    cmp     ax, V9XMINI_FN_I9XX_RING_DIAG
    je      V9xMini_Api_I9xxRingDiag
    cmp     ax, V9XMINI_FN_I9XX_RING_HASH
    je      V9xMini_Api_I9xxRingHash
    cmp     ax, V9XMINI_FN_I9XX_SCENE_EXECUTE
    je      V9xMini_Api_I9xxSceneExecute
    cmp     ax, V9XMINI_FN_I9XX_ENGINE_MAP
    je      V9xMini_Api_I9xxEngineMap
    cmp     ax, V9XMINI_FN_I9XX_RING_OPEN
    je      V9xMini_Api_I9xxRingOpen
    cmp     ax, V9XMINI_FN_I9XX_RING_SUBMIT
    je      V9xMini_Api_I9xxRingSubmit
    cmp     ax, V9XMINI_FN_HSW_ENGINE_OPEN
    je      V9xMini_Api_HswEngineOpen
    cmp     ax, V9XMINI_FN_HSW_ENGINE_CLOSE
    je      V9xMini_Api_HswEngineClose
    cmp     ax, V9XMINI_FN_HSW_STOLEN_RESERVED
    je      V9xMini_Api_HswStolenReserved
    cmp     ax, V9XMINI_FN_HSW_RPS
    je      V9xMini_Api_HswRps
    cmp     ax, V9XMINI_FN_HSW_PIPE_SOURCE
    je      V9xMini_Api_HswPipeSource
    cmp     ax, V9XMINI_FN_ATI_MMIO_MAP
    je      V9xMini_Api_AtiMmioMap
    cmp     ax, V9XMINI_FN_SIS_MMIO_MAP
    je      V9xMini_Api_SisMmioMap
    cmp     ax, V9XMINI_FN_MGA_MMIO_MAP
    je      V9xMini_Api_MgaMmioMap
    cmp     ax, V9XMINI_FN_TDFX_MMIO_MAP
    je      V9xMini_Api_TdfxMmioMap
    cmp     ax, V9XMINI_FN_TDFX_BAR0_MAP
    je      V9xMini_Api_TdfxBar0Map
    cmp     ax, V9XMINI_FN_TDFX_BAR1_MAP
    je      V9xMini_Api_TdfxBar1Map
    cmp     ax, V9XMINI_FN_R128_MMIO_MAP
    je      V9xMini_Api_R128MmioMap
    cmp     ax, V9XMINI_FN_R128_AGP_RING
    je      V9xMini_Api_R128AgpRing
    cmp     ax, V9XMINI_FN_EG_MAP
    je      V9xMini_Api_EgMap
    cmp     ax, V9XMINI_FN_VI_MAP
    je      V9xMini_Api_ViMap
    cmp     ax, V9XMINI_FN_SOC15_MAP
    je      V9xMini_Api_Soc15Map
    cmp     ax, V9XMINI_FN_PAT_INFO
    je      V9xMini_Api_PatInfo
    cmp     ax, V9XMINI_FN_PAT_COVER
    je      V9xMini_Api_PatCover
    cmp     ax, V9XMINI_FN_NV3_MMIO_MAP
    je      V9xMini_Api_Nv3MmioMap
    cmp     ax, V9XMINI_FN_GA102_3D_MAP
    je      V9xMini_Api_Ga1023dMap
    cmp     ax, V9XMINI_FN_GA102_PAGES
    je      V9xMini_Api_Ga102Pages
    cmp     ax, V9XMINI_FN_VM_POOL
    je      V9xMini_Api_VmPool
    cmp     ax, V9XMINI_FN_RS690_MMIO_MAP
    je      V9xMini_Api_Rs690MmioMap
    cmp     ax, V9XMINI_FN_HEADROOM
    je      V9xMini_Api_Headroom
    cmp     ax, V9XMINI_FN_I9XX_POOL_INFO
    je      V9xMini_Api_I9xxPoolInfo
    cmp     ax, V9XMINI_FN_I9XX_POOL_ALLOC
    je      V9xMini_Api_I9xxPoolAlloc
    cmp     ax, V9XMINI_FN_I9XX_POOL_CHUNK
    je      V9xMini_Api_I9xxPoolChunk
    cmp     ax, V9XMINI_FN_I9XX_POOL_MAP
    je      V9xMini_Api_I9xxPoolMap
    cmp     ax, V9XMINI_FN_VBE_PAL_STAGE
    je      V9xMini_Api_VbePalStage
    cmp     ax, V9XMINI_FN_VBE_PAL_LOAD
    je      V9xMini_Api_VbePalLoad

    ; Unknown function.
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxCapture:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, [ebp.Client_EBX]
    call    V9xMini_I9xx_Capture
    mov     [ebp.Client_AX], ax
ELSE
    mov     [ebp.Client_AX], 0
ENDIF
    ret

V9xMini_Api_I9xxDword:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xI9xxValid, 0
    je      short V9xMini_Api_I9xxDword_Missing
    movzx   eax, [ebp.Client_CX]
    cmp     ax, V9X_I9XX_SNAPSHOT_DWORDS
    jae     short V9xMini_Api_I9xxDword_Missing
    mov     ebx, V9xI9xxFirst[eax*4]
    mov     [ebp.Client_EBX], ebx
    mov     ecx, V9xI9xxSecond[eax*4]
    mov     [ebp.Client_ECX], ecx
    mov     edx, V9xI9xxOffsets[eax*4]
    mov     [ebp.Client_EDX], edx
    mov     esi, V9xI9xxMmioBase
    mov     [ebp.Client_ESI], esi
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxDword_Missing:
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; v6 stays a clean refusal until each Phase 4 arm and executor gate is wired.
V9xMini_Api_I9xxRingStage:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    mov     edx, [ebp.Client_EDX]
    ; ESI carries the phase. A caller that does not set it gets neither 4 nor
    ; 5 and is refused, which is the right default for a verb that writes to
    ; memory a GPU command parser will read.
    mov     esi, [ebp.Client_ESI]
    ; EDI carries the scene index for phase 6, and is ignored by 4 and 5.
    mov     edi, [ebp.Client_EDI]
    call    V9xMini_I9xx_Ring_Stage
    mov     ebx, V9xI9xxRingStageFail
    mov     [ebp.Client_EBX], ebx
    mov     ecx, V9xI9xxRingStageRead
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_AX], ax
ELSE
    mov     [ebp.Client_AX], 0
ENDIF
    ret
; Bring the ring up for runtime submission and report where it is.
;
; Two things the caller cannot do. The ADDRESS is here because only this side
; knows the true size of video memory - the HAL derived it from the already
; reduced fb.vram_bytes and landed a megabyte low, inside the DirectDraw heap.
; The ENABLE is here because every Intel card-state store is here.
;
; THE ENABLE SEQUENCE IS DUPLICATED from V9xMini_I9xx_Ring_Execute's first
; step, and that is a deliberate, recorded choice rather than an oversight.
; The armed version is bound to a step machine and a poison model that a
; runtime path must not share - a runtime timeout must not permanently poison
; a session the user is working in. Extracting one procedure for both would be
; the right shape and would edit the only Intel 3D path that has ever produced
; a measured result, with no hardware here to show it still works. So it is
; written twice, once, and the extraction waits until a runtime boot has shown
; this copy is right.
;
; Idempotent: a ring already enabled with the expected START and CTL is
; reported as success without being touched, because re-running the sequence
; would reset HEAD and TAIL underneath work in flight.
;
; EBX = GMADR (BAR2) physical base, read by the display driver. The window
; was composed from V9X_I9XX_GMADR_BASE, the netbook's D0000000, until the
; 915GM: its survey has BAR0 - the register file - at D0000000 and GMADR at
; A0000000. So the base is checked before the first store, not after.
;
; ECX = the reserve's offset into the aperture, which is the ring's graphics
; address. It was the generated V9X_I9XX_RING_START, 6B0000h, the reserve
; for a VBE size of 7B0000h, until Pineview reported 7F0000h
; (docs\decisions\2026-10-20-pineview-tommo33-tier0.md). The display driver
; passes the reserve its heap boundary was computed from, so the ring and
; the DirectDraw heap cannot disagree.
IFDEF V9X_INTEL_MMIO_FINGERPRINT
BeginProc V9xMini_I9xx_Ring_Open
    push    esi
    push    edi
    mov     esi, V9xI9xxMmioLinear
    test    esi, esi
    jz      V9xMini_I9xx_Ring_Open_Fail

    ; RING_START takes a page address, and the whole reserve must lie inside
    ; the 128 MiB of stolen memory the largest setting of a part here
    ; provides, or the mapping below would reach past the memory that backs
    ; it. It was 64 MiB, Gen3's largest, until Ironlake's rows mapped their
    ; 128 MiB (1.1.0): the reserve then sat at 127 MiB (7EF0000h), below the
    ; top of the GTT's linear run from BSM, and this check refused it, so no
    ; ring and no Direct3D (GitHub issue 28, EngineStamp ring=00000000). The
    ; display driver places the reserve from the BIOS's own figure.
    mov     edi, ecx
    test    edi, edi
    jz      V9xMini_I9xx_Ring_Open_Fail
    test    edi, 00000fffh
    jnz     V9xMini_I9xx_Ring_Open_Fail
    cmp     edi, 08000000h - V9X_I9XX_RESERVE_BYTES_TOTAL
    ja      V9xMini_I9xx_Ring_Open_Fail

    ; A 256 MiB-aligned memory BAR, the check runtime.asm applies when it
    ; reads BAR2, and neither of the two windows already mapped here.
    cmp     ebx, 01000000h
    jb      V9xMini_I9xx_Ring_Open_Fail
    test    ebx, 0fffffffh
    jnz     V9xMini_I9xx_Ring_Open_Fail
    cmp     ebx, V9xI9xxMmioBase
    je      V9xMini_I9xx_Ring_Open_Fail
    cmp     ebx, V9xI9xxGttBase
    je      V9xMini_I9xx_Ring_Open_Fail
    ; A window already mapped must be the one this base names, so a moved
    ; BAR is refused rather than mapped a second time.
    cmp     V9xI9xxRingLinear, 0
    je      short V9xMini_I9xx_Ring_Open_Based
    mov     eax, V9xI9xxRingGmadr
    test    eax, eax
    jnz     short V9xMini_I9xx_Ring_Open_Same
    mov     eax, V9X_I9XX_GMADR_BASE
V9xMini_I9xx_Ring_Open_Same:
    cmp     ebx, eax
    jne     V9xMini_I9xx_Ring_Open_Fail
    ; And the reserve it names, for the same reason: a reserve that moved
    ; between calls would start the ring outside the window mapped for it.
    mov     eax, V9xI9xxRingReserve
    test    eax, eax
    jnz     short V9xMini_I9xx_Ring_Open_SameReserve
    mov     eax, V9X_I9XX_RESERVE_OFFSET
V9xMini_I9xx_Ring_Open_SameReserve:
    cmp     edi, eax
    jne     V9xMini_I9xx_Ring_Open_Fail
V9xMini_I9xx_Ring_Open_Based:

    ; Already up? START matching and CTL enabled is the whole test; HEAD and
    ; TAIL are wherever previous work left them and are not ours to judge.
    cmp     dword ptr [esi+02038h], edi
    jne     short V9xMini_I9xx_Ring_Open_Bring
    mov     eax, [esi+0203ch]
    and     eax, 0fffff7ffh     ; ignore dynamic RING_WAIT status bit 11
    cmp     eax, 0000f001h
    je      V9xMini_I9xx_Ring_Open_Ready

V9xMini_I9xx_Ring_Open_Bring:
    ; Quiescent or nothing. Bringing up a ring that is mid-flight would reset
    ; HEAD under a GPU still fetching.
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Open_Fail
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Open_Fail
    ; G4x (V9xGm45RingTarget). On some boots the GM45 left HEAD holding
    ; START's value after the ring was written, and Direct3D drew missing or
    ; partial geometry until a reboot (GitHub PR 77, sdz, 8086:2A42); Linux
    ; met the same on G45 (commit 50aa253d, "G45 ring initialization fails
    ; to reset head to zero") and rewrites HEAD after START, then checks it.
    ; This goes further, as measured by the contributor: the ring is
    ; stopped first, HEAD written and checked after START, the enable
    ; checked, and HEAD watched after the stop is released, four tries.
    ; Not reproduced here (docs\decisions\2026-12-22-gm45-ring-head-reset.md).
    ; G45 PRM vol. 1a, MI_MODE (209Ch). Stop arbitration and
    ; wait for parser idle before changing the empty ring. Mask only
    ; STOP_RINGS and never take ownership of someone else's stop.
    cmp     V9xGm45RingTarget, 1
    jne     V9xMini_I9xx_Ring_Open_Default
    test    dword ptr [esi+0209ch], 100h
    jnz     V9xMini_I9xx_Ring_Open_Fail
    mov     ecx, 4
V9xMini_Gm45_Start:
    mov     dword ptr [esi+0209ch], 01000100h
    mov     eax, 10000h
V9xMini_Gm45_WaitIdle:
    test    dword ptr [esi+0209ch], 200h
    jnz     short V9xMini_Gm45_Idle
    dec     eax
    jnz     short V9xMini_Gm45_WaitIdle
    jmp     V9xMini_Gm45_ReleaseFail
V9xMini_Gm45_Idle:
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_Gm45_ReleaseFail
    mov     dword ptr [esi+0203ch], 0
    ; On 2A42, CTL reads back with bit 10 set while stopped,
    ; even on a disabled ring (the contributor's reading; the bit is not
    ; named for G4x in i915_reg.h). Ignore it only until STOP is cleared.
    ; Bit 11, RING_WAIT, which the plain path ignores, cannot be set on
    ; this empty, stopped ring.
    test    dword ptr [esi+0203ch], 0fffffbffh
    jne     V9xMini_Gm45_ReleaseFail
    mov     dword ptr [esi+02030h], 0
    ; START resets HEAD and its wrap count. Explicitly clear HEAD
    ; afterwards and verify the offset before allowing any fetch.
    mov     dword ptr [esi+02038h], edi
    cmp     dword ptr [esi+02038h], edi
    jne     V9xMini_Gm45_ReleaseFail
    mov     dword ptr [esi+02034h], 0
    test    dword ptr [esi+02034h], 001ffffch
    jnz     short V9xMini_Gm45_Retry
    cmp     dword ptr [esi+02030h], 0
    jne     short V9xMini_Gm45_ReleaseFail
    mov     dword ptr [esi+0203ch], 0000f001h
    mov     eax, [esi+0203ch]
    and     eax, 0fffffbffh
    cmp     eax, 0000f001h
    jne     short V9xMini_Gm45_Retry
    mov     dword ptr [esi+0209ch], 01000000h
    test    dword ptr [esi+0209ch], 100h
    jnz     short V9xMini_Gm45_Retry

    cmp     dword ptr [esi+0203ch], 0000f001h
    jne     short V9xMini_Gm45_Retry
    ; A stale HEAD can appear after release. No client has the ring yet.
    mov     eax, 256
V9xMini_Gm45_Check:
    test    dword ptr [esi+02034h], 001ffffch
    jnz     short V9xMini_Gm45_Retry
    dec     eax
    jnz     short V9xMini_Gm45_Check
    jmp     V9xMini_I9xx_Ring_Open_Ready
V9xMini_Gm45_Retry:
    cmp     dword ptr [esi+02030h], 0
    jne     short V9xMini_Gm45_ReleaseFail
    mov     dword ptr [esi+0203ch], 0
    mov     eax, [esi+0203ch]
    dec     ecx
    jnz     V9xMini_Gm45_Start
V9xMini_Gm45_ReleaseFail:
    mov     dword ptr [esi+0209ch], 01000000h
    mov     eax, [esi+0209ch]
    jmp     V9xMini_I9xx_Ring_Open_Fail
V9xMini_I9xx_Ring_Open_Default:
    ; Every store read back, exactly as the armed path does: a register that
    ; does not take the value written is a ring nobody should submit to.
    mov     dword ptr [esi+0203ch], 0
    cmp     dword ptr [esi+0203ch], 0
    jne     V9xMini_I9xx_Ring_Open_Fail
    mov     dword ptr [esi+02034h], 0
    cmp     dword ptr [esi+02034h], 0
    jne     V9xMini_I9xx_Ring_Open_Fail
    mov     dword ptr [esi+02030h], 0
    cmp     dword ptr [esi+02030h], 0
    jne     V9xMini_I9xx_Ring_Open_Fail
    mov     dword ptr [esi+02038h], edi
    cmp     dword ptr [esi+02038h], edi
    jne     V9xMini_I9xx_Ring_Open_Fail
    mov     dword ptr [esi+0203ch], 0000f001h
    mov     eax, [esi+0203ch]
    and     eax, 0fffff7ffh
    cmp     eax, 0000f001h
    jne     V9xMini_I9xx_Ring_Open_Fail

V9xMini_I9xx_Ring_Open_Ready:
    ; The window. Mapped here on first use rather than per draw; the aperture
    ; is the CPU's only route into this memory, measured 2026-09-14.
    mov     eax, V9xI9xxRingLinear
    test    eax, eax
    jnz     short V9xMini_I9xx_Ring_Open_Have
    ; The caller's GMADR plus the caller's reserve. EBX and EDI survive the
    ; VMM call, which preserves them by the C convention.
    lea     eax, [ebx+edi]
    VMMcall _MapPhysToLinear,<eax,V9X_I9XX_RESERVE_BYTES_TOTAL,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_I9xx_Ring_Open_Fail
    mov     V9xI9xxRingLinear, eax
    mov     V9xI9xxRingGmadr, ebx
    mov     V9xI9xxRingReserve, edi
V9xMini_I9xx_Ring_Open_Have:
    mov     ebx, eax
    mov     ecx, 000010000h
    mov     eax, 1
    pop     edi
    pop     esi
    ret
V9xMini_I9xx_Ring_Open_Fail:
    xor     ebx, ebx
    xor     ecx, ecx
    xor     eax, eax
    pop     edi
    pop     esi
    ret
EndProc V9xMini_I9xx_Ring_Open
ENDIF

V9xMini_Api_I9xxRingOpen:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     ebx, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    call    V9xMini_I9xx_Ring_Open
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_AX], ax
    ret
ENDIF
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], 0
    mov     [ebp.Client_AX], 0
    ret

; Move TAIL and wait. ECX = the new tail, which the caller planned.
;
; The tail is validated here as well as planned there, and the two checks are
; not the same check: the planner says where a submission ends, this says the
; register can express it. RING_TAIL drops bit 2 - measured 2026-09-16, 0x10BC
; written and 0x10B8 read back - so a tail that is not qword aligned is a
; submission the hardware would execute short of.
V9xMini_Api_I9xxRingSubmit:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
IFDEF V9X_I9XX_FIRST_WRITE_EXECUTOR
    mov     esi, V9xI9xxMmioLinear
    test    esi, esi
    jz      V9xMini_Api_I9xxRingSubmit_Fail
    mov     ecx, [ebp.Client_ECX]
    test    ecx, 7
    jnz     V9xMini_Api_I9xxRingSubmit_Fail
    cmp     ecx, 000010000h
    jae     V9xMini_Api_I9xxRingSubmit_Fail
    ; The ring must be up. Submitting to a disabled ring advances a pointer
    ; nobody reads and shows up only as a timeout.
    cmp     dword ptr [esi+02038h], V9X_I9XX_RING_START
    jne     V9xMini_Api_I9xxRingSubmit_Fail
    mov     V9xI9xxRingWant, ecx
    mov     dword ptr [esi+02030h], ecx
    call    V9xMini_I9xx_Ring_Wait
    mov     [ebp.Client_AX], ax
    ret
V9xMini_Api_I9xxRingSubmit_Fail:
ENDIF
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; Hand the 32-bit HAL the two linear windows it cannot map for itself.
;
; Reads two variables and returns them. It maps nothing, writes no card state,
; and touches no register - which is what makes it safe to call from a path
; that runs while an application is drawing, and why the mapping stays with
; the capture and GTT paths that already perform it.
;
; Both must be present. A HAL given BAR0 without BAR3 could submit but not
; inspect the page table, and one given BAR3 without BAR0 could not submit at
; all; either half alone is a caller that believes it has a working engine.
V9xMini_Api_I9xxEngineMap:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, V9xI9xxMmioLinear
    test    eax, eax
    jz      short V9xMini_Api_I9xxEngineMap_Missing
    mov     ecx, V9xI9xxGttLinear
    test    ecx, ecx
    jz      short V9xMini_Api_I9xxEngineMap_Missing
    mov     [ebp.Client_EBX], eax
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxEngineMap_Missing:
    ; Zero BOTH, so a caller that ignores AX maps nothing rather than mapping
    ; one window and half believing it has an engine.
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

IFDEF V9X_INTEL_MMIO_FINGERPRINT
; EAX = physical, ECX = bytes, EDX = address of the cached base, ESI =
; address of the cached linear. Maps once per physical base: a second call
; with the same base returns the same window instead of consuming linear
; space on every DirectDraw session. Returns EAX = linear or 0.
BeginProc V9xMini_Hsw_Map
    cmp     dword ptr [esi], 0
    je      short V9xMini_Hsw_Map_New
    cmp     [edx], eax
    jne     short V9xMini_Hsw_Map_New
    mov     eax, [esi]
    ret
V9xMini_Hsw_Map_New:
    push    edx
    push    esi
    mov     [edx], eax
    VMMcall _MapPhysToLinear,<eax,ecx,0>
    pop     esi
    pop     edx
    cmp     eax, 0ffffffffh
    jne     short V9xMini_Hsw_Map_Done
    xor     eax, eax
    mov     dword ptr [edx], 0
V9xMini_Hsw_Map_Done:
    mov     [esi], eax
    ret
EndProc V9xMini_Hsw_Map

; EDI = MMIO linear. Writes the forcewake clear and waits for the
; acknowledge to drop, bounded; the outcome is not a refusal (there is
; nothing further to undo), so nothing is returned. On Ivy Bridge, an
; acknowledge the open found set (the BIOS's) is asked for again, so the GT
; is left as it was found: kept out of RC6, which is how the BIOS hands it
; over. Not waited for - nothing here depends on it.
BeginProc V9xMini_Hsw_Release
    push    eax
    push    ecx
    push    edx
    mov     edx, V9xHswFwAck
    mov     ecx, V9xHswFwRequest
    mov     dword ptr [edi+ecx], V9X_HSW_FW_CLEAR
    xor     ecx, ecx
V9xMini_Hsw_Release_Poll:
    test    dword ptr [edi+edx], 1
    jz      short V9xMini_Hsw_Release_Cleared
    inc     ecx
    cmp     ecx, V9X_HSW_FW_POLLS
    jb      short V9xMini_Hsw_Release_Poll
V9xMini_Hsw_Release_Cleared:
    cmp     V9xHswFwEntryHeld, 0
    je      short V9xMini_Hsw_Release_Done
    mov     ecx, V9xHswFwRequest
    mov     dword ptr [edi+ecx], V9X_HSW_FW_SET
V9xMini_Hsw_Release_Done:
    pop     edx
    pop     ecx
    pop     eax
    ret
EndProc V9xMini_Hsw_Release

; EDI = MMIO linear. Both rings off and cleared, the order Phase C's
; teardown used: CTL first.
BeginProc V9xMini_Hsw_Rings_Off
    mov     dword ptr [edi+V9X_HSW_BCS_CTL], 0
    mov     dword ptr [edi+V9X_HSW_BCS_HEAD], 0
    mov     dword ptr [edi+V9X_HSW_BCS_TAIL], 0
    mov     dword ptr [edi+V9X_HSW_BCS_START], 0
    mov     dword ptr [edi+V9X_HSW_RCS_CTL], 0
    mov     dword ptr [edi+V9X_HSW_RCS_HEAD], 0
    mov     dword ptr [edi+V9X_HSW_RCS_TAIL], 0
    mov     dword ptr [edi+V9X_HSW_RCS_START], 0
    ret
EndProc V9xMini_Hsw_Rings_Off

; Enable HDMI audio output on Haswell (transcoder A, any port in HDMI mode).
; A port in DVI mode is left alone: the PRM has it send HDMI packets once
; audio is on, which a DVI monitor need not accept.
; Reuse the existing MMIO mapping and validate the PCI BAR and live
; display route. Leave ELD, timestamps and HDA codec programming alone.
BeginProc V9xMini_Hsw_Hdmi_Audio
    pushfd
    pushad
    mov     edi, V9xHswMmioLinear
    test    edi, edi
    jz      V9xMini_Hsw_Audio_Done

    ; Keep the short PCI checks and read-modify-write together.
    cli
    call    V9xMini_I9xx_Pool_Igd_Id
    ; The family's Haswell rows, one display engine: 0A0E (GitHub PR 90),
    ; 0412, 0416, 041E.
    cmp     eax, 00a0e8086h
    je      short V9xMini_Hsw_Audio_Chip
    cmp     eax, 004128086h
    je      short V9xMini_Hsw_Audio_Chip
    cmp     eax, 004168086h
    je      short V9xMini_Hsw_Audio_Chip
    cmp     eax, 0041e8086h
    jne     V9xMini_Hsw_Audio_Done
V9xMini_Hsw_Audio_Chip:
    mov     eax, 80001004h
    call    V9xMini_I9xx_Pool_Igd_Config
    test    eax, 2
    jz      V9xMini_Hsw_Audio_Done
    mov     eax, 80001014h
    call    V9xMini_I9xx_Pool_Igd_Config
    test    eax, eax
    jnz     V9xMini_Hsw_Audio_Done
    mov     eax, 80001010h
    call    V9xMini_I9xx_Pool_Igd_Config
    and     eax, 0ffc00000h
    cmp     eax, V9xHswMmioBase
    jne     V9xMini_Hsw_Audio_Done

    ; Require the live display power well, pipe A and an HDMI route.
    test    dword ptr [edi+045404h], 40000000h
    jz      short V9xMini_Hsw_Audio_Done
    test    dword ptr [edi+070008h], 80000000h
    jz      short V9xMini_Hsw_Audio_Done
    mov     eax, [edi+V9X_HSW_DDI_FUNC_A]
    test    eax, V9X_HSW_DDI_FUNC_PORT
    jz      short V9xMini_Hsw_Audio_Done
    and     eax, V9X_HSW_DDI_FUNC_ROUTE
    cmp     eax, V9X_HSW_DDI_FUNC_HDMI
    jne     short V9xMini_Hsw_Audio_Done

    ; AUD_PIN_ELD_CP_VLD, bit 2: output presence on transcoder A.
    ; Leave all other bits intact, including ELD_VALID. Idempotent.
    mov     eax, [edi+V9X_HSW_AUD_PIN]
    cmp     eax, 0ffffffffh
    je      short V9xMini_Hsw_Audio_Done
    test    eax, V9X_HSW_AUD_OUTPUT_A
    jnz     short V9xMini_Hsw_Audio_Done
    or      eax, V9X_HSW_AUD_OUTPUT_A
    mov     [edi+V9X_HSW_AUD_PIN], eax
    mov     eax, [edi+V9X_HSW_AUD_PIN]  ; posting read
V9xMini_Hsw_Audio_Done:
    popad
    popfd
    ret
EndProc V9xMini_Hsw_Hdmi_Audio

; In EBX = GTTMMADR, ECX = GMADR, EDX = BDSM, V9xHswRequestOffset = the
; reserve's aperture offset. Out AX = 1 with EBX = MMIO linear, ECX =
; reserve linear, EDX = 0 or 10h (reused); or AX = 0, EBX = ECX = 0, EDX =
; refusal code. See V9XMINI_FN_HSW_ENGINE_OPEN.
BeginProc V9xMini_Hsw_Engine_Open
    push    esi
    push    edi
    push    ebp
    mov     ebp, edx                    ; BDSM
    push    ecx                         ; GMADR

    ; An open ring of ours, still on at our reserve: hand it back as it is.
    ; Reprogramming it would drop whatever a DirectDraw session queued.
    ; A different reserve asked for is a fresh open there.
    cmp     V9xHswOpen, 0
    je      short V9xMini_Hsw_Open_Fresh
    mov     edi, V9xHswMmioLinear
    mov     eax, V9xHswReserveOffset
    cmp     eax, V9xHswRequestOffset
    jne     short V9xMini_Hsw_Open_Stale
    test    dword ptr [edi+V9X_HSW_BCS_CTL], 1
    jz      short V9xMini_Hsw_Open_Stale
    cmp     [edi+V9X_HSW_BCS_START], eax
    jne     short V9xMini_Hsw_Open_Stale
    test    dword ptr [edi+V9X_HSW_RCS_CTL], 1
    jz      short V9xMini_Hsw_Open_Stale
    add     eax, V9X_HSW_RCS_RING_OFF
    cmp     [edi+V9X_HSW_RCS_START], eax
    jne     short V9xMini_Hsw_Open_Stale
    pop     ecx
    mov     ebx, V9xHswMmioLinear
    mov     ecx, V9xHswRegionLinear
    mov     edx, 10h
    mov     ax, 1
    jmp     V9xMini_Hsw_Open_Exit
V9xMini_Hsw_Open_Stale:
    ; Ours on record but not on the hardware: forcewake is still held from
    ; that open, so drop it before starting again. Either ring may still be
    ; on, and the code-7 check below would refuse it, so both go off.
    call    V9xMini_Hsw_Rings_Off
    call    V9xMini_Hsw_Release
    mov     V9xHswOpen, 0

V9xMini_Hsw_Open_Fresh:
    ; Code 1: inputs.
    mov     edx, 1
    test    ebx, ebx
    jz      V9xMini_Hsw_Open_Refused_Pop
    test    ebx, V9X_HSW_BAR0_ALIGN
    jnz     V9xMini_Hsw_Open_Refused_Pop
    cmp     dword ptr [esp], 0
    je      V9xMini_Hsw_Open_Refused_Pop
    mov     eax, V9xHswRequestOffset
    test    eax, eax
    jz      V9xMini_Hsw_Open_Refused_Pop
    test    eax, V9X_HSW_RESERVE_ALIGN
    jnz     V9xMini_Hsw_Open_Refused_Pop
    mov     V9xHswReserveOffset, eax
    ; The chip, which picks the forcewake registers.
    mov     V9xHswFwEntryHeld, 0
    mov     V9xHswFwRequest, V9X_HSW_FW_REQUEST
    mov     V9xHswFwAck, V9X_HSW_FW_ACK
    cmp     V9xHswChip, V9X_HSW_CHIP_HASWELL
    je      short V9xMini_Hsw_Open_Chip_Known
    mov     V9xHswFwAck, V9X_IVB_FW_ACK
    cmp     V9xHswChip, V9X_HSW_CHIP_IVYBRIDGE
    je      short V9xMini_Hsw_Open_Chip_Known
    cmp     V9xHswChip, V9X_HSW_CHIP_SANDYBRIDGE
    jne     V9xMini_Hsw_Open_Refused_Pop
    mov     V9xHswFwRequest, V9X_SNB_FW_REQUEST
    mov     V9xHswFwAck, V9X_SNB_FW_ACK
V9xMini_Hsw_Open_Chip_Known:

    ; Code 2: the three windows.
    mov     eax, ebx
    mov     ecx, V9X_HSW_MMIO_BYTES
    mov     edx, OFFSET32 V9xHswMmioBase
    mov     esi, OFFSET32 V9xHswMmioLinear
    call    V9xMini_Hsw_Map
    test    eax, eax
    jz      V9xMini_Hsw_Open_Map_Failed
    mov     edi, eax
    ; The GTT half sits at a fixed distance from the MMIO half, so it is
    ; mapped whenever the MMIO is mapped fresh, and cached beside it.
    cmp     V9xHswGttLinear, 0
    jne     short V9xMini_Hsw_Open_Gtt_Mapped
    lea     eax, [ebx+V9X_HSW_GTT_OFFSET]
    VMMcall _MapPhysToLinear,<eax,V9X_HSW_GTT_BYTES,0>
    cmp     eax, 0ffffffffh
    je      V9xMini_Hsw_Open_Map_Failed
    mov     V9xHswGttLinear, eax
V9xMini_Hsw_Open_Gtt_Mapped:
    mov     eax, [esp]
    add     eax, V9xHswReserveOffset
    mov     ecx, V9X_HSW_RESERVE_BYTES
    mov     edx, OFFSET32 V9xHswRegionBase
    mov     esi, OFFSET32 V9xHswRegionLinear
    call    V9xMini_Hsw_Map
    test    eax, eax
    jz      V9xMini_Hsw_Open_Map_Failed

    ; Code 3: every page's PTE valid and mapping BDSM + offset.
    mov     edx, 3
    mov     eax, V9xHswReserveOffset
    shr     eax, 12
    mov     esi, V9xHswGttLinear
    lea     esi, [esi+eax*4]
    mov     eax, ebp
    and     eax, V9X_HSW_STOLEN_MASK
    add     eax, V9xHswReserveOffset
    or      eax, 1
    push    ebx
    mov     ebx, V9X_HSW_RESERVE_PAGES
V9xMini_Hsw_Open_Pte_Next:
    mov     ecx, [esi]
    and     ecx, V9X_HSW_PTE_MASK
    cmp     ecx, eax
    jne     short V9xMini_Hsw_Open_Pte_Bad
    add     eax, 1000h
    add     esi, 4
    dec     ebx
    jnz     short V9xMini_Hsw_Open_Pte_Next
    pop     ebx
    jmp     short V9xMini_Hsw_Open_Ptes_Ok
V9xMini_Hsw_Open_Pte_Bad:
    pop     ebx
    jmp     V9xMini_Hsw_Open_Refused_Pop
V9xMini_Hsw_Open_Ptes_Ok:

    ; Code 4: a CPU write reads back through the aperture, then the whole
    ; reserve is zeroed: rings of MI_NOOP and a status page whose sequences
    ; agree and which holds no render-initialised mark.
    mov     edx, 4
    mov     esi, V9xHswRegionLinear
    mov     dword ptr [esi], V9X_HSW_CPU_PATTERN
    cmp     dword ptr [esi], V9X_HSW_CPU_PATTERN
    jne     V9xMini_Hsw_Open_Refused_Pop
    push    edi
    mov     edi, esi
    xor     eax, eax
    mov     ecx, V9X_HSW_RESERVE_BYTES / 4
    cld
    rep     stosd
    pop     edi
    cmp     dword ptr [esi], 0
    jne     V9xMini_Hsw_Open_Refused_Pop

    ; Codes 5 and 6: forcewake, with interrupts off for the handshake.
    pushfd
    cli
    mov     edx, 5
    cmp     V9xHswChip, V9X_HSW_CHIP_IVYBRIDGE
    je      short V9xMini_Hsw_Open_Fw_Ivb
    cmp     V9xHswChip, V9X_HSW_CHIP_SANDYBRIDGE
    je      short V9xMini_Hsw_Open_Fw_Snb
    test    dword ptr [edi+V9X_HSW_FW_ACK], 1
    jnz     V9xMini_Hsw_Open_Fw_Refused
    jmp     short V9xMini_Hsw_Open_Fw_Set
V9xMini_Hsw_Open_Fw_Snb:
    ; i915's Gen6 reset: the one request register's bits cleared, then the
    ; acknowledge awaited clear, as on Ivy Bridge. M-NZHWBR's BIOS leaves
    ; it clear, but an acknowledge found set is put back at the release.
    mov     eax, [edi+V9X_SNB_FW_ACK]
    and     eax, 1
    mov     V9xHswFwEntryHeld, eax
    mov     dword ptr [edi+V9X_SNB_FW_REQUEST], V9X_IVB_FW_CLEAR_ALL
    xor     ecx, ecx
    jmp     short V9xMini_Hsw_Open_Fw_Ivb_Clear
V9xMini_Hsw_Open_Fw_Ivb:
    ; i915's Ivy Bridge reset, which is what releases the acknowledge the
    ; BIOS leaves set: the legacy request cleared and posted through ECOBUS,
    ; every MT thread bit cleared, then the acknowledge awaited clear.
    mov     eax, [edi+V9X_IVB_FW_ACK]
    and     eax, 1
    mov     V9xHswFwEntryHeld, eax
    mov     dword ptr [edi+V9X_IVB_FW_LEGACY], 0
    mov     eax, [edi+V9X_IVB_ECOBUS]
    mov     dword ptr [edi+V9X_HSW_FW_REQUEST], V9X_IVB_FW_CLEAR_ALL
    xor     ecx, ecx
V9xMini_Hsw_Open_Fw_Ivb_Clear:
    ; The chip's acknowledge: 130040h on Ivy Bridge, 130090h on Sandy
    ; Bridge, which joins here.
    mov     eax, V9xHswFwAck
    test    dword ptr [edi+eax], 1
    jz      short V9xMini_Hsw_Open_Fw_Set
    inc     ecx
    cmp     ecx, V9X_HSW_FW_POLLS
    jb      short V9xMini_Hsw_Open_Fw_Ivb_Clear
    ; Never cleared: refusal 5, and the release puts the BIOS's bit back.
    popfd
    call    V9xMini_Hsw_Release
    jmp     V9xMini_Hsw_Open_Refused_Pop
V9xMini_Hsw_Open_Fw_Set:
    mov     esi, V9xHswFwAck
    mov     eax, V9xHswFwRequest
    mov     dword ptr [edi+eax], V9X_HSW_FW_SET
    xor     ecx, ecx
V9xMini_Hsw_Open_Fw_Poll:
    test    dword ptr [edi+esi], 1
    jnz     short V9xMini_Hsw_Open_Fw_Acked
    inc     ecx
    cmp     ecx, V9X_HSW_FW_POLLS
    jb      short V9xMini_Hsw_Open_Fw_Poll
    popfd
    mov     edx, 6
    call    V9xMini_Hsw_Release
    jmp     V9xMini_Hsw_Open_Refused_Pop
V9xMini_Hsw_Open_Fw_Refused:
    popfd
    jmp     V9xMini_Hsw_Open_Refused_Pop
V9xMini_Hsw_Open_Fw_Acked:
    ; Ivy Bridge and Sandy Bridge: GT thread status C0 before the first
    ; register write (i915 WaRsForcewakeWaitTC0:snb,ivb). Bounded and not a
    ; refusal: i915 only warns, and code 8's readback catches a write that
    ; did not land.
    cmp     V9xHswChip, V9X_HSW_CHIP_HASWELL
    je      short V9xMini_Hsw_Open_Fw_Done
    xor     ecx, ecx
V9xMini_Hsw_Open_Fw_Thread:
    test    dword ptr [edi+V9X_IVB_THREAD_STATUS], V9X_IVB_THREAD_MASK
    jz      short V9xMini_Hsw_Open_Fw_Done
    inc     ecx
    cmp     ecx, V9X_HSW_FW_POLLS
    jb      short V9xMini_Hsw_Open_Fw_Thread
V9xMini_Hsw_Open_Fw_Done:
    popfd

    ; Code 7: a ring already on is someone else's.
    mov     edx, 7
    test    dword ptr [edi+V9X_HSW_BCS_CTL], 1
    jnz     short V9xMini_Hsw_Open_Ring_On
    test    dword ptr [edi+V9X_HSW_RCS_CTL], 1
    jz      short V9xMini_Hsw_Open_Program
V9xMini_Hsw_Open_Ring_On:
    call    V9xMini_Hsw_Release
    jmp     V9xMini_Hsw_Open_Refused_Pop
V9xMini_Hsw_Open_Program:
    mov     dword ptr [edi+V9X_HSW_BCS_HEAD], 0
    mov     dword ptr [edi+V9X_HSW_BCS_TAIL], 0
    mov     eax, V9xHswReserveOffset
    mov     [edi+V9X_HSW_BCS_START], eax
    mov     dword ptr [edi+V9X_HSW_BCS_CTL], V9X_HSW_CTL_ONE_PAGE
    ; The render ring the same way (Phase C measured it), at +2000h. Its
    ; initialising batch is the HAL's, on first use (d3d_hsw.c).
    mov     dword ptr [edi+V9X_HSW_RCS_HEAD], 0
    mov     dword ptr [edi+V9X_HSW_RCS_TAIL], 0
    add     eax, V9X_HSW_RCS_RING_OFF
    mov     [edi+V9X_HSW_RCS_START], eax
    mov     dword ptr [edi+V9X_HSW_RCS_CTL], V9X_HSW_CTL_ONE_PAGE
    ; Code 8: the readback, both rings.
    mov     edx, 8
    mov     eax, V9xHswReserveOffset
    cmp     [edi+V9X_HSW_BCS_START], eax
    jne     short V9xMini_Hsw_Open_Teardown
    mov     eax, [edi+V9X_HSW_BCS_CTL]
    and     eax, V9X_HSW_CTL_CHECK
    cmp     eax, V9X_HSW_CTL_ONE_PAGE
    jne     short V9xMini_Hsw_Open_Teardown
    mov     eax, V9xHswReserveOffset
    add     eax, V9X_HSW_RCS_RING_OFF
    cmp     [edi+V9X_HSW_RCS_START], eax
    jne     short V9xMini_Hsw_Open_Teardown
    mov     eax, [edi+V9X_HSW_RCS_CTL]
    and     eax, V9X_HSW_CTL_CHECK
    cmp     eax, V9X_HSW_CTL_ONE_PAGE
    jne     short V9xMini_Hsw_Open_Teardown

    pop     ecx
    mov     V9xHswOpen, 1
    mov     ebx, edi
    mov     ecx, V9xHswRegionLinear
    xor     edx, edx
    mov     ax, 1
    jmp     short V9xMini_Hsw_Open_Exit

V9xMini_Hsw_Open_Teardown:
    call    V9xMini_Hsw_Rings_Off
    call    V9xMini_Hsw_Release
    jmp     short V9xMini_Hsw_Open_Refused_Pop
V9xMini_Hsw_Open_Map_Failed:
    mov     edx, 2
V9xMini_Hsw_Open_Refused_Pop:
    pop     ecx
    xor     ebx, ebx
    xor     ecx, ecx
    xor     ax, ax
V9xMini_Hsw_Open_Exit:
    ; Cold Enable and reused DirectDraw descriptors both reach here.
    ; A refused engine open is unchanged; audio is not a prerequisite.
    cmp     ax, 1
    jne     short V9xMini_Hsw_Open_No_Audio
    call    V9xMini_Hsw_Hdmi_Audio
V9xMini_Hsw_Open_No_Audio:
    pop     ebp
    pop     edi
    pop     esi
    ret
EndProc V9xMini_Hsw_Engine_Open

; Out AX = 1 if a ring of ours was closed, 2 if it was closed after the
; render ring failed to finish in time, 0 if none was open.
;
; Since 2026-10-20 the HAL leaves one draw running when it returns
; (docs\plans\intel-haswell-pipelined-submission.md, Phase 3), so the
; render ring can be busy when Disable gets here. Turning a busy ring off is
; not something the PRM describes the outcome of, so the close first waits,
; bounded, for the render sequences in the status page (dwords 8 and 9,
; intel_hsw.h) to agree. It closes either way: Disable cannot be refused.
; Since 2026-12-17 the vsync-off present is a blit queued behind its frame
; (hsw_scanout.c), so the blitter's pair (dwords 0 and 1) is waited for
; the same way, within the same bound.
V9X_HSW_STATUS_BCS_DONE equ 00h
V9X_HSW_STATUS_BCS_SENT equ 04h
V9X_HSW_STATUS_RCS_DONE equ 20h
V9X_HSW_STATUS_RCS_SENT equ 24h
V9X_HSW_CLOSE_POLLS     equ 00400000h
BeginProc V9xMini_Hsw_Engine_Close
    push    edi
    push    esi
    push    ecx
    push    edx
    xor     ax, ax
    cmp     V9xHswOpen, 0
    je      short V9xMini_Hsw_Close_Done
    mov     esi, V9xHswRegionLinear
    add     esi, V9X_HSW_STATUS_OFF
    mov     dx, 1
    xor     ecx, ecx
V9xMini_Hsw_Close_Poll:
    mov     eax, [esi+V9X_HSW_STATUS_RCS_DONE]
    cmp     eax, [esi+V9X_HSW_STATUS_RCS_SENT]
    jne     short V9xMini_Hsw_Close_Busy
    mov     eax, [esi+V9X_HSW_STATUS_BCS_DONE]
    cmp     eax, [esi+V9X_HSW_STATUS_BCS_SENT]
    je      short V9xMini_Hsw_Close_Idle
V9xMini_Hsw_Close_Busy:
    inc     ecx
    cmp     ecx, V9X_HSW_CLOSE_POLLS
    jb      short V9xMini_Hsw_Close_Poll
    mov     dx, 2
V9xMini_Hsw_Close_Idle:
    mov     edi, V9xHswMmioLinear
    call    V9xMini_Hsw_Rings_Off
    call    V9xMini_Hsw_Release
    mov     V9xHswOpen, 0
    mov     ax, dx
V9xMini_Hsw_Close_Done:
    pop     edx
    pop     ecx
    pop     esi
    pop     edi
    ret
EndProc V9xMini_Hsw_Engine_Close
ENDIF

V9xMini_Api_HswEngineOpen:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, [ebp.Client_ESI]
    mov     V9xHswRequestOffset, eax
    mov     eax, [ebp.Client_EDI]
    mov     V9xHswChip, eax
    mov     ebx, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    mov     edx, [ebp.Client_EDX]
    push    ebp
    call    V9xMini_Hsw_Engine_Open
    pop     ebp
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_EDX], edx
    mov     [ebp.Client_AX], ax
    ret
ENDIF
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], 0
    mov     [ebp.Client_EDX], 1
    mov     [ebp.Client_AX], 0
    ret

; EBX = GTTMMADR. See V9XMINI_FN_HSW_STOLEN_RESERVED in V9XMAPI.INC.
V9xMini_Api_HswStolenReserved:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, [ebp.Client_EBX]
    test    eax, eax
    jz      short V9xMini_Api_HswStolenReserved_Refused
    test    eax, V9X_HSW_BAR0_ALIGN
    jnz     short V9xMini_Api_HswStolenReserved_Refused
    push    ebp
    mov     ecx, V9X_HSW_MMIO_BYTES
    mov     edx, OFFSET32 V9xHswMmioBase
    mov     esi, OFFSET32 V9xHswMmioLinear
    call    V9xMini_Hsw_Map
    pop     ebp
    test    eax, eax
    jz      short V9xMini_Api_HswStolenReserved_Refused
    mov     eax, [eax+V9X_HSW_STOLEN_RSVD]
    mov     [ebp.Client_EBX], eax
    mov     [ebp.Client_AX], 1
    ret
ENDIF
V9xMini_Api_HswStolenReserved_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_AX], 0
    ret

; See V9XMINI_FN_HSW_RPS in V9XMAPI.INC. Haswell's request is at 31:24
; (HSW_FREQUENCY) and its actual clock at 13:7 (HSW_CAGF); Ivy Bridge's at
; 31:25 (GEN6_FREQUENCY) and 14:8 (GEN6_CAGF), i915's i915_reg.h for both.
V9X_HSW_RPNSWREQ        equ 0000a008h
V9X_HSW_RPSTAT1         equ 0000a01ch
V9X_HSW_RP_STATE_CAP    equ 00145998h
; GEN6_RP_CONTROL (i915). The BIOS of the M4800 leaves Haswell's turbo in
; hardware mode (0B92h: enabled, media HW mode, busy/idle averaging), which
; ignores the request and dropped the GT to 400 MHz whenever it idled -
; between a frame's draws and at every flip - so 3DMark 2001 SE ran at
; 837 MHz on average against 1300 requested. Normal mode (media mode 10b,
; i915's GEN6_RP_MEDIA_HW_NORMAL_MODE) leaves the frequency to the request:
; 8911 -> 10945 (docs\decisions\2026-12-17-hd4600m-tiled-render-
; targets.md). Zero, turbo off, froze the clock where it was: at 400 MHz
; when written at engine open. Haswell only; the other two chips are not
; measured. A register found 0 takes the M4800's BIOS value in normal mode.
V9X_HSW_RP_CONTROL      equ 0000a024h
V9X_HSW_RP_MEDIA_MODE   equ 00000600h
V9X_HSW_RP_MEDIA_NORMAL equ 00000400h
V9X_HSW_RP_CONTROL_BIOS equ 00000b92h
V9X_HSW_RPS_REQ_LOW     equ 00ffffffh
V9X_HSW_RPS_REQ_SHIFT   equ 24
V9X_HSW_RPS_CAGF_SHIFT  equ 7
V9X_IVB_RPS_REQ_LOW     equ 01ffffffh
V9X_IVB_RPS_REQ_SHIFT   equ 25
V9X_IVB_RPS_CAGF_SHIFT  equ 8
V9X_HSW_RPS_CAGF_MASK   equ 7fh
V9xMini_Api_HswRps:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xHswOpen, 0
    je      V9xMini_Api_HswRps_Refused
    ; The chip's fields: ESI the bits a request may not set, BL the
    ; request's shift, BH the actual clock's.
    mov     esi, V9X_HSW_RPS_REQ_LOW
    mov     bl, V9X_HSW_RPS_REQ_SHIFT
    mov     bh, V9X_HSW_RPS_CAGF_SHIFT
    cmp     V9xHswChip, V9X_HSW_CHIP_HASWELL
    je      short V9xMini_Api_HswRps_Fields
    ; Sandy Bridge takes Ivy Bridge's fields (i915 GEN6_FREQUENCY and
    ; GEN6_CAGF on both).
    cmp     V9xHswChip, V9X_HSW_CHIP_SANDYBRIDGE
    je      short V9xMini_Api_HswRps_Gen6
    cmp     V9xHswChip, V9X_HSW_CHIP_IVYBRIDGE
    jne     V9xMini_Api_HswRps_Refused
V9xMini_Api_HswRps_Gen6:
    mov     esi, V9X_IVB_RPS_REQ_LOW
    mov     bl, V9X_IVB_RPS_REQ_SHIFT
    mov     bh, V9X_IVB_RPS_CAGF_SHIFT
V9xMini_Api_HswRps_Fields:
    mov     eax, [ebp.Client_EBX]
    test    eax, esi
    jnz     V9xMini_Api_HswRps_Refused
    mov     edi, V9xHswMmioLinear
    mov     [ebp.Client_AX], 1
    test    eax, eax
    jz      short V9xMini_Api_HswRps_Read
    cmp     V9xHswChip, V9X_HSW_CHIP_HASWELL
    jne     short V9xMini_Api_HswRps_Request
    mov     edx, [edi+V9X_HSW_RP_CONTROL]
    test    edx, edx
    jnz     short V9xMini_Api_HswRps_Mode
    mov     edx, V9X_HSW_RP_CONTROL_BIOS
V9xMini_Api_HswRps_Mode:
    and     edx, NOT V9X_HSW_RP_MEDIA_MODE
    or      edx, V9X_HSW_RP_MEDIA_NORMAL
    mov     [edi+V9X_HSW_RP_CONTROL], edx
V9xMini_Api_HswRps_Request:
    mov     [edi+V9X_HSW_RPNSWREQ], eax
    ; The PCU's answer took 106 reads on the i5-4570; the bound is the
    ; forcewake one, about a thousand times that.
    mov     edx, eax
    mov     cl, bl
    shr     edx, cl
    mov     cl, bh
    xor     esi, esi
V9xMini_Api_HswRps_Poll:
    mov     eax, [edi+V9X_HSW_RPSTAT1]
    shr     eax, cl
    and     eax, V9X_HSW_RPS_CAGF_MASK
    cmp     eax, edx
    je      short V9xMini_Api_HswRps_Read
    inc     esi
    cmp     esi, V9X_HSW_FW_POLLS
    jb      short V9xMini_Api_HswRps_Poll
    mov     [ebp.Client_AX], 2
V9xMini_Api_HswRps_Read:
    mov     eax, [edi+V9X_HSW_RP_STATE_CAP]
    mov     [ebp.Client_EBX], eax
    mov     eax, [edi+V9X_HSW_RPNSWREQ]
    mov     [ebp.Client_ECX], eax
    mov     eax, [edi+V9X_HSW_RPSTAT1]
    mov     [ebp.Client_EDX], eax
    ret
ENDIF
V9xMini_Api_HswRps_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], 0
    mov     [ebp.Client_EDX], 0
    mov     [ebp.Client_AX], 0
    ret

; See V9XMINI_FN_HSW_PIPE_SOURCE in V9XMAPI.INC.
V9X_HSW_PIPE_HTOTAL_A   equ 00060000h
V9X_HSW_PIPE_VTOTAL_A   equ 0006000ch
V9X_HSW_PIPE_SRCSZ_A    equ 0006001ch
V9X_HSW_PF_CTL_A        equ 00068080h
V9X_HSW_PF_ENABLE       equ 80000000h
V9X_HSW_ACTIVE_MASK     equ 00000fffh
V9xMini_Api_HswPipeSource:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xHswOpen, 0
    je      V9xMini_Api_HswPipeSource_Refused
    cmp     V9xHswChip, V9X_HSW_CHIP_HASWELL
    jne     V9xMini_Api_HswPipeSource_Refused
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi
    mov     ebx, [ebp.Client_EBX]       ; the request, before EBX is reused
    mov     edi, V9xHswMmioLinear
    mov     esi, [edi+V9X_HSW_PIPE_SRCSZ_A]
    mov     ecx, [edi+V9X_HSW_PF_CTL_A]
    mov     edx, [edi+V9X_HSW_PIPE_HTOTAL_A]
    mov     [ebp.Client_EBX], esi
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_EDX], edx
    mov     [ebp.Client_AX], 2
    test    ecx, V9X_HSW_PF_ENABLE
    jz      short V9xMini_Api_HswPipeSource_Out
    mov     [ebp.Client_AX], 3
    cmp     esi, ebx
    je      short V9xMini_Api_HswPipeSource_Out
    ; Width less one (27:16) against HTOTAL's active width less one (11:0),
    ; height less one (11:0) against VTOTAL's: a source larger than the
    ; pipe is not a fitter's job.
    mov     [ebp.Client_AX], 0
    mov     eax, ebx
    shr     eax, 16
    and     edx, V9X_HSW_ACTIVE_MASK
    cmp     eax, edx
    ja      short V9xMini_Api_HswPipeSource_Out
    mov     eax, ebx
    and     eax, V9X_HSW_ACTIVE_MASK
    mov     edx, [edi+V9X_HSW_PIPE_VTOTAL_A]
    and     edx, V9X_HSW_ACTIVE_MASK
    cmp     eax, edx
    ja      short V9xMini_Api_HswPipeSource_Out
    test    ebx, 0f000f000h             ; only the two 12-bit fields
    jnz     short V9xMini_Api_HswPipeSource_Out
    mov     [edi+V9X_HSW_PIPE_SRCSZ_A], ebx
    mov     [ebp.Client_AX], 1
V9xMini_Api_HswPipeSource_Out:
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    ret
ENDIF
V9xMini_Api_HswPipeSource_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], 0
    mov     [ebp.Client_EDX], 0
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_HswEngineClose:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    push    ebp
    call    V9xMini_Hsw_Engine_Close
    pop     ebp
    mov     [ebp.Client_AX], ax
    ret
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; The PAT facts, reported and not interpreted. See V9XMINI_FN_PAT_INFO in
; V9XMAPI.INC.
V9xMini_Api_PatInfo:
    pushad
    call    V9xMini_Pat_Cpu
    mov     [ebp.Client_EDX], eax
    xor     ebx, ebx
    xor     esi, esi
    xor     edi, edi
    and     eax, V9X_PAT_CPU_CPUID OR V9X_PAT_CPU_MSR OR V9X_PAT_CPU_PAT
    cmp     eax, V9X_PAT_CPU_CPUID OR V9X_PAT_CPU_MSR OR V9X_PAT_CPU_PAT
    jne     short V9xMini_Api_PatInfo_Out
    mov     ecx, 277h                   ; IA32_PAT
    rdmsr
    mov     ebx, eax
    mov     edi, edx
    inc     esi
V9xMini_Api_PatInfo_Out:
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_ECX], edi
    mov     [ebp.Client_AX], si
    popad
    ret

; Type a linear range write-combining through PAT entry 4. See
; V9XMINI_FN_PAT_COVER in V9XMAPI.INC.
V9xMini_Api_PatCover:
    pushad
    mov     eax, [ebp.Client_EBX]
    mov     V9xPatReqLinear, eax
    mov     eax, [ebp.Client_ECX]
    mov     V9xPatReqBytes, eax
    mov     eax, [ebp.Client_ESI]
    mov     V9xPatReqOld, eax
    mov     eax, [ebp.Client_EDI]
    mov     V9xPatReqNew, eax
    call    V9xMini_Pat_Cover
    mov     eax, V9xPatPages
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xPatBackHigh
    mov     [ebp.Client_ECX], eax
    mov     eax, V9xPatWhy
    mov     [ebp.Client_EDX], eax
    xor     ecx, ecx
    test    eax, eax
    jnz     short V9xMini_Api_PatCover_Refused
    inc     ecx
V9xMini_Api_PatCover_Refused:
    mov     [ebp.Client_AX], cx
    popad
    ret

; EBX = BAR2 physical. See V9XMINI_FN_ATI_MMIO_MAP in V9XMAPI.INC.
V9xMini_Api_AtiMmioMap:
IFDEF V9X_ATI_MOBILITY_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      short V9xMini_Api_AtiMmioMap_Refused
    cmp     eax, 0fffff000h
    ja      short V9xMini_Api_AtiMmioMap_Refused
    test    eax, V9X_ATI_MMIO_BYTES - 1
    jnz     short V9xMini_Api_AtiMmioMap_Refused

    cmp     V9xAtiMmioLinear, 0
    je      short V9xMini_Api_AtiMmioMap_Map
    cmp     eax, V9xAtiMmioBase
    jne     short V9xMini_Api_AtiMmioMap_Refused
    jmp     short V9xMini_Api_AtiMmioMap_Check

V9xMini_Api_AtiMmioMap_Map:
    mov     V9xAtiMmioBase, eax
    VMMcall _MapPhysToLinear,<eax,V9X_ATI_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_AtiMmioMap_Failed
    mov     V9xAtiMmioLinear, eax

    ; A decoding-disabled or wrong function reads zeros or ones here; either
    ; fails the identity check and the window is withheld.
V9xMini_Api_AtiMmioMap_Check:
    mov     edx, V9xAtiMmioLinear
    mov     eax, [edx+V9X_ATI_CONFIG_CHIP_ID]
    and     eax, 0000ffffh
    xor     ecx, ecx
V9xMini_Api_AtiMmioMap_Next:
    cmp     ax, V9xAtiChipIds[ecx*2]
    je      short V9xMini_Api_AtiMmioMap_Owned
    inc     ecx
    cmp     ecx, V9X_ATI_CHIP_COUNT
    jb      short V9xMini_Api_AtiMmioMap_Next
    jmp     short V9xMini_Api_AtiMmioMap_Refused
V9xMini_Api_AtiMmioMap_Owned:
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_AtiMmioMap_Failed:
    mov     V9xAtiMmioBase, 0
V9xMini_Api_AtiMmioMap_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR1 physical. See V9XMINI_FN_SIS_MMIO_MAP in V9XMAPI.INC.
V9xMini_Api_SisMmioMap:
IFDEF V9X_SIS_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      short V9xMini_Api_SisMmioMap_Refused
    cmp     eax, 0ffff0000h
    ja      short V9xMini_Api_SisMmioMap_Refused
    test    eax, V9X_SIS_MMIO_BYTES - 1
    jnz     short V9xMini_Api_SisMmioMap_Refused

    cmp     V9xSisMmioLinear, 0
    je      short V9xMini_Api_SisMmioMap_Map
    cmp     eax, V9xSisMmioBase
    jne     short V9xMini_Api_SisMmioMap_Refused
    jmp     short V9xMini_Api_SisMmioMap_Check

V9xMini_Api_SisMmioMap_Map:
    mov     V9xSisMmioBase, eax
    VMMcall _MapPhysToLinear,<eax,V9X_SIS_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_SisMmioMap_Failed
    mov     V9xSisMmioLinear, eax

    ; A window whose decode is off reads all ones; withhold it.
V9xMini_Api_SisMmioMap_Check:
    mov     edx, V9xSisMmioLinear
    mov     eax, [edx+V9X_SIS_2D_CMD_STATUS]
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_SisMmioMap_Refused
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_SisMmioMap_Failed:
    mov     V9xSisMmioBase, 0
V9xMini_Api_SisMmioMap_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR0 physical. See V9XMINI_FN_MGA_MMIO_MAP in V9XMAPI.INC.
V9xMini_Api_MgaMmioMap:
IFDEF V9X_MGA_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      short V9xMini_Api_MgaMmioMap_Refused
    cmp     eax, 0ffffc000h
    ja      short V9xMini_Api_MgaMmioMap_Refused
    test    eax, V9X_MGA_MMIO_BYTES - 1
    jnz     short V9xMini_Api_MgaMmioMap_Refused

    cmp     V9xMgaMmioLinear, 0
    je      short V9xMini_Api_MgaMmioMap_Map
    cmp     eax, V9xMgaMmioBase
    jne     short V9xMini_Api_MgaMmioMap_Refused
    jmp     short V9xMini_Api_MgaMmioMap_Check

V9xMini_Api_MgaMmioMap_Map:
    mov     V9xMgaMmioBase, eax
    VMMcall _MapPhysToLinear,<eax,V9X_MGA_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_MgaMmioMap_Failed
    mov     V9xMgaMmioLinear, eax

    ; An aperture that does not decode reads all ones; withhold it.
V9xMini_Api_MgaMmioMap_Check:
    mov     edx, V9xMgaMmioLinear
    mov     eax, [edx+V9X_MGA_STATUS]
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_MgaMmioMap_Refused
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_MgaMmioMap_Failed:
    mov     V9xMgaMmioBase, 0
V9xMini_Api_MgaMmioMap_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = bytes wanted, or 0. See V9XMINI_FN_VM_POOL in V9XMAPI.INC.
V9xMini_Api_VmPool:
IFDEF V9X_VM_POOL
    mov     ecx, [ebp.Client_EBX]
    test    ecx, ecx
    jnz     short V9xMini_Api_VmPool_Sized
    VMMcall _GetDemandPageInfo,<<OFFSET32 V9xVmPoolDemand>,0>
    mov     [ebp.Client_ECX], 0
    mov     eax, V9xVmPoolDemand[4]     ; DIPhys_Count, VMM.INC
    mov     [ebp.Client_EDX], eax
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_VmPool_Sized:
    cmp     V9xVmPoolLinear, 0
    jne     short V9xMini_Api_VmPool_Have
    cmp     ecx, V9X_VM_POOL_BYTES_MAX
    ja      short V9xMini_Api_VmPool_Refused
    test    ecx, 0fffh
    jnz     short V9xMini_Api_VmPool_Refused
    mov     V9xVmPoolBytes, ecx
    shr     ecx, 12
    push    ebp
    VMMcall _PageAllocate,<ecx,PG_SYS,0,0,0,V9X_VM_POOL_PAGE_MAX,<OFFSET32 V9xVmPoolPhysical>,PAGEFIXED+PAGEUSEALIGN+PAGECONTIG+PAGEZEROINIT>
    pop     ebp
    ; EAX is the handle, 0 when refused; EDX the linear address.
    test    eax, eax
    jz      short V9xMini_Api_VmPool_Refused
    mov     V9xVmPoolLinear, edx
V9xMini_Api_VmPool_Have:
    mov     eax, V9xVmPoolLinear
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xVmPoolPhysical
    mov     [ebp.Client_ECX], eax
    mov     eax, V9xVmPoolBytes
    mov     [ebp.Client_EDX], eax
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_VmPool_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], 0
    mov     [ebp.Client_EDX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR0 physical. See V9XMINI_FN_NV3_MMIO_MAP in V9XMAPI.INC.
V9xMini_Api_Nv3MmioMap:
IFDEF V9X_NV3_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      V9xMini_Api_Nv3MmioMap_Refused
    cmp     eax, 0ff000000h
    jae     V9xMini_Api_Nv3MmioMap_Refused
    test    eax, V9X_NV3_MMIO_BYTES - 1
    jnz     V9xMini_Api_Nv3MmioMap_Refused

    cmp     V9xNv3MmioLinear, 0
    je      short V9xMini_Api_Nv3MmioMap_Map
    cmp     eax, V9xNv3MmioBase
    jne     V9xMini_Api_Nv3MmioMap_Refused
    jmp     short V9xMini_Api_Nv3MmioMap_Check

V9xMini_Api_Nv3MmioMap_Map:
    mov     V9xNv3MmioBase, eax
    VMMcall _MapPhysToLinear,<eax,V9X_NV3_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_Nv3MmioMap_Failed
    mov     V9xNv3MmioLinear, eax

    ; PMC_BOOT_0 must name chip 3, chipset A8h (the GT218), 96h (the G96),
    ; 92h (the G92), C1h (the GF108), 172h (the GA102) or 34h (the NV34);
    ; a BAR whose decode is off reads all ones and fails all seven.
V9xMini_Api_Nv3MmioMap_Check:
    mov     edx, V9xNv3MmioLinear
    mov     eax, [edx+V9X_NV3_PMC_BOOT_0]
    mov     ecx, eax
    and     eax, V9X_NV3_BOOT_CHIP_MASK
    cmp     eax, V9X_NV3_BOOT_CHIP_NV3
    je      short V9xMini_Api_Nv3MmioMap_Known
    and     ecx, V9X_NV50_BOOT_CHIPSET_MASK
    cmp     ecx, V9X_NV50_BOOT_CHIPSET_GT218
    je      short V9xMini_Api_Nv3MmioMap_Known
    cmp     ecx, V9X_NV50_BOOT_CHIPSET_G96
    je      short V9xMini_Api_Nv3MmioMap_Known
    cmp     ecx, V9X_NV50_BOOT_CHIPSET_G92
    je      short V9xMini_Api_Nv3MmioMap_Known
    cmp     ecx, V9X_NV50_BOOT_CHIPSET_GF108
    je      short V9xMini_Api_Nv3MmioMap_Known
    cmp     ecx, V9X_NV50_BOOT_CHIPSET_GA102
    je      short V9xMini_Api_Nv3MmioMap_Known
    cmp     ecx, V9X_NV50_BOOT_CHIPSET_NV34
    jne     short V9xMini_Api_Nv3MmioMap_Refused
V9xMini_Api_Nv3MmioMap_Known:
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_Nv3MmioMap_Failed:
    mov     V9xNv3MmioBase, 0
V9xMini_Api_Nv3MmioMap_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR1 physical. See V9XMINI_FN_GA102_3D_MAP in V9XMAPI.INC.
V9xMini_Api_Ga1023dMap:
IFDEF V9X_NV3_MMIO
    mov     edx, V9xNv3MmioLinear
    test    edx, edx
    jz      V9xMini_Api_Ga1023dMap_Refused
    mov     eax, [edx+V9X_NV3_PMC_BOOT_0]
    and     eax, V9X_NV50_BOOT_CHIPSET_MASK
    cmp     eax, V9X_NV50_BOOT_CHIPSET_GA102
    jne     V9xMini_Api_Ga1023dMap_Refused
    mov     eax, [ebp.Client_EBX]
    test    eax, eax
    jz      V9xMini_Api_Ga1023dMap_Refused
    test    eax, V9X_GA102_BAR1_ALIGN
    jnz     V9xMini_Api_Ga1023dMap_Refused

    cmp     V9xGa102Video, 0
    je      short V9xMini_Api_Ga1023dMap_Map
    cmp     eax, V9xGa102Bar1
    jne     V9xMini_Api_Ga1023dMap_Refused
    jmp     short V9xMini_Api_Ga1023dMap_Buffer

V9xMini_Api_Ga1023dMap_Map:
    mov     V9xGa102Bar1, eax
    add     eax, V9X_GA102_3D_OFFSET
    VMMcall _MapPhysToLinear,<eax,V9X_GA102_3D_BYTES,0>
    cmp     eax, 0ffffffffh
    je      V9xMini_Api_Ga1023dMap_Refused
    mov     V9xGa102Video, eax

V9xMini_Api_Ga1023dMap_Buffer:
    cmp     V9xGa102Buffer, 0
    jne     short V9xMini_Api_Ga1023dMap_Have
    push    ebp
    VMMcall _PageAllocate,<V9X_GA102_BUFFER_PAGES,PG_SYS,0,0,0,V9X_GA102_PAGE_MAX,<OFFSET32 V9xGa102Physical>,PAGEFIXED+PAGEUSEALIGN+PAGECONTIG+PAGEZEROINIT>
    pop     ebp
    ; EAX is the handle, 0 when refused; EDX the linear address.
    test    eax, eax
    jz      V9xMini_Api_Ga1023dMap_Refused
    mov     V9xGa102Buffer, edx
    mov     eax, V9xGa102Physical
    mov     [edx+V9X_GA102_RECORD+4], eax
    mov     dword ptr [edx+V9X_GA102_RECORD], V9X_GA102_RECORD_MAGIC

V9xMini_Api_Ga1023dMap_Have:
    mov     eax, V9xGa102Video
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xGa102Buffer
    mov     [ebp.Client_ECX], eax
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_Ga1023dMap_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = linear address, ECX = pages. See V9XMINI_FN_GA102_PAGES in
; V9XMAPI.INC.
V9xMini_Api_Ga102Pages:
IFDEF V9X_NV3_MMIO
    mov     edx, V9xGa102Buffer
    test    edx, edx
    jz      short V9xMini_Api_Ga102Pages_Refused
    ; Nothing is listed until the copy is whole.
    inc     dword ptr [edx+V9X_GA102_RECORD+24]
    mov     dword ptr [edx+V9X_GA102_RECORD+20], 0
    mov     eax, [ebp.Client_EBX]
    test    eax, eax
    jz      short V9xMini_Api_Ga102Pages_Refused
    test    eax, 0fffh
    jnz     short V9xMini_Api_Ga102Pages_Refused
    mov     ecx, [ebp.Client_ECX]
    test    ecx, ecx
    jz      short V9xMini_Api_Ga102Pages_Refused
    cmp     ecx, V9X_GA102_PAGES_MAX
    ja      short V9xMini_Api_Ga102Pages_Refused
    shr     eax, 12
    add     edx, V9X_GA102_PAGES
    push    ebp
    VMMcall _CopyPageTable,<eax,ecx,edx,0>
    pop     ebp
    test    eax, eax
    jz      short V9xMini_Api_Ga102Pages_Refused
    mov     edx, V9xGa102Buffer
    mov     eax, [ebp.Client_EBX]
    mov     [edx+V9X_GA102_RECORD+16], eax
    mov     eax, [ebp.Client_ECX]
    mov     [edx+V9X_GA102_RECORD+20], eax
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_Ga102Pages_Refused:
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR0 physical. See V9XMINI_FN_TDFX_MMIO_MAP in V9XMAPI.INC.
V9xMini_Api_TdfxMmioMap:
IFDEF V9X_TDFX_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      short V9xMini_Api_TdfxMmioMap_Refused
    cmp     eax, 0fe000000h
    ja      short V9xMini_Api_TdfxMmioMap_Refused
    ; BAR0 is 32 MiB or larger on every VSA-100 board, so at least 32 MiB
    ; aligned.
    test    eax, V9X_TDFX_BAR0_ALIGN
    jnz     short V9xMini_Api_TdfxMmioMap_Refused

    cmp     V9xTdfxMmioLinear, 0
    je      short V9xMini_Api_TdfxMmioMap_Map
    cmp     eax, V9xTdfxMmioBase
    jne     short V9xMini_Api_TdfxMmioMap_Refused
    jmp     short V9xMini_Api_TdfxMmioMap_Check

V9xMini_Api_TdfxMmioMap_Map:
    mov     V9xTdfxMmioBase, eax
    add     eax, V9X_TDFX_2D_OFFSET
    VMMcall _MapPhysToLinear,<eax,V9X_TDFX_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_TdfxMmioMap_Failed
    mov     V9xTdfxMmioLinear, eax

    ; A BAR whose decode is off reads all ones; withhold it.
V9xMini_Api_TdfxMmioMap_Check:
    mov     edx, V9xTdfxMmioLinear
    mov     eax, [edx+V9X_TDFX_2D_STATUS]
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_TdfxMmioMap_Refused
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_TdfxMmioMap_Failed:
    mov     V9xTdfxMmioBase, 0
V9xMini_Api_TdfxMmioMap_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR2 physical. See V9XMINI_FN_R128_MMIO_MAP in V9XMAPI.INC.
V9xMini_Api_R128MmioMap:
IFDEF V9X_R128_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      short V9xMini_Api_R128MmioMap_Refused
    cmp     eax, 0ffffc000h
    ja      short V9xMini_Api_R128MmioMap_Refused
    test    eax, V9X_R128_MMIO_BYTES - 1
    jnz     short V9xMini_Api_R128MmioMap_Refused

    cmp     V9xR128MmioLinear, 0
    je      short V9xMini_Api_R128MmioMap_Map
    cmp     eax, V9xR128MmioBase
    jne     short V9xMini_Api_R128MmioMap_Refused
    jmp     short V9xMini_Api_R128MmioMap_Check

V9xMini_Api_R128MmioMap_Map:
    mov     V9xR128MmioBase, eax
    VMMcall _MapPhysToLinear,<eax,V9X_R128_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_R128MmioMap_Failed
    mov     V9xR128MmioLinear, eax

    ; A decoding-disabled window reads all ones, and another device's
    ; registers do not hold ATI's vendor id at 0F00h; either is withheld.
V9xMini_Api_R128MmioMap_Check:
    mov     edx, V9xR128MmioLinear
    mov     eax, [edx+V9X_R128_PCI_COPY]
    cmp     ax, V9X_R128_VENDOR_ATI
    jne     short V9xMini_Api_R128MmioMap_Refused
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_R128MmioMap_Failed:
    mov     V9xR128MmioBase, 0
V9xMini_Api_R128MmioMap_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR2 physical. See V9XMINI_FN_RS690_MMIO_MAP in V9XMAPI.INC.
V9xMini_Api_Rs690MmioMap:
IFDEF V9X_R128_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      short V9xMini_Api_Rs690MmioMap_Refused
    cmp     eax, 0ffff0000h
    ja      short V9xMini_Api_Rs690MmioMap_Refused
    test    eax, V9X_RS690_MMIO_BYTES - 1
    jnz     short V9xMini_Api_Rs690MmioMap_Refused

    cmp     V9xRs690MmioLinear, 0
    je      short V9xMini_Api_Rs690MmioMap_Map
    cmp     eax, V9xRs690MmioBase
    jne     short V9xMini_Api_Rs690MmioMap_Refused
    jmp     short V9xMini_Api_Rs690MmioMap_Check

V9xMini_Api_Rs690MmioMap_Map:
    mov     V9xRs690MmioBase, eax
    VMMcall _MapPhysToLinear,<eax,V9X_RS690_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_Rs690MmioMap_Failed
    mov     V9xRs690MmioLinear, eax

    ; A decoding-disabled window reads all ones; a memory size of zero or
    ; past 512 MiB is not this chip's register file. Either is withheld.
V9xMini_Api_Rs690MmioMap_Check:
    mov     edx, V9xRs690MmioLinear
    mov     eax, [edx+V9X_RS690_CONFIG_MEMSIZE]
    test    eax, eax
    jz      short V9xMini_Api_Rs690MmioMap_Refused
    cmp     eax, V9X_RS690_MEMSIZE_MAX
    ja      short V9xMini_Api_Rs690MmioMap_Refused
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_Rs690MmioMap_Failed:
    mov     V9xRs690MmioBase, 0
V9xMini_Api_Rs690MmioMap_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; See V9XMINI_FN_HEADROOM in V9XMAPI.INC.
V9xMini_Api_Headroom:
    push    ebx
    push    esi
    mov     ebx, V9xHeadroomLinear
    test    ebx, ebx
    jz      short V9xMini_Api_Headroom_Find

    ; A mapping that stands right behind it: a program may hold addresses.
    lea     eax, [ebx+V9X_HEADROOM_BYTES]
    mov     esi, OFFSET32 V9xHeadroomQuery
    VMMcall _PageQuery,<eax,esi,V9X_HEADROOM_Q_BYTES>
    cmp     dword ptr [esi+V9X_HEADROOM_Q_STATE], V9X_HEADROOM_COMMITTED
    jne     short V9xMini_Api_Headroom_Move
    cmp     dword ptr [esi+V9X_HEADROOM_Q_SIZE], V9X_HEADROOM_MAPPING
    jae     V9xMini_Api_Headroom_Give
V9xMini_Api_Headroom_Move:
    mov     V9xHeadroomLinear, 0
    VMMcall _PageFree,<ebx,0>

    ; The range DirectDraw will find is the one a reservation of that size
    ; gets now. It is given back and only its start taken.
V9xMini_Api_Headroom_Find:
    mov     esi, V9X_HEADROOM_FIND_MAX
V9xMini_Api_Headroom_FindNext:
    lea     eax, [esi+V9X_HEADROOM_PAGES]
    VMMcall _PageReserve,<PR_SHARED,eax,0>
    cmp     eax, 0ffffffffh
    jne     short V9xMini_Api_Headroom_Found
    shr     esi, 1
    cmp     esi, V9X_HEADROOM_FIND_MIN
    jae     short V9xMini_Api_Headroom_FindNext
    jmp     short V9xMini_Api_Headroom_None
V9xMini_Api_Headroom_Found:
    mov     ebx, eax
    VMMcall _PageFree,<ebx,0>
    mov     esi, ebx
    shr     esi, 12
    VMMcall _PageReserve,<esi,V9X_HEADROOM_PAGES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_Headroom_None
    mov     ebx, eax
    shr     eax, 12
    VMMcall _PageCommit,<eax,V9X_HEADROOM_PAGES,PD_FIXEDZERO,0,PC_FIXED+PC_USER+PC_WRITEABLE>
    test    eax, eax
    jnz     short V9xMini_Api_Headroom_Keep
    VMMcall _PageFree,<ebx,0>
V9xMini_Api_Headroom_None:
    pop     esi
    pop     ebx
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_AX], 0
    ret
V9xMini_Api_Headroom_Keep:
    mov     V9xHeadroomLinear, ebx
V9xMini_Api_Headroom_Give:
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_AX], 1
    pop     esi
    pop     ebx
    ret

; The Gen3 texture pool. See V9XMINI_FN_I9XX_POOL_* in V9XMAPI.INC; the
; work is in V9xMini_I9xx_Pool_* below the API.
V9xMini_Api_I9xxPoolInfo:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    call    V9xMini_I9xx_Pool_Info
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_EDX], edx
    mov     [ebp.Client_ESI], esi
    mov     [ebp.Client_AX], 1
    ret
ELSE
    mov     [ebp.Client_AX], 0
    ret
ENDIF

V9xMini_Api_I9xxPoolAlloc:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     ebx, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    mov     V9xI9xxPoolGot, 0
    call    V9xMini_I9xx_Pool_Alloc
    mov     [ebp.Client_EDX], edx
    mov     [ebp.Client_AX], ax
    ; On a refused allocation: the pages taken before it, and the piece
    ; size last asked for.
    mov     eax, V9xI9xxPoolGot
    mov     [ebp.Client_ESI], eax
    mov     eax, V9xI9xxPoolChunkPages
    mov     [ebp.Client_EBX], eax
    ; And the pages taken locked rather than fixed.
    mov     eax, V9xI9xxPoolLocked
    mov     [ebp.Client_ECX], eax
    ret
ELSE
    mov     [ebp.Client_AX], 0
    ret
ENDIF

V9xMini_Api_I9xxPoolChunk:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xI9xxPoolState, 0
    je      short V9xMini_Api_I9xxPoolChunk_Missing
    movzx   eax, [ebp.Client_CX]
    shl     eax, 2
    add     eax, 4
    cmp     eax, V9xI9xxPoolCount
    ja      short V9xMini_Api_I9xxPoolChunk_Missing
    movzx   eax, [ebp.Client_CX]
    shl     eax, 4
    add     eax, OFFSET32 V9xI9xxPoolPages
    mov     ebx, [eax]
    mov     [ebp.Client_EBX], ebx
    mov     ebx, [eax+4]
    mov     [ebp.Client_ECX], ebx
    mov     ebx, [eax+8]
    mov     [ebp.Client_EDX], ebx
    mov     ebx, [eax+12]
    mov     [ebp.Client_ESI], ebx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxPoolChunk_Missing:
ENDIF
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxPoolMap:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     ebx, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    mov     edx, [ebp.Client_EDX]
    call    V9xMini_I9xx_Pool_Map
    mov     [ebp.Client_EDX], edx
    mov     [ebp.Client_ESI], esi
    mov     [ebp.Client_AX], ax
    ret
ELSE
    mov     [ebp.Client_AX], 0
    ret
ENDIF

; No input. See V9XMINI_FN_R128_AGP_RING in V9XMAPI.INC.
;
; Refuses below the Windows 98 VMM (4.10): _GARTReserve, _GARTCommit and
; _GARTFree are Windows 98 VMM services that Windows 95's VMM does not have,
; and a VMMcall to a missing service faults when it is made, not when the
; image loads. A refusal is a path the caller already has: the Rage 128 runs
; without its AGP ring.
V9X_VMM_VERSION_WIN98 EQU 040Ah
V9xMini_Api_R128AgpRing:
IFDEF V9X_R128_MMIO
    cmp     V9xR128RingLinear, 0
    jne     short V9xMini_Api_R128AgpRing_Have
    VMMcall Get_VMM_Version
    cmp     ax, V9X_VMM_VERSION_WIN98
    jb      short V9xMini_Api_R128AgpRing_Refused
    mov     ebx, OFFSET32 V9xR128RingBus
    VMMcall _GARTReserve,<0,V9X_R128_RING_PAGES,0,ebx,PG_WRITECOMBINED>
    test    eax, eax
    jz      short V9xMini_Api_R128AgpRing_Refused
    mov     ecx, eax
    mov     ebx, OFFSET32 V9xR128RingBus
    push    ecx
    VMMcall _GARTCommit,<ecx,0,V9X_R128_RING_PAGES,ebx,0>
    pop     ecx
    test    eax, eax
    jnz     short V9xMini_Api_R128AgpRing_Committed
    VMMcall _GARTFree,<ecx>
    mov     V9xR128RingBus, 0
    jmp     short V9xMini_Api_R128AgpRing_Refused
V9xMini_Api_R128AgpRing_Committed:
    mov     V9xR128RingLinear, ecx
V9xMini_Api_R128AgpRing_Have:
    mov     eax, V9xR128RingLinear
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xR128RingBus
    mov     [ebp.Client_ECX], eax
    mov     [ebp.Client_EDX], V9X_R128_RING_BYTES
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_R128AgpRing_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], 0
    mov     [ebp.Client_EDX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR2 physical, ECX = BAR0 physical. See V9XMINI_FN_EG_MAP in
; V9XMAPI.INC.
V9xMini_Api_EgMap:
IFDEF V9X_R128_MMIO
    ; On a refusal EDX says which check refused (V9X_EG_REFUSED_* below)
    ; and ECX holds the value it refused, for the display driver's
    ; diagnostics: no refusal here leaves any other trace.
    mov     eax, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    mov     edx, 1
    cmp     eax, 01000000h
    jb      V9xMini_Api_EgMap_Refused_Bar2
    cmp     eax, 0fffe0000h
    ja      V9xMini_Api_EgMap_Refused_Bar2
    test    eax, V9X_EG_MMIO_BYTES - 1
    jnz     V9xMini_Api_EgMap_Refused_Bar2
    mov     edx, 2
    test    ecx, ecx
    jz      V9xMini_Api_EgMap_Refused
    test    ecx, V9X_EG_BAR0_ALIGN
    jnz     V9xMini_Api_EgMap_Refused

    cmp     V9xEgMmioLinear, 0
    je      short V9xMini_Api_EgMap_Map
    mov     edx, 3
    cmp     eax, V9xEgMmioBase
    jne     V9xMini_Api_EgMap_Refused_Bar2
    cmp     ecx, V9xEgBar0
    jne     V9xMini_Api_EgMap_Refused
    jmp     V9xMini_Api_EgMap_Done

V9xMini_Api_EgMap_Map:
    mov     V9xEgMmioBase, eax
    mov     V9xEgBar0, ecx
    VMMcall _MapPhysToLinear,<eax,V9X_EG_MMIO_BYTES,0>
    mov     edx, 4
    mov     ecx, eax
    cmp     eax, 0ffffffffh
    je      V9xMini_Api_EgMap_Failed

    ; A decoding-disabled window reads all ones; anything outside the
    ; Evergreen range here means the window is not this card's registers,
    ; and the ring window behind BAR0 is not mapped on its word.
    mov     ecx, [eax+V9X_EG_CONFIG_MEMSIZE]
    mov     edx, 5
    cmp     ecx, V9X_EG_MEMSIZE_MIN_MIB
    jb      V9xMini_Api_EgMap_Failed
    cmp     ecx, V9X_EG_MEMSIZE_MAX_MIB
    jbe     short V9xMini_Api_EgMap_Size_Ok
    ; Not a MiB count: an R6xx byte count, or refused.
    cmp     ecx, V9X_R6_MEMSIZE_MIN
    jb      V9xMini_Api_EgMap_Failed
    cmp     ecx, V9X_R6_MEMSIZE_MAX
    ja      V9xMini_Api_EgMap_Failed
V9xMini_Api_EgMap_Size_Ok:
    push    eax
    mov     edx, V9xEgBar0
    add     edx, V9X_EG_RING_OFFSET
    VMMcall _MapPhysToLinear,<edx,V9X_EG_RING_BYTES,0>
    pop     edx
    mov     ecx, eax
    cmp     eax, 0ffffffffh
    jne     short V9xMini_Api_EgMap_Ring_Ok
    mov     edx, 6
    jmp     V9xMini_Api_EgMap_Failed
V9xMini_Api_EgMap_Ring_Ok:
    mov     V9xEgRingLinear, eax
    mov     V9xEgMmioLinear, edx

V9xMini_Api_EgMap_Done:
    mov     eax, V9xEgMmioLinear
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xEgRingLinear
    mov     [ebp.Client_ECX], eax
    mov     [ebp.Client_EDX], V9X_EG_RING_BYTES
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_EgMap_Failed:
    mov     V9xEgMmioBase, 0
    mov     V9xEgBar0, 0
    jmp     short V9xMini_Api_EgMap_Refused
V9xMini_Api_EgMap_Refused_Bar2:
    mov     ecx, eax
V9xMini_Api_EgMap_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_EDX], edx
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR5 physical, ECX = BAR0 physical. See V9XMINI_FN_VI_MAP in
; V9XMAPI.INC. V9xMini_Api_EgMap's checks and order, over BAR5's size.
V9xMini_Api_ViMap:
IFDEF V9X_R128_MMIO
    mov     eax, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    mov     edx, 1
    cmp     eax, 01000000h
    jb      V9xMini_Api_ViMap_Refused_Bar5
    cmp     eax, 0fffc0000h
    ja      V9xMini_Api_ViMap_Refused_Bar5
    test    eax, V9X_VI_MMIO_BYTES - 1
    jnz     V9xMini_Api_ViMap_Refused_Bar5
    mov     edx, 2
    test    ecx, ecx
    jz      V9xMini_Api_ViMap_Refused
    test    ecx, V9X_EG_BAR0_ALIGN
    jnz     V9xMini_Api_ViMap_Refused

    cmp     V9xViMmioLinear, 0
    je      short V9xMini_Api_ViMap_Map
    mov     edx, 3
    cmp     eax, V9xViMmioBase
    jne     V9xMini_Api_ViMap_Refused_Bar5
    cmp     ecx, V9xViBar0
    jne     V9xMini_Api_ViMap_Refused
    jmp     V9xMini_Api_ViMap_Done

V9xMini_Api_ViMap_Map:
    mov     V9xViMmioBase, eax
    mov     V9xViBar0, ecx
    VMMcall _MapPhysToLinear,<eax,V9X_VI_MMIO_BYTES,0>
    mov     edx, 4
    mov     ecx, eax
    cmp     eax, 0ffffffffh
    je      V9xMini_Api_ViMap_Failed

    ; As on Evergreen: a window that decodes nothing reads all ones, and
    ; the carve-out window behind BAR0 is not mapped on its word.
    mov     ecx, [eax+V9X_EG_CONFIG_MEMSIZE]
    mov     edx, 5
    cmp     ecx, V9X_EG_MEMSIZE_MIN_MIB
    jb      V9xMini_Api_ViMap_Failed
    cmp     ecx, V9X_VI_MEMSIZE_MAX_MIB
    ja      V9xMini_Api_ViMap_Failed
    push    eax
    mov     edx, V9xViBar0
    add     edx, V9X_VI_RING_OFFSET
    VMMcall _MapPhysToLinear,<edx,V9X_VI_RING_BYTES,0>
    pop     edx
    mov     ecx, eax
    cmp     eax, 0ffffffffh
    jne     short V9xMini_Api_ViMap_Ring_Ok
    mov     edx, 6
    jmp     V9xMini_Api_ViMap_Failed
V9xMini_Api_ViMap_Ring_Ok:
    mov     V9xViRingLinear, eax
    mov     V9xViMmioLinear, edx

V9xMini_Api_ViMap_Done:
    mov     eax, V9xViMmioLinear
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xViRingLinear
    mov     [ebp.Client_ECX], eax
    mov     [ebp.Client_EDX], V9X_VI_RING_BYTES
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_ViMap_Failed:
    mov     V9xViMmioBase, 0
    mov     V9xViBar0, 0
    jmp     short V9xMini_Api_ViMap_Refused
V9xMini_Api_ViMap_Refused_Bar5:
    mov     ecx, eax
V9xMini_Api_ViMap_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_EDX], edx
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR5 physical, ECX = BAR0 physical. See V9XMINI_FN_SOC15_MAP in
; V9XMAPI.INC. V9xMini_Api_ViMap's checks and order, over a 512 KiB BAR5
; and with NBIO 7's CONFIG_MEMSIZE.
V9xMini_Api_Soc15Map:
IFDEF V9X_R128_MMIO
    mov     eax, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    mov     edx, 1
    cmp     eax, 01000000h
    jb      V9xMini_Api_Soc15Map_Refused_Bar5
    cmp     eax, 0fff80000h
    ja      V9xMini_Api_Soc15Map_Refused_Bar5
    test    eax, V9X_SOC15_MMIO_BYTES - 1
    jnz     V9xMini_Api_Soc15Map_Refused_Bar5
    mov     edx, 2
    test    ecx, ecx
    jz      V9xMini_Api_Soc15Map_Refused
    test    ecx, V9X_EG_BAR0_ALIGN
    jnz     V9xMini_Api_Soc15Map_Refused

    cmp     V9xSoc15MmioLinear, 0
    je      short V9xMini_Api_Soc15Map_Map
    mov     edx, 3
    cmp     eax, V9xSoc15MmioBase
    jne     V9xMini_Api_Soc15Map_Refused_Bar5
    cmp     ecx, V9xSoc15Bar0
    jne     V9xMini_Api_Soc15Map_Refused
    jmp     V9xMini_Api_Soc15Map_Done

V9xMini_Api_Soc15Map_Map:
    mov     V9xSoc15MmioBase, eax
    mov     V9xSoc15Bar0, ecx
    VMMcall _MapPhysToLinear,<eax,V9X_SOC15_MMIO_BYTES,0>
    mov     edx, 4
    mov     ecx, eax
    cmp     eax, 0ffffffffh
    je      V9xMini_Api_Soc15Map_Failed

    ; A window that decodes nothing reads all ones; the carve-out window
    ; behind BAR0 is not mapped on its word.
    mov     ecx, [eax+V9X_SOC15_CONFIG_MEMSIZE]
    mov     edx, 5
    cmp     ecx, V9X_EG_MEMSIZE_MIN_MIB
    jb      V9xMini_Api_Soc15Map_Failed
    cmp     ecx, V9X_VI_MEMSIZE_MAX_MIB
    ja      V9xMini_Api_Soc15Map_Failed
    push    eax
    mov     edx, V9xSoc15Bar0
    add     edx, V9X_VI_RING_OFFSET
    VMMcall _MapPhysToLinear,<edx,V9X_VI_RING_BYTES,0>
    pop     edx
    mov     ecx, eax
    cmp     eax, 0ffffffffh
    jne     short V9xMini_Api_Soc15Map_Ring_Ok
    mov     edx, 6
    jmp     V9xMini_Api_Soc15Map_Failed
V9xMini_Api_Soc15Map_Ring_Ok:
    mov     V9xSoc15RingLinear, eax
    mov     V9xSoc15MmioLinear, edx

V9xMini_Api_Soc15Map_Done:
    mov     eax, V9xSoc15MmioLinear
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xSoc15RingLinear
    mov     [ebp.Client_ECX], eax
    mov     [ebp.Client_EDX], V9X_VI_RING_BYTES
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_Soc15Map_Failed:
    mov     V9xSoc15MmioBase, 0
    mov     V9xSoc15Bar0, 0
    jmp     short V9xMini_Api_Soc15Map_Refused
V9xMini_Api_Soc15Map_Refused_Bar5:
    mov     ecx, eax
V9xMini_Api_Soc15Map_Refused:
    mov     [ebp.Client_EBX], 0
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_EDX], edx
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR0 physical. See V9XMINI_FN_TDFX_BAR0_MAP in V9XMAPI.INC.
V9xMini_Api_TdfxBar0Map:
IFDEF V9X_TDFX_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      short V9xMini_Api_TdfxBar0Map_Refused
    cmp     eax, 0fe000000h
    ja      short V9xMini_Api_TdfxBar0Map_Refused
    test    eax, V9X_TDFX_BAR0_ALIGN
    jnz     short V9xMini_Api_TdfxBar0Map_Refused

    cmp     V9xTdfxBar0Linear, 0
    je      short V9xMini_Api_TdfxBar0Map_Map
    cmp     eax, V9xTdfxBar0Base
    jne     short V9xMini_Api_TdfxBar0Map_Refused
    jmp     short V9xMini_Api_TdfxBar0Map_Check

V9xMini_Api_TdfxBar0Map_Map:
    mov     V9xTdfxBar0Base, eax
    VMMcall _MapPhysToLinear,<eax,V9X_TDFX_BAR0_MAP_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_TdfxBar0Map_Failed
    mov     V9xTdfxBar0Linear, eax

    ; A BAR whose decode is off reads all ones; withhold it.
V9xMini_Api_TdfxBar0Map_Check:
    mov     edx, V9xTdfxBar0Linear
    mov     eax, [edx+V9X_TDFX_INIT_STATUS]
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_TdfxBar0Map_Refused
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_TdfxBar0Map_Failed:
    mov     V9xTdfxBar0Base, 0
V9xMini_Api_TdfxBar0Map_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; EBX = BAR1 physical. See V9XMINI_FN_TDFX_BAR1_MAP in V9XMAPI.INC.
V9xMini_Api_TdfxBar1Map:
IFDEF V9X_TDFX_MMIO
    mov     eax, [ebp.Client_EBX]
    cmp     eax, 01000000h
    jb      short V9xMini_Api_TdfxBar1Map_Refused
    cmp     eax, 0f8000000h
    ja      short V9xMini_Api_TdfxBar1Map_Refused
    test    eax, V9X_TDFX_BAR1_ALIGN
    jnz     short V9xMini_Api_TdfxBar1Map_Refused

    cmp     V9xTdfxBar1Linear, 0
    je      short V9xMini_Api_TdfxBar1Map_Map
    cmp     eax, V9xTdfxBar1Base
    jne     short V9xMini_Api_TdfxBar1Map_Refused
    jmp     short V9xMini_Api_TdfxBar1Map_Done

V9xMini_Api_TdfxBar1Map_Map:
    mov     V9xTdfxBar1Base, eax
    VMMcall _MapPhysToLinear,<eax,V9X_TDFX_BAR1_MAP_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Api_TdfxBar1Map_Failed
    mov     V9xTdfxBar1Linear, eax

V9xMini_Api_TdfxBar1Map_Done:
    mov     edx, V9xTdfxBar1Linear
    mov     [ebp.Client_EBX], edx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_TdfxBar1Map_Failed:
    mov     V9xTdfxBar1Base, 0
V9xMini_Api_TdfxBar1Map_Refused:
    mov     [ebp.Client_EBX], 0
ENDIF
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxRingMemory:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xI9xxRingStaged, 10
    jne     short V9xMini_Api_I9xxRingMemory_Missing
    mov     eax, V9xI9xxRingLinear
    test    eax, eax
    jz      short V9xMini_Api_I9xxRingMemory_Missing
    mov     ecx, [ebp.Client_ECX]
    cmp     ecx, 000ffffch
    ja      short V9xMini_Api_I9xxRingMemory_Missing
    test    ecx, 3
    jnz     short V9xMini_Api_I9xxRingMemory_Missing
    mov     ebx, [eax+ecx]
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxRingMemory_Missing:
ENDIF
    mov     [ebp.Client_AX], 0
    ret
; Phase 6. Sets the scene, then runs the same executor - one implementation,
; two entry points, rather than a second copy of the ring logic.
V9xMini_Api_I9xxSceneExecute:
IFDEF V9X_I9XX_FIRST_WRITE_EXECUTOR
IFDEF V9X_I9XX_PHASE5_SUBMIT
    mov     ebx, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    mov     eax, [ebp.Client_EDX]
    mov     V9xI9xxExecScene, eax
    call    V9xMini_I9xx_Ring_Execute
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_EDX], edx
    mov     [ebp.Client_ESI], esi
    mov     [ebp.Client_EDI], edi
    mov     [ebp.Client_AX], ax
    ret
ENDIF
ENDIF
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxRingExecute:
IFDEF V9X_I9XX_FIRST_WRITE_EXECUTOR
    mov     ebx, [ebp.Client_EBX]
    mov     ecx, [ebp.Client_ECX]
    ; Phase 4 and 5 own no scene. Cleared rather than left, so a Phase 6
    ; selection cannot survive into a phase that does not check it.
    mov     V9xI9xxExecScene, 0ffffffffh
    call    V9xMini_I9xx_Ring_Execute
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_ECX], ecx
    mov     [ebp.Client_EDX], edx
    mov     [ebp.Client_ESI], esi
    mov     [ebp.Client_EDI], edi
    mov     [ebp.Client_AX], ax
    ret
ENDIF
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxRingDiag:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xI9xxValid, 1
    jne     short V9xMini_Api_I9xxRingDiag_Missing
    movzx   ecx, [ebp.Client_CX]
    cmp     ecx, 9
    jae     short V9xMini_Api_I9xxRingDiag_Missing
    mov     edx, V9xI9xxRingDiagOffsets[ecx*4]
    mov     eax, V9xI9xxMmioLinear
    test    eax, eax
    jz      short V9xMini_Api_I9xxRingDiag_Missing
    mov     ebx, [eax+edx]
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxRingDiag_Missing:
ENDIF
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxRingHash:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    ; Guarded by the FINGERPRINT define, not the executor one. This verb
    ; never writes, so it ships in the unarmed build and the unarmed boot
    ; proves the hash path before any armed boot depends on it.
    mov     V9xI9xxHashFail, 1
    cmp     V9xI9xxValid, 1
    jne     V9xMini_Api_I9xxRingHash_Refuse

    mov     V9xI9xxHashFail, 2
    mov     ebx, [ebp.Client_EBX]
    test    ebx, 3
    jnz     V9xMini_Api_I9xxRingHash_Refuse

    mov     V9xI9xxHashFail, 3
    mov     ecx, [ebp.Client_ECX]
    test    ecx, ecx
    jz      V9xMini_Api_I9xxRingHash_Refuse

    ; A per-call bound, so one call cannot spin over an arbitrary range.
    ; The whole reserve is the most anything may ask for.
    mov     V9xI9xxHashFail, 4
    cmp     ecx, V9X_I9XX_RESERVE_DWORDS
    ja      V9xMini_Api_I9xxRingHash_Refuse

    ; Length in bytes, then offset + length, both checked ON CARRY rather
    ; than by a signed compare: a signed test would accept a count whose
    ; byte length wrapped past 2 GiB and read wherever that landed.
    mov     V9xI9xxHashFail, 5
    mov     edx, ecx
    shl     edx, 2
    jc      V9xMini_Api_I9xxRingHash_Refuse
    add     edx, ebx
    jc      V9xMini_Api_I9xxRingHash_Refuse

    mov     V9xI9xxHashFail, 6
    cmp     edx, V9X_I9XX_RESERVE_BYTES_TOTAL
    ja      V9xMini_Api_I9xxRingHash_Refuse

    ; Map the reserve read-only, once. The address is composed from the
    ; GENERATED reserve offset, so it cannot drift from what the driver
    ; and the arm table agree on.
    mov     V9xI9xxHashFail, 7
    mov     eax, V9xI9xxHashLinear
    test    eax, eax
    jnz     short V9xMini_Api_I9xxRingHash_Mapped
    mov     eax, V9X_I9XX_RESERVE_PHYS
    VMMcall _MapPhysToLinear,<eax,V9X_I9XX_RESERVE_BYTES_TOTAL,0>
    cmp     eax, 0ffffffffh
    je      V9xMini_Api_I9xxRingHash_Refuse
    mov     V9xI9xxHashLinear, eax
V9xMini_Api_I9xxRingHash_Mapped:

    ; Two complete passes over the same bytes, returned separately. An
    ; unstable read must be visible to the caller as two different numbers,
    ; not hidden behind one boolean - the same rule the GTT capture follows.
    push    eax
    push    ebx
    push    ecx
    call    V9xMini_I9xx_Hash_Range
    mov     V9xI9xxHashPassA, edx
    pop     ecx
    pop     ebx
    pop     eax
    push    eax
    push    ebx
    push    ecx
    call    V9xMini_I9xx_Hash_Range
    mov     V9xI9xxHashPassB, edx
    pop     ecx
    pop     ebx
    pop     eax

    mov     edx, V9xI9xxHashPassA
    mov     [ebp.Client_EBX], edx
    mov     edx, V9xI9xxHashPassB
    mov     [ebp.Client_ECX], edx
    mov     [ebp.Client_EDX], 0
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxRingHash_Refuse:
    mov     edx, V9xI9xxHashFail
    mov     [ebp.Client_EDX], edx
ENDIF
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxGttCapture:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     eax, [ebp.Client_EBX]
    call    V9xMini_I9xx_Gtt_Capture
    mov     [ebp.Client_AX], ax
ELSE
    mov     [ebp.Client_AX], 0
ENDIF
    ret

V9xMini_Api_I9xxGttInfo:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xI9xxGttValid, 0
    je      short V9xMini_Api_I9xxGttInfo_Missing
    mov     [ebp.Client_EBX], V9X_I9XX_GTT_ENTRY_COUNT
    mov     eax, V9xI9xxGttHashA
    mov     [ebp.Client_ECX], eax
    mov     eax, V9xI9xxGttHashB
    mov     [ebp.Client_EDX], eax
    mov     eax, V9xI9xxGttBase
    mov     [ebp.Client_ESI], eax
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxGttInfo_Missing:
ENDIF
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxGttChunk:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xI9xxGttValid, 0
    je      short V9xMini_Api_I9xxGttChunk_Missing
    movzx   eax, [ebp.Client_CX]
    cmp     eax, V9X_I9XX_GTT_CHUNKS
    jae     short V9xMini_Api_I9xxGttChunk_Missing
    shl     eax, 4
    add     eax, V9xI9xxGttLinear
    mov     ebx, [eax]
    mov     [ebp.Client_EBX], ebx
    mov     ecx, [eax+4]
    mov     [ebp.Client_ECX], ecx
    mov     edx, [eax+8]
    mov     [ebp.Client_EDX], edx
    mov     esi, [eax+12]
    mov     [ebp.Client_ESI], esi
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxGttChunk_Missing:
ENDIF
    mov     [ebp.Client_AX], 0
    ret

V9xMini_Api_I9xxEventCapture:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    movzx   eax, [ebp.Client_CX]
    movzx   ebx, [ebp.Client_DX]
    call    V9xMini_I9xx_Event_Capture
    mov     [ebp.Client_AX], ax
ELSE
    mov     [ebp.Client_AX], 0
ENDIF
    ret

V9xMini_Api_I9xxEventInfo:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    movzx   eax, V9xI9xxEventCount
    mov     [ebp.Client_EBX], eax
    movzx   eax, V9xI9xxEventDropped
    mov     [ebp.Client_ECX], eax
    mov     [ebp.Client_EDX], V9X_I9XX_EVENT_DWORDS
    mov     [ebp.Client_ESI], V9X_I9XX_EVENT_MAX
    mov     [ebp.Client_AX], 1
ELSE
    mov     [ebp.Client_AX], 0
ENDIF
    ret

V9xMini_Api_I9xxEventDword:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    movzx   eax, [ebp.Client_CX]
    cmp     ax, V9xI9xxEventCount
    jae     short V9xMini_Api_I9xxEventDword_Missing
    imul    eax, eax, V9X_I9XX_EVENT_BYTES
    movzx   ebx, [ebp.Client_DX]
    cmp     ebx, V9X_I9XX_EVENT_DWORDS
    jae     short V9xMini_Api_I9xxEventDword_Missing
    mov     ebx, V9xI9xxEventRecords[eax+ebx*4]
    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_AX], 1
    ret
V9xMini_Api_I9xxEventDword_Missing:
ENDIF
    mov     [ebp.Client_AX], 0
    ret

; What the CPU admits to and what the two global memory-type registers hold.
; Reported, never interpreted; see V9XMAPI.INC.
V9xMini_Api_MtrrInfo:
    push    ecx
    push    edx
    push    esi
    mov     [ebp.Client_AX], 1
    mov     eax, V9xMtrrCap
    mov     [ebp.Client_EBX], eax
    mov     ecx, V9xMtrrDefType
    mov     [ebp.Client_ECX], ecx
    movzx   edx, V9xMtrrFlags
    mov     [ebp.Client_EDX], edx
    movzx   esi, V9xMtrrCount
    mov     [ebp.Client_ESI], esi
    pop     esi
    pop     edx
    pop     ecx
    ret

; In:  client CX = pair index. Out: AX=0 at or beyond the reported count.
V9xMini_Api_MtrrRange:
    push    ecx
    push    edx
    movzx   ecx, [ebp.Client_CX]
    cmp     cx, V9xMtrrCount
    jae     short V9xMini_Api_MtrrRange_Missing
    mov     [ebp.Client_AX], 1
    mov     eax, V9xMtrrBase[ecx*4]
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xMtrrMask[ecx*4]
    mov     [ebp.Client_ECX], eax
    xor     edx, edx
    mov     ax, V9xMtrrHigh
    bt      ax, cx
    jnc     short V9xMini_Api_MtrrRange_Low
    mov     edx, 1
V9xMini_Api_MtrrRange_Low:
    mov     [ebp.Client_EDX], edx
    pop     edx
    pop     ecx
    ret
V9xMini_Api_MtrrRange_Missing:
    mov     [ebp.Client_AX], 0
    pop     edx
    pop     ecx
    ret

; Stage B's one write. In: client CX = pair, EBX = PHYSBASE low half, EDX =
; PHYSMASK low half. See V9XMINI_FN_MTRR_WRITE in V9XMAPI.INC.
V9xMini_Api_MtrrWrite:
    pushad
    movzx   eax, [ebp.Client_CX]
    mov     V9xMtrrReqIndex, eax
    mov     eax, [ebp.Client_EBX]
    mov     V9xMtrrReqBase, eax
    mov     eax, [ebp.Client_EDX]
    mov     V9xMtrrReqMask, eax
    call    V9xMini_Mtrr_Write
    mov     eax, V9xMtrrBackBase
    mov     [ebp.Client_EBX], eax
    mov     eax, V9xMtrrBackMask
    mov     [ebp.Client_ECX], eax
    mov     eax, V9xMtrrWhy
    mov     [ebp.Client_EDX], eax
    xor     ecx, ecx
    test    eax, eax
    jnz     short V9xMini_Api_MtrrWrite_Refused
    inc     ecx
V9xMini_Api_MtrrWrite_Refused:
    mov     [ebp.Client_AX], cx
    popad
    ret

; What the init-time collection actually managed, so a failure can be diagnosed
; from the guest instead of guessed at from the host.
;
; See V9XMAPI.INC for the packed counts and flags.
V9xMini_Api_Status:
    push    ecx
    push    edx
    push    esi
    mov     [ebp.Client_AX], 1
    movzx   eax, V9xVbeBufSeg
    mov     [ebp.Client_EBX], eax
    movzx   ecx, V9xVbeQueried
    shl     ecx, 16
    mov     cx, V9xVbeListed
    mov     [ebp.Client_ECX], ecx
    movzx   edx, V9xVbeProbed
    shl     edx, 16
    mov     dx, V9xVbeCached
    mov     [ebp.Client_EDX], edx
    movzx   esi, V9xVbeStatus
    mov     [ebp.Client_ESI], esi
    pop     esi
    pop     edx
    pop     ecx
    ret

; VBE_PAL_STAGE: four 4F09h entries into the V86 scratch. See V9XMAPI.INC.
;
; The scratch is the init-time 4F00h/4F01h buffer. Those calls are long
; finished by the time the display driver loads a palette, and nothing else
; reads it afterwards, so it is free to reuse.
V9xMini_Api_VbePalStage:
    push    ecx
    movzx   eax, [ebp.Client_CX]
    cmp     eax, V9X_VBE_PAL_SLOTS - 4
    ja      short V9xMini_Api_VbePalStage_Refuse
    movzx   ecx, V9xVbeBufSeg
    test    ecx, ecx
    jz      short V9xMini_Api_VbePalStage_Refuse
    shl     ecx, 4                      ; first megabyte: linear = seg << 4
    lea     ecx, [ecx + eax * 4]
    mov     eax, [ebp.Client_EBX]
    mov     [ecx], eax
    mov     eax, [ebp.Client_EDX]
    mov     [ecx + 4], eax
    mov     eax, [ebp.Client_ESI]
    mov     [ecx + 8], eax
    mov     eax, [ebp.Client_EDI]
    mov     [ecx + 12], eax
    mov     [ebp.Client_AX], 1
    pop     ecx
    ret
V9xMini_Api_VbePalStage_Refuse:
    mov     [ebp.Client_AX], 0
    pop     ecx
    ret

; VBE_PAL_LOAD: 4F09h BL=00h over the staged entries. See V9XMAPI.INC.
;
; Nested V86 execution, as V9xMini_Vbe_Call does at init, but without its
; serial lines: a palette load is a runtime call that palette animation
; repeats many times a second. The client registers are the display
; driver's own, borrowed for the interrupt and restored before the reply is
; written into them.
V9xMini_Api_VbePalLoad:
    push    ebx
    push    ecx
    push    edx
    movzx   ecx, [ebp.Client_CX]
    movzx   edx, [ebp.Client_DX]
    test    ecx, ecx
    jz      V9xMini_Api_VbePalLoad_Refuse
    cmp     ecx, V9X_VBE_PAL_SLOTS
    ja      V9xMini_Api_VbePalLoad_Refuse
    cmp     V9xVbeBufSeg, 0
    je      V9xMini_Api_VbePalLoad_Refuse

    Push_Client_State
    VMMcall Begin_Nest_V86_Exec
    mov     [ebp.Client_AX], 4F09h
    mov     [ebp.Client_BX], 0          ; BL=00h: set, not during retrace
    mov     [ebp.Client_CX], cx
    mov     [ebp.Client_DX], dx
    mov     ax, V9xVbeBufSeg
    mov     [ebp.Client_ES], ax
    mov     [ebp.Client_DI], 0
    mov     eax, 10h
    VMMcall Exec_Int
    movzx   ebx, [ebp.Client_AX]        ; the reply, before the restore
    VMMcall End_Nest_Exec
    Pop_Client_State

    mov     [ebp.Client_EBX], ebx
    mov     [ebp.Client_AX], 1
    cmp     ebx, 004Fh
    je      short V9xMini_Api_VbePalLoad_Done
    mov     [ebp.Client_AX], 2
    jmp     short V9xMini_Api_VbePalLoad_Done
V9xMini_Api_VbePalLoad_Refuse:
    mov     [ebp.Client_AX], 0
V9xMini_Api_VbePalLoad_Done:
    pop     edx
    pop     ecx
    pop     ebx
    ret

; Out: AX=1, EBX=magic, ECX=contract version.
V9xMini_Api_Handshake:
    mov     [ebp.Client_AX], 1
    mov     [ebp.Client_EBX], V9XMINI_API_MAGIC
    mov     [ebp.Client_ECX], V9XMINI_API_VERSION
    ret

; Out: AX=1 when 4F00h answered, EBX=VBE version, ECX=TotalMemory in 64 KiB
;      blocks. AX=0 when the query failed or never ran.
V9xMini_Api_Controller:
    cmp     V9xVbeCtrlValid, 0
    je      short V9xMini_Api_Controller_Missing
    mov     [ebp.Client_AX], 1
    movzx   eax, V9xVbeCtrlVer
    mov     [ebp.Client_EBX], eax
    movzx   eax, V9xVbeCtrl64K
    mov     [ebp.Client_ECX], eax
    mov     eax, V9xVbeCtrlCaps
    mov     [ebp.Client_EDX], eax
    movzx   eax, V9xVbeCtrlOemRev
    mov     [ebp.Client_ESI], eax
    ret
V9xMini_Api_Controller_Missing:
    mov     [ebp.Client_AX], 0
    ret

; In:  client CX = VBE mode number.
; Out: AX=1 when that mode is in the cache and 4F01h answered for it, and then
;      EBX = PhysBasePtr
;      ECX = BytesPerScanLine in the low word, ModeAttributes in the high word
;      EDX = Width in the low word, Height in the high word
;      ESI = BitsPerPixel in the low word, MemoryModel in the high word
;      AX=0 otherwise, with the other registers left alone.
;
; The 16-bit side rebuilds its own summary from these and applies the same
; credibility and stride checks it has always applied, in host-tested C. This
; hands over facts and keeps the judgement where it can be tested.
V9xMini_Api_ModeInfo:
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi

    movzx   ecx, [ebp.Client_CX]
    movzx   edx, V9xVbeCached
    mov     edi, OFFSET32 V9xVbeCache
V9xMini_Api_Mode_Cache_Next:
    test    edx, edx
    jz      short V9xMini_Api_Mode_Probe_Start
    cmp     word ptr [edi+V9X_VBE_REC_MODE_NUMBER], cx
    je      short V9xMini_Api_Mode_Found
    add     edi, V9X_VBE_REC_BYTES
    dec     edx
    jmp     short V9xMini_Api_Mode_Cache_Next

V9xMini_Api_Mode_Probe_Start:
    movzx   edx, V9xVbeProbed
    mov     edi, OFFSET32 V9xVbeProbeCache
V9xMini_Api_Mode_Probe_Next:
    test    edx, edx
    jz      short V9xMini_Api_Mode_Missing
    cmp     word ptr [edi+V9X_VBE_REC_MODE_NUMBER], cx
    je      short V9xMini_Api_Mode_Found
    add     edi, V9X_VBE_REC_BYTES
    dec     edx
    jmp     short V9xMini_Api_Mode_Probe_Next

V9xMini_Api_Mode_Missing:
    mov     [ebp.Client_AX], 0
    jmp     short V9xMini_Api_Mode_Done

V9xMini_Api_Mode_Found:
    mov     [ebp.Client_AX], 1
    mov     ebx, dword ptr [edi+V9X_VBE_REC_PHYS_BASE]
    mov     [ebp.Client_EBX], ebx
    movzx   ecx, word ptr [edi+V9X_VBE_REC_ATTRIBUTES]
    shl     ecx, 16
    mov     cx, word ptr [edi+V9X_VBE_REC_BYTES_PER_LINE]
    mov     [ebp.Client_ECX], ecx
    movzx   edx, word ptr [edi+V9X_VBE_REC_HEIGHT]
    shl     edx, 16
    mov     dx, word ptr [edi+V9X_VBE_REC_WIDTH]
    mov     [ebp.Client_EDX], edx
    movzx   esi, word ptr [edi+V9X_VBE_REC_MEMORY_MODEL]
    shl     esi, 16
    mov     si, word ptr [edi+V9X_VBE_REC_STORAGE_DEPTH]
    mov     [ebp.Client_ESI], esi

V9xMini_Api_Mode_Done:
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    ret

; Indexed list-derived record facts. Rescue probes are intentionally absent.
V9xMini_Api_ModeAt:
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi
    movzx   edi, [ebp.Client_CX]
    movzx   eax, V9xVbeCached
    cmp     edi, eax
    jae     short V9xMini_Api_ModeAt_Missing
    shl     edi, V9X_VBE_REC_SHIFT
    add     edi, OFFSET32 V9xVbeCache
    mov     [ebp.Client_AX], 1
    mov     ebx, dword ptr [edi+V9X_VBE_REC_PHYS_BASE]
    mov     [ebp.Client_EBX], ebx
    movzx   ecx, word ptr [edi+V9X_VBE_REC_LIN_BYTES]
    shl     ecx, 16
    mov     cx, word ptr [edi+V9X_VBE_REC_BYTES_PER_LINE]
    mov     [ebp.Client_ECX], ecx
    movzx   edx, word ptr [edi+V9X_VBE_REC_HEIGHT]
    shl     edx, 16
    mov     dx, word ptr [edi+V9X_VBE_REC_WIDTH]
    mov     [ebp.Client_EDX], edx
    movzx   esi, word ptr [edi+V9X_VBE_REC_SIGNIF_DEPTH]
    shl     esi, 16
    mov     si, word ptr [edi+V9X_VBE_REC_STORAGE_DEPTH]
    mov     [ebp.Client_ESI], esi
    movzx   eax, word ptr [edi+V9X_VBE_REC_ATTRIBUTES]
    shl     eax, 16
    mov     ax, word ptr [edi+V9X_VBE_REC_MODE_NUMBER]
    mov     [ebp.Client_EDI], eax
    jmp     short V9xMini_Api_ModeAt_Done
V9xMini_Api_ModeAt_Missing:
    mov     [ebp.Client_AX], 0
V9xMini_Api_ModeAt_Done:
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    ret

V9xMini_Api_ModeMasks:
    push    ebx
    push    ecx
    push    edx
    push    edi
    movzx   edi, [ebp.Client_CX]
    movzx   eax, V9xVbeCached
    cmp     edi, eax
    jae     short V9xMini_Api_ModeMasks_Missing
    shl     edi, V9X_VBE_REC_SHIFT
    add     edi, OFFSET32 V9xVbeCache
    mov     [ebp.Client_AX], 1
    mov     ebx, dword ptr [edi+V9X_VBE_REC_RED]
    mov     [ebp.Client_EBX], ebx
    mov     ecx, dword ptr [edi+V9X_VBE_REC_BLUE]
    mov     [ebp.Client_ECX], ecx
    movzx   edx, word ptr [edi+V9X_VBE_REC_FLAGS]
    shl     edx, 16
    mov     dx, word ptr [edi+V9X_VBE_REC_MEMORY_MODEL]
    mov     [ebp.Client_EDX], edx
    jmp     short V9xMini_Api_ModeMasks_Done
V9xMini_Api_ModeMasks_Missing:
    mov     [ebp.Client_AX], 0
V9xMini_Api_ModeMasks_Done:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    ret

; One 16-byte slice of the cached EDID block, registers only. See
; V9XMAPI.INC for the register map. No caller pointer crosses in either
; direction, and an index past the block or a boot with no valid block both
; answer AX=0 exactly like an unknown function.
V9xMini_Api_EdidChunk:
    test    V9xVbeStatus, V9X_VBE_ST_EDID_VALID
    jz      short V9xMini_Api_NoData
    push    ecx
    movzx   ecx, [ebp.Client_CX]
    cmp     ecx, V9X_VBE_EDID_CHUNKS
    jb      short V9xMini_Api_EdidChunk_Block0
    ; Indices past block 0 are block 1's, and only once it was read.
    cmp     V9xVbeEdidExtValid, 0
    je      short V9xMini_Api_EdidChunk_Missing
    cmp     ecx, V9X_VBE_EDID_CHUNKS + V9X_VBE_EDID_EXT_CHUNKS
    jae     short V9xMini_Api_EdidChunk_Missing
    sub     ecx, V9X_VBE_EDID_CHUNKS
    shl     ecx, 4
    add     ecx, OFFSET32 V9xVbeEdidExt
    jmp     short V9xMini_Api_EdidChunk_Copy
V9xMini_Api_EdidChunk_Block0:
    shl     ecx, 4
    add     ecx, OFFSET32 V9xVbeEdid
V9xMini_Api_EdidChunk_Copy:
    mov     [ebp.Client_AX], 1
    mov     eax, [ecx]
    mov     [ebp.Client_EBX], eax
    mov     eax, [ecx+4]
    mov     [ebp.Client_ECX], eax
    mov     eax, [ecx+8]
    mov     [ebp.Client_EDX], eax
    mov     eax, [ecx+12]
    mov     [ebp.Client_ESI], eax
    pop     ecx
    ret
V9xMini_Api_EdidChunk_Missing:
    pop     ecx

V9xMini_Api_NoData:
    mov     [ebp.Client_AX], 0
    ret
EndProc MiniVDD_PM_API

IFDEF V9X_INTEL_MMIO_FINGERPRINT
; The Gen3 texture pool's mechanics. The policy - how big, where, whether
; these pages may be mapped - is the display driver's, from
; src\common\i9xx_pool.c; this allocates, reports and writes, and keeps the
; checks it cannot be talked out of: the device, the GTT bounds, entries
; that all hold one value before, present pages outside stolen memory, and
; every PTE read back after. Proved as G3PM.VXD on the netbook first
; (docs\decisions\2026-11-12-intel-gen3-texture-pool-phase2.md).

; Out: EBX = physical pages, ECX = state, EDX = pages in the pool,
; ESI = mismatches.
BeginProc V9xMini_I9xx_Pool_Info
    VMMcall _GetDemandPageInfo,<<OFFSET32 V9xI9xxPoolDemand>,0>
    mov     ebx, V9xI9xxPoolDemand[4]   ; DIPhys_Count, VMM.INC DemandInfoStruc
    mov     ecx, V9xI9xxPoolState
    mov     edx, V9xI9xxPoolCount
    mov     esi, V9xI9xxPoolBad
    ret
EndProc V9xMini_I9xx_Pool_Info

; Out: EAX = 00:02.0's vendor and device. CF8h saved and restored with
; interrupts off: this runs after boot, while other code may be mid-cycle.
BeginProc V9xMini_I9xx_Pool_Igd_Id
    mov     eax, V9X_I9XX_POOL_CFG_IGD
    call    V9xMini_I9xx_Pool_Igd_Config
    ret
EndProc V9xMini_I9xx_Pool_Igd_Id

; In: EAX = a mechanism-1 address in 00:02.0's configuration space. Out:
; EAX = that dword. CF8h saved and restored with interrupts off.
BeginProc V9xMini_I9xx_Pool_Igd_Config
    push    ecx
    push    edx
    push    ebx
    mov     ebx, eax
    pushfd
    cli
    mov     dx, V9X_I9XX_POOL_CFG_ADDR
    in      eax, dx
    mov     ecx, eax
    mov     eax, ebx
    out     dx, eax
    mov     dx, V9X_I9XX_POOL_CFG_DATA
    in      eax, dx
    xchg    eax, ecx
    mov     dx, V9X_I9XX_POOL_CFG_ADDR
    out     dx, eax
    mov     eax, ecx
    popfd
    pop     ebx
    pop     edx
    pop     ecx
    ret
EndProc V9xMini_I9xx_Pool_Igd_Config

; Out: ESI = linear address of the pool's first PTE.
BeginProc V9xMini_I9xx_Pool_Pte_Base
    mov     esi, V9xI9xxPoolFirst
    shl     esi, 2
    add     esi, V9xI9xxPoolGtt
    ret
EndProc V9xMini_I9xx_Pool_Pte_Base

; EBX = first entry, ECX = page count. Out: AX = 1, or AX = 0 and EDX =
; reason (V9XMAPI.INC, POOL_ALLOC).
BeginProc V9xMini_I9xx_Pool_Alloc
    push    ebx
    push    ecx
    push    esi
    push    edi
    mov     edx, 1
    cmp     V9xI9xxPoolState, 0
    jne     V9xMini_I9xx_Pool_Alloc_Refused
    mov     V9xI9xxPoolGen7, 0
    mov     V9xI9xxPoolJunk, 0

    ; Haswell first: its GTT is HSW_ENGINE_OPEN's mapping, not the Gen3
    ; capture's, and its gate is one machine. The same PTE serves: frame |
    ; valid is Haswell's uncached form below 4 GiB (Phase 0 record).
    call    V9xMini_I9xx_Pool_Igd_Id
    cmp     eax, V9X_I9XX_POOL_DEVICE_HSW
    je      short V9xMini_I9xx_Pool_Alloc_Hsw_Desktop
    cmp     eax, V9X_I9XX_POOL_DEVICE_HSW_M
    jne     V9xMini_I9xx_Pool_Alloc_Not_Hsw
    mov     eax, V9X_I9XX_POOL_CFG_SUBSYS
    call    V9xMini_I9xx_Pool_Igd_Config
    mov     edx, 3
    cmp     eax, V9X_I9XX_POOL_SUBSYS_HSW_M
    jne     V9xMini_I9xx_Pool_Alloc_Refused
    jmp     short V9xMini_I9xx_Pool_Alloc_Hsw_Gtt
V9xMini_I9xx_Pool_Alloc_Hsw_Desktop:
    mov     eax, V9X_I9XX_POOL_CFG_SUBSYS
    call    V9xMini_I9xx_Pool_Igd_Config
    mov     edx, 3
    cmp     eax, V9X_I9XX_POOL_SUBSYS_HSW
    jne     V9xMini_I9xx_Pool_Alloc_Refused
V9xMini_I9xx_Pool_Alloc_Hsw_Gtt:
    mov     edx, 2
    mov     eax, V9xHswGttLinear
    test    eax, eax
    jz      V9xMini_I9xx_Pool_Alloc_Refused
    mov     V9xI9xxPoolGtt, eax
    mov     V9xI9xxPoolGen7, 1
    mov     V9xI9xxPoolJunk, 1
    jmp     V9xMini_I9xx_Pool_Alloc_Gated

V9xMini_I9xx_Pool_Alloc_Not_Hsw:
    mov     edx, 2
    cmp     V9xI9xxGttValid, 0
    je      V9xMini_I9xx_Pool_Alloc_Refused
    push    eax
    mov     eax, V9xI9xxGttLinear
    mov     V9xI9xxPoolGtt, eax
    pop     eax
    ; The gate. The netbook's 945GSE, whose GTT is BAR3's; or any GM965,
    ; whose GTT is in BAR0 (docs\decisions\2026-11-14-intel-gm965-texture-
    ; pool-decisions.md; measured on TOMMOHP, opened to the design by
    ; Michael's decision). The same PTE serves both: every frame Windows
    ; 98 hands out is below 4 GiB, so Gen4's address bits 35:32 are zero.
    ; The 915GM's GMA 900 is the 945's design, GTT in BAR3 as there, and
    ; so are the G33/G31's GMA 3100 and Pineview's GMA 3150 (2026-12-03).
    cmp     eax, V9X_I9XX_POOL_DEVICE_945GM
    je      short V9xMini_I9xx_Pool_Alloc_Bar3
    cmp     eax, V9X_I9XX_POOL_DEVICE_945G
    je      short V9xMini_I9xx_Pool_Alloc_Bar3
    cmp     eax, V9X_I9XX_POOL_DEVICE_GMA900
    je      short V9xMini_I9xx_Pool_Alloc_Bar3
    cmp     eax, V9X_I9XX_POOL_DEVICE_GMA900G
    je      short V9xMini_I9xx_Pool_Alloc_Bar3
    cmp     eax, V9X_I9XX_POOL_DEVICE_G33
    je      short V9xMini_I9xx_Pool_Alloc_Bar3
    cmp     eax, V9X_I9XX_POOL_DEVICE_PNV
    je      short V9xMini_I9xx_Pool_Alloc_Bar3
    cmp     eax, V9X_I9XX_POOL_DEVICE
    je      short V9xMini_I9xx_Pool_Alloc_Bar3
    jmp     short V9xMini_I9xx_Pool_Alloc_Gm965
    ; None of the BAR3 parts is asked for uniform entries. The G33 and
    ; Pineview keep the GTT in its own block of DRAM (GGC's GGMS), and an
    ; Acer NAV50's BIOS sets only the entries of stolen memory there: six of
    ; the pool's 8,192 held a stray bit or so (GitHub issue 73). An Acer
    ; 915GM's BIOS leaves the GTT alone across a warm restart, so the boot
    ; after one finds the previous boot's own pool there, one run of RAM
    ; pages, and was refused (M-NGMX0T, docs\issues\2026-12-22-gma900-pool-
    ; refused-after-warm-restart.md); any 945-design BIOS may do the same.
    ; Nothing else on Windows 98 takes these entries, so they need not match.
V9xMini_I9xx_Pool_Alloc_Bar3:
    mov     V9xI9xxPoolJunk, 1
    mov     edx, 2
    cmp     V9xI9xxGttInBar0, 0
    jne     V9xMini_I9xx_Pool_Alloc_Refused
    jmp     short V9xMini_I9xx_Pool_Alloc_Gated
V9xMini_I9xx_Pool_Alloc_Gm965:
    mov     edx, 3
    cmp     eax, V9X_I9XX_POOL_DEVICE_GM965
    jne     V9xMini_I9xx_Pool_Alloc_Refused
    mov     edx, 2
    cmp     V9xI9xxGttInBar0, 1
    jne     V9xMini_I9xx_Pool_Alloc_Refused
V9xMini_I9xx_Pool_Alloc_Gated:
    mov     edx, 4
    test    ecx, ecx
    jz      V9xMini_I9xx_Pool_Alloc_Refused
    cmp     ecx, V9X_I9XX_POOL_PAGE_MAX
    ja      V9xMini_I9xx_Pool_Alloc_Refused
    cmp     ebx, V9X_I9XX_GTT_ENTRY_COUNT
    jae     V9xMini_I9xx_Pool_Alloc_Refused
    mov     eax, V9X_I9XX_GTT_ENTRY_COUNT
    sub     eax, ebx
    cmp     ecx, eax
    ja      V9xMini_I9xx_Pool_Alloc_Refused
    mov     V9xI9xxPoolFirst, ebx
    mov     V9xI9xxPoolCount, ecx

    ; Every entry the pool will take, saved as found: a failed map puts
    ; each back. Where the VBIOS fills them with its scratch PTE they must
    ; also all hold the first one's value; Haswell's and every BAR3 part's
    ; may hold anything (above). Only the GM965 is still checked.
    call    V9xMini_I9xx_Pool_Pte_Base
    mov     edi, OFFSET32 V9xI9xxPoolSavedAll
    cld
    rep     movsd
    mov     ecx, V9xI9xxPoolCount
    mov     edx, 5
    call    V9xMini_I9xx_Pool_Pte_Base
    mov     eax, [esi]
    mov     V9xI9xxPoolSaved, eax
    cmp     V9xI9xxPoolJunk, 0
    jne     short V9xMini_I9xx_Pool_Alloc_Uniform_Done
V9xMini_I9xx_Pool_Alloc_Uniform:
    cmp     [esi], eax
    jne     V9xMini_I9xx_Pool_Alloc_Refused
    add     esi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Pool_Alloc_Uniform
V9xMini_I9xx_Pool_Alloc_Uniform_Done:

    ; In pieces from the system arena, each piece's page table copied
    ; after the last's: EDI the pages taken so far (the VMM's C services
    ; keep EDI). A piece starts at V9X_I9XX_POOL_CHUNK pages and halves
    ; down to V9X_I9XX_POOL_CHUNK_MIN when _PageAllocate refuses it: the
    ; M4800's system arena gave all 8,192 pages in 1,024-page pieces on
    ; one boot and refused one on the next. Nothing uses the pieces' linear
    ; addresses. Not the shared arena: a pool reserved there whole left
    ; DOS boxes "not enough memory" (2026-12-26).
    mov     V9xI9xxPoolChunks, 0
    mov     V9xI9xxPoolChunkPages, V9X_I9XX_POOL_CHUNK
    mov     V9xI9xxPoolFlags, PAGEFIXED+PAGEZEROINIT
    mov     V9xI9xxPoolLocked, 0
    xor     edi, edi
V9xMini_I9xx_Pool_Alloc_Piece:
    mov     ecx, V9xI9xxPoolCount
    sub     ecx, edi
    jz      V9xMini_I9xx_Pool_Alloc_Done
    cmp     ecx, V9xI9xxPoolChunkPages
    jbe     short V9xMini_I9xx_Pool_Alloc_Size
    mov     ecx, V9xI9xxPoolChunkPages
V9xMini_I9xx_Pool_Alloc_Size:
    mov     V9xI9xxPoolTake, ecx
    cmp     V9xI9xxPoolChunks, V9X_I9XX_POOL_CHUNKS
    jae     V9xMini_I9xx_Pool_Alloc_No_Pages
    VMMcall _PageAllocate,<ecx,PG_SYS,0,0,0,0,0,V9xI9xxPoolFlags>
    test    eax, eax
    jnz     short V9xMini_I9xx_Pool_Alloc_Got
    ; Refused: a smaller piece, down to the least; then the rest locked
    ; rather than fixed. The M4800 gave about 30 MiB of fixed pages and no
    ; more on some boots (7,680 of 8,192 pages, then not 64); locked pages
    ; stay where they are on Windows 98 as fixed ones do, and come from
    ; the larger lockable budget.
    mov     ecx, V9xI9xxPoolChunkPages
    shr     ecx, 1
    cmp     ecx, V9X_I9XX_POOL_CHUNK_MIN
    jae     short V9xMini_I9xx_Pool_Alloc_Smaller
    test    V9xI9xxPoolFlags, PAGELOCKED
    jnz     V9xMini_I9xx_Pool_Alloc_No_Pages
    mov     V9xI9xxPoolFlags, PAGELOCKED+PAGEZEROINIT
    mov     ecx, V9X_I9XX_POOL_CHUNK
V9xMini_I9xx_Pool_Alloc_Smaller:
    mov     V9xI9xxPoolChunkPages, ecx
    jmp     V9xMini_I9xx_Pool_Alloc_Piece
V9xMini_I9xx_Pool_Alloc_Got:
    test    V9xI9xxPoolFlags, PAGELOCKED
    jz      short V9xMini_I9xx_Pool_Alloc_Got_Fixed
    mov     ecx, V9xI9xxPoolTake
    add     V9xI9xxPoolLocked, ecx
V9xMini_I9xx_Pool_Alloc_Got_Fixed:
    mov     ecx, V9xI9xxPoolChunks
    mov     V9xI9xxPoolHandles[ecx*4], eax
    inc     V9xI9xxPoolChunks
    shr     edx, PAGESHIFT
    lea     eax, V9xI9xxPoolPages[edi*4]
    VMMcall _CopyPageTable,<edx,V9xI9xxPoolTake,eax,0>
    test    eax, eax
    jz      V9xMini_I9xx_Pool_Alloc_No_Table
    add     edi, V9xI9xxPoolTake
    jmp     V9xMini_I9xx_Pool_Alloc_Piece
    ; _PageAllocate returns the linear address in EDX, so the reason is set
    ; after it, not before; every piece taken goes back.
V9xMini_I9xx_Pool_Alloc_No_Table:
    call    V9xMini_I9xx_Pool_Release
    mov     edx, 7
    jmp     short V9xMini_I9xx_Pool_Alloc_Failed
V9xMini_I9xx_Pool_Alloc_No_Pages:
    mov     V9xI9xxPoolGot, edi
    call    V9xMini_I9xx_Pool_Release
    mov     edx, 6
    jmp     short V9xMini_I9xx_Pool_Alloc_Failed

V9xMini_I9xx_Pool_Alloc_Done:
    mov     V9xI9xxPoolState, 1
    mov     V9xI9xxPoolBad, 0
    xor     edx, edx
    mov     ax, 1
    jmp     short V9xMini_I9xx_Pool_Alloc_Out
V9xMini_I9xx_Pool_Alloc_Failed:
V9xMini_I9xx_Pool_Alloc_Refused:
    xor     ax, ax
V9xMini_I9xx_Pool_Alloc_Out:
    pop     edi
    pop     esi
    pop     ecx
    pop     ebx
    ret
EndProc V9xMini_I9xx_Pool_Alloc

; Free every piece and forget them. State back to 0. Keeps every register
; (the _PageFree calls change EAX, ECX and EDX).
BeginProc V9xMini_I9xx_Pool_Release
    push    eax
    push    ecx
    push    edx
V9xMini_I9xx_Pool_Release_Piece:
    mov     ecx, V9xI9xxPoolChunks
    test    ecx, ecx
    jz      short V9xMini_I9xx_Pool_Release_Done
    dec     ecx
    mov     V9xI9xxPoolChunks, ecx
    mov     eax, V9xI9xxPoolHandles[ecx*4]
    mov     V9xI9xxPoolHandles[ecx*4], 0
    VMMcall _PageFree,<eax,0>
    jmp     short V9xMini_I9xx_Pool_Release_Piece
V9xMini_I9xx_Pool_Release_Done:
    mov     V9xI9xxPoolState, 0
    pop     edx
    pop     ecx
    pop     eax
    ret
EndProc V9xMini_I9xx_Pool_Release

; EBX = V9X_I9XX_POOL_ACCEPT to map, else release; ECX = BSM, EDX = stolen
; bytes. Out: AX = 1 mapped or released, or AX = 0 and EDX = reason, ESI =
; page index (reason 2) or mismatches (reason 3).
BeginProc V9xMini_I9xx_Pool_Map
    push    ebx
    push    ecx
    push    edi
    push    ebp
    cmp     V9xI9xxPoolState, 1
    jne     V9xMini_I9xx_Pool_Map_State
    cmp     ebx, V9X_I9XX_POOL_ACCEPT
    je      short V9xMini_I9xx_Pool_Map_Check
    call    V9xMini_I9xx_Pool_Release
    xor     edx, edx
    xor     esi, esi
    mov     ax, 1
    jmp     V9xMini_I9xx_Pool_Map_Out

    ; Present, non-zero, outside [BSM, BSM + stolen), whatever the caller
    ; decided. EBX = BSM, EBP = stolen bytes.
V9xMini_I9xx_Pool_Map_Check:
    mov     ebx, ecx
    mov     ebp, edx
    ; Haswell: the GTT's own block sits up to 2 MiB below BDSM; refuse the
    ; whole 2 MiB with stolen memory.
    cmp     V9xI9xxPoolGen7, 0
    je      short V9xMini_I9xx_Pool_Map_Range
    sub     ebx, V9X_I9XX_POOL_GSM_MAX
    add     ebp, V9X_I9XX_POOL_GSM_MAX
V9xMini_I9xx_Pool_Map_Range:
    mov     edi, OFFSET32 V9xI9xxPoolPages
    xor     esi, esi
V9xMini_I9xx_Pool_Map_Page:
    mov     eax, [edi+esi*4]
    test    eax, P_PRES
    jz      short V9xMini_I9xx_Pool_Map_Page_Refused
    and     eax, V9X_I9XX_POOL_FRAME
    jz      short V9xMini_I9xx_Pool_Map_Page_Refused
    sub     eax, ebx
    jb      short V9xMini_I9xx_Pool_Map_Page_Ok
    cmp     eax, ebp
    jb      short V9xMini_I9xx_Pool_Map_Page_Refused
V9xMini_I9xx_Pool_Map_Page_Ok:
    inc     esi
    cmp     esi, V9xI9xxPoolCount
    jb      short V9xMini_I9xx_Pool_Map_Page
    jmp     short V9xMini_I9xx_Pool_Map_Write
V9xMini_I9xx_Pool_Map_Page_Refused:
    call    V9xMini_I9xx_Pool_Release
    mov     edx, 2
    xor     ax, ax
    jmp     V9xMini_I9xx_Pool_Map_Out

    ; The zero fill out of the cache before the GPU or the aperture can
    ; read the pages, then the PTEs (frame | valid, cache type 0, as the
    ; VBIOS writes its own) and the read that posts them.
V9xMini_I9xx_Pool_Map_Write:
    wbinvd
    call    V9xMini_I9xx_Pool_Pte_Base
    mov     edi, OFFSET32 V9xI9xxPoolPages
    mov     ecx, V9xI9xxPoolCount
V9xMini_I9xx_Pool_Map_Pte:
    mov     eax, [edi]
    and     eax, V9X_I9XX_POOL_FRAME
    or      eax, 1
    mov     [esi], eax
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Pool_Map_Pte
    mov     eax, [esi-4]

    call    V9xMini_I9xx_Pool_Pte_Base
    mov     edi, OFFSET32 V9xI9xxPoolPages
    mov     ecx, V9xI9xxPoolCount
    xor     edx, edx
V9xMini_I9xx_Pool_Map_Verify:
    mov     eax, [edi]
    and     eax, V9X_I9XX_POOL_FRAME
    or      eax, 1
    cmp     eax, [esi]
    je      short V9xMini_I9xx_Pool_Map_Same
    inc     edx
V9xMini_I9xx_Pool_Map_Same:
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short V9xMini_I9xx_Pool_Map_Verify
    mov     V9xI9xxPoolBad, edx
    test    edx, edx
    jnz     short V9xMini_I9xx_Pool_Map_Restore
    mov     V9xI9xxPoolState, 2
    xor     esi, esi
    mov     ax, 1
    jmp     short V9xMini_I9xx_Pool_Map_Out

    ; A PTE that did not read back: every entry back as ALLOC found it
    ; before the pages are freed, so no entry is left naming a freed page.
V9xMini_I9xx_Pool_Map_Restore:
    mov     ebp, edx
    call    V9xMini_I9xx_Pool_Pte_Base
    mov     edi, esi
    mov     esi, OFFSET32 V9xI9xxPoolSavedAll
    mov     ecx, V9xI9xxPoolCount
    cld
    rep     movsd
    mov     eax, [edi-4]
    call    V9xMini_I9xx_Pool_Release
    mov     esi, ebp
    mov     edx, 3
    xor     ax, ax
    jmp     short V9xMini_I9xx_Pool_Map_Out

V9xMini_I9xx_Pool_Map_State:
    mov     edx, 1
    xor     esi, esi
    xor     ax, ax
V9xMini_I9xx_Pool_Map_Out:
    pop     ebp
    pop     edi
    pop     ecx
    pop     ebx
    ret
EndProc V9xMini_I9xx_Pool_Map
ENDIF

; The mask's bits above 4 GiB for this CPU's physical address width:
; CPUID 80000008h where it exists, else 36 bits with PAE or PSE-36, else 32.
; Without them the range would repeat at every 4 GiB above its base on a
; CPU with more than 32 address bits, as a P6 with PAE has.
BeginProc V9xMini_Mtrr_Phys_High
    pushad
    mov     V9xMtrrMaskHigh, 0
    mov     eax, 80000000h
    cpuid
    cmp     eax, 80000008h
    jb      short V9xMini_Mtrr_Phys_Legacy
    cmp     eax, 8000FFFFh              ; a P6 answers with basic-leaf data
    ja      short V9xMini_Mtrr_Phys_Legacy
    mov     eax, 80000008h
    cpuid
    and     eax, 0FFh                   ; MAXPHYADDR
    jmp     short V9xMini_Mtrr_Phys_Bits
V9xMini_Mtrr_Phys_Legacy:
    mov     eax, 1
    cpuid
    mov     eax, 32
    test    edx, 40h                    ; PAE
    jnz     short V9xMini_Mtrr_Phys_36
    test    edx, 20000h                 ; PSE-36
    jz      short V9xMini_Mtrr_Phys_Bits
V9xMini_Mtrr_Phys_36:
    mov     eax, 36
V9xMini_Mtrr_Phys_Bits:
    cmp     eax, 32
    jbe     short V9xMini_Mtrr_Phys_Done
    cmp     eax, 52
    jbe     short V9xMini_Mtrr_Phys_Shift
    mov     eax, 52
V9xMini_Mtrr_Phys_Shift:
    lea     ecx, [eax-32]
    mov     eax, 1
    shl     eax, cl
    dec     eax
    mov     V9xMtrrMaskHigh, eax
V9xMini_Mtrr_Phys_Done:
    popad
    ret
EndProc V9xMini_Mtrr_Phys_High

; Install the requested pair, or refuse with MSRs untouched. Inputs in
; V9xMtrrReq*, outputs in V9xMtrrWhy and V9xMtrrBack*. The checks are the
; ones ring 0 can make without interpreting anything: the CPU has the
; registers, the pair exists and is free now (read live, not from the init
; cache), the values are a write-combining base and a valid mask, and the
; MTRRs are on with an uncached default - the rule src\common\mtrr.c's plan
; rests on, re-read here because ring 0 is what acts on it.
;
; The write is the SDM's sequence (vol. 3, 11.11.7.2) for one processor.
; CR0.CD with NW clear and the WBINVD stop the caches holding lines whose
; type is about to change; PGE is cleared so the TLB flush reaches global
; pages; DEF_TYPE.E is cleared so no access sees a half-written pair. WBINVD
; is emitted as bytes, as the assembler here does not take it.
BeginProc V9xMini_Mtrr_Write
    pushad
    mov     V9xMtrrBackBase, 0
    mov     V9xMtrrBackMask, 0

    mov     V9xMtrrWhy, 1
    mov     ax, V9xMtrrFlags
    and     ax, V9X_MTRR_CPU_MSR OR V9X_MTRR_CPU_MTRR
    cmp     ax, V9X_MTRR_CPU_MSR OR V9X_MTRR_CPU_MTRR
    jne     V9xMini_Mtrr_Write_Done

    mov     V9xMtrrWhy, 2
    mov     esi, V9xMtrrReqIndex
    movzx   eax, V9xMtrrCount
    cmp     esi, eax
    jae     V9xMini_Mtrr_Write_Done

    mov     ecx, 200h                   ; IA32_MTRR_PHYSBASEn
    lea     ecx, [ecx+esi*2]
    rdmsr
    mov     V9xMtrrBackBase, eax
    mov     ecx, 201h                   ; IA32_MTRR_PHYSMASKn
    lea     ecx, [ecx+esi*2]
    rdmsr
    mov     V9xMtrrBackMask, eax
    mov     V9xMtrrWhy, 3
    test    eax, 800h                   ; valid: somebody's range
    jnz     V9xMini_Mtrr_Write_Done

    mov     V9xMtrrWhy, 4
    mov     eax, V9xMtrrReqBase
    and     eax, 0FFFh
    cmp     eax, 001h                   ; type WC, nothing else
    jne     V9xMini_Mtrr_Write_Done
    mov     eax, V9xMtrrReqMask
    and     eax, 0FFFh
    cmp     eax, 800h                   ; valid, nothing else
    jne     V9xMini_Mtrr_Write_Done

    mov     ecx, 2FFh                   ; IA32_MTRR_DEF_TYPE
    rdmsr
    mov     V9xMtrrSaveDefLo, eax
    mov     V9xMtrrSaveDefHi, edx
    mov     V9xMtrrWhy, 5
    and     eax, 8FFh                   ; E and the default type
    cmp     eax, 800h                   ; enabled, default UC
    jne     V9xMini_Mtrr_Write_Done

    call    V9xMini_Mtrr_Phys_High

    pushfd
    cli
    mov     eax, cr0
    mov     V9xMtrrSaveCr0, eax
    and     eax, NOT 20000000h          ; NW off
    or      eax, 40000000h              ; CD on: no-fill cache mode
    mov     cr0, eax
    db      0Fh, 09h                    ; WBINVD
    mov     eax, cr4
    mov     V9xMtrrSaveCr4, eax
    test    V9xMtrrFlags, V9X_MTRR_CPU_PGE
    jz      short V9xMini_Mtrr_Write_Cr3
    and     eax, NOT 80h                ; PGE off flushes the global pages too
    mov     cr4, eax
    jmp     short V9xMini_Mtrr_Write_Off
V9xMini_Mtrr_Write_Cr3:
    mov     eax, cr3
    mov     cr3, eax
V9xMini_Mtrr_Write_Off:
    mov     ecx, 2FFh
    mov     eax, V9xMtrrSaveDefLo
    and     eax, NOT 800h               ; every MTRR off for the write
    mov     edx, V9xMtrrSaveDefHi
    wrmsr
    mov     ecx, 200h
    lea     ecx, [ecx+esi*2]
    mov     eax, V9xMtrrReqBase
    xor     edx, edx                    ; the aperture is below 4 GiB
    wrmsr
    mov     ecx, 201h
    lea     ecx, [ecx+esi*2]
    mov     eax, V9xMtrrReqMask
    mov     edx, V9xMtrrMaskHigh
    wrmsr
    mov     ecx, 2FFh
    mov     eax, V9xMtrrSaveDefLo
    mov     edx, V9xMtrrSaveDefHi
    wrmsr
    db      0Fh, 09h                    ; WBINVD
    mov     eax, cr3
    mov     cr3, eax
    mov     eax, V9xMtrrSaveCr0
    mov     cr0, eax
    mov     eax, V9xMtrrSaveCr4
    mov     cr4, eax
    popfd

    ; Read back, and let MTRR_RANGE report the pair as it now is.
    mov     ecx, 200h
    lea     ecx, [ecx+esi*2]
    rdmsr
    mov     V9xMtrrBackBase, eax
    mov     V9xMtrrBase[esi*4], eax
    btr     word ptr V9xMtrrHigh, si
    mov     ecx, 201h
    lea     ecx, [ecx+esi*2]
    rdmsr
    mov     V9xMtrrBackMask, eax
    mov     V9xMtrrMask[esi*4], eax
    mov     V9xMtrrWhy, 0
    mov     eax, V9xMtrrBackBase
    cmp     eax, V9xMtrrReqBase
    jne     short V9xMini_Mtrr_Write_Differs
    mov     eax, V9xMtrrBackMask
    cmp     eax, V9xMtrrReqMask
    je      short V9xMini_Mtrr_Write_Done
V9xMini_Mtrr_Write_Differs:
    mov     V9xMtrrWhy, 6
V9xMini_Mtrr_Write_Done:
    popad
    ret
EndProc V9xMini_Mtrr_Write

; What the CPU admits to for the PAT, as V9X_PAT_CPU_* flags in EAX. CPUID
; is used only when the init-time inspection found it (V9X_MTRR_CPU_CPUID).
BeginProc V9xMini_Pat_Cpu
    push    ebx
    push    ecx
    push    edx
    push    edi
    xor     edi, edi
    test    V9xMtrrFlags, V9X_MTRR_CPU_CPUID
    jz      short V9xMini_Pat_Cpu_Done
    or      edi, V9X_PAT_CPU_CPUID
    xor     eax, eax
    cpuid
    test    eax, eax
    jz      short V9xMini_Pat_Cpu_Done  ; leaf 1 does not exist
    mov     eax, 1
    cpuid
    test    edx, 20h                    ; MSR
    jz      short V9xMini_Pat_Cpu_Done
    or      edi, V9X_PAT_CPU_MSR
    test    edx, 10000h                 ; PAT
    jz      short V9xMini_Pat_Cpu_Done
    or      edi, V9X_PAT_CPU_PAT
V9xMini_Pat_Cpu_Done:
    mov     eax, edi
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    ret
EndProc V9xMini_Pat_Cpu

; Flush the whole TLB, global pages included: CR4.PGE off and back on when
; the CPU has it, and CR3 reloaded either way. Interrupts are off.
BeginProc V9xMini_Pat_Flush_Tlb
    mov     eax, cr4
    mov     V9xPatSaveCr4, eax
    test    V9xMtrrFlags, V9X_MTRR_CPU_PGE
    jz      short V9xMini_Pat_Flush_Cr3
    and     eax, NOT 80h
    mov     cr4, eax
    mov     eax, V9xPatSaveCr4
    mov     cr4, eax
V9xMini_Pat_Flush_Cr3:
    mov     eax, cr3
    mov     cr3, eax
    ret
EndProc V9xMini_Pat_Flush_Tlb

; Set IA32_PAT's high dword to V9xPatReqNew, the low dword kept as read.
; Interrupts are off. The sequence is the one the SDM asks of a PAT change
; (vol. 3, 11.12.4, which points to 11.11.8): no-fill cache mode, WBINVD,
; TLB flushed, the write, WBINVD and TLB again, CR0 restored. Entry 4 is
; selected by no page yet, so nothing is cached under the type it loses.
BeginProc V9xMini_Pat_Write
    mov     eax, cr0
    mov     V9xPatSaveCr0, eax
    and     eax, NOT 20000000h          ; NW off
    or      eax, 40000000h              ; CD on: no-fill cache mode
    mov     cr0, eax
    db      0Fh, 09h                    ; WBINVD
    call    V9xMini_Pat_Flush_Tlb
    mov     ecx, 277h                   ; IA32_PAT
    rdmsr
    mov     edx, V9xPatReqNew
    wrmsr
    db      0Fh, 09h                    ; WBINVD
    call    V9xMini_Pat_Flush_Tlb
    mov     eax, V9xPatSaveCr0
    mov     cr0, eax
    ret
EndProc V9xMini_Pat_Write

; The page tables as a 4 MiB window, in V9xPatWindow, with ESI the page
; directory's linear address. Carry set when they are not found, V9xPatWhy
; saying why. Changes EAX, EBX, ECX and EDX.
BeginProc V9xMini_Pat_Find_Tables
    ; Code 4: the page directory, mapped once per CR3.
    mov     V9xPatWhy, 4
    mov     eax, cr3
    and     eax, 0FFFFF000h
    cmp     V9xPatPdLinear, 0
    je      short V9xMini_Pat_Find_Map
    cmp     eax, V9xPatPdPhys
    je      short V9xMini_Pat_Find_Mapped
V9xMini_Pat_Find_Map:
    mov     V9xPatPdPhys, eax
    VMMcall _MapPhysToLinear,<eax,1000h,0>
    cmp     eax, 0ffffffffh
    je      short V9xMini_Pat_Find_Failed
    mov     V9xPatPdLinear, eax
V9xMini_Pat_Find_Mapped:

    ; Code 5: the directory's entry for itself, which makes the page tables
    ; a 4 MiB window at that entry's address.
    mov     V9xPatWhy, 5
    mov     esi, V9xPatPdLinear
    mov     edx, V9xPatPdPhys
    or      edx, 1                      ; present
    xor     ebx, ebx
V9xMini_Pat_Find_Next:
    mov     eax, [esi+ebx*4]
    and     eax, 0FFFFF001h
    cmp     eax, edx
    je      short V9xMini_Pat_Find_Found
    inc     ebx
    cmp     ebx, 1024
    jb      short V9xMini_Pat_Find_Next
V9xMini_Pat_Find_Failed:
    stc
    ret
V9xMini_Pat_Find_Found:
    shl     ebx, 22
    mov     V9xPatWindow, ebx
    clc
    ret
EndProc V9xMini_Pat_Find_Tables

; Whether the window agrees with the VMM's own copy of the requested range's
; first entry; carry set when not. Accessed and dirty may move between the
; two reads. Changes EAX, EBX, ECX and EDX.
BeginProc V9xMini_Pat_Check_Window
    mov     V9xPatWhy, 5
    mov     V9xPatCopy, 0
    mov     ebx, V9xPatReqLinear
    shr     ebx, 12
    mov     eax, OFFSET32 V9xPatCopy
    VMMcall _CopyPageTable,<ebx,1,eax,0>
    test    eax, eax
    jz      short V9xMini_Pat_Check_Bad
    mov     eax, V9xPatWindow
    mov     eax, [eax+ebx*4]
    xor     eax, V9xPatCopy
    test    eax, NOT 60h
    jnz     short V9xMini_Pat_Check_Bad
    clc
    ret
V9xMini_Pat_Check_Bad:
    stc
    ret
EndProc V9xMini_Pat_Check_Window

; Remember the range PAT_COVER has just typed as physical memory, if it is
; one piece and larger than the one remembered (the engine reserve is inside
; the aperture). Changes EAX, ECX, EDX and EDI.
BeginProc V9xMini_Pat_Note_Cover
    mov     ecx, V9xPatReqBytes
    cmp     ecx, V9xPatCoverBytes
    jbe     short V9xMini_Pat_Note_Done
    mov     edx, V9xPatWindow
    mov     edi, V9xPatReqLinear
    shr     edi, 12
    mov     eax, [edx+edi*4]
    and     eax, 0FFFFF000h
    shr     ecx, 12
    lea     edi, [edi+ecx-1]
    mov     edx, [edx+edi*4]
    and     edx, 0FFFFF000h
    sub     edx, eax
    add     edx, 1000h
    cmp     edx, V9xPatReqBytes
    jne     short V9xMini_Pat_Note_Done
    mov     V9xPatCoverPhys, eax
    mov     V9xPatCoverBytes, edx
    mov     eax, V9xPatReqNew
    mov     V9xPatCoverHigh, eax
V9xMini_Pat_Note_Done:
    ret
EndProc V9xMini_Pat_Note_Cover

; Select PAT entry 4 for the pages of the requested range that map memory
; PAT_COVER has covered, and for no other. See V9X_PAT_DIOC_ALIAS in
; V9XMAPI.INC. The range comes from a private field of DirectDraw's, so its
; pages are judged by what they map: a register window or system memory is
; outside the covered range and keeps its type.
BeginProc V9xMini_Pat_Alias
    pushad
    mov     V9xPatAliasPages, 0
    mov     V9xPatAliasChanged, 0
    mov     V9xPatWhy, V9X_PAT_DIOC_NO_COVER
    cmp     V9xPatCoverBytes, 0
    je      V9xMini_Pat_Alias_Done

    ; Code 2: whole pages, at or above 2 GiB, not past 4 GiB.
    mov     V9xPatWhy, 2
    mov     edi, V9xPatReqLinear
    mov     ecx, V9xPatReqBytes
    test    ecx, ecx
    jz      V9xMini_Pat_Alias_Done
    mov     eax, edi
    or      eax, ecx
    test    eax, 0FFFh
    jnz     V9xMini_Pat_Alias_Done
    cmp     edi, 80000000h
    jb      V9xMini_Pat_Alias_Done
    mov     eax, edi
    add     eax, ecx
    jc      V9xMini_Pat_Alias_Done

    ; Code 3: entry 4 still as PAT_COVER left it.
    mov     V9xPatWhy, 3
    mov     ecx, 277h                   ; IA32_PAT
    rdmsr
    cmp     edx, V9xPatCoverHigh
    jne     V9xMini_Pat_Alias_Done

    call    V9xMini_Pat_Find_Tables
    jc      V9xMini_Pat_Alias_Done

    ; Codes 6 and 7: every directory entry present and not a 4 MiB page.
    ; Counts the pages to type and those not typed yet.
    mov     ebx, V9xPatWindow
    mov     edi, V9xPatReqLinear
    shr     edi, 12
    mov     ecx, V9xPatReqBytes
    shr     ecx, 12
V9xMini_Pat_Alias_Check_Next:
    mov     eax, edi
    shr     eax, 10
    mov     edx, [esi+eax*4]
    mov     V9xPatWhy, 6
    test    edx, 1
    jz      V9xMini_Pat_Alias_Done
    mov     V9xPatWhy, 7
    test    edx, 80h                    ; PS
    jnz     V9xMini_Pat_Alias_Done
    mov     eax, [ebx+edi*4]
    test    eax, 1
    jz      short V9xMini_Pat_Alias_Check_Skip
    mov     edx, eax
    and     edx, 0FFFFF000h
    sub     edx, V9xPatCoverPhys
    cmp     edx, V9xPatCoverBytes
    jae     short V9xMini_Pat_Alias_Check_Skip
    inc     V9xPatAliasPages
    and     eax, 98h
    cmp     eax, 80h
    je      short V9xMini_Pat_Alias_Check_Skip
    inc     V9xPatAliasChanged
V9xMini_Pat_Alias_Check_Skip:
    inc     edi
    dec     ecx
    jnz     short V9xMini_Pat_Alias_Check_Next

    call    V9xMini_Pat_Check_Window
    jc      short V9xMini_Pat_Alias_Done
    cmp     V9xPatAliasChanged, 0
    je      short V9xMini_Pat_Alias_Ok

    ; The edit, as PAT_COVER's: PAT set, PCD and PWT clear, one flush.
    pushfd
    cli
    mov     ebx, V9xPatWindow
    mov     edi, V9xPatReqLinear
    shr     edi, 12
    mov     ecx, V9xPatReqBytes
    shr     ecx, 12
V9xMini_Pat_Alias_Edit_Next:
    mov     eax, [ebx+edi*4]
    test    eax, 1
    jz      short V9xMini_Pat_Alias_Edit_Skip
    mov     edx, eax
    and     edx, 0FFFFF000h
    sub     edx, V9xPatCoverPhys
    cmp     edx, V9xPatCoverBytes
    jae     short V9xMini_Pat_Alias_Edit_Skip
    or      eax, 80h
    and     eax, NOT 18h
    mov     [ebx+edi*4], eax
V9xMini_Pat_Alias_Edit_Skip:
    inc     edi
    dec     ecx
    jnz     short V9xMini_Pat_Alias_Edit_Next
    call    V9xMini_Pat_Flush_Tlb
    popfd
V9xMini_Pat_Alias_Ok:
    mov     V9xPatWhy, 0

V9xMini_Pat_Alias_Done:
    popad
    ret
EndProc V9xMini_Pat_Alias

; Select PAT entry 4, write-combining, for every page of the requested
; range, or refuse with nothing changed. Inputs in V9xPatReq*, outputs in
; V9xPatWhy, V9xPatPages and V9xPatBackHigh.
;
; Ring 0 checks what it can without interpreting: the CPU has the PAT, the
; request changes entry 4 to WC and nothing else, the range is whole pages in
; the shared arena, entry 4 still reads what the plan was made from (or is
; already WC), and every page is present and 4 KiB. The page tables are found
; through the page directory's own entry for itself, located by mapping CR3's
; page and searching it rather than assumed at FF800000h, and that window is
; checked against the VMM's _CopyPageTable for the first page before anything
; is edited. Every page is checked before any is changed.
BeginProc V9xMini_Pat_Cover
    pushad
    mov     V9xPatPages, 0
    mov     V9xPatBackHigh, 0

    ; Code 1: the CPU.
    mov     V9xPatWhy, 1
    call    V9xMini_Pat_Cpu
    and     eax, V9X_PAT_CPU_CPUID OR V9X_PAT_CPU_MSR OR V9X_PAT_CPU_PAT
    cmp     eax, V9X_PAT_CPU_CPUID OR V9X_PAT_CPU_MSR OR V9X_PAT_CPU_PAT
    jne     V9xMini_Pat_Cover_Done

    ; Code 9: entry 4 to WC, entries 5-7 as they were.
    mov     V9xPatWhy, 9
    mov     eax, V9xPatReqNew
    mov     ecx, eax
    and     ecx, 0FFh
    cmp     ecx, 01h
    jne     V9xMini_Pat_Cover_Done
    xor     eax, V9xPatReqOld
    test    eax, 0FFFFFF00h
    jnz     V9xMini_Pat_Cover_Done

    ; Code 2: whole pages, at or above 2 GiB, not past 4 GiB.
    mov     V9xPatWhy, 2
    mov     esi, V9xPatReqLinear
    mov     ecx, V9xPatReqBytes
    test    ecx, ecx
    jz      V9xMini_Pat_Cover_Done
    test    esi, 0FFFh
    jnz     V9xMini_Pat_Cover_Done
    test    ecx, 0FFFh
    jnz     V9xMini_Pat_Cover_Done
    cmp     esi, 80000000h
    jb      V9xMini_Pat_Cover_Done
    mov     eax, esi
    add     eax, ecx
    jc      V9xMini_Pat_Cover_Done

    ; Code 3: entry 4 as the plan saw it, or already ours.
    mov     V9xPatWhy, 3
    mov     ecx, 277h                   ; IA32_PAT
    rdmsr
    mov     V9xPatBackHigh, edx
    cmp     edx, V9xPatReqNew
    je      short V9xMini_Pat_Cover_Entry_Ok
    cmp     edx, V9xPatReqOld
    jne     V9xMini_Pat_Cover_Done
V9xMini_Pat_Cover_Entry_Ok:

    ; Codes 4 and 5: the page tables.
    call    V9xMini_Pat_Find_Tables
    jc      V9xMini_Pat_Cover_Done

    ; Codes 6 and 7: every page's directory entry present and not a 4 MiB
    ; page, and its table entry present.
    mov     edi, V9xPatReqLinear
    mov     ecx, V9xPatReqBytes
    shr     ecx, 12
V9xMini_Pat_Cover_Check_Next:
    mov     V9xPatWhy, 6
    mov     eax, edi
    shr     eax, 22
    mov     edx, [esi+eax*4]
    test    edx, 1
    jz      V9xMini_Pat_Cover_Done
    mov     V9xPatWhy, 7
    test    edx, 80h                    ; PS
    jnz     V9xMini_Pat_Cover_Done
    mov     V9xPatWhy, 6
    mov     eax, edi
    shr     eax, 12
    mov     edx, V9xPatWindow
    mov     edx, [edx+eax*4]
    test    edx, 1
    jz      V9xMini_Pat_Cover_Done
    add     edi, 1000h
    dec     ecx
    jnz     short V9xMini_Pat_Cover_Check_Next

    ; Code 5 again: the window agrees with the VMM.
    call    V9xMini_Pat_Check_Window
    jc      V9xMini_Pat_Cover_Done

    pushfd
    cli
    ; Code 8: the MSR, when entry 4 is not WC yet, read back before any page
    ; selects it.
    mov     ecx, 277h
    rdmsr
    cmp     edx, V9xPatReqNew
    je      short V9xMini_Pat_Cover_Msr_Done
    call    V9xMini_Pat_Write
    mov     ecx, 277h
    rdmsr
V9xMini_Pat_Cover_Msr_Done:
    mov     V9xPatBackHigh, edx
    cmp     edx, V9xPatReqNew
    je      short V9xMini_Pat_Cover_Edit
    popfd
    mov     V9xPatWhy, 8
    jmp     short V9xMini_Pat_Cover_Done

    ; The edit: PAT set, PCD and PWT clear (v9x_pat_pte_wc), counted only
    ; where it changes the entry, then one flush for the lot.
V9xMini_Pat_Cover_Edit:
    mov     esi, V9xPatWindow
    mov     edi, V9xPatReqLinear
    shr     edi, 12
    mov     ecx, V9xPatReqBytes
    shr     ecx, 12
V9xMini_Pat_Cover_Edit_Next:
    mov     eax, [esi+edi*4]
    mov     edx, eax
    or      edx, 80h
    and     edx, NOT 18h
    cmp     edx, eax
    je      short V9xMini_Pat_Cover_Edit_Same
    mov     [esi+edi*4], edx
    inc     V9xPatPages
V9xMini_Pat_Cover_Edit_Same:
    inc     edi
    dec     ecx
    jnz     short V9xMini_Pat_Cover_Edit_Next
    call    V9xMini_Pat_Flush_Tlb
    popfd
    call    V9xMini_Pat_Note_Cover
    mov     V9xPatWhy, 0

V9xMini_Pat_Cover_Done:
    popad
    ret
EndProc V9xMini_Pat_Cover

VxD_LOCKED_CODE_ENDS

VxD_ICODE_SEG

; Everything down to MiniVDD_Dynamic_Init is the init-time VBE collection. It
; assembles away under V9X_NO_VBE_COLLECT: the 4F9Ch API above stays, and its
; zeroed cache is the designed "collection never ran" state it already reports
; as invalid, so families that never read the cache can ship without ever
; running the BIOS at boot.
IFNDEF V9X_NO_VBE_COLLECT

; Render AX as four ASCII hex digits at EDI, for the serial call markers.
; Preserves everything.
BeginProc V9xMini_Hex16
    push    eax
    push    ebx
    push    ecx
    push    edi
    mov     ebx, eax
    mov     ecx, 4
V9xMini_Hex16_Next:
    rol     bx, 4
    mov     al, bl
    and     al, 0Fh
    add     al, '0'
    cmp     al, '9'
    jbe     short V9xMini_Hex16_Store
    add     al, 'a' - '9' - 1
V9xMini_Hex16_Store:
    mov     [edi], al
    inc     edi
    dec     ecx
    jnz     short V9xMini_Hex16_Next
    pop     edi
    pop     ecx
    pop     ebx
    pop     eax
    ret
EndProc V9xMini_Hex16

; Run one buffered VBE call in V86 mode and leave the BIOS status in AX.
;
; In:  AX = VBE function (4F00h, 4F01h or 4F15h), CX = its argument,
;      BX = the client BX (4F15h's subfunction in BL; the earlier functions
;      ignore it and pass 0). Client DX is always 0 - for 4F15h that selects
;      EDID block zero, and 4F00h/4F01h ignore it.
; Out: AX = the BIOS reply, or 0 if there was no buffer to hand it.
;
; The buffer has to be addressable by the real-mode BIOS, which is the entire
; difficulty this routine exists to remove: from ring 3 the driver could get
; neither a DOS block out of the DPMI host nor a working simulated interrupt.
; Here there is no DPMI host in the way - the V86 data area is allocated by the
; VMM and the interrupt runs through nested execution.
;
; Client state is saved and restored around the call, because the client
; registers belong to whatever was running and this borrows them.
;
; EBP has to be loaded from the VM control block first. Every Client_* reference
; is an offset off EBP, and at Device_Init nothing has set EBP up - it is the
; event handlers that get it for free. The first version of this routine assumed
; otherwise and wrote the BIOS request to wherever EBP happened to point, so the
; interrupt ran with whatever registers the VM already had and every call came
; back useless. That is what "s=1829 m=0 c=0" in the boot trace meant: a buffer
; allocated fine, and not one usable answer.
BeginProc V9xMini_Vbe_Call

    cmp     V9xVbeBufSeg, 0
    jne     short V9xMini_Vbe_Call_Ready
    xor     eax, eax
    ret

V9xMini_Vbe_Call_Ready:
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi
    push    ebp

    movzx   esi, ax                     ; hold the function
    movzx   edx, cx                     ; hold its argument
    mov     V9xVbeCallBx, bx            ; hold the client BX (see above)

    ; Name the call on the wire before making it. If the BIOS never comes
    ; back, fn= and arg= are the last line of the boot and identify the
    ; killer call exactly.
    mov     eax, esi
    mov     edi, OFFSET32 V9xMiniVbeCallFnHex
    call    V9xMini_Hex16
    mov     eax, edx
    mov     edi, OFFSET32 V9xMiniVbeCallArgHex
    call    V9xMini_Hex16
    push    esi
    mov     esi, OFFSET32 V9xMiniVbeCallLine
    mov     ecx, V9xMiniVbeCallLineLength
    call    V9xMini_Serial_Write
    pop     esi

    VMMcall Get_Cur_VM_Handle           ; EBX = the VM to run this in
    mov     ebp, [ebx.CB_Client_Pointer]

    Push_Client_State
    VMMcall Begin_Nest_V86_Exec         ; V86, because this is a BIOS interrupt

    mov     [ebp.Client_AX], si
    mov     [ebp.Client_CX], dx
    mov     ax, V9xVbeCallBx
    mov     [ebp.Client_BX], ax
    mov     ax, V9xVbeCallDx
    mov     [ebp.Client_DX], ax
    mov     ax, V9xVbeBufSeg
    mov     [ebp.Client_ES], ax
    mov     [ebp.Client_DI], 0

    mov     eax, 10h
    VMMcall Exec_Int

    mov     ax, [ebp.Client_BX]         ; 4F03h's answer; the rest ignore it
    mov     V9xVbeCallRetBx, ax
    movzx   esi, [ebp.Client_AX]        ; reply, before the state is restored

    VMMcall End_Nest_Exec
    Pop_Client_State

    ; Report the reply. "ret=" arriving at all separates "hung in the BIOS"
    ; from "returned and died later".
    mov     eax, esi
    mov     edi, OFFSET32 V9xMiniVbeCallRetHex
    call    V9xMini_Hex16
    push    esi
    mov     esi, OFFSET32 V9xMiniVbeCallRetLine
    mov     ecx, V9xMiniVbeCallRetLineLength
    call    V9xMini_Serial_Write
    pop     esi

    mov     eax, esi

    pop     ebp
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    ret
EndProc V9xMini_Vbe_Call

; Read a word out of the V86 scratch at offset AX, returning it in AX.
;
; The scratch sits in the first megabyte, so its ring-0 linear address is the
; segment shifted left four - no mapping needed.
BeginProc V9xMini_Vbe_Peek_Word
    push    edx
    movzx   edx, V9xVbeBufSeg
    shl     edx, 4
    movzx   eax, ax
    add     edx, eax
    mov     ax, [edx]
    pop     edx
    ret
EndProc V9xMini_Vbe_Peek_Word

; Zero all 512 bytes before a 4F01h call. A failed BIOS call must not turn the
; preceding mode's bytes into a second record.
BeginProc V9xMini_Vbe_Clear_Scratch
    push    eax
    push    ecx
    push    edi
    movzx   edi, V9xVbeBufSeg
    shl     edi, 4
    xor     eax, eax
    mov     ecx, 128
    cld
    rep stosd
    pop     edi
    pop     ecx
    pop     eax
    ret
EndProc V9xMini_Vbe_Clear_Scratch

; Query one mode into a packed cache record.
;
; In: CX = bare VBE mode number, DX = V9X_VBE_RF_ORIGIN_*, EDI = destination.
; Out: AX=1 when a bounded record was written, AX=0 otherwise.
;
; Ring 0 performs only the cheap shape filter from the plan. Attributes, linear
; capability, layout and VRAM remain facts for the host-tested C policy; in
; particular an Attributes=0 answer is retained for contradiction diagnostics.
BeginProc V9xMini_Vbe_Query_Record
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi

    call    V9xMini_Vbe_Clear_Scratch
    mov     ax, 4F01h
    xor     bx, bx
    call    V9xMini_Vbe_Call
    cmp     ax, 004Fh
    je      short V9xMini_Vbe_Query_Record_Answered
    test    dx, V9X_VBE_RF_ORIGIN_LIST
    jz      short V9xMini_Vbe_Query_Record_Bios_Failed
    ; 014Fh is the standard's "function call failed": a VBE 1.2 BIOS's way
    ; of saying a listed mode is not available. Kept apart from every other
    ; answer, which says the walk itself is incomplete (vbe_cache.h).
    cmp     ax, 014Fh
    jne     short V9xMini_Vbe_Query_Record_Query_Failed
    or      V9xVbeStatus, V9X_VBE_ST_QUERY_UNAVAIL
    jmp     short V9xMini_Vbe_Query_Record_Bios_Failed
V9xMini_Vbe_Query_Record_Query_Failed:
    or      V9xVbeStatus, V9X_VBE_ST_QUERY_FAILED
V9xMini_Vbe_Query_Record_Bios_Failed:
    inc     V9xVbeFailed
    jmp     V9xMini_Vbe_Query_Record_Reject_Done

V9xMini_Vbe_Query_Record_Answered:
    movzx   esi, V9xVbeBufSeg
    shl     esi, 4
    cmp     word ptr [esi+18], 0        ; XResolution
    je      V9xMini_Vbe_Query_Record_Reject
    cmp     word ptr [esi+20], 0        ; YResolution
    je      V9xMini_Vbe_Query_Record_Reject
    mov     al, byte ptr [esi+25]       ; BitsPerPixel
    cmp     al, 8
    je      short V9xMini_Vbe_Query_Record_Depth_Ok
    ; 15: an ATI BIOS's 5:5:5 modes (0x110/0x113/0x116), which the 555
    ; desktop sets. Dropped here, they left that mode with no record and
    ; the tier-0 aperture check answered "minivdd-no-mode" (A8U4I5 Rage
    ; IIC, boot 457). Scanned-row admission still refuses 15 (C policy).
    cmp     al, 15
    je      short V9xMini_Vbe_Query_Record_Depth_Ok
    cmp     al, 16
    je      short V9xMini_Vbe_Query_Record_Depth_Ok
    cmp     al, 24
    je      short V9xMini_Vbe_Query_Record_Depth_Ok
    cmp     al, 32
    jne     V9xMini_Vbe_Query_Record_Reject
V9xMini_Vbe_Query_Record_Depth_Ok:
    mov     al, byte ptr [esi+27]       ; MemoryModel
    cmp     al, 4                       ; packed pixel
    je      short V9xMini_Vbe_Query_Record_Model_Ok
    cmp     al, 6                       ; direct colour
    jne     V9xMini_Vbe_Query_Record_Reject
V9xMini_Vbe_Query_Record_Model_Ok:
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    cmp     V9xHswDosTarget, 1
    jne     HswDosCacheDone
    pushad
    movzx   eax, cx
    call    V9xMini_Hsw_Dos_ModeIndex
    jc      short HswDosCacheExit
    mov     ebx, eax
    mov     eax, [esi+12h]               ; height:width from the BIOS
    rol     eax, 16
    sub     eax, 10001h                  ; Pipe A source-size encoding
    cmp     eax, V9xHswDosPipeSize[ebx*4]
    jne     short HswDosCacheExit
    cmp     byte ptr [esi+19h], 8
    jne     short HswDosCacheExit
    cmp     byte ptr [esi+1bh], 4        ; packed pixel
    jne     short HswDosCacheExit
    mov     eax, 4096                    ; 12-bit plane Y offset
    xor     edx, edx
    movzx   ecx, word ptr [esi+14h]
    div     ecx
    dec     eax                          ; VBE reports *additional* pages
    mov     edi, ebx
    shl     edi, 8
    add     edi, OFFSET32 V9xHswDosModeInfo
    push    edi
    mov     ecx, 64
    cld
    rep movsd
    pop     edi
    cmp     byte ptr [edi+1dh], al
    jbe     short HswDosBankPages
    mov     [edi+1dh], al
HswDosBankPages:
    cmp     V9xVbeCtrlVer, 0300h
    jb      short HswDosCacheReady
    cmp     byte ptr [edi+34h], al
    jbe     short HswDosLinearPages
    mov     [edi+34h], al
HswDosLinearPages:
    cmp     byte ptr [edi+35h], al
    jbe     short HswDosCacheReady
    mov     [edi+35h], al
HswDosCacheReady:
    bts     V9xHswDosModeValid, ebx
HswDosCacheExit:
    popad
HswDosCacheDone:
ENDIF
    mov     word ptr [edi+V9X_VBE_REC_MODE_NUMBER], cx
    mov     ax, word ptr [esi+0]
    mov     word ptr [edi+V9X_VBE_REC_ATTRIBUTES], ax
    mov     ax, word ptr [esi+16]
    mov     word ptr [edi+V9X_VBE_REC_BYTES_PER_LINE], ax
    mov     ax, word ptr [esi+50]
    mov     word ptr [edi+V9X_VBE_REC_LIN_BYTES], ax
    mov     ax, word ptr [esi+18]
    mov     word ptr [edi+V9X_VBE_REC_WIDTH], ax
    mov     ax, word ptr [esi+20]
    mov     word ptr [edi+V9X_VBE_REC_HEIGHT], ax
    movzx   ax, byte ptr [esi+27]
    mov     word ptr [edi+V9X_VBE_REC_MEMORY_MODEL], ax
    movzx   ax, byte ptr [esi+25]
    mov     word ptr [edi+V9X_VBE_REC_STORAGE_DEPTH], ax
    mov     word ptr [edi+V9X_VBE_REC_SIGNIF_DEPTH], 0
    mov     bx, dx
    cmp     word ptr [esi+50], 0
    je      short V9xMini_Vbe_Query_Record_No_Lin_Stride
    or      bx, V9X_VBE_RF_LIN_STRIDE
V9xMini_Vbe_Query_Record_No_Lin_Stride:
    mov     eax, dword ptr [esi+40]
    mov     dword ptr [edi+V9X_VBE_REC_PHYS_BASE], eax

    ; VBE 3 linear colour fields win when any was actually supplied. A VBE 3
    ; BIOS that leaves all eight zero falls back to the legacy set.
    cmp     V9xVbeCtrlVer, 0300h
    jb      short V9xMini_Vbe_Query_Record_Legacy_Masks
    mov     eax, dword ptr [esi+54]
    or      eax, dword ptr [esi+58]
    jz      short V9xMini_Vbe_Query_Record_Legacy_Masks
    mov     eax, dword ptr [esi+54]
    mov     dword ptr [edi+V9X_VBE_REC_RED], eax
    mov     eax, dword ptr [esi+58]
    mov     dword ptr [edi+V9X_VBE_REC_BLUE], eax
    or      bx, V9X_VBE_RF_MASKS_LINEAR
    jmp     short V9xMini_Vbe_Query_Record_Masks_Done
V9xMini_Vbe_Query_Record_Legacy_Masks:
    mov     eax, dword ptr [esi+31]
    mov     dword ptr [edi+V9X_VBE_REC_RED], eax
    mov     eax, dword ptr [esi+35]
    mov     dword ptr [edi+V9X_VBE_REC_BLUE], eax
    or      bx, V9X_VBE_RF_MASKS_LEGACY
V9xMini_Vbe_Query_Record_Masks_Done:
    mov     word ptr [edi+V9X_VBE_REC_FLAGS], bx

    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    mov     ax, 1
    ret

V9xMini_Vbe_Query_Record_Reject:
    inc     V9xVbeFailed
V9xMini_Vbe_Query_Record_Reject_Done:
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    xor     ax, ax
    ret
EndProc V9xMini_Vbe_Query_Record

IFDEF V9X_VBE_MODE_SWEEP
; Set each listed mode the query pass could not describe, and ask again.
;
; VBE lets a BIOS answer 4F01h with the mode-supported bit clear for a mode
; that is in its table but not available in the current hardware
; configuration. Pineview does exactly that for all eighteen of its OEM
; numbers, including whichever one the panel's own EDID is asking for
; (docs\decisions\2026-08-28-pineview-vbe-mode-list.md). Some BIOSes will
; describe such a mode once it is the active one, so this sets it and asks
; again; a record that comes back usable goes into the same cache as any
; other and the host-tested admit rules judge it on its content.
;
; The cost is stated plainly. 4F02h is a heavier call than the collection's
; 4F00h and 4F01h, it runs the real BIOS at Device_Init with no timeout, and
; it changes the display mid-boot. That is why it is assembled in rather than
; always on. Every attempt is named on the wire by V9xMini_Vbe_Call before it
; is made, so a boot that dies names the mode that killed it.
;
; The entry mode is captured with 4F03h first and put back at the end. A BIOS
; that will not say what mode it is in is not swept at all: without that
; answer there is nothing to restore to.
BeginProc V9xMini_Vbe_Sweep
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi

    or      V9xVbeStatus, V9X_VBE_ST_SWEEP_RAN

    mov     ax, 4F03h
    xor     bx, bx
    xor     cx, cx
    call    V9xMini_Vbe_Call
    cmp     ax, 004Fh
    jne     V9xMini_Vbe_Sweep_Done
    mov     ax, V9xVbeCallRetBx
    mov     V9xVbeEntryMode, ax

    xor     edi, edi                    ; staged-list index
V9xMini_Vbe_Sweep_Next:
    cmp     di, V9xVbeListed
    jae     V9xMini_Vbe_Sweep_Restore
    cmp     V9xVbeSwept, V9X_STAGE1_SWEEP_MAX
    jae     V9xMini_Vbe_Sweep_Restore
    cmp     V9xVbeCached, V9X_VBE_CACHE_MAX
    jae     V9xMini_Vbe_Sweep_Restore

    mov     cx, V9xVbeListStage[edi*2]

    ; A mode this list already appeared at was tried on its first appearance.
    xor     ebx, ebx
V9xMini_Vbe_Sweep_Duplicate_Next:
    cmp     ebx, edi
    jae     short V9xMini_Vbe_Sweep_Cached_Check
    cmp     cx, V9xVbeListStage[ebx*2]
    je      V9xMini_Vbe_Sweep_Skip
    inc     ebx
    jmp     short V9xMini_Vbe_Sweep_Duplicate_Next

    ; A mode the query pass described needs no setting to describe it.
V9xMini_Vbe_Sweep_Cached_Check:
    movzx   edx, V9xVbeCached
    mov     esi, OFFSET32 V9xVbeCache
V9xMini_Vbe_Sweep_Cached_Find:
    test    edx, edx
    jz      short V9xMini_Vbe_Sweep_Set
    cmp     word ptr [esi+V9X_VBE_REC_MODE_NUMBER], cx
    je      V9xMini_Vbe_Sweep_Skip
    add     esi, V9X_VBE_REC_BYTES
    dec     edx
    jmp     short V9xMini_Vbe_Sweep_Cached_Find

V9xMini_Vbe_Sweep_Set:
    inc     V9xVbeSwept
    mov     bx, cx
    or      bx, 0C000h                  ; linear framebuffer, do not clear
    mov     ax, 4F02h
    push    ecx
    xor     cx, cx
    call    V9xMini_Vbe_Call
    pop     ecx
    cmp     ax, 004Fh
    jne     short V9xMini_Vbe_Sweep_Skip

    movzx   eax, V9xVbeCached
    shl     eax, V9X_VBE_REC_SHIFT
    add     eax, OFFSET32 V9xVbeCache
    push    edi
    mov     edi, eax
    mov     dx, V9X_VBE_RF_ORIGIN_SWEEP
    inc     V9xVbeQueried
    call    V9xMini_Vbe_Query_Record
    pop     edi
    or      ax, ax
    jz      short V9xMini_Vbe_Sweep_Skip
    inc     V9xVbeCached

V9xMini_Vbe_Sweep_Skip:
    inc     edi
    jmp     V9xMini_Vbe_Sweep_Next

V9xMini_Vbe_Sweep_Restore:
    mov     bx, V9xVbeEntryMode
    mov     ax, 4F02h
    xor     cx, cx
    call    V9xMini_Vbe_Call
    cmp     ax, 004Fh
    je      short V9xMini_Vbe_Sweep_Done
    or      V9xVbeStatus, V9X_VBE_ST_SWEEP_UNRESTORED

V9xMini_Vbe_Sweep_Done:
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    ret
EndProc V9xMini_Vbe_Sweep
ENDIF

; Collect 4F00h, stage its complete bounded VideoModePtr list before any 4F01h
; can overwrite the controller block, then fill the dynamic and rescue caches.
; Nothing here is fatal: every failure leaves the static family table intact.
BeginProc V9xMini_Vbe_Collect

    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi

    mov     esi, OFFSET32 V9xMiniVbeStartLine
    mov     ecx, V9xMiniVbeStartLineLength
    call    V9xMini_Serial_Write

    ; 512 bytes is what 4F00h may write. VMM_ICODE only, hence init.
    ; Paragraph alignment because the shr below must be exact: a byte-aligned
    ; block truncates to a segment that starts before the allocation, skewing
    ; every peek and letting the stamp and the BIOS write outside it.
    ; Zero-init so a BIOS that answers 004Fh without writing cannot leave
    ; stale bytes to be read back as answers.
    VMMcall _Allocate_Global_V86_Data_Area, <512, GVDAParaAlign + GVDAZeroInit>
    test    eax, eax
    jz      V9xMini_Vbe_Collect_Done
    mov     edx, eax                    ; keep the ring-0 linear for the stamp
    shr     eax, 4                      ; paragraph-aligned first MiB -> segment
    mov     V9xVbeBufSeg, ax

    ; 4F00h. Stamp "VBE2" first so a 2.0-aware BIOS fills in the longer block.
    mov     dword ptr [edx], 32454256h  ; 'VBE2'
    mov     ax, 4F00h
    xor     bx, bx
    xor     cx, cx
    call    V9xMini_Vbe_Call
    cmp     ax, 004Fh
    jne     V9xMini_Vbe_Collect_Done

    ; Accept only a real VESA 1.2-or-later answer, matching vbe_parse.c: 1.2 is
    ; the first version whose ModeInfoBlock is complete. The 16-bit side decides
    ; per family whether a 1.x controller may be used
    ; (v9x_vbe_controller_scan_usable).
    mov     ax, 0
    call    V9xMini_Vbe_Peek_Word
    cmp     ax, 4556h                   ; 'EV' - first half of "VESA"
    jne     V9xMini_Vbe_Collect_Done
    mov     ax, 2
    call    V9xMini_Vbe_Peek_Word
    cmp     ax, 4153h                   ; 'SA' - second half of "VESA"
    jne     V9xMini_Vbe_Collect_Done
    mov     ax, 4
    call    V9xMini_Vbe_Peek_Word
    cmp     ax, 0102h
    jb      V9xMini_Vbe_Collect_Done
    mov     V9xVbeCtrlVer, ax
    mov     ax, 18
    call    V9xMini_Vbe_Peek_Word
    test    ax, ax
    jz      V9xMini_Vbe_Collect_Done
    mov     V9xVbeCtrl64K, ax
    mov     V9xVbeCtrlValid, 1
    or      V9xVbeStatus, V9X_VBE_ST_CTRL_VALID
    mov     eax, dword ptr [edx+10]
    mov     V9xVbeCtrlCaps, eax
    mov     ax, word ptr [edx+20]
    mov     V9xVbeCtrlOemRev, ax

    ; Resolve VideoModePtr as segment:offset and reject any word that would
    ; cross the first-megabyte boundary. Null and unreachable pointers are
    ; diagnostics, not invitations to query the rescue list as enumeration.
    movzx   eax, word ptr [edx+16]      ; segment
    movzx   esi, word ptr [edx+14]      ; offset
    mov     V9xVbeListSeg, ax
    mov     V9xVbeListOff, si
    mov     ebx, eax
    or      ebx, esi
    jz      V9xMini_Vbe_Collect_List_Unreached
    shl     eax, 4
    add     esi, eax
    movzx   ebx, V9xVbeBufSeg
    shl     ebx, 4
    cmp     esi, ebx
    jb      short V9xMini_Vbe_Collect_List_Classified
    add     ebx, 512
    cmp     esi, ebx
    jae     short V9xMini_Vbe_Collect_List_Classified
    mov     V9xVbeListSelf, 1
V9xMini_Vbe_Collect_List_Classified:
    xor     edi, edi
V9xMini_Vbe_Collect_Stage_Next:
    cmp     edi, V9X_VBE_MODE_LIST_MAX
    jae     V9xMini_Vbe_Collect_List_Overflow
    cmp     esi, 000ffffeh
    ja      V9xMini_Vbe_Collect_List_Unreached
    mov     ax, word ptr [esi]
    cmp     ax, 0ffffh
    je      V9xMini_Vbe_Collect_List_Terminated
    test    ax, 0c000h
    jnz     V9xMini_Vbe_Collect_List_Flagged
    mov     V9xVbeListStage[edi*2], ax
    inc     edi
    inc     V9xVbeListed
    add     esi, 2
    jmp     V9xMini_Vbe_Collect_Stage_Next

V9xMini_Vbe_Collect_List_Unreached:
    or      V9xVbeStatus, V9X_VBE_ST_LIST_UNREACHED
    jmp     V9xMini_Vbe_Collect_Probes
V9xMini_Vbe_Collect_List_Overflow:
    or      V9xVbeStatus, V9X_VBE_ST_LIST_OVERFLOW
    jmp     V9xMini_Vbe_Collect_Probes
V9xMini_Vbe_Collect_List_Flagged:
    or      V9xVbeStatus, V9X_VBE_ST_LIST_FLAGGED
    jmp     V9xMini_Vbe_Collect_Probes
V9xMini_Vbe_Collect_List_Terminated:
    or      V9xVbeStatus, V9X_VBE_ST_LIST_TERM + V9X_VBE_ST_LIST_VALID

    ; The slot filled above, when its record names its modes. The HD 4600's
    ; BIOS answers 4F01h and 4F02h for a slot but never lists one: its list
    ; is fixed (docs\decisions\2026-12-23-hd4600-vbios-modes.md). Only these
    ; three are asked about: a blank slot answers 014Fh, which would mark the
    ; whole scan incomplete.
    mov     eax, V9xVbiosSlotMode
    test    eax, eax
    jz      short V9xMini_Vbe_Collect_Slots_Done
    mov     ecx, 3
V9xMini_Vbe_Collect_Slot_Next:
    cmp     edi, V9X_VBE_MODE_LIST_MAX
    jae     short V9xMini_Vbe_Collect_Slots_Done
    mov     V9xVbeListStage[edi*2], ax
    inc     edi
    inc     V9xVbeListed
    inc     eax
    dec     ecx
    jnz     short V9xMini_Vbe_Collect_Slot_Next
V9xMini_Vbe_Collect_Slots_Done:

    xor     edi, edi                   ; staged-list index
V9xMini_Vbe_Collect_List_Next:
    cmp     di, V9xVbeListed
    jae     V9xMini_Vbe_Collect_Probes
    cmp     V9xVbeQueried, V9X_STAGE1_QUERY_MAX
    jae     V9xMini_Vbe_Collect_Query_Limit
    cmp     V9xVbeCached, V9X_VBE_CACHE_MAX
    jae     V9xMini_Vbe_Collect_Cache_Full

    ; Duplicate mode numbers are ignored after their first appearance.
    xor     ebx, ebx
    mov     ax, V9xVbeListStage[edi*2]
V9xMini_Vbe_Collect_Duplicate_Next:
    cmp     ebx, edi
    jae     short V9xMini_Vbe_Collect_Query_List_Mode
    cmp     ax, V9xVbeListStage[ebx*2]
    je      V9xMini_Vbe_Collect_List_Skip
    inc     ebx
    jmp     short V9xMini_Vbe_Collect_Duplicate_Next

V9xMini_Vbe_Collect_Query_List_Mode:
    mov     cx, ax
    movzx   eax, V9xVbeCached
    shl     eax, V9X_VBE_REC_SHIFT
    add     eax, OFFSET32 V9xVbeCache
    push    edi
    mov     edi, eax
    mov     dx, V9X_VBE_RF_ORIGIN_LIST
    inc     V9xVbeQueried
    call    V9xMini_Vbe_Query_Record
    pop     edi
    or      ax, ax
    jz      short V9xMini_Vbe_Collect_List_Skip
    inc     V9xVbeCached
V9xMini_Vbe_Collect_List_Skip:
    inc     edi
    jmp     V9xMini_Vbe_Collect_List_Next

V9xMini_Vbe_Collect_Query_Limit:
    or      V9xVbeStatus, V9X_VBE_ST_QUERY_LIMIT
    mov     ax, V9xVbeListed
    sub     ax, di
    add     V9xVbeOverflow, ax
    jmp     short V9xMini_Vbe_Collect_Probes
V9xMini_Vbe_Collect_Cache_Full:
    or      V9xVbeStatus, V9X_VBE_ST_CACHE_FULL
    mov     ax, V9xVbeListed
    sub     ax, di
    add     V9xVbeOverflow, ax

V9xMini_Vbe_Collect_Probes:
    xor     esi, esi
V9xMini_Vbe_Collect_Probe_Next:
    cmp     esi, V9xVbeProbeCount
    jae     V9xMini_Vbe_Collect_Edid
    mov     cx, V9xVbeProbeList[esi*2]

    ; A list-derived answer already satisfies by-mode lookup.
    movzx   edx, V9xVbeCached
    mov     edi, OFFSET32 V9xVbeCache
V9xMini_Vbe_Collect_Probe_Find:
    test    edx, edx
    jz      short V9xMini_Vbe_Collect_Probe_Query
    cmp     word ptr [edi+V9X_VBE_REC_MODE_NUMBER], cx
    je      short V9xMini_Vbe_Collect_Probe_Skip
    add     edi, V9X_VBE_REC_BYTES
    dec     edx
    jmp     short V9xMini_Vbe_Collect_Probe_Find

V9xMini_Vbe_Collect_Probe_Query:
    movzx   eax, V9xVbeProbed
    shl     eax, V9X_VBE_REC_SHIFT
    add     eax, OFFSET32 V9xVbeProbeCache
    mov     edi, eax
    mov     dx, V9X_VBE_RF_ORIGIN_PROBE
    call    V9xMini_Vbe_Query_Record
    or      ax, ax
    jz      short V9xMini_Vbe_Collect_Probe_Skip
    inc     V9xVbeProbed
V9xMini_Vbe_Collect_Probe_Skip:
    inc     esi
    jmp     V9xMini_Vbe_Collect_Probe_Next

; EDID block 0 through 4F15h, after mode collection so a hung DDC read cannot
; cost the mode table. DDC failure is non-fatal and never changes mode-scan
; validity: the three EDID status bits are the whole story.
;
; BL=00h asks whether DDC is supported at all; a BIOS that refuses it gets
; the no-DDC bit and no read attempt. BL=01h reads block CX=0 into ES:DI -
; the same 512-byte scratch, cleared first so a lying BIOS that answers 004Fh
; without writing produces 128 zero bytes, which the host-tested parser
; refuses on the header. Client DX is zero (block zero) by V9xMini_Vbe_Call.
V9xMini_Vbe_Collect_Edid:
    mov     ax, 4F15h
    xor     bx, bx                      ; BL=00h: DDC capability probe
    xor     cx, cx
    call    V9xMini_Vbe_Call
    cmp     ax, 004Fh
    je      short V9xMini_Vbe_Collect_Edid_Read
    or      V9xVbeStatus, V9X_VBE_ST_EDID_NO_DDC
    jmp     V9xMini_Vbe_Collect_Done

V9xMini_Vbe_Collect_Edid_Read:
    call    V9xMini_Vbe_Clear_Scratch
    mov     ax, 4F15h
    mov     bx, 1                       ; BL=01h: read EDID
    xor     cx, cx                      ; controller unit 0
    call    V9xMini_Vbe_Call
    cmp     ax, 004Fh
    je      short V9xMini_Vbe_Collect_Edid_Copy
    or      V9xVbeStatus, V9X_VBE_ST_EDID_FAILED
    jmp     V9xMini_Vbe_Collect_Done

V9xMini_Vbe_Collect_Edid_Copy:
    movzx   esi, V9xVbeBufSeg
    shl     esi, 4
    mov     edi, OFFSET32 V9xVbeEdid
    mov     ecx, V9X_VBE_EDID_BYTES / 4
    cld
    rep movsd
    or      V9xVbeStatus, V9X_VBE_ST_EDID_VALID

    ; Block 1, when block 0 counts an extension (byte 126, EDID 1.3
    ; section 3.12). Same scratch, cleared first; DX names the block. A
    ; refusal costs nothing but block 1: block 0 stays valid. Its content
    ; is judged by the host-tested parser (display_audio.c), not here.
    cmp     V9xVbeEdid[V9X_VBE_EDID_EXT_COUNT], 0
    je      short V9xMini_Vbe_Collect_Edid_Done
    call    V9xMini_Vbe_Clear_Scratch
    mov     V9xVbeCallDx, 1
    mov     ax, 4F15h
    mov     bx, 1                       ; BL=01h: read EDID
    xor     cx, cx                      ; controller unit 0
    call    V9xMini_Vbe_Call
    mov     V9xVbeCallDx, 0
    cmp     ax, 004Fh
    jne     short V9xMini_Vbe_Collect_Edid_Done
    movzx   esi, V9xVbeBufSeg
    shl     esi, 4
    mov     edi, OFFSET32 V9xVbeEdidExt
    mov     ecx, V9X_VBE_EDID_BYTES / 4
    cld
    rep movsd
    mov     V9xVbeEdidExtValid, 1
V9xMini_Vbe_Collect_Edid_Done:

IFDEF V9X_VBE_MODE_SWEEP
    ; Last, and only on the path where the list was trustworthy: a sweep over
    ; a list that could not be walked would be setting arbitrary numbers.
    call    V9xMini_Vbe_Sweep
ENDIF

V9xMini_Vbe_Collect_Done:
    mov     ax, V9xVbeListSeg
    mov     edi, OFFSET32 V9xMiniVbeStatusPtrSegHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeListOff
    mov     edi, OFFSET32 V9xMiniVbeStatusPtrOffHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeListSelf
    mov     edi, OFFSET32 V9xMiniVbeStatusPtrSelfHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeListed
    mov     edi, OFFSET32 V9xMiniVbeStatusListedHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeQueried
    mov     edi, OFFSET32 V9xMiniVbeStatusQueriedHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeCached
    mov     edi, OFFSET32 V9xMiniVbeStatusCachedHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeFailed
    mov     edi, OFFSET32 V9xMiniVbeStatusFailedHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeOverflow
    mov     edi, OFFSET32 V9xMiniVbeStatusOverflowHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeProbed
    mov     edi, OFFSET32 V9xMiniVbeStatusProbedHex
    call    V9xMini_Hex16
    mov     ax, V9xVbeStatus
    mov     edi, OFFSET32 V9xMiniVbeStatusFlagsHex
    call    V9xMini_Hex16
    mov     esi, OFFSET32 V9xMiniVbeStatusLine
    mov     ecx, V9xMiniVbeStatusLineLength
    call    V9xMini_Serial_Write
    mov     esi, OFFSET32 V9xMiniVbeDoneLine
    mov     ecx, V9xMiniVbeDoneLineLength
    call    V9xMini_Serial_Write
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    ret
EndProc V9xMini_Vbe_Collect

ENDIF ; IFNDEF V9X_NO_VBE_COLLECT

public MiniVDD_Dynamic_Init
; Establish what the CPU admits to, then read the memory-type registers.
;
; Reads only. Nothing here writes an MTRR: Stage A of
; docs\plans\tier0-quality.md deliberately stops at reporting, because the
; rules that would decide a write are host-tested C and their answers have to
; be seen to be right on real machines before any of them acts. A wrong rule
; that has already written shows up as corruption somewhere else entirely.
;
; Each step is the licence for the next, and the ordering is a safety property:
; CPUID is an invalid opcode without the EFLAGS.ID test, RDMSR is one without
; the MSR feature bit, and the MTRR registers exist only when the MTRR bit is
; set. The serial markers bracket the reads for the same reason the vbe-call
; markers bracket a BIOS call - if a CPU whose CPUID claims MTRR still faults
; on RDMSR, a capture names the step instead of leaving a silent boot hang.
;
; Deliberately outside the V9X_NO_VBE_COLLECT gate: that gate is about nested
; BIOS calls, and none of this is one. Every family gets the diagnostics.
BeginProc V9xMini_Mtrr_Inspect
    pushad

    ; EFLAGS.ID (bit 21) will not toggle on a CPU without CPUID.
    pushfd
    pop     eax
    mov     ecx, eax
    xor     eax, 200000h
    push    eax
    popfd
    pushfd
    pop     eax
    push    ecx
    popfd                               ; restore the caller's EFLAGS
    xor     eax, ecx
    test    eax, 200000h
    jz      V9xMini_Mtrr_Done
    or      V9xMtrrFlags, V9X_MTRR_CPU_CPUID

    xor     eax, eax
    cpuid
    test    eax, eax
    jz      V9xMini_Mtrr_Done           ; leaf 1 does not exist
    mov     eax, 1
    cpuid
    test    edx, 20h                    ; MSR
    jz      short V9xMini_Mtrr_No_Msr
    or      V9xMtrrFlags, V9X_MTRR_CPU_MSR
V9xMini_Mtrr_No_Msr:
    test    edx, 1000h                  ; MTRR
    jz      short V9xMini_Mtrr_No_Mtrr
    or      V9xMtrrFlags, V9X_MTRR_CPU_MTRR
V9xMini_Mtrr_No_Mtrr:
    test    edx, 2000h                  ; PGE, which a Stage B write sequence
    jz      short V9xMini_Mtrr_No_Pge   ; would need before touching CR4
    or      V9xMtrrFlags, V9X_MTRR_CPU_PGE
V9xMini_Mtrr_No_Pge:
    test    edx, 1000000h               ; FXSR: CR4.OSFXSR exists
    jz      short V9xMini_Mtrr_No_Fxsr
    mov     eax, cr4
    test    eax, 200h                   ; OSFXSR: Windows turned SSE on
    jz      short V9xMini_Mtrr_No_Fxsr
    or      V9xMtrrFlags, V9X_MTRR_CPU_OSFXSR
V9xMini_Mtrr_No_Fxsr:

    ; Both bits, or no MSR is read at all.
    mov     ax, V9xMtrrFlags
    and     ax, V9X_MTRR_CPU_MSR OR V9X_MTRR_CPU_MTRR
    cmp     ax, V9X_MTRR_CPU_MSR OR V9X_MTRR_CPU_MTRR
    jne     V9xMini_Mtrr_Done

    mov     esi, OFFSET32 V9xMiniMtrrReadLine
    mov     ecx, V9xMiniMtrrReadLineLength
    call    V9xMini_Serial_Write

    mov     ecx, 0FEh                   ; IA32_MTRRCAP
    rdmsr
    mov     V9xMtrrCap, eax
    mov     ecx, 2FFh                   ; IA32_MTRR_DEF_TYPE
    rdmsr
    mov     V9xMtrrDefType, eax

    mov     eax, V9xMtrrCap
    and     eax, 0FFh                   ; VCNT
    cmp     eax, V9X_MTRR_RANGE_MAX
    jbe     short V9xMini_Mtrr_Count_Ok
    mov     eax, V9X_MTRR_RANGE_MAX
V9xMini_Mtrr_Count_Ok:
    mov     V9xMtrrCount, ax

    xor     esi, esi
V9xMini_Mtrr_Pair:
    cmp     si, V9xMtrrCount
    jae     short V9xMini_Mtrr_Read_Done
    mov     ecx, 200h                   ; IA32_MTRR_PHYSBASEn
    lea     ecx, [ecx+esi*2]
    rdmsr
    mov     V9xMtrrBase[esi*4], eax
    test    edx, edx
    jz      short V9xMini_Mtrr_Base_Low
    bts     word ptr V9xMtrrHigh, si    ; the range starts above 4 GiB
V9xMini_Mtrr_Base_Low:
    mov     ecx, 201h                   ; IA32_MTRR_PHYSMASKn
    lea     ecx, [ecx+esi*2]
    rdmsr
    mov     V9xMtrrMask[esi*4], eax
    inc     esi
    jmp     short V9xMini_Mtrr_Pair

V9xMini_Mtrr_Read_Done:
    mov     esi, OFFSET32 V9xMiniMtrrDoneLine
    mov     ecx, V9xMiniMtrrDoneLineLength
    call    V9xMini_Serial_Write

V9xMini_Mtrr_Done:
    popad
    ret
EndProc V9xMini_Mtrr_Inspect

IFDEF V9X_NO_SCREEN_SWITCH
; Refuse to switch a DOS box to full screen at all.
;
; Not a workaround invented here: the Windows 98 DDK's own XGA mini-VDD does
; exactly this, and says why - "The XGA's HiRes screen cannot be reliably
; saved and restored if we're in a VESA mode ... So.... we disallow switching
; away from any VESA HiRes mode DOS box." Tier-0 is in that position by
; construction. It drives an unknown chip through its VESA BIOS, has no
; register-level backend to save and restore state with, and on the GMA 950
; the BIOS mode set that would return the adapter to text hangs the machine -
; measured from every mode the panel offers, and again with the driver issuing
; the mode set itself.
;
; Entry per MINIVDD: EAX = -1 in a VESA mode, EBX = the VM being switched away
; from, ECX = the mode number. Exit: CY prohibits the switch, NC allows it.
;
; Refused unconditionally rather than on EAX, deliberately: this build's job is
; to establish whether refusing prevents the hang at all. Whether the main VDD
; reports a driver-set linear-framebuffer mode as "a VESA mode" is exactly the
; kind of assumption that has been wrong twice on this round trip, so it is not
; assumed here. Narrowing the condition is the next build's problem, and only
; worth having if this one works.
BeginProc MiniVDD_CheckScreenSwitchOK
    stc
    ret
EndProc MiniVDD_CheckScreenSwitchOK
ENDIF

IFDEF V9X_VGA_RETURN
; Differential build for docs\issues\2026-08-28-dos-box-entry-hang-gma950.md:
; return the adapter to standard VGA ourselves, before the main VDD tries.
;
; A full-screen DOS box hangs that machine from every Velocity9x mode measured
; - 1024x576 at 32 and 16bpp and 640x480 at 8bpp - while a windowed box is
; clean and the stock VGA driver survives the same transition. The one
; structural difference is that we are sitting in a VESA linear-framebuffer
; mode the main VDD did not set and knows nothing about.
;
; What this is NOT: a way to stop the main VDD doing its own work. These
; callbacks are additive, not overriding - the DDK's own mini-VDDs just `ret`
; from them and the VDD proceeds regardless. Hooking them with no-ops would
; measure nothing, which is what the first draft of this experiment would have
; done.
;
; What it is: the job MINIVDD's PreHiResToVGA comment actually asks for -
; "if your hardware does not return to a standard VGA mode via a call to
; INT 10H, function 0, make sure to do whatever it takes to restore your
; hardware to a standard VGA mode at this time". So set mode 3 through the
; BIOS here, from a point where nothing else is mid-transition.
;
; Reading the outcome: if the hang goes, the main VDD's own route out of an
; LFB mode was the wedge and getting there first avoids it. If it still hangs,
; a BIOS mode set from VxD context is the wedge whoever issues it, and the
; next build has to leave the BIOS out of the path entirely.
;
; Exec_Int runs the real video BIOS with no timeout, exactly as the mode sweep
; does. This build can hang a machine that did not hang before.
BeginProc MiniVDD_PreHiResToVGA
    pushfd
    pushad

    mov     ax, 0003h                   ; INT 10h AH=00h, AL=03h: 80x25 text
    xor     bx, bx
    xor     cx, cx
    call    V9xMini_Vbe_Call

    popad
    popfd
    ret
EndProc MiniVDD_PreHiResToVGA
ENDIF

IFDEF V9X_SCREEN_SWITCH_HOOKS
; Observer hooks for docs\issues\2026-08-28-dos-box-entry-hang-gma950.md, so
; the DOS-box round trip can be watched from the VxD side instead of inferred.
;
; The display driver's own nine-point trace writes nothing on this path and
; neither does the serial log, which says the driver is never entered - but not
; whether the main VDD got as far as intending to. These five callbacks are the
; VDD's own narration of the round trip.
;
; They are notifications, which is what licenses a body that only observes:
; MINIVDD documents PRE_HIRES_TO_VGA, POST_HIRES_TO_VGA, PRE_VGA_TO_HIRES and
; POST_VGA_TO_HIRES as "we are notified", with "Exit: Nothing assumed", and
; CHECK_SCREEN_SWITCH_OK as carry-prohibits / no-carry-allows, so a CLC is the
; same answer as not hooking it at all.
;
; Two variants, because the first one changed the outcome. With the serial
; writes in (-ScreenSwitchTrace) the box never reaches full screen at all and
; the Win16 side wedges, twice out of two, and not one byte is emitted - while
; the plain mini-VDD on the same guest and the same serial device goes full
; screen cleanly. Two mechanisms fit that: a dispatch entry in one of these
; slots changing the main VDD's path, or V9xMini_Serial_Write's raw port I/O on
; 0x3F8-0x3FB deadlocking because it runs inside a callback belonging to the VM
; being switched, whose COM1 the VCD is virtualising. -ScreenSwitchQuiet
; assembles the same hooks with the writes omitted, so the outcome alone
; separates them: a round trip that behaves like the plain build means hooking
; is free and the serial write was the wedge, which would in turn mean a hook
; is a legitimate place to put a repair.
;
; The one measurement already in hand: -NoScreenSwitch installs a single
; refusing hook on CHECK_SCREEN_SWITCH_OK, and the box goes full screen anyway
; with the agent healthy. So the main VDD does not consult that callback on
; this path, and whatever the trace build broke was one of the other four.
;
; What is deliberately NOT hooked: SAVE_REGISTERS and RESTORE_REGISTERS. Those
; are work, not narration - hooking them tells the main VDD the mini-VDD will
; save and restore the state itself, and an observer that only traced would
; destroy exactly the state this round trip is failing to bring back.
;
; Fixed strings only: V9xMini_Hex16 is in ICODE, discarded after init, and
; these run long afterwards.
BeginProc MiniVDD_TraceCheckScreenSwitchOK
IFDEF V9X_SCREEN_SWITCH_TRACE
    pushfd
    pushad

    mov     esi, OFFSET32 V9xMiniSsCheckLine
    mov     ecx, V9xMiniSsCheckLineLength
    call    V9xMini_Serial_Write

    popad
    popfd
ENDIF
    clc                                 ; allow the switch, as no hook does
    ret
EndProc MiniVDD_TraceCheckScreenSwitchOK

BeginProc MiniVDD_TracePreHiResToVGA
IFDEF V9X_SCREEN_SWITCH_TRACE
    pushfd
    pushad

    mov     esi, OFFSET32 V9xMiniSsPreToVgaLine
    mov     ecx, V9xMiniSsPreToVgaLineLength
    call    V9xMini_Serial_Write

    popad
    popfd
ENDIF
    ret
EndProc MiniVDD_TracePreHiResToVGA

BeginProc MiniVDD_TracePostHiResToVGA
IFDEF V9X_SCREEN_SWITCH_TRACE
    pushfd
    pushad

    mov     esi, OFFSET32 V9xMiniSsPostToVgaLine
    mov     ecx, V9xMiniSsPostToVgaLineLength
    call    V9xMini_Serial_Write

    popad
    popfd
ENDIF
    ret
EndProc MiniVDD_TracePostHiResToVGA

BeginProc MiniVDD_TracePreVGAToHiRes
IFDEF V9X_SCREEN_SWITCH_TRACE
    pushfd
    pushad

    mov     esi, OFFSET32 V9xMiniSsPreToHiResLine
    mov     ecx, V9xMiniSsPreToHiResLineLength
    call    V9xMini_Serial_Write

    popad
    popfd
ENDIF
    ret
EndProc MiniVDD_TracePreVGAToHiRes

BeginProc MiniVDD_TracePostVGAToHiRes
IFDEF V9X_SCREEN_SWITCH_TRACE
    pushfd
    pushad

    mov     esi, OFFSET32 V9xMiniSsPostToHiResLine
    mov     ecx, V9xMiniSsPostToHiResLineLength
    call    V9xMini_Serial_Write

    popad
    popfd
ENDIF
    ret
EndProc MiniVDD_TracePostVGAToHiRes
ENDIF

; ---------------------------------------------------------------------------
; The Intel panel-mode patch: write the panel's timing into the video BIOS's
; panel slot in shadow RAM, before V9xMini_Vbe_Collect reads the mode list.
;
; Mechanism only. Which bytes go where is the 16-bit driver's decision,
; planned in host-tested C (src\common\vbios_panel.c) from the ROM and the
; EDID at an earlier Enable and stored in SYSTEM.INI [Velocity9x]
; VbiosPanelPatch as "OOOO PP MM " + 18 old bytes + " " + 18 new bytes, in
; hex. A blank slot (GitHub issue 46's Acer) also gets VbiosPanelHeader, the
; same with 8 bytes, applied only after the descriptor went in, so a header
; never names a size over a timing that was refused. Each record is applied
; only while the ROM still holds its old bytes, so a
; different BIOS, a different panel or a record from another machine changes
; nothing. Shadow RAM is unlocked through the one PAM half the record names
; (0:0.0 config 91h or 92h, or 81h or 82h on Ivy Bridge and Haswell; bits
; 03h or 30h), written, flushed, read back, and the PAM register is restored to the
; value it had. On an AMD processor the record names the processor's own
; register for the page instead (V9xMini_Vbios_Amd_Write).
;
; Device_Init only, ring 0, before any VM can run the BIOS. Never fails the
; init.
V9X_VBIOS_ROM_PHYS     equ 0C0000h
V9X_VBIOS_ROM_BYTES    equ 10000h
V9X_VBIOS_DTD_BYTES    equ 18
V9X_VBIOS_HEADER_BYTES equ 8
V9X_VBIOS_TIMING_BYTES equ 20           ; atom_vesa.h V9X_ATOM_VESA_PATCH_BYTES
V9X_VBIOS_WIDE_BYTES   equ 26           ; atom_vesa.h V9X_ATOM_VESA_DTD_PATCH_BYTES
V9X_VBIOS_LIMIT_BYTES  equ 2            ; atom_vesa.h V9X_ATOM_VESA_LIMIT_BYTES
V9X_VBIOS_NV_PITCH_BYTES equ 2          ; nv_vbios.h V9X_NV_VBIOS_PITCH_BYTES
V9X_VBIOS_NV_CRTC_BYTES equ 17          ; nv_vbios.h V9X_NV_VBIOS_CRTC_BYTES
V9X_VBIOS_NV_SIZE_BYTES equ 8           ; nv_vbios.h V9X_NV_VBIOS_SIZE_BYTES
V9X_VBIOS_RECORD_BYTES equ 116          ; the longest: 12 + 4 x 26
V9X_VBIOS_PAM_LOW      equ 91h
V9X_VBIOS_PAM_HIGH     equ 92h
V9X_VBIOS_PAM_LOW_G7   equ 81h          ; vbios_panel.h V9X_VBIOS_PAM1_GEN7
V9X_VBIOS_PAM_HIGH_G7  equ 82h
V9X_VBIOS_SLOT_FIRST   equ 160h         ; the panel slots' VBE numbers
V9X_VBIOS_SLOT_LAST    equ 171h
V9X_VBIOS_RW_LOW       equ 03h
V9X_VBIOS_RW_HIGH      equ 30h
; On an AMD processor the record's PP and MM are the processor's instead
; (atom_vesa.h v9x_atom_vesa_lock): the low byte of the fixed-range MTRR, 268h
; for C0000h-C7FFFh or 269h for C8000h-CFFFFh, and its RdMem and WrMem bits.
V9X_VBIOS_AMD_LOW      equ 68h
V9X_VBIOS_AMD_HIGH     equ 69h
V9X_VBIOS_AMD_RW       equ 18h
V9X_VBIOS_AMD_RDMEM    equ 10h
V9X_VBIOS_AMD_WRMEM    equ 08h
V9X_VBIOS_AMD_EXT_LAST equ 7            ; family 0Fh + 7 = 16h
V9X_VBIOS_AMD_SYSCFG   equ 0C0010010h
V9X_VBIOS_AMD_FIX_DRAM equ 40000h       ; MtrrFixDramEn
V9X_VBIOS_AMD_FIX_MODIFY equ 80000h     ; MtrrFixDramModEn
V9X_PCI_HOST_BRIDGE    equ 80000000h    ; bus 0, device 0, function 0
V9X_VBIOS_VENDOR_INTEL equ 8086h
V9X_VBIOS_CONFIG_ADDRESS equ 0cf8h      ; PCI configuration mechanism 1
V9X_VBIOS_CONFIG_DATA    equ 0cfch

; Configuration cycles for the patch. V9xMini_Pci_Read and _Write are in the
; I/O-trace build only; these are the same two cycles, in every build.
; EAX = config address. Returns EAX = the dword there.
BeginProc V9xMini_Vbios_Cfg_Read
    push    edx
    mov     dx, V9X_VBIOS_CONFIG_ADDRESS
    out     dx, eax
    mov     dx, V9X_VBIOS_CONFIG_DATA
    in      eax, dx
    pop     edx
    ret
EndProc V9xMini_Vbios_Cfg_Read

; EAX = config address, ECX = the dword to write.
BeginProc V9xMini_Vbios_Cfg_Write
    push    edx
    mov     dx, V9X_VBIOS_CONFIG_ADDRESS
    out     dx, eax
    mov     eax, ecx
    mov     dx, V9X_VBIOS_CONFIG_DATA
    out     dx, eax
    pop     edx
    ret
EndProc V9xMini_Vbios_Cfg_Write

; ESI = two hex digits. Returns AL = their value and ESI past them, or CF.
BeginProc V9xMini_Hex_Byte
    push    ecx
    xor     eax, eax
    mov     ecx, 2
V9xMini_Hex_Next:
    shl     al, 4
    mov     ah, byte ptr [esi]
    inc     esi
    cmp     ah, '0'
    jb      short V9xMini_Hex_Bad
    cmp     ah, '9'
    jbe     short V9xMini_Hex_Digit
    and     ah, 0DFh                    ; upper case
    cmp     ah, 'A'
    jb      short V9xMini_Hex_Bad
    cmp     ah, 'F'
    ja      short V9xMini_Hex_Bad
    sub     ah, 'A' - 10 - '0'
V9xMini_Hex_Digit:
    sub     ah, '0'
    or      al, ah
    dec     ecx
    jnz     short V9xMini_Hex_Next
    xor     ah, ah
    pop     ecx
    clc
    ret
V9xMini_Hex_Bad:
    pop     ecx
    stc
    ret
EndProc V9xMini_Hex_Byte

; ESI = a space. Steps past it, or CF.
BeginProc V9xMini_Hex_Space
    cmp     byte ptr [esi], ' '
    jne     short V9xMini_Hex_Space_Bad
    inc     esi
    clc
    ret
V9xMini_Hex_Space_Bad:
    stc
    ret
EndProc V9xMini_Hex_Space

; ESI = V9xVbiosLen x 2 hex digits, EDI = that many bytes to fill. CF on a
; bad digit.
BeginProc V9xMini_Hex_Dtd
    push    ecx
    mov     ecx, V9xVbiosLen
V9xMini_Hex_Dtd_Next:
    call    V9xMini_Hex_Byte
    jc      short V9xMini_Hex_Dtd_Done
    mov     byte ptr [edi], al
    inc     edi
    dec     ecx
    jnz     short V9xMini_Hex_Dtd_Next
    clc
V9xMini_Hex_Dtd_Done:
    pop     ecx
    ret
EndProc V9xMini_Hex_Dtd

; The BIOS's copy of the monitor's preferred timing first, on its own
; (vbios_panel.h v9x_vbios_edid_plan). The descriptor record, then the header
; record only if the descriptor went in or was there already, and with it the
; slot's mode number for V9xMini_Vbe_Collect. Then, on its
; own, the AtomBIOS timing record
; (include\velocity9x\atom_vesa.h, route M on ATI): 20 bytes of one
; StandardVESA_Timing entry, through the same checks and PAM handling. Last,
; the two records for a monitor past a single link on a revision 1.2 table:
; 26 bytes of an entry, and the 2-byte width the BIOS stops at. Either is
; harmless without the other. And an NVIDIA BIOS's 1440x900
; (include\velocity9x\nv_vbios.h): three modes' pitches and the CRTC set
; of the size they name, then the size, only once all the others are in.
BeginProc V9xMini_Vbios_Patch
    push    ebx
    push    edi
    mov     edi, OFFSET32 V9xVbiosEdidKey
    mov     ebx, V9X_VBIOS_DTD_BYTES
    call    V9xMini_Vbios_Apply
    mov     edi, OFFSET32 V9xVbiosKey
    mov     ebx, V9X_VBIOS_DTD_BYTES
    call    V9xMini_Vbios_Apply
    cmp     V9xVbiosApplied, 0
    je      short V9xMini_Vbios_Panel_Done
    mov     edi, OFFSET32 V9xVbiosHeaderKey
    mov     ebx, V9X_VBIOS_HEADER_BYTES
    call    V9xMini_Vbios_Apply
    cmp     V9xVbiosApplied, 0
    je      short V9xMini_Vbios_Panel_Done
    mov     esi, OFFSET32 V9xVbiosSection
    mov     edi, OFFSET32 V9xVbiosModesKey
    xor     eax, eax
    VMMcall Get_Profile_Hex_Int
    cmp     eax, V9X_VBIOS_SLOT_FIRST
    jb      short V9xMini_Vbios_Panel_Done
    cmp     eax, V9X_VBIOS_SLOT_LAST - 2
    ja      short V9xMini_Vbios_Panel_Done
    mov     V9xVbiosSlotMode, eax
V9xMini_Vbios_Panel_Done:
    mov     edi, OFFSET32 V9xVbiosTimingKey
    mov     ebx, V9X_VBIOS_TIMING_BYTES
    call    V9xMini_Vbios_Apply
    mov     edi, OFFSET32 V9xVbiosDtdKey
    mov     ebx, V9X_VBIOS_WIDE_BYTES
    call    V9xMini_Vbios_Apply
    mov     edi, OFFSET32 V9xVbiosLimitKey
    mov     ebx, V9X_VBIOS_LIMIT_BYTES
    call    V9xMini_Vbios_Apply
    mov     edi, OFFSET32 V9xVbiosNvPitch8Key
    mov     ebx, V9X_VBIOS_NV_PITCH_BYTES
    call    V9xMini_Vbios_Apply
    cmp     V9xVbiosApplied, 0
    je      short V9xMini_Vbios_Patch_Done
    mov     edi, OFFSET32 V9xVbiosNvPitch16Key
    call    V9xMini_Vbios_Apply
    cmp     V9xVbiosApplied, 0
    je      short V9xMini_Vbios_Patch_Done
    mov     edi, OFFSET32 V9xVbiosNvPitch32Key
    call    V9xMini_Vbios_Apply
    cmp     V9xVbiosApplied, 0
    je      short V9xMini_Vbios_Patch_Done
    mov     edi, OFFSET32 V9xVbiosNvCrtcKey
    mov     ebx, V9X_VBIOS_NV_CRTC_BYTES
    call    V9xMini_Vbios_Apply
    cmp     V9xVbiosApplied, 0
    je      short V9xMini_Vbios_Patch_Done
    mov     edi, OFFSET32 V9xVbiosNvSizeKey
    mov     ebx, V9X_VBIOS_NV_SIZE_BYTES
    call    V9xMini_Vbios_Apply
V9xMini_Vbios_Patch_Done:
    pop     edi
    pop     ebx
    ret
EndProc V9xMini_Vbios_Patch

; Whether the record's bytes can be written on this processor: an AMD one of
; family 0Fh to 16h whose fixed-range MTRRs are on and say where C0000h's
; reads and writes go. The record names the MSR its offset lies in, and one
; 4 KiB page holds all its bytes. CF when any of that is not so.
BeginProc V9xMini_Vbios_Amd_Check
    pushad

    ; CPUID at all: a drive can be moved to an older PC with its SYSTEM.INI.
    pushfd
    pop     eax
    mov     ecx, eax
    xor     eax, 200000h                ; EFLAGS.ID
    push    eax
    popfd
    pushfd
    pop     eax
    push    ecx
    popfd
    xor     eax, ecx
    test    eax, 200000h
    jz      V9xMini_Vbios_Amd_No

    xor     eax, eax
    cpuid
    cmp     ebx, 68747541h              ; "AuthenticAMD"
    jne     V9xMini_Vbios_Amd_No
    cmp     edx, 69746E65h
    jne     V9xMini_Vbios_Amd_No
    cmp     ecx, 444D4163h
    jne     V9xMini_Vbios_Amd_No

    mov     eax, 1
    cpuid
    and     edx, 1020h                  ; MSR and MTRR
    cmp     edx, 1020h
    jne     V9xMini_Vbios_Amd_No
    mov     ebx, eax
    shr     ebx, 8
    and     ebx, 0Fh
    cmp     ebx, 0Fh                    ; K8 and later
    jne     short V9xMini_Vbios_Amd_No
    shr     eax, 20
    and     eax, 0FFh
    cmp     eax, V9X_VBIOS_AMD_EXT_LAST
    ja      short V9xMini_Vbios_Amd_No

    mov     ecx, 0FEh                   ; MTRRcap
    rdmsr
    test    eax, 100h                   ; FIX
    jz      short V9xMini_Vbios_Amd_No
    mov     ecx, 2FFh                   ; MTRRdefType
    rdmsr
    and     eax, 0C00h                  ; E and FE
    cmp     eax, 0C00h
    jne     short V9xMini_Vbios_Amd_No
    mov     ecx, V9X_VBIOS_AMD_SYSCFG
    rdmsr
    test    eax, V9X_VBIOS_AMD_FIX_DRAM
    jz      short V9xMini_Vbios_Amd_No

    mov     eax, V9xVbiosOffset
    mov     ecx, eax
    shr     ecx, 15
    add     ecx, V9X_VBIOS_AMD_LOW
    cmp     ecx, V9xVbiosPam
    jne     short V9xMini_Vbios_Amd_No
    mov     ecx, eax
    add     ecx, V9xVbiosLen
    dec     ecx
    xor     eax, ecx
    test    eax, 0F000h
    jnz     short V9xMini_Vbios_Amd_No

    popad
    clc
    ret
V9xMini_Vbios_Amd_No:
    popad
    stc
    ret
EndProc V9xMini_Vbios_Amd_Check

; Flush the whole TLB, global pages included: it may hold the page's old
; routing. V9xMini_Pat_Flush_Tlb goes by flags not collected yet here.
; Interrupts are off. Changes EAX and EDX.
BeginProc V9xMini_Vbios_Amd_Tlb
    mov     eax, cr4
    test    eax, 80h                    ; PGE
    jz      short V9xMini_Vbios_Amd_Cr3
    mov     edx, eax
    and     eax, NOT 80h
    mov     cr4, eax
    mov     cr4, edx
V9xMini_Vbios_Amd_Cr3:
    mov     eax, cr3
    mov     cr3, eax
    ret
EndProc V9xMini_Vbios_Amd_Tlb

; EBP = the bytes in the ROM's window. Writes V9xVbiosNew there with the one
; page's writes sent to memory, and puts everything back. ZF when the bytes
; read back.
;
; Only a page whose reads already come from memory is opened: where they come
; from the ROM chip there is no shadow, and opening it would write to memory
; nobody reads. The caches are off (no-fill) for the whole of it, so nothing
; is held under a routing that has changed and the read back is of memory.
; Only this core is changed, and only this core writes.
BeginProc V9xMini_Vbios_Amd_Write
    pushad
    mov     V9xVbiosAmdOk, 0
    pushfd
    cli
    mov     eax, cr0
    mov     V9xVbiosAmdCr0, eax
    and     eax, NOT 20000000h          ; NW off
    or      eax, 40000000h              ; CD on
    mov     cr0, eax
    wbinvd

    ; The routing bits read as zero, and are not written, until SYSCFG says so.
    mov     ecx, V9X_VBIOS_AMD_SYSCFG
    rdmsr
    mov     V9xVbiosAmdSysLow, eax
    mov     V9xVbiosAmdSysHigh, edx
    or      eax, V9X_VBIOS_AMD_FIX_MODIFY
    wrmsr

    mov     ebx, V9xVbiosPam
    add     ebx, 200h                   ; the MSR
    mov     ecx, ebx
    rdmsr
    mov     V9xVbiosAmdFixLow, eax
    mov     V9xVbiosAmdFixHigh, edx

    ; The page's byte: 0 to 3 in EAX, 4 to 7 in EDX.
    mov     ecx, V9xVbiosOffset
    shr     ecx, 12
    and     ecx, 7
    mov     esi, V9X_VBIOS_AMD_RDMEM
    mov     edi, V9X_VBIOS_AMD_WRMEM
    cmp     ecx, 4
    jae     short V9xMini_Vbios_Amd_High
    shl     ecx, 3
    shl     esi, cl
    shl     edi, cl
    test    eax, esi
    jz      short V9xMini_Vbios_Amd_Restore
    or      eax, edi
    jmp     short V9xMini_Vbios_Amd_Open
V9xMini_Vbios_Amd_High:
    sub     ecx, 4
    shl     ecx, 3
    shl     esi, cl
    shl     edi, cl
    test    edx, esi
    jz      short V9xMini_Vbios_Amd_Restore
    or      edx, edi
V9xMini_Vbios_Amd_Open:
    mov     ecx, ebx
    wrmsr
    call    V9xMini_Vbios_Amd_Tlb

    cld
    mov     esi, OFFSET32 V9xVbiosNew
    mov     edi, ebp
    mov     ecx, V9xVbiosLen
    rep     movsb
    wbinvd
    mov     esi, ebp
    mov     edi, OFFSET32 V9xVbiosNew
    mov     ecx, V9xVbiosLen
    repe    cmpsb
    jne     short V9xMini_Vbios_Amd_Restore
    mov     V9xVbiosAmdOk, 1

V9xMini_Vbios_Amd_Restore:
    mov     ecx, ebx
    mov     eax, V9xVbiosAmdFixLow
    mov     edx, V9xVbiosAmdFixHigh
    wrmsr
    mov     ecx, V9X_VBIOS_AMD_SYSCFG
    mov     eax, V9xVbiosAmdSysLow
    mov     edx, V9xVbiosAmdSysHigh
    wrmsr
    wbinvd
    call    V9xMini_Vbios_Amd_Tlb
    mov     eax, V9xVbiosAmdCr0
    mov     cr0, eax
    popfd
    popad
    cmp     V9xVbiosAmdOk, 1
    ret
EndProc V9xMini_Vbios_Amd_Write

; EDI = the record's key, EBX = its byte count (18, 8, 20, 26 or 2). Sets
; V9xVbiosApplied to 1 when the bytes were written or were there already.
BeginProc V9xMini_Vbios_Apply
    pushad

    mov     V9xVbiosApplied, 0
    mov     V9xVbiosLen, ebx
    xor     edx, edx
    mov     esi, OFFSET32 V9xVbiosSection
    VMMcall Get_Profile_String
    jc      V9xMini_Vbios_Done          ; nothing planned
    mov     esi, edx

    ; The record is fixed width for its key, 12 + 4 characters a byte;
    ; anything else is not one of ours.
    xor     ecx, ecx
V9xMini_Vbios_Length:
    cmp     byte ptr [esi+ecx], 0
    je      short V9xMini_Vbios_Measured
    inc     ecx
    cmp     ecx, V9X_VBIOS_RECORD_BYTES
    jbe     short V9xMini_Vbios_Length
V9xMini_Vbios_Measured:
    mov     eax, V9xVbiosLen
    lea     eax, [eax*4+12]
    cmp     ecx, eax
    jne     V9xMini_Vbios_Bad

    call    V9xMini_Hex_Byte
    jc      V9xMini_Vbios_Bad
    movzx   ebx, al
    shl     ebx, 8
    call    V9xMini_Hex_Byte
    jc      V9xMini_Vbios_Bad
    mov     bl, al
    mov     V9xVbiosOffset, ebx
    call    V9xMini_Hex_Space
    jc      V9xMini_Vbios_Bad
    call    V9xMini_Hex_Byte
    jc      V9xMini_Vbios_Bad
    cmp     al, V9X_VBIOS_PAM_LOW
    je      short V9xMini_Vbios_Pam_Ok
    cmp     al, V9X_VBIOS_PAM_HIGH
    je      short V9xMini_Vbios_Pam_Ok
    cmp     al, V9X_VBIOS_PAM_LOW_G7
    je      short V9xMini_Vbios_Pam_Ok
    cmp     al, V9X_VBIOS_AMD_LOW
    je      short V9xMini_Vbios_Pam_Ok
    cmp     al, V9X_VBIOS_AMD_HIGH
    je      short V9xMini_Vbios_Pam_Ok
    cmp     al, V9X_VBIOS_PAM_HIGH_G7
    jne     V9xMini_Vbios_Bad
V9xMini_Vbios_Pam_Ok:
    movzx   eax, al
    mov     V9xVbiosPam, eax
    call    V9xMini_Hex_Space
    jc      V9xMini_Vbios_Bad
    call    V9xMini_Hex_Byte
    jc      V9xMini_Vbios_Bad
    cmp     al, V9X_VBIOS_RW_LOW
    je      short V9xMini_Vbios_Rw_Ok
    cmp     al, V9X_VBIOS_AMD_RW
    je      short V9xMini_Vbios_Rw_Ok
    cmp     al, V9X_VBIOS_RW_HIGH
    jne     V9xMini_Vbios_Bad
V9xMini_Vbios_Rw_Ok:
    movzx   eax, al
    mov     V9xVbiosRw, eax
    call    V9xMini_Hex_Space
    jc      V9xMini_Vbios_Bad
    mov     edi, OFFSET32 V9xVbiosOld
    call    V9xMini_Hex_Dtd
    jc      V9xMini_Vbios_Bad
    call    V9xMini_Hex_Space
    jc      V9xMini_Vbios_Bad
    mov     edi, OFFSET32 V9xVbiosNew
    call    V9xMini_Hex_Dtd
    jc      V9xMini_Vbios_Bad

    ; Inside the 64 KiB window.
    mov     eax, V9xVbiosOffset
    add     eax, V9xVbiosLen
    cmp     eax, V9X_VBIOS_ROM_BYTES
    ja      V9xMini_Vbios_Bad

    cmp     V9xVbiosRw, V9X_VBIOS_AMD_RW
    jne     short V9xMini_Vbios_Intel
    call    V9xMini_Vbios_Amd_Check
    jc      V9xMini_Vbios_Bad
    jmp     short V9xMini_Vbios_Map

V9xMini_Vbios_Intel:
    ; The PAM layout is Intel's: an Intel host bridge or nothing, and no AMD
    ; register taken for one of its.
    cmp     V9xVbiosPam, V9X_VBIOS_PAM_LOW_G7
    jb      V9xMini_Vbios_Bad
    mov     eax, V9X_PCI_HOST_BRIDGE
    call    V9xMini_Vbios_Cfg_Read
    cmp     ax, V9X_VBIOS_VENDOR_INTEL
    jne     V9xMini_Vbios_Bad

V9xMini_Vbios_Map:
    VMMcall _MapPhysToLinear,<V9X_VBIOS_ROM_PHYS,V9X_VBIOS_ROM_BYTES,0>
    cmp     eax, 0FFFFFFFFh
    je      V9xMini_Vbios_Bad
    add     eax, V9xVbiosOffset
    mov     ebp, eax                    ; the descriptor in the ROM

    ; The old bytes, or the new ones already, or neither.
    mov     esi, ebp
    mov     edi, OFFSET32 V9xVbiosOld
    mov     ecx, V9xVbiosLen
    cld
    repe    cmpsb
    je      short V9xMini_Vbios_Write
    mov     esi, ebp
    mov     edi, OFFSET32 V9xVbiosNew
    mov     ecx, V9xVbiosLen
    repe    cmpsb
    jne     V9xMini_Vbios_Mismatch
    mov     V9xVbiosApplied, 1
    mov     esi, OFFSET32 V9xVbiosAlreadyLine
    mov     ecx, V9xVbiosAlreadyLineLength
    jmp     V9xMini_Vbios_Report

V9xMini_Vbios_Write:
    cmp     V9xVbiosRw, V9X_VBIOS_AMD_RW
    jne     short V9xMini_Vbios_Write_Pam
    call    V9xMini_Vbios_Amd_Write
    jne     V9xMini_Vbios_Readback
    jmp     V9xMini_Vbios_Written

V9xMini_Vbios_Write_Pam:
    ; Open the one half read-write: OR its two bits into the PAM byte, in the
    ; dword config cycle that holds it.
    mov     eax, V9xVbiosPam
    and     eax, 0FCh
    or      eax, V9X_PCI_HOST_BRIDGE
    mov     ebx, eax                    ; the config address
    call    V9xMini_Vbios_Cfg_Read
    mov     V9xVbiosSavedPam, eax
    mov     ecx, V9xVbiosPam
    and     ecx, 3
    shl     ecx, 3                      ; the byte's bit position
    mov     edx, V9xVbiosRw
    shl     edx, cl
    or      eax, edx
    mov     ecx, eax
    mov     eax, ebx
    call    V9xMini_Vbios_Cfg_Write

    mov     esi, OFFSET32 V9xVbiosNew
    mov     edi, ebp
    mov     ecx, V9xVbiosLen
    rep     movsb
    ; Out of the caches before the half is locked again: a line written back
    ; after the lock would go nowhere.
    wbinvd

    mov     esi, ebp
    mov     edi, OFFSET32 V9xVbiosNew
    mov     ecx, V9xVbiosLen
    repe    cmpsb
    pushfd
    mov     eax, ebx
    mov     ecx, V9xVbiosSavedPam
    call    V9xMini_Vbios_Cfg_Write
    popfd
    jne     short V9xMini_Vbios_Readback

V9xMini_Vbios_Written:
    mov     V9xVbiosApplied, 1
    mov     esi, OFFSET32 V9xVbiosAppliedLine
    mov     ecx, V9xVbiosAppliedLineLength
    jmp     short V9xMini_Vbios_Report

V9xMini_Vbios_Readback:
    mov     esi, OFFSET32 V9xVbiosReadbackLine
    mov     ecx, V9xVbiosReadbackLineLength
    jmp     short V9xMini_Vbios_Report
V9xMini_Vbios_Mismatch:
    mov     esi, OFFSET32 V9xVbiosMismatchLine
    mov     ecx, V9xVbiosMismatchLineLength
    jmp     short V9xMini_Vbios_Report
V9xMini_Vbios_Bad:
    mov     esi, OFFSET32 V9xVbiosBadLine
    mov     ecx, V9xVbiosBadLineLength
V9xMini_Vbios_Report:
    call    V9xMini_Serial_Write
V9xMini_Vbios_Done:
    popad
    ret
EndProc V9xMini_Vbios_Apply

BeginProc MiniVDD_Dynamic_Init
    pushad
    mov     eax, 1
    mov     esi, OFFSET32 V9xVbiosSection
    mov     edi, OFFSET32 V9xDebugKey
    VMMcall Get_Profile_Decimal_Int
    mov     V9xDebugOutput, eax
    popad

    mov     esi, OFFSET32 V9xMiniInitLine
    mov     ecx, V9xMiniInitLineLength
    call    V9xMini_Serial_Write

IFDEF V9X_SCREEN_SWITCH_HOOKS
    ; Both hook variants name themselves here, and the text says which one is
    ; running - the quiet build writes nothing from the hooks themselves, so
    ; this is the only line that identifies it.
    ;
    ; Before the dispatch table is fetched, deliberately: further down, ECX
    ; holds the table size the power-callback test needs, and code inserted
    ; between the short jumps below and their targets pushes them out of range.
    ; Device_Init is also the one context on this path known to be safe for a
    ; serial write, which is the whole question the quiet variant exists to ask.
    mov     esi, OFFSET32 V9xMiniSsTraceLine
    mov     ecx, V9xMiniSsTraceLineLength
    call    V9xMini_Serial_Write
ENDIF

    VxDCall VDD_Get_Mini_Dispatch_Table
    test    edi, edi
    ; Not short jumps: the dispatch block below them can carry the
    ; screen-switch trace's five extra table writes, which is more than the
    ; -128 byte reach spans. Same instruction either way, two bytes wider.
    jz      V9xMini_Init_Failed
    cmp     ecx, NBR_MINI_VDD_FUNCTIONS
    jb      V9xMini_Init_Failed

    ; These callbacks exist in the legacy 49-entry table.  VESA_SUPPORT
    ; prevents the problematic BIOS DPMS call; the post hook is a D0 safety
    ; net for calls that another component sends directly to the BIOS.
    MiniVDDDispatch VESA_SUPPORT, VESASupport
    MiniVDDDispatch VESA_CALL_POST_PROCESSING, VESACallPostProcessing

    ; Functions 0 and 36, the memory-size pair. Without them the main VDD is
    ; never told the card has anything beyond the visible screen, and it was
    ; measured reserving nothing for itself - so a full-screen DOS box has no
    ; off-screen area for its state to be saved into. Neither is on the
    ; screen-switch path: one runs at registration, the other answers a query.
IFNDEF V9X_NO_VRAM_SIZE
    ; -NoVramSize leaves the pair out. Differential build for
    ; docs\issues\2026-09-06-dos-box-doubles-the-desktop-on-physical-trio64.md:
    ; a windowed DOS box on real Trio64 silicon rewrites the framebuffer at
    ; twice its stride, first seen with the build that added these two entries,
    ; and the dispatch entry alone has already been measured changing the main
    ; VDD's behaviour on a related path.
    MiniVDDDispatch REGISTER_DISPLAY_DRIVER, RegisterDisplayDriver
    MiniVDDDispatch GET_TOTAL_VRAM_SIZE, GetTotalVRAMSize
ENDIF

IFDEF V9X_NV_DOS_TEXT_ANY_CARD
    ; Any other maker's card keeps the main VDD's own answer.
    call    V9xMini_Nv_Bios_Present
    jnc     short V9xMini_Nv_Dos_Text_Done
ENDIF
IFDEF V9X_NV_DOS_TEXT
    ; Function 16, in the 40-entry table as well as the 49-entry one.
    MiniVDDDispatch VIRTUALIZE_CRTC_IN, NvVirtualCrtcIn
    mov     V9xNvDosText, 1
V9xMini_Nv_Dos_Text_Done:
ENDIF

IFDEF V9X_VGA_RETURN
    ; Experiment only; see MiniVDD_PreHiResToVGA above. Function 4 is in the
    ; 40-entry table as well as the 49-entry one, so the count checked above
    ; already covers it.
    MiniVDDDispatch PRE_HIRES_TO_VGA, PreHiResToVGA
ENDIF

IFDEF V9X_NO_SCREEN_SWITCH
    ; Function 43, inside the 49-entry table the count above already required.
    MiniVDDDispatch CHECK_SCREEN_SWITCH_OK, CheckScreenSwitchOK
ENDIF

IFDEF V9X_SCREEN_SWITCH_HOOKS
    ; Functions 4 to 7 and 43; see the observer bodies above. Functions 4 and 5
    ; also exist in the 40-entry table, 6, 7 and 43 only in the 49-entry one
    ; the count checked above already required.
    MiniVDDDispatch CHECK_SCREEN_SWITCH_OK, TraceCheckScreenSwitchOK
    MiniVDDDispatch PRE_HIRES_TO_VGA, TracePreHiResToVGA
    MiniVDDDispatch POST_HIRES_TO_VGA, TracePostHiResToVGA
    MiniVDDDispatch PRE_VGA_TO_HIRES, TracePreVGAToHiRes
    MiniVDDDispatch POST_VGA_TO_HIRES, TracePostVGAToHiRes
ENDIF

IFDEF V9X_ATI_DPMS
    ; Before the table-size test: the VESA hooks call the ATI body too.
    call    V9xMini_Ati_Find_Crtc
ENDIF

    ; Power callbacks were added to the Windows 98 (4.1) dispatch table.
    ; Older tables are covered by the VESA post hook above.
    cmp     ecx, GET_MONITOR_POWER_STATE_CAPS + 1
    jb      short V9xMini_Power_Defaults
    MiniVDDDispatch SET_MONITOR_POWER_STATE, SetMonitorPowerState
    MiniVDDDispatch GET_MONITOR_POWER_STATE_CAPS, GetMonitorPowerStateCaps

    mov     esi, OFFSET32 V9xMiniPowerCallbacksLine
    mov     ecx, V9xMiniPowerCallbacksLineLength
    call    V9xMini_Serial_Write
IFNDEF V9X_S3_DPMS
    ; Names the family guard in the image, so the build audit can assert that
    ; the S3 register body is absent and a capture says which image is running.
    mov     esi, OFFSET32 V9xMiniDpmsDisabledLine
    mov     ecx, V9xMiniDpmsDisabledLineLength
    call    V9xMini_Serial_Write
ENDIF
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    mov     esi, OFFSET32 V9xMiniIntelMmioLine
    mov     ecx, V9xMiniIntelMmioLineLength
    call    V9xMini_Serial_Write
ENDIF
    jmp     short V9xMini_Init_Succeeded

V9xMini_Power_Defaults:

    mov     esi, OFFSET32 V9xMiniDefaultsLine
    mov     ecx, V9xMiniDefaultsLineLength
    call    V9xMini_Serial_Write
V9xMini_Init_Succeeded:
IFDEF V9X_IO_TRACE
    ; Install the port traps. Global for every VM; the System VM is exempted
    ; at Sys_VM_Init. A port whose install fails is counted by omission -
    ; Installed says how many took.
    push    esi
    push    ecx
    push    edx
    mov     ecx, V9X_IOTRACE_PORTS
    mov     edi, OFFSET32 V9xIoTracePorts
V9xMini_IoTrace_Install_Next:
    movzx   edx, word ptr [edi]
    mov     esi, OFFSET32 V9xMini_IoTrace_Handler
    VMMcall Install_IO_Handler
    jc      short V9xMini_IoTrace_Install_Skip
    inc     V9xIoTraceInstalled
V9xMini_IoTrace_Install_Skip:
    add     edi, 2
    dec     ecx
    jnz     short V9xMini_IoTrace_Install_Next
    pop     edx
    pop     ecx
    pop     esi
ENDIF
IFDEF V9X_ADVFUNC_SHIELD
    ; Install the ADVFUNC shield on its one port, global for every VM; the
    ; handler exempts the System VM by handle. The serial line is written
    ; only when the install took, so its absence from a boot log is the
    ; report of a failure.
    push    esi
    push    ecx
    push    edx
    mov     edx, 04ae8h
    mov     esi, OFFSET32 V9xMini_AdvFunc_Handler
    VMMcall Install_IO_Handler
    jc      short V9xMini_AdvFunc_Install_Skip
    mov     esi, OFFSET32 V9xMiniShieldLine
    mov     ecx, V9xMiniShieldLineLength
    call    V9xMini_Serial_Write
V9xMini_AdvFunc_Install_Skip:
    pop     edx
    pop     ecx
    pop     esi
ENDIF
IFDEF V9X_IO_TRACE
    ; The adapter and its I/O BARs. Cannot fail the init: an adapter it does
    ; not find is recorded as none.
    call    V9xMini_Find_Adapter
    call    V9xMini_IoTrace_Bars
ENDIF
IFNDEF V9X_NO_INT10_GUARD
IFDEF V9X_INTEL_MMIO_FINGERPRINT
    ; Integrated graphics at 00:02.0. Preserve the PCI address latch.
    pushad
    xor     esi, esi
    pushfd
    cli
    mov     dx, 0cf8h
    in      eax, dx
    push    eax
    mov     eax, 80001000h
    out     dx, eax
    mov     dx, 0cfch
    in      eax, dx
    ; The G4x rows the family binds. One ring design, one bring-up: Linux
    ; applies its G45 HEAD fix to every part of the generation; the
    ; sequence below was run on the GM45 alone (2A42).
    cmp     eax, 02a428086h
    je      short Gm45RingKnownDevice
    cmp     eax, 02e228086h
    je      short Gm45RingKnownDevice
    cmp     eax, 02e128086h
    je      short Gm45RingKnownDevice
    cmp     eax, 02e328086h
Gm45RingKnownDevice:
    sete    V9xGm45RingTarget
    ; The Haswell graphics rows: 0412 desktop, 0416 mobile, 041E, 0A0E. The
    ; desktop HD 4600's BIOS advertises pages its plane cannot reach just as
    ; the mobile one does (800x600x8: 62 extra pages, row 4200 shows row 104,
    ; docs\decisions\2026-12-16-dos-prs-57-58.md).
    cmp     eax, 04128086h
    je      short HswDosKnownDevice
    cmp     eax, 04168086h
    je      short HswDosKnownDevice
    cmp     eax, 0a0e8086h
    je      short HswDosKnownDevice
    cmp     eax, 041e8086h
HswDosKnownDevice:
    sete    V9xHswDosTarget
    jne     short HswDosRestorePci
    mov     dx, 0cf8h
    mov     eax, 80001004h
    out     dx, eax
    mov     dx, 0cfch
    in      eax, dx
    test    al, 2                        ; memory decoding enabled
    jz      short HswDosRestorePci
    mov     dx, 0cf8h
    mov     eax, 80001014h
    out     dx, eax
    mov     dx, 0cfch
    in      eax, dx
    test    eax, eax                     ; high dword of the 64-bit BAR
    jnz     short HswDosRestorePci
    mov     dx, 0cf8h
    mov     eax, 80001010h
    out     dx, eax
    mov     dx, 0cfch
    in      eax, dx
    and     eax, 0fff00000h
    jz      short HswDosRestorePci
    add     eax, 60000h
    mov     esi, eax
HswDosRestorePci:
    pop     eax
    mov     dx, 0cf8h
    out     dx, eax
    popfd
    test    esi, esi
    jz      short HswDosMapDone
    VMMcall _MapPhysToLinear, <esi, 11000h, 0>
    cmp     eax, -1
    je      short HswDosMapDone
    mov     V9xHswDosDisplay, eax
HswDosMapDone:
    popad
ENDIF
    ; Each VM's deferred mode set lives in its control block, which VMM
    ; zeroes when the VM is created. Without one the guard still skips,
    ; and defers nothing.
    VMMcall _Allocate_Device_CB_Area, <V9X_INT10_CB_BYTES, 0>
    mov     V9xInt10CbOffset, eax
    ; The serial line is written only when the hook took, so its absence
    ; from a boot log is the report of a failure.
    mov     eax, 10h
    mov     esi, OFFSET32 V9xMini_Int10_Hook
    VMMcall Hook_V86_Int_Chain
    jc      short V9xMini_Int10_Hook_Skip
    mov     esi, OFFSET32 V9xMiniInt10GuardLine
    mov     ecx, V9xMiniInt10GuardLineLength
    call    V9xMini_Serial_Write
V9xMini_Int10_Hook_Skip:
ENDIF
    ; Read-only, and no BIOS call, so it runs for every family and cannot fail
    ; the init any more than the collection below can.
    call    V9xMini_Mtrr_Inspect
IFNDEF V9X_NO_VBE_COLLECT
    ; Collect the VBE answers for the tier-0 driver. Deliberately last, and
    ; deliberately not able to fail the init: an adapter with no usable VESA
    ; BIOS should still get the DPMS and power callbacks above.
    ;
    ; What cannot be engineered away: Exec_Int runs the real video BIOS and
    ; has no timeout, so a BIOS that never IRETs hangs the boot. The vbe-call
    ; markers exist so a serial capture names the exact call.
    ;
    ; The panel-mode patch first, so the list collected below is the one the
    ; patched BIOS describes. A no-op without a SYSTEM.INI record.
    call    V9xMini_Vbios_Patch
    call    V9xMini_Vbe_Collect
ELSE
    ; Assembled without the collection. Families whose drivers read the
    ; aperture from hardware never consult the 4F9Ch cache; its zeroed
    ; entries are the designed "collection never ran" answer.
    mov     esi, OFFSET32 V9xMiniVbeDisabledLine
    mov     ecx, V9xMiniVbeDisabledLineLength
    call    V9xMini_Serial_Write
ENDIF
    xor     eax, eax
    clc
    ret

V9xMini_Init_Failed:
    mov     esi, OFFSET32 V9xMiniFailLine
    mov     ecx, V9xMiniFailLineLength
    call    V9xMini_Serial_Write
    stc
    ret
EndProc MiniVDD_Dynamic_Init
VxD_ICODE_ENDS

VxD_LOCKED_CODE_SEG
Begin_Control_Dispatch MiniVDD
    Control_Dispatch Device_Init, MiniVDD_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Init, MiniVDD_Dynamic_Init
IFNDEF V9X_NO_INT10_GUARD
    Control_Dispatch Set_Device_Focus, MiniVDD_Set_Device_Focus
ENDIF
IFDEF V9X_IO_TRACE
    Control_Dispatch Sys_VM_Init, MiniVDD_Sys_VM_Init
ENDIF
    Control_Dispatch W32_DeviceIoControl, MiniVDD_W32_DeviceIoControl
End_Control_Dispatch MiniVDD
VxD_LOCKED_CODE_ENDS

end
