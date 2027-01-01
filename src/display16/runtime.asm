; Original Velocity9x Win16 DIB Engine and framebuffer runtime glue.
;
; The DIB Engine names are supplied by the external Windows 98 DDK import
; library. Hardware bring-up is restricted to an audited VBE mode table and a
; validated framebuffer aperture. S3 reads CR59/CR5A; the guarded Matrox
; Millennium II build reads the direct-framebuffer PCI BAR without touching
; any Matrox MMIO register.

.model compact
.386p

.data
EXTRN _v9x_active_vbe_mode:WORD
EXTRN _v9x_active_visible_bytes:DWORD
; What VDD_DRIVER_REGISTER answered. Defined in ddi.c, which reports it;
; see the comment there for the three documented cases.
EXTRN _v9x_vdd_register_result:DWORD
; What VDD_REGISTER_DISPLAY_DRIVER_INFO answered, likewise.
EXTRN _v9x_vdd_info_result:DWORD
; The card's total memory, established by ddi.c before the first call into
; the VDD. Zero when nothing could report it.
EXTRN _v9x_vdd_total_vram_bytes:DWORD
EXTRN _v9x_active_width:WORD
EXTRN _v9x_active_pitch:WORD
; Stamped from the family's v9x_hw16 table at load time (ddi.c). Keeping the
; PCI identity, the VBE mode-set flags and the aperture size out of the
; instruction stream is what lets one binary serve more than one card.
EXTRN _v9x_pci_vendor:WORD
EXTRN _v9x_pci_device:WORD
EXTRN _v9x_pci_count:WORD
EXTRN _v9x_pci_match:WORD
EXTRN _v9x_vbe_mode_flags:WORD
EXTRN _v9x_map_pages_hi:WORD
EXTRN _v9x_map_pages_lo:WORD
; Shared with enable16.c: it owns stages 1-3, 8 and 9 and V9XMAPAPERTURE owns
; 4-7, so the numbered sequence stays one variable.
EXTRN _v9x_hardware_stage_code:WORD
EXTRN _v9x_map_physical_base:DWORD
; AX from a refused DPMI 0800h, for the boot record. Defined in enable16.c.
EXTRN _v9x_dpmi_map_error:WORD
; What the mini-VDD's cached BIOS answers said, written by the API callers
; below and read by enable16.c. Defined in C, like the stage code above.
EXTRN _v9x_minivdd_base:DWORD
EXTRN _v9x_minivdd_bytes:WORD
EXTRN _v9x_minivdd_lin_bytes:WORD
EXTRN _v9x_minivdd_attr:WORD
EXTRN _v9x_minivdd_mode_number:WORD
EXTRN _v9x_minivdd_width:WORD
EXTRN _v9x_minivdd_height:WORD
EXTRN _v9x_minivdd_bpp:WORD
EXTRN _v9x_minivdd_significant:WORD
EXTRN _v9x_minivdd_model:WORD
EXTRN _v9x_minivdd_record_flags:WORD
EXTRN _v9x_minivdd_red:WORD
EXTRN _v9x_minivdd_green:WORD
EXTRN _v9x_minivdd_blue:WORD
EXTRN _v9x_minivdd_rsvd:WORD
EXTRN _v9x_minivdd_version:WORD
EXTRN _v9x_minivdd_total64k:WORD
EXTRN _v9x_minivdd_capabilities:DWORD
EXTRN _v9x_minivdd_oem_revision:WORD
EXTRN _v9x_minivdd_bufseg:WORD
EXTRN _v9x_minivdd_listed:WORD
EXTRN _v9x_minivdd_queried:WORD
EXTRN _v9x_minivdd_cached:WORD
EXTRN _v9x_minivdd_probed:WORD
EXTRN _v9x_minivdd_status:WORD
; The memory-type registers the mini-VDD read at init. Diagnostic in this
; build; V9xMiniMtrrWrite below asks the mini-VDD for Stage B's one write,
; for a chip that opts in. See include\velocity9x\mtrr.h.
EXTRN _v9x_minivdd_mtrr_flags:WORD
EXTRN _v9x_minivdd_mtrr_count:WORD
EXTRN _v9x_minivdd_mtrr_cap:DWORD
EXTRN _v9x_minivdd_mtrr_deftype:DWORD
EXTRN _v9x_minivdd_mtrr_base:DWORD
EXTRN _v9x_minivdd_mtrr_mask:DWORD
EXTRN _v9x_minivdd_mtrr_high:WORD
EXTRN _v9x_minivdd_mtrr_why:WORD
; One 16-byte EDID chunk, as the four dwords the API hands back.
EXTRN _v9x_minivdd_edid0:DWORD
EXTRN _v9x_minivdd_edid1:DWORD
EXTRN _v9x_minivdd_edid2:DWORD
EXTRN _v9x_minivdd_edid3:DWORD
IFDEF V9X_INTEL_GMA_FAMILY
EXTRN _v9x_i9xx_first:DWORD
EXTRN _v9x_i9xx_second:DWORD
EXTRN _v9x_i9xx_offset:DWORD
EXTRN _v9x_i9xx_bar0:DWORD
EXTRN _v9x_i9xx_gtt_chunk:DWORD
EXTRN _v9x_i9xx_gtt_bar3:DWORD
EXTRN _v9x_i9xx_gmadr_bar2:DWORD
EXTRN _v9x_i9xx_bsm:DWORD
EXTRN _v9x_i9xx_ggc:WORD
EXTRN _v9x_i9xx_gtt_hash_a:DWORD
EXTRN _v9x_i9xx_gtt_hash_b:DWORD
EXTRN _v9x_i9xx_event_value:DWORD
EXTRN _v9x_i9xx_event_count:WORD
EXTRN _v9x_i9xx_event_dropped:WORD
EXTRN _v9x_i9xx_ring_memory_value:DWORD
EXTRN _v9x_i9xx_hash_pass_a:DWORD
EXTRN _v9x_i9xx_hash_pass_b:DWORD
EXTRN _v9x_i9xx_hash_fail:DWORD
EXTRN _v9x_i9xx_ring_stage_fail:DWORD
EXTRN _v9x_i9xx_ring_stage_read:DWORD
EXTRN _v9x_i9xx_ring_exec_head:DWORD
EXTRN _v9x_i9xx_ring_exec_tail:DWORD
EXTRN _v9x_i9xx_ring_exec_elapsed:DWORD
EXTRN _v9x_i9xx_ring_exec_polls:DWORD
EXTRN _v9x_i9xx_ring_exec_failure:DWORD
EXTRN _v9x_i9xx_ring_diag_value:DWORD
; intel_pool16.c: EBX, ECX, EDX and ESI as the last pool call left them.
EXTRN _v9x_i9xx_pool_regs:DWORD
ENDIF
V9xScreenSelector dw 0
V9xLinearAddress  dd 0
V9xPhysicalBase   dd 0
V9xEnableResult   dw 0
V9xVddEntryPoint dd 0
; Our own mini-VDD's PM API entry point, and how far we have got with it:
; 0 = not looked yet, 1 = usable, 2 = looked and refused.
V9xMiniApiEntry  dd 0
V9xMiniApiState  dw 0
V9xVmHandle       dw 0
V9xVddRegistered dw 0
; The INT 2Fh vector the screen-switch hook displaced, and whether the hook
; is installed (V9XHOOKSCREENSWITCH). In DGROUP, not the code segment the
; DDK samples keep it in: the hook chains with a far return built on the
; stack, so it needs no writable code alias.
V9xPrevInt2F     dd 0
V9xInt2FHooked   dw 0
V9xHardwareStageCode dw 0
V9xCreateDibReturn dd 0
V9xDdSharedSel   dw 0
V9xDdSharedLin   dd 0
; One LDT descriptor over the engine's MMIO window (the ViRGE's new-MMIO
; window, the Matrox control aperture), for GDI acceleration.
; Allocated lazily by V9XENGINESELECTOR and held for the driver's lifetime,
; for the same reason V9xScreenSelector is (see V9XHARDWAREDISABLE): a
; descriptor handed back to the LDT and re-acquired later is a descriptor that
; could belong to anything in between.
V9xEngineSel dw 0
; One read-only LDT descriptor over the shadowed video BIOS at C0000h, for
; the Intel panel-mode plan (include\velocity9x\vbios_panel.h). Allocated
; once by V9XROMSELECTOR and kept, as V9xEngineSel is.
V9xRomSel dw 0
IFDEF V9X_INTEL_GMA_FAMILY
; One LDT descriptor over the mini-VDD's mapping of the Intel ring and the
; status page after it, for the GDI copies on the blitter
; (docs\plans\gen3-gdi-blitter.md). Allocated once by V9XI9XXRINGSELECTOR
; and kept, as V9xEngineSel is.
V9xRingSel dw 0
; One LDT descriptor for the Intel hardware cursor (src\display16\cursor16.c):
; over the GTT entries of the cursor image while its base is worked out, then
; over the display registers at BAR0 + 70000h. Allocated once by
; V9XI9XXDISPLAYSELECTOR and kept, as V9xEngineSel is.
V9xDisplaySel dw 0
ENDIF
IFDEF V9X_ATI_FAMILY
; One LDT descriptor over the whole 128 KiB Evergreen register window, for
; the display-audio writes after each mode set (src\chipsets\ati\evergreen\
; eg_audio16.c): the encoder blocks reach 12F10h, past what a 64 KiB
; selector can address, so it is read and written with 32-bit offsets.
; Allocated once by V9XEGAUDIOSELECTOR and kept, as V9xEngineSel is.
V9xEgAudioSel dw 0
; The Cezanne's BAR5 register window, mapped once by V9XDCNAUDIOMAP for
; the DP audio writes after each mode set (src\chipsets\ati\soc15\
; cezanne_audio16.c); 0 until then.
V9xDcnAudioLinear dd 0
ENDIF
IFDEF V9X_VM_FAMILY
; The SVGA II FIFO, mapped once by V9XVMFIFOMAP (src\chipsets\vm\
; vm_hw16.c): the physical base it was mapped from and the linear one.
V9xVmFifoPhysical dd 0
V9xVmFifoLinear   dd 0
ENDIF
; V9xEnsureDiagDir's once-latch and the directory it creates. The diagnostic
; INI writers all target C:\V9XDIAG (include\velocity9x\diagpaths.h), and
; WritePrivateProfileString fails silently into a missing directory, so the
; directory has to exist before the first write.
V9xDiagDirDone dw 0
V9xDiagDirName db 'C:\V9XDIAG', 0
IFDEF V9X_DURABLE_TRAIL
; V9xTrailWrite's file.
V9xTrailName db 'C:\V9XDIAG\V9XTRAIL.TXT', 0
ENDIF
IFDEF V9X_SCREEN_SHADOW
; The vbe screen shadow (src\display16\shadow16.c): one block of locked DPMI
; linear memory and one LDT descriptor over it. The descriptor is kept across
; a free and reallocation, for the reason V9xScreenSelector is.
V9xShadowSel     dw 0
V9xShadowLin     dd 0
V9xShadowHandle  dd 0
V9xShadowBytes   dd 0
ENDIF

; GDI acceleration state that has to survive a live mode switch.
;
; It lives here, in DGROUP, and not in the PDEVICE and not in V9X_DD_SHARED.
; Two concrete reasons: V9X_DD_SHARED does not exist before the HAL DLL loads,
; and ReEnable rebuilds the PDEVICE in place on a live mode switch, so anything
; latched inside it would be silently cleared by a resolution change. The
; poison latch is required to survive mode switches; DGROUP is what makes that
; true.
;
; Defined in C (src\display16\gdi_accel.c) and only read here, so the
; two-instruction fast path below and the C policy cannot disagree about which
; word they mean.
EXTRN _v9x_gdi_engine_dirty:WORD

IFDEF V9X_SCREEN_SHADOW
; The page V9xShadowFlush and V9xShadowFetch offset the frame buffer by
; (src\display16\shadow16.c): in DGROUP, so declared here, in .data.
EXTRN _v9x_shadow_page:WORD
ENDIF

; DirectDraw shared-block size: sizeof(V9X_DD_SHARED) rounded up.
; Must match the v9x_dd_assert_shared_fits_dpmi_block bound in
; include/velocity9x/win9x_ddraw_abi.h.
;
; EIGHT KiB from 2026-09-16, up from four.
;
; The block had four bytes of slack: appending one DWORD for the Gen3 GTT
; aperture overflowed the assertion in win9x_ddraw_abi.h, and the size that
; would have gone beside it had to become a compile-time constant instead.
; The runtime ring window needs two more, and there is nowhere left to take
; them from.
;
; Two DPMI pages rather than one. The allocation is per display driver
; instance and happens once at DriverInit, so the cost is 4 KiB of one
; process's address space; the alternative was continuing to pick which
; addresses the 32-bit side is allowed to know, which is how the GTT size
; ended up as a constant rather than a field.
;
; Three pages since the trace identity (2026-10-06): two builds, a clock
; stamp and an eight-row process table did not fit the 164 bytes left.
;
; Five since the flipped-page cursor (2026-12-01): GDI's cursor shape,
; colour image and position, 4,372 bytes (velocity9x\flip_cursor.h), did
; not fit in three.
;
; Seven since what that cursor covers is shared too (2026-12-30): 4,136 bytes
; each for the page shown and the page leaving the screen.
V9X_DD_SHARED_BYTES EQU 28672

.code

EXTRN DIB_Enable:FAR
EXTRN CreateDIBPDevice:FAR
EXTRN DIB_BeginAccess:FAR
EXTRN DIB_EndAccess:FAR
EXTRN DIB_SetPaletteExt:FAR
EXTRN DIB_SetPaletteTranslateExt:FAR
EXTRN RESETHIRESMODE:FAR

; Our mini-VDD's private device id and API contract. Shared verbatim with
; src\minivdd32\loader.asm rather than copied from it: a driver reading a field
; from an offset the mini-VDD does not write assembles, links and installs
; cleanly, and then misreads the BIOS answers at boot with nothing pointing
; here.
include V9XMAPI.INC

VDD_DEVICE_ID          EQU 000ah
VDD_DRIVER_REGISTER    EQU 0080h
VDD_DRIVER_UNREGISTER  EQU 0081h
VDD_SAVE_DRIVER_STATE  EQU 0082h
VDD_REGISTER_DISPLAY_DRIVER_INFO EQU 0083h
VDD_GET_DISPLAY_CONFIG EQU 0085h
VDD_PRE_MODE_CHANGE    EQU 0086h
VDD_POST_MODE_CHANGE   EQU 0087h
STOP_IO_TRAP           EQU 4000h
START_IO_TRAP          EQU 4007h

PUBLIC V9XDIBENABLECALL
V9XDIBENABLECALL PROC FAR
    jmp DIB_Enable
V9XDIBENABLECALL ENDP

PUBLIC V9XCREATEDIBPDEVICECALL
V9XCREATEDIBPDEVICECALL PROC FAR
    ; CreateDIBPDevice is an unusual Win16 API: DIBENG returns its DWORD in
    ; EAX, while Open Watcom's 16-bit C ABI expects DWORD results in DX:AX.
    ; Convert explicitly; a transparent jump can turn a valid selector:0
    ; result into a false zero depending on the stale value in DX.
    ; Remove this wrapper's far return address so DIBENG sees the original
    ; Pascal argument frame immediately below its own return address.
    pop  dword ptr V9xCreateDibReturn
    call CreateDIBPDevice
    push dword ptr V9xCreateDibReturn
    mov  dx, ax
    shr  eax, 16
    xchg ax, dx
    retf
V9XCREATEDIBPDEVICECALL ENDP

; The GDI engine drain, in C. Called only from the two BeginAccess entries
; below and only when the dirty flag is set; it may touch MMIO, ports and
; DGROUP and nothing else, because it can run at interrupt time on a
; software-cursor draw.
EXTRN V9XGDIBEGINACCESSSLOW:FAR

; Drain pending engine work before the CPU touches the framebuffer.
;
; This macro is what both deBeginAccess entry points get. The DIB Engine calls
; through the PDEVICE with DS holding whatever its caller had, so the flag is
; reached through ES and an explicit DGROUP load - the same idiom every thunk
; in dib_thunks.asm uses, and the reason this is four instructions on the fast
; path rather than the two the plan describes. AX and ES are the caller-scratch
; registers of the Pascal convention and DIB_BeginAccess may clobber them
; itself, so tail-jumping to it after using them is transparent.
V9X_BEGIN_ACCESS_DRAIN MACRO
    LOCAL V9xDrainPending
    mov ax,DGROUP
    mov es,ax
    cmp word ptr es:_v9x_gdi_engine_dirty,0
    jne short V9xDrainPending
    jmp DIB_BeginAccess
V9xDrainPending:
    call V9XGDIBEGINACCESSSLOW
    jmp DIB_BeginAccess
ENDM

PUBLIC V9XDIBBEGINACCESS
V9XDIBBEGINACCESS PROC FAR
    V9X_BEGIN_ACCESS_DRAIN
V9XDIBBEGINACCESS ENDP

PUBLIC V9XDIBENDACCESS
V9XDIBENDACCESS PROC FAR
    jmp DIB_EndAccess
V9XDIBENDACCESS ENDP

; Typed entry points for cursor exclusion around a live mode switch. They
; are the same DIBENG routines as the deBeginAccess/deEndAccess pointers,
; re-exported so C code can call them with the full argument list.
; Typed forward of the DIB engine Control handler for the C escape
; dispatcher in dd16.c.
EXTRN DIB_Control:FAR
PUBLIC V9XDIBCONTROLCALL
V9XDIBCONTROLCALL PROC FAR
    jmp DIB_Control
V9XDIBCONTROLCALL ENDP

; Typed forward of the DIB Engine's BitBlt, for the C dispatcher's decline
; branch in gdi_accel.c.
;
; Ordinal 1 used to be an unconditional `jmp DIB_BitBlt` thunk in
; dib_thunks.asm. It is a C function now, and a C function cannot name
; DIB_BitBlt directly: this driver compiles PASCAL exports with their names
; uppercased (which is what `export Control.3=CONTROL` in the build script is
; about), so a C `extern WORD FAR PASCAL DIB_BitBlt(...)` would ask the linker
; for DIB_BITBLT and DIBENG.LIB supplies DIB_BitBlt. Every other DIBENG routine
; C code calls reaches it through a wrapper like this one for the same reason.
;
; Stack-transparent: the caller's eleven Pascal arguments are already below our
; far return address, and DIB_BitBlt pops them itself, so the jump lands the
; DIB Engine's return straight back at the C caller.
EXTRN DIB_BitBlt:FAR
PUBLIC V9XDIBBITBLTCALL
V9XDIBBITBLTCALL PROC FAR
    jmp DIB_BitBlt
V9XDIBBITBLTCALL ENDP

; The same two-hop route for ordinal 14. ExtTextOut is a C dispatcher in
; gdi_accel.c since build 005; its decline branch forwards to DIB_ExtTextOut
; and its accept branch to DIB_ExtTextOutExt, the DIB Engine entry that takes
; the twelve ExtTextOut arguments plus two driver callbacks and pops all
; fourteen itself. Both are stack-transparent tail jumps for the reason given
; above V9XDIBBITBLTCALL.
EXTRN DIB_ExtTextOut:FAR
PUBLIC V9XDIBEXTTEXTOUTCALL
V9XDIBEXTTEXTOUTCALL PROC FAR
    jmp DIB_ExtTextOut
V9XDIBEXTTEXTOUTCALL ENDP

EXTRN DIB_ExtTextOutExt:FAR
PUBLIC V9XDIBEXTTEXTOUTEXTCALL
V9XDIBEXTTEXTOUTEXTCALL PROC FAR
    jmp DIB_ExtTextOutExt
V9XDIBEXTTEXTOUTEXTCALL ENDP

IFDEF V9X_HW_CURSOR
; The same route for the cursor entries, which cursor16.c (intel-gma) and
; vm_hw16.c (vm) implement in C:
; SetCursor (ordinal 102) and MoveCursor (103) hand a shape the hardware
; cannot show, and every position, to the DIB Engine with the screen PDEVICE
; as the extra last argument, which dib_thunks.asm's forwards used to push.
EXTRN DIB_SetCursorExt:FAR
PUBLIC V9XDIBSETCURSORCALL
V9XDIBSETCURSORCALL PROC FAR
    jmp DIB_SetCursorExt
V9XDIBSETCURSORCALL ENDP

EXTRN DIB_MoveCursorExt:FAR
PUBLIC V9XDIBMOVECURSORCALL
V9XDIBMOVECURSORCALL PROC FAR
    jmp DIB_MoveCursorExt
V9XDIBMOVECURSORCALL ENDP
ENDIF

; V9xTrioPixTransWords(WORD source_selector, WORD source_offset, WORD words)
;
; Feed one run of string-bitmap words to the Trio64's pixel transfer register.
; A word port, so `rep outsw` is the whole transfer: no FIFO check in here -
; the C caller paces bursts against CMD_STATUS - and no tail handling, because
; the caller hands over whole words only and writes an odd trailing byte itself.
; The engine takes bit 15 of each word first, and the command's byte-swap bit
; is what puts the buffer's first byte there; see V9X_TRIO_CMD_RECT_CPU_MONO.
PUBLIC V9XTRIOPIXTRANSWORDS
V9XTRIOPIXTRANSWORDS PROC FAR
    push    bp
    mov     bp, sp
    push    ds
    push    si
    push    cx
    push    dx

    mov     cx, word ptr [bp+6]     ; words
    jcxz    short V9xPixTransDone
    mov     ds, word ptr [bp+10]    ; source selector
    mov     si, word ptr [bp+8]     ; source offset
    mov     dx, 0E2E8h              ; V9X_TRIO_PIX_TRANS
    cld
    rep     outsw

V9xPixTransDone:
    pop     dx
    pop     cx
    pop     si
    pop     ds
    pop     bp
    retf    6
V9XTRIOPIXTRANSWORDS ENDP

; Return the linear address of the mapped framebuffer aperture in DX:AX.
PUBLIC V9XLINEARBASE
V9XLINEARBASE PROC FAR
    mov     ax, word ptr V9xLinearAddress
    mov     dx, word ptr V9xLinearAddress+2
    retf
V9XLINEARBASE ENDP

; Allocate the DirectDraw shared block once: DPMI linear memory plus one
; LDT descriptor addressing it. Returns the selector in AX (0 on failure).
PUBLIC V9XDDSHAREDALLOC
V9XDDSHAREDALLOC PROC FAR
    push    bx
    push    cx
    push    dx
    push    si
    push    di

    cmp     V9xDdSharedSel, 0
    jne     short V9xDdSharedReady

    mov     bx, 0
    mov     cx, V9X_DD_SHARED_BYTES
    mov     ax, 0501h
    int     31h
    jc      short V9xDdSharedFailed
    mov     word ptr V9xDdSharedLin, cx
    mov     word ptr V9xDdSharedLin+2, bx

    xor     ax, ax
    mov     cx, 1
    int     31h
    jc      short V9xDdSharedFailed
    mov     V9xDdSharedSel, ax

    mov     bx, ax
    mov     dx, word ptr V9xDdSharedLin
    mov     cx, word ptr V9xDdSharedLin+2
    mov     ax, 0007h
    int     31h
    jc      short V9xDdSharedFreeSelector

    mov     bx, V9xDdSharedSel
    xor     cx, cx
    mov     dx, V9X_DD_SHARED_BYTES - 1
    mov     ax, 0008h
    int     31h
    jc      short V9xDdSharedFreeSelector

V9xDdSharedReady:
    mov     ax, V9xDdSharedSel
    jmp     short V9xDdSharedDone

V9xDdSharedFreeSelector:
    mov     bx, V9xDdSharedSel
    mov     ax, 0001h
    int     31h
    mov     V9xDdSharedSel, 0
V9xDdSharedFailed:
    xor     ax, ax
V9xDdSharedDone:
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    retf
V9XDDSHAREDALLOC ENDP

; WORD FAR PASCAL V9xRomSelector(void): a selector over linear C0000h-CFFFFh,
; the video BIOS as the system VM sees it, or 0. Linear, not physical: the
; first megabyte of the system VM is mapped where it lies, so no DPMI 0800h
; mapping is needed, and reading through it reads the shadow the BIOS runs
; from. Data only: the caller reads the ROM; it never writes through this.
V9X_ROM_LINEAR_HIGH equ 000Ch
V9X_ROM_LIMIT       equ 0FFFFh
PUBLIC V9XROMSELECTOR
V9XROMSELECTOR PROC FAR
    push    bx
    push    cx
    push    dx

    cmp     V9xRomSel, 0
    jne     short V9xRomSelectorReady

    xor     ax, ax
    mov     cx, 1
    int     31h
    jc      short V9xRomSelectorFailed
    mov     V9xRomSel, ax

    mov     bx, ax
    xor     dx, dx
    mov     cx, V9X_ROM_LINEAR_HIGH
    mov     ax, 0007h
    int     31h
    jc      short V9xRomSelectorFree

    mov     bx, V9xRomSel
    xor     cx, cx
    mov     dx, V9X_ROM_LIMIT
    mov     ax, 0008h
    int     31h
    jc      short V9xRomSelectorFree

V9xRomSelectorReady:
    mov     ax, V9xRomSel
    jmp     short V9xRomSelectorDone

V9xRomSelectorFree:
    mov     bx, V9xRomSel
    mov     ax, 0001h
    int     31h
    mov     V9xRomSel, 0
V9xRomSelectorFailed:
    xor     ax, ax
V9xRomSelectorDone:
    pop     dx
    pop     cx
    pop     bx
    retf
V9XROMSELECTOR ENDP

; ---------------------------------------------------------------------------
; ViRGE new-MMIO access for GDI acceleration.
;
; These three routines exist because of one measured compiler fact, not for
; convenience: this driver is built without a -3, so wcc emits 8086 code, and a
; `volatile DWORD FAR *` store compiles to TWO 16-bit writes. On the ViRGE that
; is wrong rather than merely slow - CMD_SET starts the blit, so a split write
; would trigger the engine on the low half with a stale high half, and a split
; SUBSYS_STAT read would sample the FIFO count and the idle bit at different
; instants. Every 32-bit engine register therefore goes through here, where
; .386p guarantees one bus cycle.
;
; Offsets are WORDs: every 2D register in include\velocity9x\s3_engine_regs.h
; is below 0x10000, which is exactly the constraint that makes one 64 KiB
; selector enough.

; V9xEngineSelector(DWORD linear_base, WORD limit): describe the engine's
; register window and return its selector in AX, 0 on failure.
;
; The base is the chip hook's control_linear_base: on the ViRGE the new-MMIO
; window at the 64 MiB BAR + 0x01000000 (limit 0xFFFF), on the Matrox the
; 16 KiB control aperture the mini-VDD mapped (limit 0x3FFF). The descriptor
; is allocated once; its base and limit are set on every call, so an Enable
; after the window moved describes the new one. Families with no MMIO engine
; never call this, so they allocate no descriptor at all.
;
; FAR PASCAL pushes left to right: linear_base at [bp+8], limit at [bp+6].
PUBLIC V9XENGINESELECTOR
V9XENGINESELECTOR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx

    ; No window mapped means nothing to describe.
    cmp     dword ptr [bp+8], 0
    je      short V9xEngineSelectorFailed

    mov     ax, V9xEngineSel
    cmp     ax, 0
    jne     short V9xEngineSelectorDescribe
    xor     ax, ax
    mov     cx, 1
    int     31h
    jc      short V9xEngineSelectorFailed
    mov     V9xEngineSel, ax

V9xEngineSelectorDescribe:
    mov     bx, V9xEngineSel
    mov     dx, word ptr [bp+8]
    mov     cx, word ptr [bp+10]
    mov     ax, 0007h
    int     31h
    jc      short V9xEngineSelectorFree

    mov     bx, V9xEngineSel
    xor     cx, cx
    mov     dx, word ptr [bp+6]
    mov     ax, 0008h
    int     31h
    jc      short V9xEngineSelectorFree

    mov     ax, V9xEngineSel
    jmp     short V9xEngineSelectorDone

V9xEngineSelectorFree:
    mov     bx, V9xEngineSel
    mov     ax, 0001h
    int     31h
    mov     V9xEngineSel, 0
V9xEngineSelectorFailed:
    xor     ax, ax
V9xEngineSelectorDone:
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    6
V9XENGINESELECTOR ENDP

; V9xEngineRead(WORD offset) -> DWORD in DX:AX, the Watcom 16-bit convention.
;
; FAR PASCAL pushes arguments left to right, so with the four-byte far return
; address below them the single WORD argument sits at [bp+6]. Reading through
; an unallocated selector would fault, so a zero selector answers 0 - which
; every caller already treats as "the engine is not there".
PUBLIC V9XENGINEREAD
V9XENGINEREAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     eax, eax
    mov     bx, V9xEngineSel
    or      bx, bx
    je      short V9xEngineReadDone
    mov     es, bx
    mov     bx, word ptr [bp+6]
    mov     eax, es:[bx]
V9xEngineReadDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     bx
    pop     bp
    retf    2
V9XENGINEREAD ENDP

IFDEF V9X_INTEL_GMA_FAMILY
; DWORD FAR PASCAL V9xGmadrRead(DWORD offset)
;
; Read one diagnostic dword through the framebuffer selector that
; V9XMAPAPERTURE already established over GMADR.  The C caller is responsible
; for proving the corresponding GTT PTE present before it comes here and for
; keeping the offset inside the VBE-reported aperture.  Keeping those policy
; checks out of this primitive also keeps this routine incapable of probing
; beyond the mapping in search of a boundary.
PUBLIC V9XGMADRREAD
V9XGMADRREAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     eax, eax
    mov     bx, V9xScreenSelector
    or      bx, bx
    je      short V9xGmadrReadDone
    mov     es, bx
    mov     ebx, dword ptr [bp+6]
    mov     eax, es:[ebx]
V9xGmadrReadDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     bx
    pop     bp
    retf    4
V9XGMADRREAD ENDP

; WORD FAR PASCAL V9xGmadrWrite(DWORD offset, DWORD value)
;
; The CPU's only working path into stolen memory. Measured 2026-09-14: a ring-0
; store through a _MapPhysToLinear mapping of BSM does not read back, while the
; GMADR aperture round-trips, which is what the aperture and the GTT exist for
; and what the Linux driver uses. Same selector and the same policy split as
; V9xGmadrRead: the C caller proves the PTE and keeps the offset inside the
; VBE-reported aperture, and this primitive stays incapable of searching for a
; boundary. Returns 1 when the selector existed.
PUBLIC V9XGMADRWRITE
V9XGMADRWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     ax, ax
    mov     bx, V9xScreenSelector
    or      bx, bx
    je      short V9xGmadrWriteDone
    mov     es, bx
    mov     ebx, dword ptr [bp+10]
    mov     eax, dword ptr [bp+6]
    mov     es:[ebx], eax
    mov     ax, 1
V9xGmadrWriteDone:
    pop     es
    pop     bx
    pop     bp
    retf    8
V9XGMADRWRITE ENDP

; From here to LEAFCODE ENDS: the Intel ring, register and cursor helpers
; for the Gen3 GDI copies and hardware cursor, in LEAFCODE with the C that
; calls them (gdi_gen3.c, cursor16.c), since _TEXT has no room for them.
; Every entry is FAR and none makes a near call, as for SSWCODE below; the
; class matches the -nc= those modules are compiled with, so the
; contributions combine into one NE segment.
LEAFCODE SEGMENT WORD PUBLIC 'LEAFCODE'
    ASSUME CS:LEAFCODE

; ---------------------------------------------------------------------------
; The GDI copies on the Gen3 blitter (src\display16\gdi_gen3.c,
; docs\plans\gen3-gdi-blitter.md).
;
; The ring and its status page are reached through the same mapping the HAL
; writes them through - the mini-VDD's ring window, ring_linear_base - so the
; two producers never alias one physical page under two memory types. HEAD
; and TAIL are reached through V9xEngineSel, described over BAR0 by
; V9XENGINESELECTOR. Every access is one 32-bit bus cycle (.386): this driver
; compiles 8086 code, where a C DWORD store is two 16-bit writes, and a TAIL
; that moved on its low half alone would start the GPU on a stale high half.

; WORD FAR PASCAL V9xI9xxRingSelector(DWORD linear_base, DWORD limit)
;
; Describe the ring window and return its selector in AX, 0 on failure. The
; descriptor is allocated once; base and limit are set on every call, so an
; Enable after the window moved describes the new one. linear_base at
; [bp+10], limit at [bp+6].
PUBLIC V9XI9XXRINGSELECTOR
V9XI9XXRINGSELECTOR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx

    cmp     dword ptr [bp+10], 0
    je      short V9xI9xxRingSelectorFailed

    mov     ax, V9xRingSel
    cmp     ax, 0
    jne     short V9xI9xxRingSelectorDescribe
    xor     ax, ax
    mov     cx, 1
    int     31h
    jc      short V9xI9xxRingSelectorFailed
    mov     V9xRingSel, ax

V9xI9xxRingSelectorDescribe:
    mov     bx, V9xRingSel
    mov     dx, word ptr [bp+10]
    mov     cx, word ptr [bp+12]
    mov     ax, 0007h
    int     31h
    jc      short V9xI9xxRingSelectorFree

    mov     bx, V9xRingSel
    mov     dx, word ptr [bp+6]
    mov     cx, word ptr [bp+8]
    mov     ax, 0008h
    int     31h
    jc      short V9xI9xxRingSelectorFree

    mov     ax, V9xRingSel
    jmp     short V9xI9xxRingSelectorDone

V9xI9xxRingSelectorFree:
    mov     bx, V9xRingSel
    mov     ax, 0001h
    int     31h
    mov     V9xRingSel, 0
V9xI9xxRingSelectorFailed:
    xor     ax, ax
V9xI9xxRingSelectorDone:
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XI9XXRINGSELECTOR ENDP

; DWORD FAR PASCAL V9xI9xxRingRead(DWORD offset)
;
; One dword of the ring window, for the GDI breadcrumb. 0 without a
; selector; the caller keeps the offset inside the limit it described.
PUBLIC V9XI9XXRINGREAD
V9XI9XXRINGREAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     eax, eax
    mov     bx, V9xRingSel
    or      bx, bx
    je      short V9xI9xxRingReadDone
    mov     es, bx
    mov     ebx, dword ptr [bp+6]
    mov     eax, es:[ebx]
V9xI9xxRingReadDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     bx
    pop     bp
    retf    4
V9XI9XXRINGREAD ENDP

; WORD FAR PASCAL V9xI9xxRingCopy(DWORD offset, const DWORD FAR *source,
;                                 WORD dwords)
;
; Copy a built stream into the ring at offset. Returns 1 when the selector
; existed. offset at [bp+12], source at [bp+8], dwords at [bp+6].
PUBLIC V9XI9XXRINGCOPY
V9XI9XXRINGCOPY PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    si
    push    ds
    push    es
    push    edi

    xor     ax, ax
    mov     bx, V9xRingSel
    or      bx, bx
    je      short V9xI9xxRingCopyDone
    mov     es, bx
    mov     edi, dword ptr [bp+12]
    mov     cx, word ptr [bp+6]
    lds     si, dword ptr [bp+8]
V9xI9xxRingCopyNext:
    jcxz    short V9xI9xxRingCopyCopied
    mov     eax, dword ptr [si]
    mov     es:[edi], eax
    add     si, 4
    add     edi, 4
    dec     cx
    jmp     short V9xI9xxRingCopyNext
V9xI9xxRingCopyCopied:
    mov     ax, 1
V9xI9xxRingCopyDone:
    pop     edi
    pop     es
    pop     ds
    pop     si
    pop     cx
    pop     bx
    pop     bp
    retf    10
V9XI9XXRINGCOPY ENDP

; DWORD FAR PASCAL V9xI9xxMmioRead(WORD offset)
;
; One 32-bit register through V9xEngineSel. 0 without a selector.
PUBLIC V9XI9XXMMIOREAD
V9XI9XXMMIOREAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     eax, eax
    mov     bx, V9xEngineSel
    or      bx, bx
    je      short V9xI9xxMmioReadDone
    mov     es, bx
    mov     bx, word ptr [bp+6]
    mov     eax, es:[bx]
V9xI9xxMmioReadDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     bx
    pop     bp
    retf    2
V9XI9XXMMIOREAD ENDP

; WORD FAR PASCAL V9xI9xxRingKick(WORD tail_register, DWORD tail)
;
; Move TAIL, after draining the write-combining buffers: the ring words just
; copied can still sit in them, and an uncached store is not promised to
; flush them first (the HAL's v9x_wc_drain, d3d_i9xx.c, for the same
; reason). A locked operation drains them (Intel SDM vol. 3, 11.3.1); this
; one ORs zero into the word this routine itself pushed. tail_register at
; [bp+10], tail at [bp+6]. Returns 1 when the selector existed.
PUBLIC V9XI9XXRINGKICK
V9XI9XXRINGKICK PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     ax, ax
    mov     bx, V9xEngineSel
    or      bx, bx
    je      short V9xI9xxRingKickDone
    mov     es, bx
    lock or word ptr [bp-2], 0
    mov     eax, dword ptr [bp+6]
    mov     bx, word ptr [bp+10]
    mov     es:[bx], eax
    mov     ax, 1
V9xI9xxRingKickDone:
    pop     es
    pop     bx
    pop     bp
    retf    6
V9XI9XXRINGKICK ENDP

; ---------------------------------------------------------------------------
; The hardware cursor (src\display16\cursor16.c,
; docs\plans\gen3-hardware-cursor.md). Same .386 rule as above: every
; register access is one 32-bit bus cycle.

; WORD FAR PASCAL V9xI9xxDisplaySelector(DWORD linear_base, WORD limit)
;
; Describe V9xDisplaySel and return it in AX, 0 on failure. Allocated once;
; base and limit set on every call. linear_base at [bp+8], limit at [bp+6].
PUBLIC V9XI9XXDISPLAYSELECTOR
V9XI9XXDISPLAYSELECTOR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx

    cmp     dword ptr [bp+8], 0
    je      short V9xI9xxDisplaySelectorFailed

    mov     ax, V9xDisplaySel
    cmp     ax, 0
    jne     short V9xI9xxDisplaySelectorDescribe
    xor     ax, ax
    mov     cx, 1
    int     31h
    jc      short V9xI9xxDisplaySelectorFailed
    mov     V9xDisplaySel, ax

V9xI9xxDisplaySelectorDescribe:
    mov     bx, V9xDisplaySel
    mov     dx, word ptr [bp+8]
    mov     cx, word ptr [bp+10]
    mov     ax, 0007h
    int     31h
    jc      short V9xI9xxDisplaySelectorFree

    mov     bx, V9xDisplaySel
    xor     cx, cx
    mov     dx, word ptr [bp+6]
    mov     ax, 0008h
    int     31h
    jc      short V9xI9xxDisplaySelectorFree

    mov     ax, V9xDisplaySel
    jmp     short V9xI9xxDisplaySelectorDone

V9xI9xxDisplaySelectorFree:
    mov     bx, V9xDisplaySel
    mov     ax, 0001h
    int     31h
    mov     V9xDisplaySel, 0
V9xI9xxDisplaySelectorFailed:
    xor     ax, ax
V9xI9xxDisplaySelectorDone:
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    6
V9XI9XXDISPLAYSELECTOR ENDP

; DWORD FAR PASCAL V9xI9xxDisplayRead(WORD offset)
;
; One dword through V9xDisplaySel. 0 without a selector.
PUBLIC V9XI9XXDISPLAYREAD
V9XI9XXDISPLAYREAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     eax, eax
    mov     bx, V9xDisplaySel
    or      bx, bx
    je      short V9xI9xxDisplayReadDone
    mov     es, bx
    mov     bx, word ptr [bp+6]
    mov     eax, es:[bx]
V9xI9xxDisplayReadDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     bx
    pop     bp
    retf    2
V9XI9XXDISPLAYREAD ENDP

; WORD FAR PASCAL V9xI9xxDisplayWrite(WORD offset, DWORD value)
;
; One register through V9xDisplaySel, after draining the write-combining
; buffers, as V9XI9XXRINGKICK does: the cursor image written through the
; aperture just before must be in memory when the BASE write arms the
; display engine to fetch it. offset at [bp+10], value at [bp+6]. Returns 1
; when the selector existed.
PUBLIC V9XI9XXDISPLAYWRITE
V9XI9XXDISPLAYWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     ax, ax
    mov     bx, V9xDisplaySel
    or      bx, bx
    je      short V9xI9xxDisplayWriteDone
    mov     es, bx
    lock or word ptr [bp-2], 0
    mov     eax, dword ptr [bp+6]
    mov     bx, word ptr [bp+10]
    mov     es:[bx], eax
    mov     ax, 1
V9xI9xxDisplayWriteDone:
    pop     es
    pop     bx
    pop     bp
    retf    6
V9XI9XXDISPLAYWRITE ENDP

; WORD FAR PASCAL V9xGmadrCopy(DWORD offset, const DWORD FAR *source,
;                              WORD dwords)
;
; Copy dwords into the aperture at offset through V9xScreenSelector: a row
; of the cursor image. The same policy split as V9xGmadrWrite: the C caller
; keeps the offset inside the reserve. offset at [bp+12], source at [bp+8],
; dwords at [bp+6]. Returns 1 when the selector existed.
PUBLIC V9XGMADRCOPY
V9XGMADRCOPY PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    si
    push    ds
    push    es
    push    edi

    xor     ax, ax
    mov     bx, V9xScreenSelector
    or      bx, bx
    je      short V9xGmadrCopyDone
    mov     es, bx
    mov     edi, dword ptr [bp+12]
    mov     cx, word ptr [bp+6]
    lds     si, dword ptr [bp+8]
V9xGmadrCopyNext:
    jcxz    short V9xGmadrCopyCopied
    mov     eax, dword ptr [si]
    mov     es:[edi], eax
    add     si, 4
    add     edi, 4
    dec     cx
    jmp     short V9xGmadrCopyNext
V9xGmadrCopyCopied:
    mov     ax, 1
V9xGmadrCopyDone:
    pop     edi
    pop     es
    pop     ds
    pop     si
    pop     cx
    pop     bx
    pop     bp
    retf    10
V9XGMADRCOPY ENDP

; Pack one XRGB8888 DIB scanline into RGB565. The Win16 C compilation
; targets an 8086, so do the shifts on a whole source pixel here.
PUBLIC V9XHSWCONVERT565
V9XHSWCONVERT565 PROC FAR
    push bp
    mov bp,sp
    push ds
    push es
    push si
    push di
    push cx
    push edx
    push ebx
    lds si,dword ptr [bp+12]
    les di,dword ptr [bp+8]
    mov cx,word ptr [bp+6]
HswConvertPixel:
    lodsd
    mov edx,eax
    mov ebx,eax
    shr eax,8
    and ax,0f800h
    shr edx,5
    and dx,07e0h
    or ax,dx
    shr ebx,3
    and bx,001fh
    or ax,bx
    stosw
    loop HswConvertPixel
    pop ebx
    pop edx
    pop cx
    pop di
    pop si
    pop es
    pop ds
    pop bp
    retf 10
V9XHSWCONVERT565 ENDP

; DIB selectors can span 64 KiB. Check the full linear offset of all
; 32 RGB555 pixels before reading through DS:ESI.
PUBLIC V9XHSWREADICONROW
V9XHSWREADICONROW PROC FAR
    push bp
    mov bp,sp
    push ds
    push es
    push esi
    push di
    mov ax,word ptr [bp+14]
    verr ax
    jnz short icon_read_fail
    lsl ecx,eax
    jnz short icon_read_fail
    mov esi,dword ptr [bp+10]
    sub ecx,esi
    jc short icon_read_fail
    cmp ecx,63
    jb short icon_read_fail
    mov ds,ax
    les di,dword ptr [bp+6]
    mov cx,16
icon_read_loop:
    mov eax,dword ptr [esi]
    stosd
    add esi,4
    loop icon_read_loop
    mov ax,1
    jmp short icon_read_done
icon_read_fail:
    xor ax,ax
icon_read_done:
    pop di
    pop esi
    pop es
    pop ds
    pop bp
    retf 10
V9XHSWREADICONROW ENDP

PUBLIC V9XHSWANDICONROW
V9XHSWANDICONROW PROC FAR
    push bp
    mov bp,sp
    push ds
    push es
    push edi
    push si
    mov ax,V9xScreenSelector
    test ax,ax
    jz short icon_and_done
    mov es,ax
    mov edi,dword ptr [bp+12]
    lds si,dword ptr [bp+8]
    mov cx,word ptr [bp+6]
icon_and_loop:
    lodsd
    test eax,eax
    jz short icon_store_black       ; avoid an unnecessary framebuffer read
    and dword ptr es:[edi],eax
    jmp short icon_and_next
icon_store_black:
    mov dword ptr es:[edi],eax
icon_and_next:
    add edi,4
    loop icon_and_loop
    lock or word ptr [bp-2],0       ; drain write-combined framebuffer stores
    mov ax,1
icon_and_done:
    pop si
    pop edi
    pop es
    pop ds
    pop bp
    retf 10
V9XHSWANDICONROW ENDP

; Expand a black/white GDI mask directly into the write-combined screen.
; A set source bit preserves the destination. A clear bit replaces it with
; a constant. Neither case needs a framebuffer read. Bounds, pitches and
; the entire source selector span have already been checked by gdi_hsw.c.
; V9xHswMask(pixel_bytes, offset, dst_pitch, src, src_pitch, bit, width, height, colour)
PUBLIC V9XHSWMASK
V9XHSWMASK PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    si
    push    edi
    push    ds
    push    es
    mov     bx, V9xScreenSelector
    xor     ax, ax
    test    bx, bx
    jz      short HswMaskDone
    mov     es, bx
    lds     si, dword ptr [bp+18]
    mov     edi, dword ptr [bp+24]
    mov     eax, dword ptr [bp+6]
    movzx   edx, word ptr [bp+28]
    mov     bh, 80h
    mov     cl, byte ptr [bp+14]
    shr     bh, cl
HswMaskRow:
    push    si
    push    edi
    mov     bl, bh
    mov     cx, word ptr [bp+12]
HswMaskPixel:
    test    byte ptr [si], bl
    jnz     short HswMaskAdvance
    cmp     dl, 2
    je      short HswMaskWord
    mov     es:[edi], eax
    jmp     short HswMaskAdvance
HswMaskWord:
    mov     es:[edi], ax
HswMaskAdvance:
    add     edi, edx
    ror     bl, 1
    jnc     short HswMaskSameByte
    inc     si
HswMaskSameByte:
    loop    HswMaskPixel
    pop     edi
    pop     si
    movzx   ecx, word ptr [bp+22]
    add     edi, ecx
    add     si, word ptr [bp+16]
    dec     word ptr [bp+10]
    jnz     short HswMaskRow
    lock or word ptr [bp-2], 0
    mov     ax, 1
HswMaskDone:
    pop     es
    pop     ds
    pop     edi
    pop     si
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    24
V9XHSWMASK ENDP

LEAFCODE ENDS

.code

; V9xGmadrFill was removed on 2026-09-15. The GPU fills its own render
; target with an XY_COLOR_BLT now, and the CPU does not write that memory
; at all - a condition of the Phase 5 errata gate opening. A bulk-store
; primitive that nothing calls is worse than none: it is a loaded weapon
; with the safety catch in a different file.
ENDIF

; V9xEngineWrite(WORD offset, DWORD value). One 32-bit store, or nothing.
;
; Pushed left to right, so value (four bytes, last pushed) is at [bp+6] and
; offset is above it at [bp+10].
PUBLIC V9XENGINEWRITE
V9XENGINEWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    mov     bx, V9xEngineSel
    or      bx, bx
    je      short V9xEngineWriteDone
    mov     es, bx
    mov     bx, word ptr [bp+10]
    mov     eax, dword ptr [bp+6]
    mov     es:[bx], eax
V9xEngineWriteDone:
    pop     es
    pop     bx
    pop     bp
    retf    6
V9XENGINEWRITE ENDP

; V9xEngineImageRow(WORD source_selector, WORD source_offset, WORD bytes)
;
; Push one scanline of image data into the ViRGE's image-transfer window, which
; S3.INC:688 places at MMIO offset 0 - inside the 64 KiB window V9xEngineSel
; already covers, so this needs no mapping of its own.
;
; Three things about this are copied from the reference driver's ColorSourceBlt
; (98DDK\src\display\mini\s3v\S3BLT.ASM:1400-1460) rather than invented:
;
;  - The destination offset restarts at 0 for every row. The window is a FIFO
;    port, not memory; writing further into it is meaningless.
;  - There is no FIFO polling in the loop. The engine throttles the bus itself
;    and the writes stall until it can accept them, so a pacing loop here would
;    be a slower way to do nothing.
;  - The tail is handled without ever reading past the source. A row is not
;    necessarily a whole number of dwords, and `rep movsd` rounded up would read
;    up to three bytes beyond the bitmap - which in a display driver is a GP
;    fault, not a rounding error. Whole dwords go first, then the remaining one
;    to three bytes are assembled into a register and written as a single dword,
;    because the window takes dword writes.
;
; The engine consumes exactly the pixel count the command told it to expect, so
; the padding bits in that final dword are discarded by the hardware.
PUBLIC V9XENGINEIMAGEROW
V9XENGINEIMAGEROW PROC FAR
    push    bp
    mov     bp, sp
    push    ds
    push    si
    push    di
    push    cx
    push    bx
    push    ax

    mov     ax, V9xEngineSel
    or      ax, ax
    je      short V9xImageRowDone

    mov     es, ax
    xor     di, di                  ; ES:DI -> IMAGE_XFER, offset 0 always
    mov     cx, word ptr [bp+6]     ; bytes
    mov     ds, word ptr [bp+10]    ; source selector
    mov     si, word ptr [bp+8]     ; source offset

    mov     bx, cx
    shr     cx, 2                   ; whole dwords
    jz      short V9xImageRowTail
    cld
    rep     movsd

V9xImageRowTail:
    and     bx, 3                   ; leftover 1..3 bytes, or none
    jz      short V9xImageRowDone
    ; Assemble the tail a byte at a time, from the last byte down to the first,
    ; shifting left as we go. Reading a whole dword is what would fault here;
    ; the reference avoids that by reading from *before* the end and shifting
    ; down, which needs the row to be at least a dword long. Building the value
    ; upward needs no such assumption and no compensating shift.
    ;
    ; Traced, because the obvious alternative is wrong: loading each byte into
    ; AH and rotating right lands the bytes correctly only for a full dword. For
    ; two bytes it leaves them at opposite ends of the register, and any single
    ; shift that rescues one discards the other.
    ;
    ; b0 must end up in the dword's byte 0, so with N bytes:
    ;   N=1 -> 0x000000b0, N=2 -> 0x0000b1b0, N=3 -> 0x00b2b1b0
    xor     eax, eax
    mov     cx, bx
    add     si, bx                  ; one past the row's last byte
V9xImageRowTailByte:
    dec     si
    shl     eax, 8
    mov     al, ds:[si]
    loop    V9xImageRowTailByte
    mov     es:[di], eax

V9xImageRowDone:
    pop     ax
    pop     bx
    pop     cx
    pop     di
    pop     si
    pop     ds
    pop     bp
    retf    6
V9XENGINEIMAGEROW ENDP

; Return the linear address of the DirectDraw shared block in DX:AX.
PUBLIC V9XDDSHAREDLINEAR
V9XDDSHAREDLINEAR PROC FAR
    mov     ax, word ptr V9xDdSharedLin
    mov     dx, word ptr V9xDdSharedLin+2
    retf
V9XDDSHAREDLINEAR ENDP

IFDEF V9X_SCREEN_SHADOW
; ---------------------------------------------------------------------------
; The vbe screen shadow's memory and its copy loop (src\display16\shadow16.c,
; docs\plans\vbe-shadow-framebuffer.md).
;
; DPMI rather than the mini-VDD: the DirectDraw shared block above is the same
; kind of memory reached the same two ways - a selector here, a linear address
; in the HAL - and has been since the HAL existed. The block is locked (0600h)
; because the DIB Engine draws the software cursor into it from the mouse
; interrupt.

; WORD FAR PASCAL V9xShadowAlloc(DWORD bytes): a selector over at least
; `bytes` of locked memory, 0 on failure. The same size again returns the
; block already held; a different one frees it first. FAR PASCAL with one
; dword argument: bytes at [bp+6].
PUBLIC V9XSHADOWALLOC
V9XSHADOWALLOC PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di

    ; Whole pages, so the limit below ends in FFFh as DPMI 0008h requires
    ; above 1 MiB.
    mov     eax, dword ptr [bp+6]
    add     eax, 0FFFh
    and     eax, 0FFFFF000h
    jz      V9xShadowAllocFailed

    cmp     dword ptr V9xShadowHandle, 0
    je      short V9xShadowAllocNew
    cmp     eax, dword ptr V9xShadowBytes
    je      V9xShadowAllocReady
    push    eax
    call    far ptr V9XSHADOWFREE
    pop     eax

V9xShadowAllocNew:
    mov     dword ptr V9xShadowBytes, eax
    mov     cx, ax
    shr     eax, 16
    mov     bx, ax
    mov     ax, 0501h               ; BX:CX size -> BX:CX linear, SI:DI handle
    int     31h
    jc      V9xShadowAllocFailed
    mov     word ptr V9xShadowLin, cx
    mov     word ptr V9xShadowLin+2, bx
    mov     word ptr V9xShadowHandle, di
    mov     word ptr V9xShadowHandle+2, si

    mov     di, word ptr V9xShadowBytes
    mov     si, word ptr V9xShadowBytes+2
    mov     ax, 0600h               ; lock BX:CX for SI:DI bytes
    int     31h
    jc      short V9xShadowAllocUnwind

    cmp     V9xShadowSel, 0
    jne     short V9xShadowAllocDescribe
    xor     ax, ax
    mov     cx, 1
    int     31h
    jc      short V9xShadowAllocUnlock
    mov     V9xShadowSel, ax

V9xShadowAllocDescribe:
    mov     bx, V9xShadowSel
    mov     dx, word ptr V9xShadowLin
    mov     cx, word ptr V9xShadowLin+2
    mov     ax, 0007h
    int     31h
    jc      short V9xShadowAllocUnlock
    mov     eax, dword ptr V9xShadowBytes
    dec     eax
    mov     dx, ax
    shr     eax, 16
    mov     cx, ax
    mov     bx, V9xShadowSel
    mov     ax, 0008h
    int     31h
    jc      short V9xShadowAllocUnlock

V9xShadowAllocReady:
    mov     ax, V9xShadowSel
    jmp     short V9xShadowAllocDone

V9xShadowAllocUnlock:
    mov     bx, word ptr V9xShadowLin+2
    mov     cx, word ptr V9xShadowLin
    mov     si, word ptr V9xShadowBytes+2
    mov     di, word ptr V9xShadowBytes
    mov     ax, 0601h
    int     31h
V9xShadowAllocUnwind:
    mov     si, word ptr V9xShadowHandle+2
    mov     di, word ptr V9xShadowHandle
    mov     ax, 0502h
    int     31h
    mov     dword ptr V9xShadowHandle, 0
    mov     dword ptr V9xShadowLin, 0
    mov     dword ptr V9xShadowBytes, 0
V9xShadowAllocFailed:
    xor     ax, ax
V9xShadowAllocDone:
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XSHADOWALLOC ENDP

; void FAR PASCAL V9xShadowFree(void): unlock and free the block. The
; descriptor is kept, described as one byte at linear 0, so nothing reaching
; it afterwards lands in memory DPMI has handed to someone else.
PUBLIC V9XSHADOWFREE
V9XSHADOWFREE PROC FAR
    push    ax
    push    bx
    push    cx
    push    dx
    push    si
    push    di

    cmp     dword ptr V9xShadowHandle, 0
    je      short V9xShadowFreeDone

    mov     bx, word ptr V9xShadowLin+2
    mov     cx, word ptr V9xShadowLin
    mov     si, word ptr V9xShadowBytes+2
    mov     di, word ptr V9xShadowBytes
    mov     ax, 0601h
    int     31h
    mov     si, word ptr V9xShadowHandle+2
    mov     di, word ptr V9xShadowHandle
    mov     ax, 0502h
    int     31h
    mov     dword ptr V9xShadowHandle, 0
    mov     dword ptr V9xShadowLin, 0
    mov     dword ptr V9xShadowBytes, 0

    mov     bx, V9xShadowSel
    or      bx, bx
    jz      short V9xShadowFreeDone
    xor     cx, cx
    xor     dx, dx
    mov     ax, 0007h
    int     31h
    mov     bx, V9xShadowSel
    xor     cx, cx
    xor     dx, dx
    mov     ax, 0008h
    int     31h

V9xShadowFreeDone:
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     ax
    retf
V9XSHADOWFREE ENDP

; DWORD FAR PASCAL V9xShadowLinear(void): the block's linear address in
; DX:AX, 0 when none is held. The HAL's half of option B reaches it there.
PUBLIC V9XSHADOWLINEAR
V9XSHADOWLINEAR PROC FAR
    mov     ax, word ptr V9xShadowLin
    mov     dx, word ptr V9xShadowLin+2
    retf
V9XSHADOWLINEAR ENDP

; void FAR PASCAL V9xShadowFlush(DWORD offset, WORD row_bytes, WORD rows,
;                                DWORD pitch)
;
; Copy `rows` rows of `row_bytes` from the shadow to the frame buffer, both at
; `offset` and stepping by `pitch`. Pascal pushes left to right: pitch at
; [bp+6], rows [bp+10], row_bytes [bp+12], offset [bp+14].
;
; Runs from the mouse interrupt (the cursor flushes), so it touches the two
; selectors and nothing else, and saves every 32-bit register it uses: the
; DIB Engine keeps values in the high halves across its calls into the driver.
;
; The 67h prefixes make the string moves use ESI/EDI, because both blocks are
; larger than 64 KiB. Each iteration of a rep move completes before an
; interrupt is taken, so a cursor flush that interrupts this one never has
; its newer pixels overwritten with older ones.
;
; The frame buffer side is offset by _v9x_shadow_page (256-byte units, 0
; for the GDI page): GDI drawing on under a full-screen program that has
; stopped flipping goes to the page on screen (shadow16.c,
; velocity9x\shadow.h). Read once into the frame at [bp-32]; the exit
; restores SP from BP, since the early exits come before that push.
; _v9x_shadow_page is declared in .data with _v9x_gdi_engine_dirty: an
; EXTRN here, in .code, made MASM read it through CS, a code word, and on
; the t630 (boot 17) every desktop copy went to a wrong page.
PUBLIC V9XSHADOWFLUSH
V9XSHADOWFLUSH PROC FAR
    push    bp
    mov     bp, sp
    push    ds
    push    es
    push    eax
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi

    mov     ax, DGROUP
    mov     ds, ax
    mov     bx, V9xShadowSel
    mov     dx, V9xScreenSelector
    or      bx, bx
    jz      short V9xShadowFlushDone
    or      dx, dx
    jz      short V9xShadowFlushDone
    cmp     dword ptr V9xShadowHandle, 0
    je      short V9xShadowFlushDone
    movzx   ecx, _v9x_shadow_page
    shl     ecx, 8
    push    ecx
    mov     es, dx
    mov     ds, bx

    mov     ebx, dword ptr [bp+14]
    movzx   edx, word ptr [bp+12]
    mov     ax, word ptr [bp+10]
    cld
V9xShadowFlushRow:
    or      ax, ax
    jz      short V9xShadowFlushDone
    mov     esi, ebx
    mov     edi, ebx
    add     edi, dword ptr [bp-32]
    mov     ecx, edx
    shr     ecx, 2
    db      67h
    rep     movsd
    mov     ecx, edx
    and     ecx, 3
    db      67h
    rep     movsb
    add     ebx, dword ptr [bp+6]
    dec     ax
    jmp     short V9xShadowFlushRow

V9xShadowFlushDone:
    lea     sp, [bp-28]
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    pop     eax
    pop     es
    pop     ds
    pop     bp
    retf    12
V9XSHADOWFLUSH ENDP

; void FAR PASCAL V9xShadowRow(DWORD offset, WORD bytes, void FAR *row,
;                              WORD way)
;
; One run of bytes between memory a C far pointer reaches and the shadow or
; the frame buffer, which are both larger than a segment. way bit 0: the
; shadow, else the frame buffer at the page V9xShadowFlush copies to, or at its
; start with bit 2 (V9X_DCE_CURSOR); bit 1: write it from row, else read it into row. Also run from the mouse
; interrupt.
PUBLIC V9XSHADOWROW
V9XSHADOWROW PROC FAR
    push    bp
    mov     bp, sp
    push    ds
    push    es
    push    eax
    push    ecx
    push    edx
    push    esi
    push    edi

    mov     ax, DGROUP
    mov     ds, ax
    cmp     dword ptr V9xShadowHandle, 0
    je      short V9xShadowRowDone
    mov     edx, dword ptr [bp+14]
    mov     ax, V9xShadowSel
    test    word ptr [bp+6], 1
    jnz     short V9xShadowRowSide
    mov     ax, V9xScreenSelector
IFDEF V9X_DCE_CURSOR
    ; The pointer's image: an offset from the frame buffer's start.
    test    word ptr [bp+6], 4
    jnz     short V9xShadowRowSide
ENDIF
    movzx   ecx, _v9x_shadow_page
    shl     ecx, 8
    add     edx, ecx
V9xShadowRowSide:
    or      ax, ax
    jz      short V9xShadowRowDone
    cld
    movzx   ecx, word ptr [bp+12]
    test    word ptr [bp+6], 2
    jnz     short V9xShadowRowWrite
    les     di, dword ptr [bp+8]
    movzx   edi, di
    mov     esi, edx
    mov     ds, ax
    jmp     short V9xShadowRowCopy
V9xShadowRowWrite:
    lds     si, dword ptr [bp+8]
    movzx   esi, si
    mov     edi, edx
    mov     es, ax
V9xShadowRowCopy:
    mov     edx, ecx
    shr     ecx, 2
    db      67h
    rep     movsd
    mov     ecx, edx
    and     ecx, 3
    db      67h
    rep     movsb

V9xShadowRowDone:
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     eax
    pop     es
    pop     ds
    pop     bp
    retf    12
V9XSHADOWROW ENDP

; void FAR PASCAL V9xShadowFetch(DWORD offset, WORD row_bytes, WORD rows,
;                                DWORD pitch)
;
; V9xShadowFlush the other way: from the frame buffer into the shadow. The
; deferred read-back (shadow16.c, v9x_shadow_stale_take): an engine copy
; wrote these pixels to the frame buffer only, and GDI or the cursor is about
; to read or draw over them. Same frame, same registers saved, and also run
; from the mouse interrupt.
PUBLIC V9XSHADOWFETCH
V9XSHADOWFETCH PROC FAR
    push    bp
    mov     bp, sp
    push    ds
    push    es
    push    eax
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi

    mov     ax, DGROUP
    mov     ds, ax
    mov     bx, V9xShadowSel
    mov     dx, V9xScreenSelector
    or      bx, bx
    jz      short V9xShadowFetchDone
    or      dx, dx
    jz      short V9xShadowFetchDone
    cmp     dword ptr V9xShadowHandle, 0
    je      short V9xShadowFetchDone
    ; The frame buffer side, as V9xShadowFlush's: from the page on screen.
    movzx   ecx, _v9x_shadow_page
    shl     ecx, 8
    push    ecx
    mov     es, bx
    mov     ds, dx

    mov     ebx, dword ptr [bp+14]
    movzx   edx, word ptr [bp+12]
    mov     ax, word ptr [bp+10]
    cld
V9xShadowFetchRow:
    or      ax, ax
    jz      short V9xShadowFetchDone
    mov     esi, ebx
    add     esi, dword ptr [bp-32]
    mov     edi, ebx
    mov     ecx, edx
    shr     ecx, 2
    db      67h
    rep     movsd
    mov     ecx, edx
    and     ecx, 3
    db      67h
    rep     movsb
    add     ebx, dword ptr [bp+6]
    dec     ax
    jmp     short V9xShadowFetchRow

V9xShadowFetchDone:
    lea     sp, [bp-28]
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    pop     eax
    pop     es
    pop     ds
    pop     bp
    retf    12
V9XSHADOWFETCH ENDP

IFDEF V9X_CONVERT_16BPP
; In LEAFCODE with shadow16.c, their one caller, because the nvidia image's
; _TEXT is at its budget. FAR entries that make no near call.
LEAFCODE SEGMENT WORD PUBLIC 'LEAFCODE'
    ASSUME CS:LEAFCODE

; DWORD FAR PASCAL V9xPhysicalRam(void): the machine's RAM in bytes, 0 when
; DPMI does not say. Function 0500h fills 48 bytes; the dword at 18h is the
; physical pages (DPMI 0.9, "Get Free Memory Information"), -1 for unknown.
; A block of RAM that would not fit the answer reads as 0 too.
PUBLIC V9XPHYSICALRAM
V9XPHYSICALRAM PROC FAR
    push    bp
    mov     bp, sp
    sub     sp, 48
    push    es
    push    di
    push    ss
    pop     es
    lea     di, [bp-48]
    mov     dword ptr [bp-24], 0
    mov     ax, 0500h
    int     31h
    xor     ax, ax
    xor     dx, dx
    mov     cx, word ptr [bp-22]    ; pages, high word: at 4 GiB it is 10h
    cmp     cx, 10h
    jae     short V9xPhysicalRamDone
    mov     dx, cx
    mov     cx, word ptr [bp-24]
    ; pages << 12: DX:AX = CX:0000 with the high word above it, over 16.
    shl     dx, 12
    mov     ax, cx
    shr     ax, 4
    or      dx, ax
    mov     ax, cx
    shl     ax, 12
V9xPhysicalRamDone:
    pop     di
    pop     es
    mov     sp, bp
    pop     bp
    retf
V9XPHYSICALRAM ENDP

; void FAR PASCAL V9xShadowConvert(WORD convert, DWORD source, DWORD screen,
;                                  WORD count, WORD rows, DWORD source_pitch,
;                                  DWORD screen_pitch)
;
; A converted or a copied mode's copy out (velocity9x\convert16.h), from the
; block at `source` to the screen at `screen`. With `convert`, `rows` rows of
; `count` 5:6:5 pixels to a 32 bpp screen; without, of `count` bytes as they
; are. Pascal pushes left to right: screen_pitch at [bp+6], source_pitch
; [bp+10], rows [bp+14], count [bp+16], screen [bp+18], source [bp+22],
; convert [bp+26]. The offsets and the row count are stepped in place.
;
; The arithmetic is v9x_convert_565's (src\common\convert16.c), which the host
; tests hold. Runs from the mouse interrupt, so the same registers are saved
; as in V9xShadowFlush. Unlike a rep move, a pixel here is a read, some
; arithmetic and a write: a cursor copy that interrupts between them can have
; that one pixel written over with what it was before, until the next copy.
PUBLIC V9XSHADOWCONVERT
V9XSHADOWCONVERT PROC FAR
    push    bp
    mov     bp, sp
    push    ds
    push    es
    push    eax
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi

    mov     ax, DGROUP
    mov     ds, ax
    mov     bx, V9xShadowSel
    mov     dx, V9xScreenSelector
    or      bx, bx
    jz      V9xShadowConvertDone
    or      dx, dx
    jz      V9xShadowConvertDone
    cmp     dword ptr V9xShadowHandle, 0
    je      V9xShadowConvertDone
    cmp     word ptr [bp+16], 0
    je      V9xShadowConvertDone
    mov     es, dx
    mov     ds, bx
    cld

V9xShadowConvertRow:
    cmp     word ptr [bp+14], 0
    je      V9xShadowConvertDone
    mov     esi, dword ptr [bp+22]
    mov     edi, dword ptr [bp+18]
    movzx   ecx, word ptr [bp+16]
    cmp     word ptr [bp+26], 0
    jne     short V9xShadowConvertPixel
    mov     edx, ecx
    shr     ecx, 2
    db      67h
    rep     movsd
    mov     ecx, edx
    and     ecx, 3
    db      67h
    rep     movsb
    jmp     short V9xShadowConvertNext
V9xShadowConvertPixel:
    movzx   eax, word ptr ds:[esi]
    mov     edx, eax
    mov     ebx, eax
    and     eax, 0F800h
    shl     eax, 8
    and     edx, 07E0h
    shl     edx, 5
    and     ebx, 001Fh
    shl     ebx, 3
    or      eax, edx
    or      eax, ebx
    mov     edx, eax
    mov     ebx, eax
    shr     edx, 5
    and     edx, 00070007h
    shr     ebx, 6
    and     ebx, 0300h
    or      eax, edx
    or      eax, ebx
    mov     dword ptr es:[edi], eax
    add     esi, 2
    add     edi, 4
    dec     ecx
    jnz     short V9xShadowConvertPixel

V9xShadowConvertNext:
    mov     eax, dword ptr [bp+10]
    add     dword ptr [bp+22], eax
    mov     eax, dword ptr [bp+6]
    add     dword ptr [bp+18], eax
    dec     word ptr [bp+14]
    jmp     short V9xShadowConvertRow

V9xShadowConvertDone:
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    pop     eax
    pop     es
    pop     ds
    pop     bp
    retf    22
V9XSHADOWCONVERT ENDP
LEAFCODE ENDS

.code
ENDIF

; void FAR PASCAL V9xShadowZero(void): clear the whole block, so the shadow
; and a frame buffer cleared by the mode set start out agreeing.
PUBLIC V9XSHADOWZERO
V9XSHADOWZERO PROC FAR
    push    es
    push    eax
    push    ecx
    push    edi

    mov     ax, V9xShadowSel
    or      ax, ax
    jz      short V9xShadowZeroDone
    cmp     dword ptr V9xShadowHandle, 0
    je      short V9xShadowZeroDone
    mov     es, ax
    mov     ecx, dword ptr V9xShadowBytes
    shr     ecx, 2
    xor     eax, eax
    xor     edi, edi
    cld
    db      67h
    rep     stosd

V9xShadowZeroDone:
    pop     edi
    pop     ecx
    pop     eax
    pop     es
    retf
V9XSHADOWZERO ENDP
ENDIF

; The rectangle form of the same DIBENG routine, re-exported so C code can call
; it with the full argument list. It gets the same dirty check as the plain
; entry - not because a caller is known to race pending engine work, but
; because reasoning per caller about who cannot is a worse trade than a shared
; stub: this is the same four instructions either way.
PUBLIC V9XDIBBEGINACCESSRECT
V9XDIBBEGINACCESSRECT PROC FAR
    V9X_BEGIN_ACCESS_DRAIN
V9XDIBBEGINACCESSRECT ENDP

PUBLIC V9XDIBENDACCESSRECT
V9XDIBENDACCESSRECT PROC FAR
    jmp DIB_EndAccess
V9XDIBENDACCESSRECT ENDP

PUBLIC V9XDIBSETPALETTECALL
V9XDIBSETPALETTECALL PROC FAR
    jmp DIB_SetPaletteExt
V9XDIBSETPALETTECALL ENDP

PUBLIC V9XDIBSETPALETTETRANSLATECALL
V9XDIBSETPALETTETRANSLATECALL PROC FAR
    jmp DIB_SetPaletteTranslateExt
V9XDIBSETPALETTETRANSLATECALL ENDP

V9xVddInitialize PROC NEAR
    cmp     V9xVddEntryPoint, 0
    jne     short V9xVddInitializeReady

    mov     ax, 1684h
    mov     bx, VDD_DEVICE_ID
    int     2fh
    mov     word ptr V9xVddEntryPoint, di
    mov     word ptr V9xVddEntryPoint+2, es
    mov     ax, es
    or      ax, di
    jz      short V9xVddInitializeFailed

    mov     ax, 1683h
    int     2fh
    mov     V9xVmHandle, bx

V9xVddInitializeReady:
    mov     ax, 1
    ret
V9xVddInitializeFailed:
    mov     V9xVddEntryPoint, 0
    xor     ax, ax
    ret
V9xVddInitialize ENDP

; Find our mini-VDD's PM API and satisfy ourselves that it is ours.
;
; Returns AX=1 when the entry point is usable. The result is latched either way,
; so a machine without the VxD pays for one INT 2Fh and no more.
;
; The handshake is not ceremony. The device id is private and unallocated, so
; another VxD may already own it; INT 2Fh 1684h would then hand back a stranger's
; entry point and calling it blind is how you corrupt an unrelated driver. A
; wrong magic or any contract version other than this package's v2 means refuse
; and never call again. The DRV and VxD ship as one mandatory pair.
V9xMiniApiInitialize PROC NEAR
    cmp     V9xMiniApiState, 0
    je      short V9xMiniApiProbe
    cmp     V9xMiniApiState, 1
    je      short V9xMiniApiUsable
    xor     ax, ax
    ret

V9xMiniApiProbe:
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    mov     V9xMiniApiState, 2          ; refuse unless everything below passes

    mov     ax, 1684h
    mov     bx, V9XMINI_DEVICE_ID
    int     2fh
    mov     ax, es
    or      ax, di
    jz      short V9xMiniApiProbeDone   ; no such VxD loaded

    mov     word ptr V9xMiniApiEntry, di
    mov     word ptr V9xMiniApiEntry+2, es

    mov     eax, V9XMINI_FN_HANDSHAKE
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniApiProbeDone
    cmp     ebx, V9XMINI_API_MAGIC
    jne     short V9xMiniApiProbeDone
    cmp     ecx, V9XMINI_API_VERSION
    jne     short V9xMiniApiProbeDone  ; v2 package pairs are mandatory

    mov     V9xMiniApiState, 1

V9xMiniApiProbeDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    cmp     V9xMiniApiState, 1
    je      short V9xMiniApiUsable
    xor     ax, ax
    ret
V9xMiniApiUsable:
    mov     ax, 1
    ret
V9xMiniApiInitialize ENDP

; WORD FAR PASCAL V9xMiniVbeModeInfo(WORD mode)
;
; Ask the mini-VDD what the BIOS said about one VBE mode.
;
; Returns 1 and fills the _v9x_minivdd_* DGROUP variables; 2 when the API
; answered but has nothing cached for that mode; 0 when there is no usable API
; at all. Those last two are worth telling apart in the boot trace: one means
; the VxD is missing or is not ours, the other means it is there and its BIOS
; query came back empty, and the fixes are in different files.
;
; This lives in assembly because calling a VxD entry point needs 32-bit
; registers and the C in this driver is compiled for 8086. It hands the fields
; to C rather than judging them: whether the answer is credible, and whether it
; matches the family's table, stays in host-tested vbe_parse.c.
PUBLIC V9XMINIVBEMODEINFO
V9XMINIVBEMODEINFO PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniVbeModeInfoFailed

    movzx   ecx, word ptr [bp+6]        ; the mode number
    mov     eax, V9XMINI_FN_MODE_INFO
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniVbeModeInfoNoData

    mov     _v9x_minivdd_base, ebx
    mov     _v9x_minivdd_bytes, cx
    shr     ecx, 16
    mov     _v9x_minivdd_attr, cx
    mov     _v9x_minivdd_width, dx
    shr     edx, 16
    mov     _v9x_minivdd_height, dx
    mov     _v9x_minivdd_bpp, si
    shr     esi, 16
    mov     _v9x_minivdd_model, si

    mov     ax, 1
    jmp     short V9xMiniVbeModeInfoDone
V9xMiniVbeModeInfoNoData:
    mov     ax, 2
    jmp     short V9xMiniVbeModeInfoDone
V9xMiniVbeModeInfoFailed:
    xor     ax, ax
V9xMiniVbeModeInfoDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    ret     2
V9XMINIVBEMODEINFO ENDP

; WORD FAR PASCAL V9xMiniVbeController(void)
;
; Returns 1 and fills _v9x_minivdd_version and _v9x_minivdd_total64k, or 0.
PUBLIC V9XMINIVBECONTROLLER
V9XMINIVBECONTROLLER PROC FAR
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniVbeCtrlFailed

    mov     eax, V9XMINI_FN_CONTROLLER
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniVbeCtrlFailed

    mov     _v9x_minivdd_version, bx
    mov     _v9x_minivdd_total64k, cx
    mov     _v9x_minivdd_capabilities, edx
    mov     _v9x_minivdd_oem_revision, si
    mov     ax, 1
    jmp     short V9xMiniVbeCtrlDone
V9xMiniVbeCtrlFailed:
    xor     ax, ax
V9xMiniVbeCtrlDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    retf
V9XMINIVBECONTROLLER ENDP

; WORD FAR PASCAL V9xMiniVbeStatus(void)
;
; Returns 1 and fills the bounded count/status globals with what the mini-VDD's
; init-time collection achieved, or
; 0 when there is no usable API. Diagnostic only: it exists so an empty cache
; can be told apart from a failed allocation without guessing.
PUBLIC V9XMINIVBESTATUS
V9XMINIVBESTATUS PROC FAR
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniVbeStatusFailed

    mov     eax, V9XMINI_FN_STATUS
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniVbeStatusFailed

    mov     _v9x_minivdd_bufseg, bx
    mov     _v9x_minivdd_listed, cx
    shr     ecx, 16
    mov     _v9x_minivdd_queried, cx
    mov     _v9x_minivdd_cached, dx
    shr     edx, 16
    mov     _v9x_minivdd_probed, dx
    mov     _v9x_minivdd_status, si
    mov     ax, 1
    jmp     short V9xMiniVbeStatusDone
V9xMiniVbeStatusFailed:
    xor     ax, ax
V9xMiniVbeStatusDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    retf
V9XMINIVBESTATUS ENDP

; WORD FAR PASCAL V9xMiniMtrrInfo(void)
;
; What the CPU admits to and what the two global memory-type registers hold.
; Returns 1 and fills the globals, or 0 when there is no usable API.
;
; The registers say whether the framebuffer aperture is uncached and whether
; a write-combining range could be installed over it; the rules that read
; them are host-tested C in src\common\mtrr.c. See
; docs\plans\write-combining-stage-b.md for the one write that follows.
PUBLIC V9XMINIMTRRINFO
V9XMINIMTRRINFO PROC FAR
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniMtrrInfoFailed

    mov     eax, V9XMINI_FN_MTRR_INFO
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniMtrrInfoFailed

    mov     _v9x_minivdd_mtrr_cap, ebx
    mov     _v9x_minivdd_mtrr_deftype, ecx
    mov     _v9x_minivdd_mtrr_flags, dx
    mov     _v9x_minivdd_mtrr_count, si
    mov     ax, 1
    jmp     short V9xMiniMtrrInfoDone
V9xMiniMtrrInfoFailed:
    xor     ax, ax
V9xMiniMtrrInfoDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    retf
V9XMINIMTRRINFO ENDP

; WORD FAR PASCAL V9xMiniMtrrRange(WORD index)
;
; One variable-range pair. Returns 1 and fills the globals, 0 for an index at
; or beyond the count V9xMiniMtrrInfo reported, or when there is no API.
;
; _v9x_minivdd_mtrr_high is 1 when that pair's PHYSBASE had a non-zero high
; dword: the range starts above 4 GiB and cannot reach anything this driver
; maps.
PUBLIC V9XMINIMTRRRANGE
V9XMINIMTRRRANGE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniMtrrRangeFailed

    movzx   ecx, word ptr [bp+6]        ; the pair index
    mov     eax, V9XMINI_FN_MTRR_RANGE
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniMtrrRangeFailed

    mov     _v9x_minivdd_mtrr_base, ebx
    mov     _v9x_minivdd_mtrr_mask, ecx
    mov     _v9x_minivdd_mtrr_high, dx
    mov     ax, 1
    jmp     short V9xMiniMtrrRangeDone
V9xMiniMtrrRangeFailed:
    xor     ax, ax
V9xMiniMtrrRangeDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    2
V9XMINIMTRRRANGE ENDP

; WORD FAR PASCAL V9xMiniMtrrWrite(WORD index, DWORD base, DWORD mask)
;
; Stage B's one write: the pair the C policy planned, base and mask as
; PHYSBASEn/PHYSMASKn low halves (docs\plans\write-combining-stage-b.md).
; Returns 1 when written and read back equal, else 0. Either way the pair as
; read back is left in _v9x_minivdd_mtrr_base/_mask and the reason in
; _v9x_minivdd_mtrr_why (V9XMINI_FN_MTRR_WRITE in V9XMAPI.INC); with no API
; at all the reason is 0FFFFh.
PUBLIC V9XMINIMTRRWRITE
V9XMINIMTRRWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    mov     _v9x_minivdd_mtrr_why, 0FFFFh
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniMtrrWriteFailed

    movzx   ecx, word ptr [bp+14]       ; the pair index
    mov     ebx, dword ptr [bp+10]      ; PHYSBASE low half
    mov     edx, dword ptr [bp+6]       ; PHYSMASK low half
    mov     eax, V9XMINI_FN_MTRR_WRITE
    call    dword ptr V9xMiniApiEntry
    mov     _v9x_minivdd_mtrr_base, ebx
    mov     _v9x_minivdd_mtrr_mask, ecx
    mov     _v9x_minivdd_mtrr_why, dx
    or      ax, ax
    jz      short V9xMiniMtrrWriteFailed
    mov     ax, 1
    jmp     short V9xMiniMtrrWriteDone
V9xMiniMtrrWriteFailed:
    xor     ax, ax
V9xMiniMtrrWriteDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    10
V9XMINIMTRRWRITE ENDP

; void FAR PASCAL V9xMiniHeadroom(void)
; V9XMINI_FN_HEADROOM: the mini-VDD puts readable memory where DirectDraw's
; mapping of video memory will follow it. Nothing here depends on the answer.
PUBLIC V9XMINIHEADROOM
V9XMINIHEADROOM PROC FAR
    push    bx
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniHeadroomDone
    mov     eax, V9XMINI_FN_HEADROOM
    call    dword ptr V9xMiniApiEntry
V9xMiniHeadroomDone:
    pop     bx
    retf
V9XMINIHEADROOM ENDP

IFDEF V9X_INTEL_GMA_FAMILY
; WORD FAR PASCAL V9xMiniI9xxCapture(DWORD bar0)
; Captures through the Intel-only mini-VDD body, then copies the fixed result
; into DGROUP so ordinary 16-bit C can decode and publish it.
PUBLIC V9XMINII9XXCAPTURE
V9XMINII9XXCAPTURE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxCaptureFailed

    mov     ebx, dword ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_CAPTURE
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxCaptureFailed

    xor     di, di
V9xMiniI9xxCaptureNext:
    movzx   ecx, di
    mov     eax, V9XMINI_FN_I9XX_DWORD
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxCaptureFailed
    movzx   edi, di
    mov     _v9x_i9xx_first[edi*4], ebx
    mov     _v9x_i9xx_second[edi*4], ecx
    mov     _v9x_i9xx_offset[edi*4], edx
    mov     _v9x_i9xx_bar0, esi
    inc     di
    cmp     di, V9X_I9XX_SNAPSHOT_DWORDS
    jb      short V9xMiniI9xxCaptureNext
    mov     ax, 1
    jmp     short V9xMiniI9xxCaptureDone
V9xMiniI9xxCaptureFailed:
    xor     ax, ax
V9xMiniI9xxCaptureDone:
    pop     es
    pop     edi
    pop     esi
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XMINII9XXCAPTURE ENDP

; WORD FAR PASCAL V9xMiniI9xxGttCapture(DWORD bar3)
PUBLIC V9XMINII9XXGTTCAPTURE
V9XMINII9XXGTTCAPTURE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxGttCaptureFailed
    mov     ebx, dword ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_GTT_CAPTURE
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxGttCaptureFailed
    mov     eax, V9XMINI_FN_I9XX_GTT_INFO
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxGttCaptureFailed
    cmp     ebx, V9X_I9XX_GTT_ENTRY_COUNT
    jne     short V9xMiniI9xxGttCaptureFailed
    mov     _v9x_i9xx_gtt_hash_a, ecx
    mov     _v9x_i9xx_gtt_hash_b, edx
    mov     _v9x_i9xx_gtt_bar3, esi
    mov     ax, 1
    jmp     short V9xMiniI9xxGttCaptureDone
V9xMiniI9xxGttCaptureFailed:
    xor     ax, ax
V9xMiniI9xxGttCaptureDone:
    pop     es
    pop     edi
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XMINII9XXGTTCAPTURE ENDP

; WORD FAR PASCAL V9xMiniI9xxGttChunk(WORD chunk)
PUBLIC V9XMINII9XXGTTCHUNK
V9XMINII9XXGTTCHUNK PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    edi
    push    es
    movzx   ecx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_GTT_CHUNK
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxGttChunkFailed
    mov     _v9x_i9xx_gtt_chunk, ebx
    mov     _v9x_i9xx_gtt_chunk[4], ecx
    mov     _v9x_i9xx_gtt_chunk[8], edx
    mov     _v9x_i9xx_gtt_chunk[12], esi
    mov     ax, 1
    jmp     short V9xMiniI9xxGttChunkDone
V9xMiniI9xxGttChunkFailed:
    xor     ax, ax
V9xMiniI9xxGttChunkDone:
    pop     es
    pop     edi
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    2
V9XMINII9XXGTTCHUNK ENDP

; WORD FAR PASCAL V9xMiniI9xxPoolCall(WORD function, DWORD ebx_in,
;                                     DWORD ecx_in, DWORD edx_in)
; One of the four texture-pool functions (V9XMINI_FN_I9XX_POOL_* in
; V9XMAPI.INC) with EBX, ECX and EDX as given; anything else is refused
; here. EBX, ECX, EDX and ESI come back in v9x_i9xx_pool_regs whatever AX.
PUBLIC V9XMINII9XXPOOLCALL
V9XMINII9XXPOOLCALL PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    edi
    push    es
    movzx   eax, word ptr [bp+18]
    cmp     eax, V9XMINI_FN_I9XX_POOL_INFO
    jb      short V9xMiniI9xxPoolCallRefused
    cmp     eax, V9XMINI_FN_I9XX_POOL_MAP
    ja      short V9xMiniI9xxPoolCallRefused
    cmp     dword ptr V9xMiniApiEntry, 0
    je      short V9xMiniI9xxPoolCallRefused
    mov     ebx, dword ptr [bp+14]
    mov     ecx, dword ptr [bp+10]
    mov     edx, dword ptr [bp+6]
    xor     esi, esi
    call    dword ptr V9xMiniApiEntry
    mov     _v9x_i9xx_pool_regs, ebx
    mov     _v9x_i9xx_pool_regs[4], ecx
    mov     _v9x_i9xx_pool_regs[8], edx
    mov     _v9x_i9xx_pool_regs[12], esi
    jmp     short V9xMiniI9xxPoolCallDone
V9xMiniI9xxPoolCallRefused:
    xor     ax, ax
V9xMiniI9xxPoolCallDone:
    pop     es
    pop     edi
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    14
V9XMINII9XXPOOLCALL ENDP

; WORD FAR PASCAL V9xMiniI9xxEventCapture(WORD kind, WORD context)
; Captures the caller's lifecycle point, then returns the complete retained
; journal dimensions. A DPMS record may already be present from ring 0.
PUBLIC V9XMINII9XXEVENTCAPTURE
V9XMINII9XXEVENTCAPTURE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxEventCaptureFailed
    movzx   ecx, word ptr [bp+8]
    movzx   edx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_EVENT_CAPTURE
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxEventCaptureFailed
    mov     eax, V9XMINI_FN_I9XX_EVENT_INFO
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxEventCaptureFailed
    cmp     edx, V9X_I9XX_EVENT_DWORDS
    jne     short V9xMiniI9xxEventCaptureFailed
    cmp     esi, V9X_I9XX_EVENT_MAX
    jne     short V9xMiniI9xxEventCaptureFailed
    mov     _v9x_i9xx_event_count, bx
    mov     _v9x_i9xx_event_dropped, cx
    mov     ax, 1
    jmp     short V9xMiniI9xxEventCaptureDone
V9xMiniI9xxEventCaptureFailed:
    xor     ax, ax
V9xMiniI9xxEventCaptureDone:
    pop     es
    pop     edi
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XMINII9XXEVENTCAPTURE ENDP

; WORD FAR PASCAL V9xMiniI9xxEventDword(WORD event, WORD field)
PUBLIC V9XMINII9XXEVENTDWORD
V9XMINII9XXEVENTDWORD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    edi
    push    es
    movzx   ecx, word ptr [bp+8]
    movzx   edx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_EVENT_DWORD
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxEventDwordFailed
    mov     _v9x_i9xx_event_value, ebx
    mov     ax, 1
    jmp     short V9xMiniI9xxEventDwordDone
V9xMiniI9xxEventDwordFailed:
    xor     ax, ax
V9xMiniI9xxEventDwordDone:
    pop     es
    pop     edi
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XMINII9XXEVENTDWORD ENDP

; WORD FAR PASCAL V9xMiniI9xxRingStage(DWORD physical, WORD index, DWORD word)
PUBLIC V9XMINII9XXRINGSTAGE
V9XMINII9XXRINGSTAGE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxRingStageFailed
    mov     ebx, dword ptr [bp+12]
    movzx   ecx, word ptr [bp+10]
    mov     edx, dword ptr [bp+6]
    ; The phase is pinned here, not passed in: this thunk IS
    ; Phase 4. V9xMiniI9xxP5Stage below is Phase 5.
    mov     esi, 4
    mov     eax, V9XMINI_FN_I9XX_RING_STAGE
    call    dword ptr V9xMiniApiEntry
    ; Why the VxD refused, whether or not it did, and what its own physical
    ; read-back returned. See V9XMAPI.INC.
    mov     _v9x_i9xx_ring_stage_fail, ebx
    mov     _v9x_i9xx_ring_stage_read, ecx
    or      ax, ax
    jz      short V9xMiniI9xxRingStageFailed
    mov     ax, 1
    jmp     short V9xMiniI9xxRingStageDone
V9xMiniI9xxRingStageFailed:
    xor     ax, ax
V9xMiniI9xxRingStageDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    10
V9XMINII9XXRINGSTAGE ENDP

; WORD FAR PASCAL V9xMiniI9xxP5Stage(DWORD physical, WORD index, DWORD word)
;
; A SEPARATE entry point from V9xMiniI9xxRingStage, with the phase pinned
; here rather than passed in. A caller cannot select the wrong phase by
; getting an argument wrong, because there is no argument: the two thunks
; are the two phases. That is the same reasoning as having two arm scripts.
; WORD FAR PASCAL V9xMiniI9xxSceneStage(DWORD base, WORD index, DWORD value,
;                                       WORD scene)
;
; Phase 6 staging. ESI carries the phase and EDI the scene, so a scene index
; can never be mistaken for a Phase 5 dword: the mini-VDD refuses any ESI it
; does not know, and phase 6 is the only one that looks at EDI.
PUBLIC V9XMINII9XXSCENESTAGE
V9XMINII9XXSCENESTAGE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxSceneStageFailed
    ; PASCAL: leftmost argument is deepest. base, index, value, scene.
    mov     ebx, dword ptr [bp+14]
    movzx   ecx, word ptr [bp+12]
    mov     edx, dword ptr [bp+8]
    movzx   edi, word ptr [bp+6]
    mov     esi, 6
    mov     eax, V9XMINI_FN_I9XX_RING_STAGE
    call    dword ptr V9xMiniApiEntry
    mov     _v9x_i9xx_ring_stage_fail, ebx
    mov     _v9x_i9xx_ring_stage_read, ecx
    or      ax, ax
    jz      short V9xMiniI9xxSceneStageFailed
    mov     ax, 1
    jmp     short V9xMiniI9xxSceneStageDone
V9xMiniI9xxSceneStageFailed:
    xor     ax, ax
V9xMiniI9xxSceneStageDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    12
V9XMINII9XXSCENESTAGE ENDP

PUBLIC V9XMINII9XXP5STAGE
V9XMINII9XXP5STAGE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxP5StageFailed
    mov     ebx, dword ptr [bp+12]
    movzx   ecx, word ptr [bp+10]
    mov     edx, dword ptr [bp+6]
    mov     esi, 5
    mov     eax, V9XMINI_FN_I9XX_RING_STAGE
    call    dword ptr V9xMiniApiEntry
    mov     _v9x_i9xx_ring_stage_fail, ebx
    mov     _v9x_i9xx_ring_stage_read, ecx
    or      ax, ax
    jz      short V9xMiniI9xxP5StageFailed
    mov     ax, 1
    jmp     short V9xMiniI9xxP5StageDone
V9xMiniI9xxP5StageFailed:
    xor     ax, ax
V9xMiniI9xxP5StageDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    10
V9XMINII9XXP5STAGE ENDP

; WORD FAR PASCAL V9xMiniI9xxRingMemory(DWORD reserve_byte_offset)
PUBLIC V9XMINII9XXRINGMEMORY
V9XMINII9XXRINGMEMORY PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxRingMemoryFailed
    mov     ecx, dword ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_RING_MEMORY
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxRingMemoryFailed
    mov     _v9x_i9xx_ring_memory_value, ebx
    mov     ax, 1
    jmp     short V9xMiniI9xxRingMemoryDone
V9xMiniI9xxRingMemoryFailed:
    xor     ax, ax
V9xMiniI9xxRingMemoryDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XMINII9XXRINGMEMORY ENDP

; WORD FAR PASCAL V9xMiniI9xxRingHash(DWORD byte_offset, WORD dword_count_hi,
;                                    WORD dword_count_lo)
;
; Read-only. Returns both hash passes and the refusal reason through
; globals rather than registers, because a Win16 PASCAL function has one
; return value and three numbers matter here: pass A, pass B, and - when
; it refuses - which bound it hit.
;
; Both passes are returned separately and deliberately NOT compared here.
; An unstable read has to be visible in the capture as two different
; numbers; collapsing it to a boolean would hide exactly the failure this
; verb exists to detect.
PUBLIC V9XMINII9XXRINGHASH
V9XMINII9XXRINGHASH PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    mov     _v9x_i9xx_hash_fail, 0
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxRingHashFailed
    movzx   ecx, word ptr [bp+6]
    movzx   edx, word ptr [bp+8]
    shl     edx, 16
    or      ecx, edx
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_I9XX_RING_HASH
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxRingHashRefused
    mov     _v9x_i9xx_hash_pass_a, ebx
    mov     _v9x_i9xx_hash_pass_b, ecx
    mov     ax, 1
    jmp     short V9xMiniI9xxRingHashDone
V9xMiniI9xxRingHashRefused:
    mov     _v9x_i9xx_hash_fail, edx
V9xMiniI9xxRingHashFailed:
    xor     ax, ax
V9xMiniI9xxRingHashDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINII9XXRINGHASH ENDP

; WORD FAR PASCAL V9xMiniI9xxEngineMap(DWORD FAR *bar0, DWORD FAR *bar3)
;
; The two linear windows the mini-VDD has already mapped. Returns 1 with both
; written, or 0 with both zeroed - never one of the two, because a caller with
; BAR0 and no BAR3 believes it has an engine it cannot inspect.
; WORD FAR PASCAL V9xMiniI9xxRingOpen(DWORD gmadr, DWORD reserve,
;                                    DWORD FAR *base, DWORD FAR *bytes)
;
; Enable the ring and report where it is. Both outputs written, or both zeroed.
; gmadr is BAR2's physical base, handed to the mini-VDD in EBX; reserve is
; the reserve's offset into the aperture, the ring's graphics address, in ECX.
PUBLIC V9XMINII9XXRINGOPEN
V9XMINII9XXRINGOPEN PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    cx
    push    edx
    push    esi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxRingOpenFailed
    ; PASCAL: gmadr was pushed first, so it is the farthest argument.
    mov     ebx, dword ptr [bp+18]
    mov     ecx, dword ptr [bp+14]
    mov     eax, V9XMINI_FN_I9XX_RING_OPEN
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxRingOpenFailed
    ; Saved before any pointer load: `les bx` writes BX, which is the low half
    ; of EBX, so loading a destination first destroys the address being
    ; stored. That defect shipped once in the engine-map wrapper.
    mov     edx, ebx
    mov     esi, ecx
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], esi
    mov     ax, 1
    jmp     short V9xMiniI9xxRingOpenDone
V9xMiniI9xxRingOpenFailed:
    les     bx, dword ptr [bp+10]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniI9xxRingOpenDone:
    pop     es
    pop     esi
    pop     edx
    pop     cx
    pop     ebx
    pop     bp
    retf    16
V9XMINII9XXRINGOPEN ENDP

PUBLIC V9XMINII9XXENGINEMAP
V9XMINII9XXENGINEMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    esi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxEngineMapFailed
    mov     eax, V9XMINI_FN_I9XX_ENGINE_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxEngineMapFailed
    ; SAVE BOTH BEFORE LOADING A POINTER.
    ;
    ; `les bx, ...` writes BX, which IS the low half of EBX - so loading the
    ; destination pointer destroys half the address being stored, and BAR0
    ; would arrive with its low word replaced by an offset. EDX and ESI are
    ; already preserved by this procedure's prologue.
    mov     edx, ebx
    mov     esi, ecx
    ; PASCAL pushes left to right, so bar0 is the FARTHER argument.
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], esi
    mov     ax, 1
    jmp     short V9xMiniI9xxEngineMapDone
V9xMiniI9xxEngineMapFailed:
    les     bx, dword ptr [bp+10]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniI9xxEngineMapDone:
    pop     es
    pop     esi
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINII9XXENGINEMAP ENDP

; WORD FAR PASCAL V9xMiniI9xxSceneExecute(DWORD crc, WORD step, WORD scene)
;
; Phase 6. Same returns as V9xMiniI9xxRingExecute, into the same globals, so
; the capture reads identically whichever phase produced it.
PUBLIC V9XMINII9XXSCENEEXECUTE
V9XMINII9XXSCENEEXECUTE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxSceneExecuteFailed
    ; PASCAL pushes left to right, so the LAST argument is nearest bp.
    mov     ebx, dword ptr [bp+10]
    movzx   ecx, word ptr [bp+8]
    movzx   edx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_SCENE_EXECUTE
    call    dword ptr V9xMiniApiEntry
    mov     _v9x_i9xx_ring_exec_head, ebx
    mov     _v9x_i9xx_ring_exec_tail, ecx
    mov     _v9x_i9xx_ring_exec_elapsed, edx
    mov     _v9x_i9xx_ring_exec_polls, esi
    mov     _v9x_i9xx_ring_exec_failure, edi
    or      ax, ax
    jz      short V9xMiniI9xxSceneExecuteFailed
    mov     ax, 1
    jmp     short V9xMiniI9xxSceneExecuteDone
V9xMiniI9xxSceneExecuteFailed:
    xor     ax, ax
V9xMiniI9xxSceneExecuteDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINII9XXSCENEEXECUTE ENDP

; WORD FAR PASCAL V9xMiniI9xxRingExecute(DWORD crc, WORD step)
PUBLIC V9XMINII9XXRINGEXECUTE
V9XMINII9XXRINGEXECUTE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxRingExecuteFailed
    mov     ebx, dword ptr [bp+8]
    movzx   ecx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_RING_EXECUTE
    call    dword ptr V9xMiniApiEntry
    mov     _v9x_i9xx_ring_exec_head, ebx
    mov     _v9x_i9xx_ring_exec_tail, ecx
    mov     _v9x_i9xx_ring_exec_elapsed, edx
    mov     _v9x_i9xx_ring_exec_polls, esi
    mov     _v9x_i9xx_ring_exec_failure, edi
    or      ax, ax
    jz      short V9xMiniI9xxRingExecuteFailed
    mov     ax, 1
    jmp     short V9xMiniI9xxRingExecuteDone
V9xMiniI9xxRingExecuteFailed:
    xor     ax, ax
V9xMiniI9xxRingExecuteDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    6
V9XMINII9XXRINGEXECUTE ENDP

; WORD FAR PASCAL V9xMiniI9xxRingDiag(WORD index)
PUBLIC V9XMINII9XXRINGDIAG
V9XMINII9XXRINGDIAG PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniI9xxRingDiagFailed
    movzx   ecx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_I9XX_RING_DIAG
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniI9xxRingDiagFailed
    mov     _v9x_i9xx_ring_diag_value, ebx
    mov     ax, 1
    jmp     short V9xMiniI9xxRingDiagDone
V9xMiniI9xxRingDiagFailed:
    xor     ax, ax
V9xMiniI9xxRingDiagDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    2
V9XMINII9XXRINGDIAG ENDP

; DWORD FAR PASCAL V9xPciReadIgdSubsystem(void)
;
; The PCI subsystem id (vendor in 15:0, device in 31:16) of Intel's
; integrated graphics at 00:02.0, read live through the PCI BIOS (B10Ah)
; rather than from the registry's enumeration, or 0 when 00:02.0 is not an
; Intel function. For machine quirks a chip backend keys on, such as the
; panel backlight (src\chipsets\intel\hsw\hsw_panel.c).
V9X_IGD_BUS_DEVFN       equ 0010h
V9X_PCI_VENDOR_INTEL    equ 8086h
V9X_PCI_SUBSYSTEM       equ 002ch
PUBLIC V9XPCIREADIGDSUBSYSTEM
V9XPCIREADIGDSUBSYSTEM PROC FAR
    push    bx
    push    ecx
    push    di
    mov     bx, V9X_IGD_BUS_DEVFN
    xor     di, di
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xIgdSubsystemMissing
    cmp     cx, V9X_PCI_VENDOR_INTEL
    jne     short V9xIgdSubsystemMissing
    mov     di, V9X_PCI_SUBSYSTEM
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xIgdSubsystemMissing
    mov     ax, cx
    shr     ecx, 16
    mov     dx, cx
    jmp     short V9xIgdSubsystemDone
V9xIgdSubsystemMissing:
    xor     ax, ax
    xor     dx, dx
V9xIgdSubsystemDone:
    pop     di
    pop     ecx
    pop     bx
    retf
V9XPCIREADIGDSUBSYSTEM ENDP

; WORD FAR PASCAL V9xPciReadHswConfig(DWORD FAR *bar0, DWORD FAR *gmadr,
;                                     DWORD FAR *bdsm)
;
; Haswell's three config facts for HSW_ENGINE_OPEN, read-only: GTTMMADR (10h)
; and GMADR (18h) as 64-bit memory BARs whose high dwords (14h, 1Ch) must be
; zero - Windows 98 cannot reach above 4 GB - and BDSM (5Ch). The Gen3
; readers refuse these BARs: one wants 16 MB alignment, the other a 32-bit
; BAR2. Returns 1 with all three written, else 0 with all three zeroed.
PUBLIC V9XPCIREADHSWCONFIG
V9XPCIREADHSWCONFIG PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    esi
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      V9xPciReadHswConfigFailed
    ; High dwords first: a BAR above 4 GB is refused before its low half
    ; is read as if it were the whole address.
    mov     di, 0014h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadHswConfigFailed
    or      ah, ah
    jnz     V9xPciReadHswConfigFailed
    or      ecx, ecx
    jnz     V9xPciReadHswConfigFailed
    mov     di, 001ch
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadHswConfigFailed
    or      ah, ah
    jnz     V9xPciReadHswConfigFailed
    or      ecx, ecx
    jnz     V9xPciReadHswConfigFailed
    ; GTTMMADR: memory, 64-bit type (bits 2:1 = 10b).
    mov     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadHswConfigFailed
    or      ah, ah
    jnz     V9xPciReadHswConfigFailed
    mov     al, cl
    and     al, 7
    cmp     al, 4
    jne     V9xPciReadHswConfigFailed
    mov     edx, ecx
    and     edx, 0fffffff0h
    ; GMADR, the same type rule.
    mov     di, 0018h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadHswConfigFailed
    or      ah, ah
    jnz     V9xPciReadHswConfigFailed
    mov     al, cl
    and     al, 7
    cmp     al, 4
    jne     V9xPciReadHswConfigFailed
    mov     esi, ecx
    and     esi, 0fffffff0h
    ; BDSM.
    mov     di, 005ch
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadHswConfigFailed
    or      ah, ah
    jnz     short V9xPciReadHswConfigFailed
    les     bx, dword ptr [bp+14]
    mov     es:[bx], edx
    les     bx, dword ptr [bp+10]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+6]
    mov     es:[bx], ecx
    mov     ax, 1
    jmp     short V9xPciReadHswConfigDone
V9xPciReadHswConfigFailed:
    les     bx, dword ptr [bp+14]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+10]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xPciReadHswConfigDone:
    pop     es
    pop     di
    pop     esi
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    12
V9XPCIREADHSWCONFIG ENDP

; WORD FAR PASCAL V9xPciReadHswGgc(WORD FAR *ggc)
;
; Haswell's GGC (50h), read-only, for the stolen-memory size the heap plan
; needs (docs\plans\intel-haswell-heap-beyond-16-mib.md). Returns 1 with the
; word written, else 0 with 0 written.
PUBLIC V9XPCIREADHSWGGC
V9XPCIREADHSWGGC PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadHswGgcFailed
    mov     di, 0050h
    mov     ax, 0b109h
    int     1ah
    jc      short V9xPciReadHswGgcFailed
    or      ah, ah
    jnz     short V9xPciReadHswGgcFailed
    les     bx, dword ptr [bp+6]
    mov     es:[bx], cx
    mov     ax, 1
    jmp     short V9xPciReadHswGgcDone
V9xPciReadHswGgcFailed:
    les     bx, dword ptr [bp+6]
    mov     word ptr es:[bx], 0
    xor     ax, ax
V9xPciReadHswGgcDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIREADHSWGGC ENDP

; WORD FAR PASCAL V9xMiniHswStolenReserved(DWORD bar0, DWORD FAR *reg)
;
; HSW_STOLEN_RESERVED (V9XMAPI.INC): MMIO 1082C0h through the mini-VDD.
; Returns the verb's AX, or 0 with no mini-VDD API; *reg is 0 unless AX=1.
PUBLIC V9XMINIHSWSTOLENRESERVED
V9XMINIHSWSTOLENRESERVED PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    ecx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniHswStolenReservedNoApi
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_HSW_STOLEN_RESERVED
    call    dword ptr V9xMiniApiEntry
    mov     ecx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], ecx
    jmp     short V9xMiniHswStolenReservedDone
V9xMiniHswStolenReservedNoApi:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniHswStolenReservedDone:
    pop     es
    pop     edx
    pop     ecx
    pop     ebx
    pop     bp
    retf    8
V9XMINIHSWSTOLENRESERVED ENDP

; WORD FAR PASCAL V9xMiniHswEngineOpen(DWORD bar0, DWORD gmadr, DWORD bdsm,
;                                      DWORD offset, DWORD chip,
;                                      DWORD FAR *mmio, DWORD FAR *reserve,
;                                      WORD FAR *code)
;
; HSW_ENGINE_OPEN (V9XMAPI.INC); offset is the reserve's aperture offset, in
; ESI, and chip which forcewake to take, in EDI. Outputs copied out of
; EBX/ECX/EDX before any `les bx`, which would overwrite BX. With no mini-VDD
; API the code is FFFFh.
PUBLIC V9XMINIHSWENGINEOPEN
V9XMINIHSWENGINEOPEN PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniHswEngineOpenNoApi
    mov     ebx, dword ptr [bp+34]
    mov     ecx, dword ptr [bp+30]
    mov     edx, dword ptr [bp+26]
    mov     esi, dword ptr [bp+22]
    mov     edi, dword ptr [bp+18]
    mov     eax, V9XMINI_FN_HSW_ENGINE_OPEN
    call    dword ptr V9xMiniApiEntry
    mov     esi, ebx
    mov     edi, ecx
    push    ax
    les     bx, dword ptr [bp+14]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edi
    les     bx, dword ptr [bp+6]
    mov     es:[bx], dx
    pop     ax
    jmp     short V9xMiniHswEngineOpenDone
V9xMiniHswEngineOpenNoApi:
    les     bx, dword ptr [bp+14]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+10]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+6]
    mov     word ptr es:[bx], 0ffffh
    xor     ax, ax
V9xMiniHswEngineOpenDone:
    pop     es
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    pop     bp
    retf    32
V9XMINIHSWENGINEOPEN ENDP

; WORD FAR PASCAL V9xMiniHswEngineClose(void)
;
; HSW_ENGINE_CLOSE. Returns the verb's AX, or 0 with no mini-VDD API.
PUBLIC V9XMINIHSWENGINECLOSE
V9XMINIHSWENGINECLOSE PROC FAR
    push    ebx
    push    ecx
    push    edx
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniHswEngineCloseDone
    mov     eax, V9XMINI_FN_HSW_ENGINE_CLOSE
    call    dword ptr V9xMiniApiEntry
V9xMiniHswEngineCloseDone:
    pop     edx
    pop     ecx
    pop     ebx
    retf
V9XMINIHSWENGINECLOSE ENDP

; WORD FAR PASCAL V9xMiniHswRps(DWORD request, DWORD FAR *cap,
;                               DWORD FAR *rpnswreq, DWORD FAR *rpstat1)
;
; HSW_RPS (V9XMAPI.INC): request in EBX (0 reads only); the three registers
; copied out of EBX/ECX/EDX before any `les bx`. Returns the verb's AX, or 0
; with no mini-VDD API, the outputs then 0.
PUBLIC V9XMINIHSWRPS
V9XMINIHSWRPS PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniHswRpsNoApi
    mov     ebx, dword ptr [bp+18]
    mov     eax, V9XMINI_FN_HSW_RPS
    call    dword ptr V9xMiniApiEntry
    mov     esi, ebx
    mov     edi, ecx
    push    ax
    les     bx, dword ptr [bp+14]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edi
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    pop     ax
    jmp     short V9xMiniHswRpsDone
V9xMiniHswRpsNoApi:
    les     bx, dword ptr [bp+14]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+10]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniHswRpsDone:
    pop     es
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    pop     bp
    retf    16
V9XMINIHSWRPS ENDP

; WORD FAR PASCAL V9xMiniHswPipeSource(DWORD srcsz, DWORD FAR *found)
;
; HSW_PIPE_SOURCE (V9XMAPI.INC): the mode's PIPE_SRCSZ word in EBX;
; PIPE_SRCSZ_A as found copied out. Returns the verb's AX, or 0 with no
; mini-VDD API, *found then 0.
PUBLIC V9XMINIHSWPIPESOURCE
V9XMINIHSWPIPESOURCE PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi
    push    es
    xor     esi, esi
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniHswPipeSourceDone
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_HSW_PIPE_SOURCE
    call    dword ptr V9xMiniApiEntry
    mov     esi, ebx
V9xMiniHswPipeSourceDone:
    les     bx, dword ptr [bp+6]
    mov     es:[bx], esi
    pop     es
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    pop     bp
    retf    8
V9XMINIHSWPIPESOURCE ENDP
ENDIF

; The PAT verbs: in _TEXT for a family whose manifest sets V9X_PAT_ROUTE
; (intel-gma for the HD 4600, nvidia, vbe), in LEAFCODE for one that sets
; V9X_PAT_ROUTE_LEAF (ati, whose _TEXT had 23 bytes left when field report
; V9X-5E7GFS asked for them; ati_wc16.c calls them from LEAFCODE). In
; LEAFCODE they cannot call V9xMiniApiInitialize, which is NEAR in _TEXT,
; so they test the state word it leaves instead: enable16.c calls the
; write-combining fallback only after V9xMiniMtrrInfo succeeded, and that
; ran the probe, so the state is 1 there whenever the API is usable.
IFDEF V9X_PAT_ROUTE
V9X_PAT_VERBS = 1
ENDIF
IFDEF V9X_PAT_ROUTE_LEAF
V9X_PAT_VERBS = 1
LEAFCODE SEGMENT WORD PUBLIC 'LEAFCODE'
    ASSUME CS:LEAFCODE
ENDIF

; AX nonzero and on to the verb when the mini-VDD API is usable; AX 0 and
; on to refused when it is not.
V9xMiniPatApiReady MACRO refused
IFDEF V9X_PAT_ROUTE_LEAF
    xor     ax, ax
    cmp     V9xMiniApiState, 1
    jne     short refused
ELSE
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short refused
ENDIF
ENDM

IFDEF V9X_PAT_VERBS
; WORD FAR PASCAL V9xMiniPatInfo(DWORD FAR *low, DWORD FAR *high,
;                                WORD FAR *flags)
;
; PAT_INFO (V9XMAPI.INC): IA32_PAT and the V9X_PAT_CPU_* flags. Returns the
; verb's AX; with no mini-VDD API everything is 0.
PUBLIC V9XMINIPATINFO
V9XMINIPATINFO PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi
    push    es
    xor     ebx, ebx
    xor     ecx, ecx
    xor     edx, edx
    V9xMiniPatApiReady V9xMiniPatInfoOut
    mov     eax, V9XMINI_FN_PAT_INFO
    call    dword ptr V9xMiniApiEntry
V9xMiniPatInfoOut:
    mov     esi, ebx
    mov     edi, ecx
    push    ax
    les     bx, dword ptr [bp+14]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edi
    les     bx, dword ptr [bp+6]
    mov     es:[bx], dx
    pop     ax
    pop     es
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    pop     bp
    retf    12
V9XMINIPATINFO ENDP

; WORD FAR PASCAL V9xMiniPatCover(DWORD linear, DWORD bytes, DWORD old_high,
;                                 DWORD new_high, DWORD FAR *pages,
;                                 DWORD FAR *back, WORD FAR *why)
;
; PAT_COVER (V9XMAPI.INC). Returns the verb's AX; with no mini-VDD API the
; reason is FFFFh.
PUBLIC V9XMINIPATCOVER
V9XMINIPATCOVER PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    ecx
    push    edx
    push    esi
    push    edi
    push    es
    xor     ebx, ebx
    xor     ecx, ecx
    mov     edx, 0ffffh
    V9xMiniPatApiReady V9xMiniPatCoverOut
    mov     ebx, dword ptr [bp+30]
    mov     ecx, dword ptr [bp+26]
    mov     esi, dword ptr [bp+22]
    mov     edi, dword ptr [bp+18]
    mov     eax, V9XMINI_FN_PAT_COVER
    call    dword ptr V9xMiniApiEntry
V9xMiniPatCoverOut:
    mov     esi, ebx
    mov     edi, ecx
    push    ax
    les     bx, dword ptr [bp+14]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edi
    les     bx, dword ptr [bp+6]
    mov     es:[bx], dx
    pop     ax
    pop     es
    pop     edi
    pop     esi
    pop     edx
    pop     ecx
    pop     ebx
    pop     bp
    retf    28
V9XMINIPATCOVER ENDP
ENDIF
IFDEF V9X_PAT_ROUTE_LEAF
LEAFCODE ENDS

.code
ENDIF

; WORD FAR PASCAL V9xMiniVbeModeAt(WORD index)
PUBLIC V9XMINIVBEMODEAT
V9XMINIVBEMODEAT PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniVbeModeAtFailed
    movzx   ecx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_MODE_AT
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniVbeModeAtFailed
    mov     _v9x_minivdd_base, ebx
    mov     _v9x_minivdd_bytes, cx
    shr     ecx, 16
    mov     _v9x_minivdd_lin_bytes, cx
    mov     _v9x_minivdd_width, dx
    shr     edx, 16
    mov     _v9x_minivdd_height, dx
    mov     _v9x_minivdd_bpp, si
    shr     esi, 16
    mov     _v9x_minivdd_significant, si
    mov     _v9x_minivdd_mode_number, di
    shr     edi, 16
    mov     _v9x_minivdd_attr, di
    mov     ax, 1
    jmp     short V9xMiniVbeModeAtDone
V9xMiniVbeModeAtFailed:
    xor     ax, ax
V9xMiniVbeModeAtDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    ret     2
V9XMINIVBEMODEAT ENDP

; WORD FAR PASCAL V9xMiniVbeModeMasks(WORD index)
PUBLIC V9XMINIVBEMODEMASKS
V9XMINIVBEMODEMASKS PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniVbeModeMasksFailed
    movzx   ecx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_MODE_MASKS
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniVbeModeMasksFailed
    mov     _v9x_minivdd_red, bx
    shr     ebx, 16
    mov     _v9x_minivdd_green, bx
    mov     _v9x_minivdd_blue, cx
    shr     ecx, 16
    mov     _v9x_minivdd_rsvd, cx
    mov     _v9x_minivdd_model, dx
    shr     edx, 16
    mov     _v9x_minivdd_record_flags, dx
    mov     ax, 1
    jmp     short V9xMiniVbeModeMasksDone
V9xMiniVbeModeMasksFailed:
    xor     ax, ax
V9xMiniVbeModeMasksDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    ret     2
V9XMINIVBEMODEMASKS ENDP

; WORD FAR PASCAL V9xMiniVbeEdidChunk(WORD index)
;
; One 16-byte slice of the mini-VDD's cached EDID block 0 into the four
; _v9x_minivdd_edidN dwords, low byte of EBX first. 0 when no valid block was
; collected or the index is out of range.
PUBLIC V9XMINIVBEEDIDCHUNK
V9XMINIVBEEDIDCHUNK PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniVbeEdidChunkFailed
    movzx   ecx, word ptr [bp+6]
    mov     eax, V9XMINI_FN_EDID_CHUNK
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniVbeEdidChunkFailed
    mov     _v9x_minivdd_edid0, ebx
    mov     _v9x_minivdd_edid1, ecx
    mov     _v9x_minivdd_edid2, edx
    mov     _v9x_minivdd_edid3, esi
    mov     ax, 1
    jmp     short V9xMiniVbeEdidChunkDone
V9xMiniVbeEdidChunkFailed:
    xor     ax, ax
V9xMiniVbeEdidChunkDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    ret     2
V9XMINIVBEEDIDCHUNK ENDP

PUBLIC V9XVDDGETDISPLAYCONFIG
V9XVDDGETDISPLAYCONFIG PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    call    V9xVddInitialize
    or      ax, ax
    jz      short V9xVddGetConfigFailed
    movzx   edi, word ptr [bp+6]
    mov     es, word ptr [bp+8]
    mov     eax, VDD_GET_DISPLAY_CONFIG
    movzx   ebx, V9xVmHandle
    mov     ecx, 34
    xor     edx, edx
    call    dword ptr V9xVddEntryPoint
    cmp     eax, VDD_GET_DISPLAY_CONFIG
    je      short V9xVddGetConfigFailed
    inc     eax
    jz      short V9xVddGetConfigFailed
    mov     ax, 1
    jmp     short V9xVddGetConfigDone
V9xVddGetConfigFailed:
    xor     ax, ax
V9xVddGetConfigDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XVDDGETDISPLAYCONFIG ENDP

; Hand the card's total memory to the VDD, which the DDK's framebuffer driver
; does and this driver never did: "we need to get this to the MiniVDD before
; calling VDD_DRIVER_REGISTER since the VDD needs the video memory size to
; calculate the off-screen area available to it".
;
; Called before VDD_PRE_MODE_CHANGE, not before VDD_DRIVER_REGISTER as the
; sample does, and the difference is the measurement: the main VDD asks the
; mini-VDD for the total exactly once per boot, during the pre-mode call, and
; never asks again. Handing it over at registration time was one call too late,
; and the VDD went on reserving nothing for itself - so a full-screen DOS box
; had no off-screen area for its state to be saved into. Serial order on the s3
; guest was `vram-asked` then `regdd-called`; this reverses it. See
; docs\decisions6-08-29-dos-box-exit-tier0.md.
;
; ECX is the size. EDX is the "extra" screen selector the DDK's driver passes
; for mini-VDDs that need to control it during virtualization, which ours does
; not, so zero; EDI is zeroed the way the sample does it. Skipped when the size
; is unknown, because claiming zero would be worse than not answering.
;
; Preserves the 16-bit registers its callers rely on; the high halves of ECX,
; EDX and EDI are already caller-scratch on every path through this file.
V9xVddSendInfo PROC NEAR
    cmp     V9xVddEntryPoint, 0
    je      short V9xVddSendInfoDone
    mov     ecx, _v9x_vdd_total_vram_bytes
    test    ecx, ecx
    jz      short V9xVddSendInfoDone
    push    bx
    xor     edx, edx
    xor     edi, edi
    mov     eax, VDD_REGISTER_DISPLAY_DRIVER_INFO
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint
    ; The service number back means no mini-VDD handled it, which the DDK's XGA
    ; driver tests for. Recorded either way; nothing here fails on it.
    mov     _v9x_vdd_info_result, eax
    pop     bx
V9xVddSendInfoDone:
    ret
V9xVddSendInfo ENDP

PUBLIC V9XVDDPREMODE
V9XVDDPREMODE PROC FAR
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es

    call    V9xVddInitialize
    or      ax, ax
    jz      short V9xVddPreModeFailed
    call    V9xVddSendInfo
    mov     eax, VDD_PRE_MODE_CHANGE
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint
    mov     ax, 1
    jmp     short V9xVddPreModeDone
V9xVddPreModeFailed:
    xor     ax, ax
V9xVddPreModeDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    retf
V9XVDDPREMODE ENDP

PUBLIC V9XVDDREGISTER
V9XVDDREGISTER PROC FAR
    push    bx
    push    cx
    push    dx
    push    di
    push    es

    cmp     V9xVddRegistered, 0
    ; Not short: the memory-size call added below sits between these jumps
    ; and their targets, which is past a -128 byte reach.
    jne     V9xVddRegisterReady
    call    V9xVddInitialize
    or      ax, ax
    jz      V9xVddRegisterFailed

    call    V9xVddSendInfo
    mov     ax, STOP_IO_TRAP
    int     2fh

    ; Load ES:DI before EAX: the SEG fixup goes through AX and would
    ; otherwise overwrite the low word of the service code (the working
    ; vmdisp9x reference loads the callback pointer first for this reason).
    mov     ax, SEG RESETHIRESMODE
    mov     es, ax
    mov     di, OFFSET RESETHIRESMODE
    mov     eax, VDD_DRIVER_REGISTER
    movzx   ebx, V9xVmHandle
    mov     ecx, _v9x_active_visible_bytes
    xor     edx, edx
    call    dword ptr V9xVddEntryPoint
    ; Recorded before the failure test: EAX is also how much video memory
    ; the VDD reserved for itself, which nothing here has ever read.
    mov     _v9x_vdd_register_result, eax
    cmp     eax, VDD_DRIVER_REGISTER
    je      short V9xVddRegisterRestartTrap

    mov     V9xVddRegistered, 1
    mov     eax, VDD_POST_MODE_CHANGE
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint
    mov     eax, VDD_SAVE_DRIVER_STATE
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint

V9xVddRegisterReady:
    mov     ax, 1
    jmp     short V9xVddRegisterDone

V9xVddRegisterRestartTrap:
    mov     ax, START_IO_TRAP
    int     2fh
V9xVddRegisterFailed:
    xor     ax, ax
V9xVddRegisterDone:
    pop     es
    pop     di
    pop     dx
    pop     cx
    pop     bx
    retf
V9XVDDREGISTER ENDP

; From here to SSWCODE ENDS: the VDD calls that make no near call (the
; re-registration, post-mode-change and unregister) and the screen-switch
; hook with its helpers, in SSWCODE with sswitch16.c, to keep _TEXT under
; budget (docs\decisions\2026-11-10-dos-box-return-screen-switch-hook.md).
; V9XVDDREGISTER stays in _TEXT: it calls two near helpers. Every entry
; here is FAR, so callers in _TEXT reach them by far calls. The class name
; must end in CODE or wlink links the segment as DATA; it matches the -nc=
; that sswitch16.c is compiled with, so the two contributions combine into
; one NE segment.
SSWCODE SEGMENT WORD PUBLIC 'SSWCODE'
    ASSUME CS:SSWCODE

; Re-issue VDD_DRIVER_REGISTER with the new visible-byte count during a live
; mode switch. The VDD accepts a repeated registration and updates its
; save/restore state; I/O trapping stays stopped because the driver never
; released the display. Fails when the driver is not registered yet.
PUBLIC V9XVDDREREGISTER
V9XVDDREREGISTER PROC FAR
    push    bx
    push    cx
    push    dx
    push    di
    push    es

    cmp     V9xVddRegistered, 0
    je      short V9xVddReregisterFailed

    mov     ax, SEG RESETHIRESMODE
    mov     es, ax
    mov     di, OFFSET RESETHIRESMODE
    mov     eax, VDD_DRIVER_REGISTER
    movzx   ebx, V9xVmHandle
    mov     ecx, _v9x_active_visible_bytes
    xor     edx, edx
    call    dword ptr V9xVddEntryPoint
    ; Recorded before the failure test: EAX is also how much video memory
    ; the VDD reserved for itself, which nothing here has ever read.
    mov     _v9x_vdd_register_result, eax
    cmp     eax, VDD_DRIVER_REGISTER
    je      short V9xVddReregisterFailed

    mov     eax, VDD_POST_MODE_CHANGE
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint
    mov     eax, VDD_SAVE_DRIVER_STATE
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint

    mov     ax, 1
    jmp     short V9xVddReregisterDone
V9xVddReregisterFailed:
    xor     ax, ax
V9xVddReregisterDone:
    pop     es
    pop     di
    pop     dx
    pop     cx
    pop     bx
    retf
V9XVDDREREGISTER ENDP

PUBLIC V9XVDDPOSTMODE
V9XVDDPOSTMODE PROC FAR
    push    bx
    cmp     V9xVddRegistered, 0
    je      short V9xVddPostModeDone
    mov     eax, VDD_POST_MODE_CHANGE
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint
    mov     eax, VDD_SAVE_DRIVER_STATE
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint
V9xVddPostModeDone:
    pop     bx
    retf
V9XVDDPOSTMODE ENDP

PUBLIC V9XVDDUNREGISTER
V9XVDDUNREGISTER PROC FAR
    push    bx
    cmp     V9xVddRegistered, 0
    je      short V9xVddUnregisterDone
    mov     ax, START_IO_TRAP
    int     2fh
    mov     eax, VDD_DRIVER_UNREGISTER
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint
    mov     V9xVddRegistered, 0
V9xVddUnregisterDone:
    pop     bx
    retf
V9XVDDUNREGISTER ENDP

; VDD_SAVE_DRIVER_STATE alone, for ResetHiResMode: the DDK's framebuffer
; ResetHiResMode asks the VDD to save the restored register state, and
; sends no POST_MODE_CHANGE (98DDK\src\display\mini\framebuf\VGA.ASM).
PUBLIC V9XVDDSAVESTATE
V9XVDDSAVESTATE PROC FAR
    push    bx
    cmp     V9xVddRegistered, 0
    je      short V9xVddSaveStateDone
    mov     eax, VDD_SAVE_DRIVER_STATE
    movzx   ebx, V9xVmHandle
    call    dword ptr V9xVddEntryPoint
V9xVddSaveStateDone:
    pop     bx
    retf
V9XVDDSAVESTATE ENDP

; The screen-switch notifications every DDK display sample hooks
; (98DDK\src\display\mini\framebuf\SSWITCH.ASM): INT 2Fh AX=4001h when a
; full-screen DOS box takes the display, 4002h when Windows gets it back.
; The driver marks its PDEVICE busy on the first, so the DIB Engine stops
; drawing to a screen it does not own, and repaints on the second. Without
; them a full-screen round trip left the desktop frozen and unrepainted
; (Win86SE boot 680, 2026-11-10).
SCREEN_SWITCH_OUT EQU 4001h
SCREEN_SWITCH_IN  EQU 4002h
EXTRN V9XSCREENSWITCH:FAR

V9xScreenSwitchHook PROC FAR
    cmp     ax, SCREEN_SWITCH_IN
    je      short V9xScreenSwitchHandle
    cmp     ax, SCREEN_SWITCH_OUT
    je      short V9xScreenSwitchHandle

    ; Not ours: chain to the previous handler by building its address as a
    ; far return over the caller's interrupt frame, which stays intact.
    sub     sp, 4
    push    bp
    mov     bp, sp
    push    ds
    push    ax
    mov     ax, DGROUP
    mov     ds, ax
    mov     ax, word ptr V9xPrevInt2F
    mov     [bp+2], ax
    mov     ax, word ptr V9xPrevInt2F+2
    mov     [bp+4], ax
    pop     ax
    pop     ds
    pop     bp
    retf

V9xScreenSwitchHandle:
    ; Handled here and not passed on, as the samples do. Carry clear in the
    ; returned flags says the switch may proceed.
    push    bp
    mov     bp, sp
    push    ds
    push    es
    pushad
    mov     bx, DGROUP
    mov     ds, bx
    push    ax
    call    V9XSCREENSWITCH
    popad
    pop     es
    pop     ds
    and     word ptr [bp+6], NOT 1
    pop     bp
    iret
V9xScreenSwitchHook ENDP

; Install the hook once; later Enables find it installed. DS is DGROUP.
PUBLIC V9XHOOKSCREENSWITCH
V9XHOOKSCREENSWITCH PROC FAR
    push    bx
    push    dx
    push    ds
    push    es
    cmp     V9xInt2FHooked, 0
    jne     short V9xHookScreenSwitchDone
    cli
    mov     ax, 352Fh
    int     21h
    mov     word ptr V9xPrevInt2F, bx
    mov     word ptr V9xPrevInt2F+2, es
    mov     V9xInt2FHooked, 1
    mov     dx, OFFSET V9xScreenSwitchHook
    mov     ax, SEG V9xScreenSwitchHook
    mov     ds, ax
    mov     ax, 252Fh
    int     21h
    sti
V9xHookScreenSwitchDone:
    pop     es
    pop     ds
    pop     dx
    pop     bx
    retf
V9XHOOKSCREENSWITCH ENDP

; Put the displaced vector back. Like the samples, this assumes nobody
; hooked INT 2Fh after the driver did.
PUBLIC V9XUNHOOKSCREENSWITCH
V9XUNHOOKSCREENSWITCH PROC FAR
    push    dx
    push    ds
    cmp     V9xInt2FHooked, 0
    je      short V9xUnhookScreenSwitchDone
    cli
    mov     V9xInt2FHooked, 0
    lds     dx, V9xPrevInt2F
    mov     ax, 252Fh
    int     21h
    sti
V9xUnhookScreenSwitchDone:
    pop     ds
    pop     dx
    retf
V9XUNHOOKSCREENSWITCH ENDP

; WORD FAR PASCAL V9xMiniVbePalStage(WORD slot, DWORD e0, DWORD e1,
;                                    DWORD e2, DWORD e3)
; WORD FAR PASCAL V9xMiniVbePalLoad(WORD first, WORD count)
;
; The 4F09h palette route (V9XMAPI.INC, VBE_PAL_STAGE and VBE_PAL_LOAD),
; for palette16.c. Each returns the mini-VDD's AX, or 0 when there is no
; API. In SSWCODE for _TEXT's budget, so they cannot near-call
; V9xMiniApiInitialize: they need the entry already found, which it is,
; because palette16.c picks this route only after V9xMiniVbeController()
; has answered.
PUBLIC V9XMINIVBEPALSTAGE
V9XMINIVBEPALSTAGE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    xor     ax, ax
    cmp     dword ptr V9xMiniApiEntry, 0
    je      short V9xMiniVbePalStageDone
    movzx   ecx, word ptr [bp+22]       ; the first slot
    mov     ebx, dword ptr [bp+18]      ; e0
    mov     edx, dword ptr [bp+14]      ; e1
    mov     esi, dword ptr [bp+10]      ; e2
    mov     edi, dword ptr [bp+6]       ; e3
    mov     eax, V9XMINI_FN_VBE_PAL_STAGE
    call    dword ptr V9xMiniApiEntry
V9xMiniVbePalStageDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    18
V9XMINIVBEPALSTAGE ENDP

PUBLIC V9XMINIVBEPALLOAD
V9XMINIVBEPALLOAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    esi
    push    edi
    push    es

    xor     ax, ax
    cmp     dword ptr V9xMiniApiEntry, 0
    je      short V9xMiniVbePalLoadDone
    movzx   edx, word ptr [bp+8]        ; the first palette index
    movzx   ecx, word ptr [bp+6]        ; the entry count
    mov     eax, V9XMINI_FN_VBE_PAL_LOAD
    call    dword ptr V9xMiniApiEntry
V9xMiniVbePalLoadDone:
    pop     es
    pop     edi
    pop     esi
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XMINIVBEPALLOAD ENDP

SSWCODE ENDS

.code

V9xFindPciDevice PROC NEAR
    push    di
    xor     di, di
V9xFindPciDeviceNext:
    mov     ax, _v9x_pci_count
    shl     ax, 1
    cmp     di, ax
    jae     short V9xFindPciDeviceFailed
    mov     cx, _v9x_pci_device[di]
    mov     dx, _v9x_pci_vendor[di]
    mov     ax, 0b102h
    xor     si, si
    int     1ah
    jc      short V9xFindPciDeviceTryNext
    or      ah, ah
    je      short V9xFindPciDeviceFound
V9xFindPciDeviceTryNext:
    add     di, 2
    jmp     short V9xFindPciDeviceNext
V9xFindPciDeviceFound:
    ; Record which entry answered. DI is the byte offset into the parallel
    ; vendor/device arrays, so the index is DI/2. A family with more than one
    ; chip needs this to know whose hooks to call; a single-chip family lands
    ; on 0 and behaves exactly as before.
    shr     di, 1
    mov     _v9x_pci_match, di
    pop     di
    mov     ax, 1
    ret
V9xFindPciDeviceFailed:
    mov     _v9x_pci_match, 0FFFFh
    pop     di
    xor     ax, ax
    ret
V9xFindPciDevice ENDP

; Is there a PCI BIOS at all? Returns 1 when INT 1Ah AX=B101h answers.
;
; V9xFindPciDevice cannot tell "this machine has no PCI" from "this machine has
; PCI and none of our cards are in it": B102h fails the same way for both, and
; both land on V9xFindPciDeviceFailed. Those two situations want opposite
; responses. The first is a VESA Local Bus or ISA machine, where a family that
; can identify its own silicon should be allowed to try. The second is our
; package bound to somebody else's card, where reading that card's extended
; registers is exactly what should not happen.
;
; So the distinction is made here rather than inferred. CF clear with AH zero is
; the documented presence answer; the 'PCI ' signature B101h also returns lands
; in EDX, which is not needed for a yes/no.
PUBLIC V9XPCIBIOSPRESENT
V9XPCIBIOSPRESENT PROC FAR
    push    bx
    push    cx
    push    dx
    push    si
    mov     ax, 0b101h
    xor     si, si
    int     1ah
    jc      short V9xPciBiosAbsent
    or      ah, ah
    jne     short V9xPciBiosAbsent
    mov     ax, 1
    jmp     short V9xPciBiosDone
V9xPciBiosAbsent:
    xor     ax, ax
V9xPciBiosDone:
    pop     si
    pop     dx
    pop     cx
    pop     bx
    retf
V9XPCIBIOSPRESENT ENDP

PUBLIC V9XHARDWAREPRESENT
V9XHARDWAREPRESENT PROC FAR
    push    bx
    push    cx
    push    dx
    push    si
    call    V9xFindPciDevice
    pop     si
    pop     dx
    pop     cx
    pop     bx
    retf
V9XHARDWAREPRESENT ENDP

; Read and validate one PCI base address register of the family's card into
; the DWORD the caller points at. Returns 1 on success, 0 on refusal.
;
; V9xPciReadBar(DWORD FAR *base, WORD bar_index), PASCAL: base is pushed
; first, so the index is nearest at 6[bp] and the far pointer follows at
; 8[bp]. The index is a BAR number, 0 through 5, and the configuration offset
; is computed from it rather than written as a literal - which also keeps the
; instruction stream free of the 'mov di,14H' the Matrox family's audit
; forbids as the signature of an S3 aperture path.
;
; This stays in assembly because PCI BIOS B10Ah returns its result in ECX and
; the validation masks are 32-bit, while the C is compiled for 8086. It is a
; chip-agnostic INT 1Ah primitive: which card it reads comes from the family's
; device list, not from a build-time define, and which BAR comes from the
; matched chip.
;
; It used to read offset 10h unconditionally, which is right only for a chip
; whose framebuffer is in BAR0. The MGA-2064W's is in BAR1
; (docs\decisions\2026-09-09-millennium-2064w-bar-ordering.md).
;
; A base below 16 MiB, above FE000000h, or not aligned to 16 MiB is a read
; that went wrong rather than an unusual slot, and is refused. That guard used
; to be what stopped a wrong BAR reaching the display code, by luck rather
; than by design - a 16 KiB control aperture is not 16 MiB aligned. It is not
; relied on for that any more.
PUBLIC V9XPCIREADBAR
V9XPCIREADBAR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es

    ; A BAR index above 5 is not a slot this header has.
    mov     _v9x_hardware_stage_code, 12
    mov     di, word ptr 6[bp]
    cmp     di, 5
    ja      short V9xPciReadBar0Failed

    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadBar0Failed

    ; Configuration offset 10h + index * 4.
    mov     di, word ptr 6[bp]
    shl     di, 1
    shl     di, 1
    add     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    ; Each refusal sets its own stage code before leaving.
    ;
    ; The stage code is the only diagnostic that survives a failing Enable:
    ; an INI write from inside this window never reaches the file, measured
    ; three times on the Millennium guest, while ddi.c's later write of the
    ; stage name always does. So the reasons are numbered rather than
    ; described (docs\decisions6-09-10-the-2064w-in-a-guest.md).
    mov     _v9x_hardware_stage_code, 13
    jc      short V9xPciReadBar0Failed
    or      ah, ah
    jne     short V9xPciReadBar0Failed
    ; Bit 0 set marks an I/O BAR; this must be the memory aperture.
    mov     _v9x_hardware_stage_code, 14
    test    cl, 1
    jnz     short V9xPciReadBar0Failed

    mov     _v9x_hardware_stage_code, 15
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      short V9xPciReadBar0Failed
    cmp     eax, 0fe000000h
    ja      short V9xPciReadBar0Failed
    test    eax, 00ffffffh
    jnz     short V9xPciReadBar0Failed
    ; Nothing refused: put the stage back so a later failure is not blamed
    ; on the read that worked.
    mov     _v9x_hardware_stage_code, 3

    les     bx, dword ptr 8[bp]
    mov     es:[bx], eax
    mov     ax, 1
    jmp     short V9xPciReadBar0Done

V9xPciReadBar0Failed:
    xor     ax, ax
V9xPciReadBar0Done:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    6
V9XPCIREADBAR ENDP

IFDEF V9X_ATI_FAMILY
; WORD FAR PASCAL V9xPciReadAtiMmioBar(DWORD FAR *base)
; The Rage Mobility-M's BAR2, its 4 KiB MMIO register window. The generic
; helper above refuses anything below 16 MiB alignment, which is right for a
; framebuffer and wrong here. A read-only config access; a refusal changes
; no stage code, because a missing engine must not fail Enable.
PUBLIC V9XPCIREADATIMMIOBAR
V9XPCIREADATIMMIOBAR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadAtiMmioBarFailed
    mov     di, 0018h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadAtiMmioBarFailed
    or      ah, ah
    jnz     short V9xPciReadAtiMmioBarFailed
    test    cl, 1
    jnz     short V9xPciReadAtiMmioBarFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      short V9xPciReadAtiMmioBarFailed
    cmp     eax, 0fffff000h
    ja      short V9xPciReadAtiMmioBarFailed
    test    eax, 00000fffh
    jnz     short V9xPciReadAtiMmioBarFailed
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    mov     ax, 1
    jmp     short V9xPciReadAtiMmioBarDone
V9xPciReadAtiMmioBarFailed:
    xor     ax, ax
V9xPciReadAtiMmioBarDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIREADATIMMIOBAR ENDP

; WORD FAR PASCAL V9xMiniAtiMmioMap(DWORD bar2, DWORD FAR *linear)
; V9XMINI_FN_ATI_MMIO_MAP: the mini-VDD maps BAR2, checks the chip identity
; through it, and returns the linear window. On any refusal *linear is 0.
PUBLIC V9XMINIATIMMIOMAP
V9XMINIATIMMIOMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniAtiMmioMapFailed
    ; PASCAL pushes left to right: bar2 is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_ATI_MMIO_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniAtiMmioMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniAtiMmioMapDone
V9xMiniAtiMmioMapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniAtiMmioMapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINIATIMMIOMAP ENDP

; WORD FAR PASCAL V9xPciReadEgBars(DWORD FAR *bar0, DWORD FAR *bar2)
; AMD Evergreen (Cedar): BAR0, the framebuffer, and BAR2, the register
; window. On the discrete cards both are 64-bit memory BARs (type 10b),
; whose high halves (14h, 1Ch) must be zero: half of a BAR above 4 GiB
; names some other physical range. On Trinity (HD 7660D) both are 32-bit
; (type 00b), and 14h and 1Ch are other BARs, not read here
; (docs\decisions\2026-11-03-trinity-dma-write-probe.md). Any other type
; is refused. BAR0 must be 256 MiB aligned, BAR2 128 KiB aligned. A
; read-only config access; a refusal changes no stage code, because a
; missing engine must not fail Enable.
PUBLIC V9XPCIREADEGBARS
V9XPCIREADEGBARS PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      V9xPciReadEgBarsFailed

    ; BAR0 low half; then, for a 64-bit BAR, its high half.
    mov     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadEgBarsFailed
    or      ah, ah
    jnz     V9xPciReadEgBarsFailed
    mov     edx, ecx
    mov     eax, ecx
    and     eax, 00000007h
    jz      short V9xPciReadEgBar0Low
    cmp     eax, 00000004h
    jne     V9xPciReadEgBarsFailed
    mov     di, 0014h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadEgBarsFailed
    or      ah, ah
    jnz     V9xPciReadEgBarsFailed
    or      ecx, ecx
    jnz     V9xPciReadEgBarsFailed
V9xPciReadEgBar0Low:
    and     edx, 0fffffff0h
    jz      V9xPciReadEgBarsFailed
    test    edx, 0fffffffh
    jnz     V9xPciReadEgBarsFailed

    ; BAR2 low half; then, for a 64-bit BAR, its high half. EDX holds
    ; BAR0 across these calls, as the PCI BIOS returns only in ECX and AX.
    mov     di, 0018h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadEgBarsFailed
    or      ah, ah
    jnz     V9xPciReadEgBarsFailed
    push    ecx
    and     ecx, 00000007h
    jz      short V9xPciReadEgBar2Low
    cmp     ecx, 00000004h
    jne     short V9xPciReadEgBar2Bad
    mov     di, 001ch
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadEgBar2Bad
    or      ah, ah
    jnz     short V9xPciReadEgBar2Bad
    or      ecx, ecx
    jnz     short V9xPciReadEgBar2Bad
V9xPciReadEgBar2Low:
    pop     eax
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      V9xPciReadEgBarsFailed
    test    eax, 0001ffffh
    jnz     V9xPciReadEgBarsFailed

    ; PASCAL pushes left to right: bar2 is the nearest argument.
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xPciReadEgBarsDone
V9xPciReadEgBar2Bad:
    ; BAR2's low half, pushed above; ECX is restored on the way out.
    pop     ecx
V9xPciReadEgBarsFailed:
    xor     ax, ax
V9xPciReadEgBarsDone:
    pop     es
    pop     di
    pop     si
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    8
V9XPCIREADEGBARS ENDP

; WORD FAR PASCAL V9xMiniEgMap(DWORD bar2, DWORD bar0, DWORD FAR *mmio,
;                              DWORD FAR *ring, DWORD FAR *ring_bytes)
; V9XMINI_FN_EG_MAP: the mini-VDD maps the Evergreen register window and the
; DMA ring window behind BAR0. On a refusal *mmio is 0, *ring_bytes holds the
; mini-VDD's reason (FFFFFFFFh when the API itself was unreachable) and
; *ring the value it refused, for the diagnostics.
PUBLIC V9XMINIEGMAP
V9XMINIEGMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    esi
    push    es
    xor     ecx, ecx
    mov     edx, 0ffffffffh
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniEgMapFailed
    ; PASCAL pushes left to right: bar2 [bp+22], bar0 [bp+18], mmio
    ; [bp+14], ring [bp+10], ring_bytes [bp+6].
    mov     ebx, dword ptr [bp+22]
    mov     ecx, dword ptr [bp+18]
    mov     eax, V9XMINI_FN_EG_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniEgMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     esi, ebx
    les     bx, dword ptr [bp+14]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+10]
    mov     es:[bx], ecx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniEgMapDone
V9xMiniEgMapFailed:
    les     bx, dword ptr [bp+14]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+10]
    mov     es:[bx], ecx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    xor     ax, ax
V9xMiniEgMapDone:
    pop     es
    pop     esi
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    20
V9XMINIEGMAP ENDP

; WORD FAR PASCAL V9xPciReadViBars(DWORD FAR *bar0, DWORD FAR *bar5)
; AMD Carrizo: BAR0, the window into the carve-out, a 64-bit memory BAR
; read with its high half (14h), which must be zero and the BAR 256 MiB
; aligned; and BAR5 (24h), the 256 KiB register window, a 32-bit memory BAR
; 256 KiB aligned - it cannot be 64-bit, whose high half would be 28h, the
; CardBus CIS pointer. M-XP7053 reads E000000Ch and FEB00000h
; (docs\decisions\2026-10-28-carrizo-register-probe.md). A read-only config
; access; a refusal changes no stage code.
PUBLIC V9XPCIREADVIBARS
V9XPCIREADVIBARS PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      V9xPciReadViBarsFailed

    ; BAR0 high half, then low half.
    mov     di, 0014h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadViBarsFailed
    or      ah, ah
    jnz     V9xPciReadViBarsFailed
    or      ecx, ecx
    jnz     V9xPciReadViBarsFailed
    mov     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadViBarsFailed
    or      ah, ah
    jnz     V9xPciReadViBarsFailed
    mov     edx, ecx
    and     edx, 00000007h
    cmp     edx, 00000004h
    jne     V9xPciReadViBarsFailed
    mov     edx, ecx
    and     edx, 0fffffff0h
    jz      V9xPciReadViBarsFailed
    test    edx, 0fffffffh
    jnz     V9xPciReadViBarsFailed

    ; BAR5: memory, 32-bit (type bits 2:1 zero).
    mov     di, 0024h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadViBarsFailed
    or      ah, ah
    jnz     V9xPciReadViBarsFailed
    mov     eax, ecx
    and     eax, 00000007h
    jnz     V9xPciReadViBarsFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      V9xPciReadViBarsFailed
    test    eax, 0003ffffh
    jnz     V9xPciReadViBarsFailed

    ; PASCAL pushes left to right: bar5 is the nearest argument.
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xPciReadViBarsDone
V9xPciReadViBarsFailed:
    xor     ax, ax
V9xPciReadViBarsDone:
    pop     es
    pop     di
    pop     si
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    8
V9XPCIREADVIBARS ENDP

; WORD FAR PASCAL V9xPciReadSiBars(DWORD FAR *bar0, DWORD FAR *bar2)
; AMD Oland (Southern Islands): BAR0, the VRAM aperture, as Carrizo's (a
; 64-bit memory BAR whose high half at 14h must be zero, 256 MiB aligned);
; and BAR2 (18h), the 256 KiB register window, which Linux radeon and amdgpu
; map as rmmio for every SI part. BAR2 may be 32-bit or 64-bit; when 64-bit
; its high half (1Ch) must be zero. 256 KiB aligned and at or above 16 MiB,
; as BAR5 is on Carrizo. Not yet run on an Oland: the BAR types come from
; Linux, not a measurement. A read-only config access; a refusal changes no
; stage code.
PUBLIC V9XPCIREADSIBARS
V9XPCIREADSIBARS PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      V9xPciReadSiBarsFailed

    ; BAR0 high half, then low half.
    mov     di, 0014h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadSiBarsFailed
    or      ah, ah
    jnz     V9xPciReadSiBarsFailed
    or      ecx, ecx
    jnz     V9xPciReadSiBarsFailed
    mov     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadSiBarsFailed
    or      ah, ah
    jnz     V9xPciReadSiBarsFailed
    mov     edx, ecx
    and     edx, 00000007h
    cmp     edx, 00000004h
    jne     V9xPciReadSiBarsFailed
    mov     edx, ecx
    and     edx, 0fffffff0h
    jz      V9xPciReadSiBarsFailed
    test    edx, 0fffffffh
    jnz     V9xPciReadSiBarsFailed

    ; BAR2: memory (bit 0 clear), type 0 (32-bit) or 2 (64-bit, bits 2:1).
    mov     di, 0018h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadSiBarsFailed
    or      ah, ah
    jnz     V9xPciReadSiBarsFailed
    mov     eax, ecx
    and     eax, 00000007h
    jz      short V9xPciReadSiBarsBar2Low
    cmp     eax, 00000004h
    jne     V9xPciReadSiBarsFailed
    ; 64-bit: BAR3, the high half, must be zero. ECX is BAR2 still; keep it.
    push    ecx
    mov     di, 001ch
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadSiBarsHighFailed
    or      ah, ah
    jnz     short V9xPciReadSiBarsHighFailed
    or      ecx, ecx
    jnz     short V9xPciReadSiBarsHighFailed
    pop     ecx
    jmp     short V9xPciReadSiBarsBar2Low
V9xPciReadSiBarsHighFailed:
    pop     ecx
    jmp     short V9xPciReadSiBarsFailed
V9xPciReadSiBarsBar2Low:
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      short V9xPciReadSiBarsFailed
    test    eax, 0003ffffh
    jnz     short V9xPciReadSiBarsFailed

    ; PASCAL pushes left to right: bar2 is the nearest argument.
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xPciReadSiBarsDone
V9xPciReadSiBarsFailed:
    xor     ax, ax
V9xPciReadSiBarsDone:
    pop     es
    pop     di
    pop     si
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    8
V9XPCIREADSIBARS ENDP

; WORD FAR PASCAL V9xMiniViMap(DWORD bar5, DWORD bar0, DWORD FAR *mmio,
;                              DWORD FAR *ring, DWORD FAR *ring_bytes)
; V9XMINI_FN_VI_MAP: the mini-VDD maps the Carrizo register window and the
; SDMA ring window behind BAR0. V9xMiniEgMap's contract: on a refusal *mmio
; is 0, *ring_bytes holds the mini-VDD's reason (FFFFFFFFh when the API
; itself was unreachable) and *ring the value it refused.
;
; WORD FAR PASCAL V9xMiniSoc15Map, the same arguments: V9XMINI_FN_SOC15_MAP,
; the Cezanne's 512 KiB register window and the same ring window. A second
; entry into this body, not a copy: the ati image's _TEXT had no room for
; one (111 bytes over its budget, 2026-12-07).
PUBLIC V9XMINIVIMAP
PUBLIC V9XMINISOC15MAP
V9XMINIVIMAP PROC FAR
    mov     ax, V9XMINI_FN_VI_MAP
    jmp     short V9xMiniViMapEntry
V9XMINISOC15MAP LABEL FAR
    mov     ax, V9XMINI_FN_SOC15_MAP
V9xMiniViMapEntry:
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    esi
    push    es
    ; The function number, across the API lookup; the mini-VDD reads only
    ; AX (movzx from Client_AX). POP leaves the flags.
    push    ax
    xor     ecx, ecx
    mov     edx, 0ffffffffh
    call    V9xMiniApiInitialize
    or      ax, ax
    pop     ax
    jz      short V9xMiniViMapFailed
    ; PASCAL pushes left to right: bar5 [bp+22], bar0 [bp+18], mmio
    ; [bp+14], ring [bp+10], ring_bytes [bp+6].
    mov     ebx, dword ptr [bp+22]
    mov     ecx, dword ptr [bp+18]
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniViMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     esi, ebx
    les     bx, dword ptr [bp+14]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+10]
    mov     es:[bx], ecx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniViMapDone
V9xMiniViMapFailed:
    les     bx, dword ptr [bp+14]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+10]
    mov     es:[bx], ecx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    xor     ax, ax
V9xMiniViMapDone:
    pop     es
    pop     esi
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    20
V9XMINIVIMAP ENDP

; WORD FAR PASCAL V9xMiniR128MmioMap(DWORD bar2, DWORD FAR *linear)
; V9XMINI_FN_R128_MMIO_MAP: the mini-VDD maps the Rage 128's 16 KiB register
; BAR, checks the vendor in its configuration copy, and returns the linear
; window. BAR2 comes from V9xPciReadAtiMmioBar, the same config read the
; Mach64 parts use. On any refusal *linear is 0.
PUBLIC V9XMINIR128MMIOMAP
V9XMINIR128MMIOMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniR128MmioMapFailed
    ; PASCAL pushes left to right: bar2 is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_R128_MMIO_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniR128MmioMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniR128MmioMapDone
V9xMiniR128MmioMapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniR128MmioMapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINIR128MMIOMAP ENDP

; WORD FAR PASCAL V9xMiniRs690MmioMap(DWORD bar2, DWORD FAR *linear)
; V9XMINI_FN_RS690_MMIO_MAP: the mini-VDD maps the RS690's 64 KiB register
; BAR, checks CONFIG_MEMSIZE through it, and returns the linear window.
; BAR2 comes from V9xPciReadAtiMmioBar, the BAR's low dword. On any
; refusal *linear is 0. The Rage 128's wrapper with another function code.
PUBLIC V9XMINIRS690MMIOMAP
V9XMINIRS690MMIOMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniRs690MmioMapFailed
    ; PASCAL pushes left to right: bar2 is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_RS690_MMIO_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniRs690MmioMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniRs690MmioMapDone
V9xMiniRs690MmioMapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniRs690MmioMapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINIRS690MMIOMAP ENDP

; WORD FAR PASCAL V9xMiniR128AgpRing(DWORD FAR *linear, DWORD FAR *bus,
;                                    DWORD FAR *bytes)
; V9XMINI_FN_R128_AGP_RING: the Rage 128's CCE ring pages in the AGP
; aperture, reserved by the mini-VDD once a boot. On a refusal all three
; are 0.
PUBLIC V9XMINIR128AGPRING
V9XMINIR128AGPRING PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    esi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniR128AgpRingFailed
    mov     eax, V9XMINI_FN_R128_AGP_RING
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniR128AgpRingFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     esi, ebx
    ; PASCAL pushes left to right: bytes is the nearest argument.
    les     bx, dword ptr [bp+14]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+10]
    mov     es:[bx], ecx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniR128AgpRingDone
V9xMiniR128AgpRingFailed:
    les     bx, dword ptr [bp+14]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+10]
    mov     dword ptr es:[bx], 0
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniR128AgpRingDone:
    pop     es
    pop     esi
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    12
V9XMINIR128AGPRING ENDP

; From here to LEAFCODE ENDS: the Evergreen display-audio helpers, in
; LEAFCODE with eg_audio16.c, the C that calls them, since _TEXT has no
; room (they took the ati image 259 bytes past its budget there). FAR, and
; neither makes a near call, as for the Intel helpers above.
LEAFCODE SEGMENT WORD PUBLIC 'LEAFCODE'
    ASSUME CS:LEAFCODE

; DWORD FAR PASCAL V9xDcnAudioMap(void)
;
; The Cezanne (1002:1638) register window, BAR5 (24h), mapped through DPMI
; 0800h for 128 KiB, which covers every register the DP audio list touches
; (DIO 14E78h to the last encoder block, 16xxxh). Returns the linear base,
; 0 on any refusal: no PCI BIOS answer, an I/O or 64-bit BAR (a 64-bit
; BAR5's high half would be 28h, the CardBus pointer), a base of zero or
; one not 128 KiB aligned, or a failed map. Mapped once and kept; a second
; call returns the first mapping. M-VEYK4N reads F0600000h. A read-only
; config access. Self-contained (INT 1Ah B102h by id), so it needs nothing
; in _TEXT.
V9X_DCN_VENDOR          EQU 1002h
V9X_DCN_DEVICE          EQU 1638h
V9X_DCN_BAR5            EQU 0024h
V9X_DCN_BAR_FLAGS       EQU 0000000fh
V9X_DCN_MAP_ALIGN       EQU 0001ffffh
V9X_DCN_MAP_HIGH        EQU 0002h       ; 00020000h bytes
PUBLIC V9XDCNAUDIOMAP
V9XDCNAUDIOMAP PROC FAR
    push    bx
    push    ecx
    push    si
    push    di

    mov     eax, V9xDcnAudioLinear
    or      eax, eax
    jnz     short V9xDcnAudioMapDone

    mov     ax, 0b102h
    mov     cx, V9X_DCN_DEVICE
    mov     dx, V9X_DCN_VENDOR
    xor     si, si
    int     1ah
    jc      short V9xDcnAudioMapFailed
    or      ah, ah
    jnz     short V9xDcnAudioMapFailed

    mov     ax, 0b10ah
    mov     di, V9X_DCN_BAR5
    int     1ah
    jc      short V9xDcnAudioMapFailed
    or      ah, ah
    jnz     short V9xDcnAudioMapFailed
    ; Memory, 32-bit (bits 2:0 all zero; prefetchable bit 3 either way).
    test    ecx, 7
    jnz     short V9xDcnAudioMapFailed
    and     ecx, NOT V9X_DCN_BAR_FLAGS
    jz      short V9xDcnAudioMapFailed
    test    ecx, V9X_DCN_MAP_ALIGN
    jnz     short V9xDcnAudioMapFailed

    mov     bx, cx
    shr     ecx, 16
    xchg    bx, cx                      ; BX:CX = physical
    mov     si, V9X_DCN_MAP_HIGH
    xor     di, di                      ; SI:DI = bytes
    mov     ax, 0800h
    int     31h
    jc      short V9xDcnAudioMapFailed
    mov     word ptr V9xDcnAudioLinear, cx
    mov     word ptr V9xDcnAudioLinear+2, bx
    mov     eax, V9xDcnAudioLinear
    jmp     short V9xDcnAudioMapDone

V9xDcnAudioMapFailed:
    xor     eax, eax
V9xDcnAudioMapDone:
    mov     edx, eax
    shr     edx, 16
    pop     di
    pop     si
    pop     ecx
    pop     bx
    retf
V9XDCNAUDIOMAP ENDP

; WORD FAR PASCAL V9xEgAudioSelector(DWORD linear_base)
;
; Describe V9xEgAudioSel over the Evergreen register window the mini-VDD
; mapped (V9xMiniEgMap's mmio, 128 KiB) and return it in AX, 0 on failure.
; Allocated once; base and limit set on every call, as V9XENGINESELECTOR
; does. linear_base at [bp+6].
V9X_EG_AUDIO_LIMIT_HIGH EQU 0001h       ; limit 0001FFFFh: 128 KiB
PUBLIC V9XEGAUDIOSELECTOR
V9XEGAUDIOSELECTOR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx

    cmp     dword ptr [bp+6], 0
    je      short V9xEgAudioSelectorFailed

    mov     ax, V9xEgAudioSel
    cmp     ax, 0
    jne     short V9xEgAudioSelectorDescribe
    xor     ax, ax
    mov     cx, 1
    int     31h
    jc      short V9xEgAudioSelectorFailed
    mov     V9xEgAudioSel, ax

V9xEgAudioSelectorDescribe:
    mov     bx, V9xEgAudioSel
    mov     dx, word ptr [bp+6]
    mov     cx, word ptr [bp+8]
    mov     ax, 0007h
    int     31h
    jc      short V9xEgAudioSelectorFree

    mov     bx, V9xEgAudioSel
    mov     cx, V9X_EG_AUDIO_LIMIT_HIGH
    mov     dx, 0ffffh
    mov     ax, 0008h
    int     31h
    jc      short V9xEgAudioSelectorFree

    mov     ax, V9xEgAudioSel
    jmp     short V9xEgAudioSelectorDone

V9xEgAudioSelectorFree:
    mov     bx, V9xEgAudioSel
    mov     ax, 0001h
    int     31h
    mov     V9xEgAudioSel, 0
V9xEgAudioSelectorFailed:
    xor     ax, ax
V9xEgAudioSelectorDone:
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XEGAUDIOSELECTOR ENDP

; DWORD FAR PASCAL V9xEgAudioRmw(DWORD offset, DWORD keep, DWORD set)
;
; One Evergreen register through V9xEgAudioSel, one 32-bit bus cycle each
; way: read, and unless keep is all ones and set zero (a plain read),
; write (old AND keep) OR set; then read back and return that. 0FFFFFFFFh
; without a selector or for an offset that is unaligned or past the
; window, so a bad caller reads as a dead register rather than writing
; anywhere. offset at [bp+14], keep at [bp+10], set at [bp+6].
PUBLIC V9XEGAUDIORMW
V9XEGAUDIORMW PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    es

    mov     eax, 0ffffffffh
    mov     bx, V9xEgAudioSel
    or      bx, bx
    je      short V9xEgAudioRmwDone
    mov     ebx, dword ptr [bp+14]
    test    ebx, 3
    jnz     short V9xEgAudioRmwDone
    cmp     ebx, 0001fffch
    ja      short V9xEgAudioRmwDone
    mov     ax, V9xEgAudioSel
    mov     es, ax
    mov     eax, es:[ebx]
    cmp     dword ptr [bp+10], 0ffffffffh
    jne     short V9xEgAudioRmwWrite
    cmp     dword ptr [bp+6], 0
    je      short V9xEgAudioRmwDone
V9xEgAudioRmwWrite:
    and     eax, dword ptr [bp+10]
    or      eax, dword ptr [bp+6]
    mov     es:[ebx], eax
    mov     eax, es:[ebx]
V9xEgAudioRmwDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx
    pop     es
    pop     ebx
    pop     bp
    retf    12
V9XEGAUDIORMW ENDP

; void FAR PASCAL V9xPointerWrite(WORD offset, DWORD value)
;
; V9XENGINEWRITE for the hardware pointer (dce_cursor16.c), which the mouse
; interrupt moves: every register is kept, EAX's upper half too. offset at
; [bp+10], value at [bp+6].
PUBLIC V9XPOINTERWRITE
V9XPOINTERWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    eax
    push    bx
    push    es
    mov     bx, V9xEngineSel
    or      bx, bx
    je      short V9xPointerWriteDone
    mov     es, bx
    mov     bx, word ptr [bp+10]
    mov     eax, dword ptr [bp+6]
    mov     es:[bx], eax
V9xPointerWriteDone:
    pop     es
    pop     bx
    pop     eax
    pop     bp
    retf    6
V9XPOINTERWRITE ENDP

; void FAR PASCAL V9xDcnWrite(DWORD offset, DWORD value)
;
; One 32-bit write through V9xEgAudioSel and no read, for the Cezanne's
; palette (cezanne_palette16.c): its RAMs' data ports step on a read too,
; so V9XEGAUDIORMW's would skip entries. Nothing without a selector or
; for an offset that is unaligned or past the window. offset at [bp+10],
; value at [bp+6].
PUBLIC V9XDCNWRITE
V9XDCNWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    eax
    push    ebx
    push    es

    mov     bx, V9xEgAudioSel
    or      bx, bx
    je      short V9xDcnWriteDone
    mov     es, bx
    mov     ebx, dword ptr [bp+10]
    test    ebx, 3
    jnz     short V9xDcnWriteDone
    cmp     ebx, 0001fffch
    ja      short V9xDcnWriteDone
    mov     eax, dword ptr [bp+6]
    mov     es:[ebx], eax
V9xDcnWriteDone:
    pop     es
    pop     ebx
    pop     eax
    pop     bp
    retf    8
V9XDCNWRITE ENDP

LEAFCODE ENDS

.code
ENDIF

IFDEF V9X_SIS_FAMILY
; WORD FAR PASCAL V9xPciReadSisMmioBar(DWORD FAR *base)
; The SiS 6326's BAR1, its 64 KiB MMIO register window (datasheet 7.10.5;
; DD000000h on A8U4I5). A read-only config access; a refusal changes no
; stage code, because a missing engine must not fail Enable.
PUBLIC V9XPCIREADSISMMIOBAR
V9XPCIREADSISMMIOBAR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadSisMmioBarFailed
    mov     di, 0014h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadSisMmioBarFailed
    or      ah, ah
    jnz     short V9xPciReadSisMmioBarFailed
    test    cl, 1
    jnz     short V9xPciReadSisMmioBarFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      short V9xPciReadSisMmioBarFailed
    cmp     eax, 0ffff0000h
    ja      short V9xPciReadSisMmioBarFailed
    test    eax, 0000ffffh
    jnz     short V9xPciReadSisMmioBarFailed
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    mov     ax, 1
    jmp     short V9xPciReadSisMmioBarDone
V9xPciReadSisMmioBarFailed:
    xor     ax, ax
V9xPciReadSisMmioBarDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIREADSISMMIOBAR ENDP

; WORD FAR PASCAL V9xMiniSisMmioMap(DWORD bar1, DWORD FAR *linear)
; V9XMINI_FN_SIS_MMIO_MAP: the mini-VDD maps BAR1, checks it decodes, and
; returns the linear window. On any refusal *linear is 0.
PUBLIC V9XMINISISMMIOMAP
V9XMINISISMMIOMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniSisMmioMapFailed
    ; PASCAL pushes left to right: bar1 is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_SIS_MMIO_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniSisMmioMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniSisMmioMapDone
V9xMiniSisMmioMapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniSisMmioMapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINISISMMIOMAP ENDP
ENDIF

IFDEF V9X_VM_FAMILY
; WORD FAR PASCAL V9xPciReadVmIoBar(WORD FAR *port)
; The matched virtual adapter's first I/O BAR, the SVGA II index/value
; pair (svga_reg.h: BAR0 on 15AD:0405; 1070h on VMware 26, C110h on QEMU
; 11, docs\decisions\2026-12-14-vm-phase0-survey.md). BARs 0 to 2 are
; tried in order, since VirtualBox's 80EE:BEEF is not yet measured. Returns
; 0, and changes no stage code, when the function has none or its I/O
; decode is off: DISPI needs neither.
PUBLIC V9XPCIREADVMIOBAR
V9XPCIREADVMIOBAR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadVmIoBarFailed
    ; Command register bit 0: I/O space decode.
    mov     di, 0004h
    mov     ax, 0b109h
    int     1ah
    jc      short V9xPciReadVmIoBarFailed
    or      ah, ah
    jnz     short V9xPciReadVmIoBarFailed
    test    cl, 1
    jz      short V9xPciReadVmIoBarFailed
    mov     di, 0010h
V9xPciReadVmIoBarNext:
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadVmIoBarFailed
    or      ah, ah
    jnz     short V9xPciReadVmIoBarFailed
    test    cl, 1
    jnz     short V9xPciReadVmIoBarFound
    add     di, 4
    cmp     di, 001ch
    jb      short V9xPciReadVmIoBarNext
    jmp     short V9xPciReadVmIoBarFailed
V9xPciReadVmIoBarFound:
    and     cx, 0fffch
    jz      short V9xPciReadVmIoBarFailed
    les     bx, dword ptr [bp+6]
    mov     es:[bx], cx
    mov     ax, 1
    jmp     short V9xPciReadVmIoBarDone
V9xPciReadVmIoBarFailed:
    xor     ax, ax
V9xPciReadVmIoBarDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIREADVMIOBAR ENDP

; DWORD FAR PASCAL V9xVmSvgaRead(WORD port, DWORD index)
; SVGA II register read: the index to port+0, the value from port+1, both
; 32-bit accesses as svga_reg.h requires. Here because the C is compiled
; for 8086 and has no 32-bit port instructions. PASCAL: index is nearest,
; at [bp+6]; port at [bp+10]. Result in DX:AX.
PUBLIC V9XVMSVGAREAD
V9XVMSVGAREAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    mov     bx, word ptr [bp+10]
    mov     dx, bx
    mov     eax, dword ptr [bp+6]
    out     dx, eax
    inc     dx
    in      eax, dx
    mov     edx, eax
    shr     edx, 16
    pop     bx
    pop     bp
    retf    6
V9XVMSVGAREAD ENDP

; void FAR PASCAL V9xVmSvgaWrite(WORD port, DWORD index, DWORD value)
; PASCAL: value at [bp+6], index at [bp+10], port at [bp+14].
PUBLIC V9XVMSVGAWRITE
V9XVMSVGAWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    dx
    mov     dx, word ptr [bp+14]
    mov     eax, dword ptr [bp+10]
    out     dx, eax
    inc     dx
    mov     eax, dword ptr [bp+6]
    out     dx, eax
    pop     dx
    pop     bp
    retf    10
V9XVMSVGAWRITE ENDP

; DWORD FAR PASCAL V9xVmFifoMap(DWORD physical, DWORD bytes)
; The SVGA II command FIFO (SVGA_REG_MEM_START, BAR2 on VMware) mapped
; through DPMI 0800h. Returns the linear base in DX:AX, 0 on a refused map
; or a zero base. Mapped once and kept: the FIFO does not move, and DPMI
; 0800h has no unmap in this host. A later call with another base maps
; that one. PASCAL: bytes at [bp+6], physical at [bp+10].
PUBLIC V9XVMFIFOMAP
V9XVMFIFOMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    si
    push    di

    mov     eax, dword ptr [bp+10]
    or      eax, eax
    jz      short V9xVmFifoMapFailed
    cmp     eax, V9xVmFifoPhysical
    jne     short V9xVmFifoMapNew
    mov     eax, V9xVmFifoLinear
    or      eax, eax
    jnz     short V9xVmFifoMapDone

V9xVmFifoMapNew:
    mov     cx, word ptr [bp+10]
    mov     bx, word ptr [bp+12]        ; BX:CX = physical
    mov     di, word ptr [bp+6]
    mov     si, word ptr [bp+8]         ; SI:DI = bytes
    mov     ax, 0800h
    int     31h
    jc      short V9xVmFifoMapFailed
    mov     word ptr V9xVmFifoLinear, cx
    mov     word ptr V9xVmFifoLinear+2, bx
    mov     eax, dword ptr [bp+10]
    mov     V9xVmFifoPhysical, eax
    mov     eax, V9xVmFifoLinear
    jmp     short V9xVmFifoMapDone

V9xVmFifoMapFailed:
    xor     eax, eax
V9xVmFifoMapDone:
    mov     edx, eax
    shr     edx, 16
    pop     di
    pop     si
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XVMFIFOMAP ENDP

; WORD FAR PASCAL V9xMiniVmPool(DWORD bytes, DWORD FAR *linear,
;                               DWORD FAR *physical, DWORD FAR *size)
; V9XMINI_FN_VM_POOL: the mini-VDD's block of guest RAM for SVGA3D's
; guest-backed objects, or with bytes 0 the machine's physical pages in
; *size. All three are 0 on a refusal and when the API is unreachable.
; PASCAL pushes left to right: bytes [bp+18], linear [bp+14], physical
; [bp+10], size [bp+6].
PUBLIC V9XMINIVMPOOL
V9XMINIVMPOOL PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    esi
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniVmPoolFailed
    mov     ebx, dword ptr [bp+18]
    mov     ax, V9XMINI_FN_VM_POOL
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniVmPoolFailed
    mov     ax, 1
    jmp     short V9xMiniVmPoolStore
V9xMiniVmPoolFailed:
    xor     ax, ax
    xor     ebx, ebx
    xor     ecx, ecx
    xor     edx, edx
V9xMiniVmPoolStore:
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     esi, ebx
    les     bx, dword ptr [bp+14]
    mov     es:[bx], esi
    les     bx, dword ptr [bp+10]
    mov     es:[bx], ecx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    pop     es
    pop     esi
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    16
V9XMINIVMPOOL ENDP
ENDIF

IFDEF V9X_NVIDIA_FAMILY
; WORD FAR PASCAL V9xPciReadNv3MmioBar(DWORD FAR *base)
; The RIVA 128's BAR0, its 16 MiB register window (1F000000h on M-7V636C,
; docs\decisions\2026-11-02-m-7v636c-riva128-first-look.md). A read-only
; config access; a refusal changes no stage code, because a missing engine
; must not fail Enable.
PUBLIC V9XPCIREADNV3MMIOBAR
V9XPCIREADNV3MMIOBAR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadNv3MmioBarFailed
    mov     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadNv3MmioBarFailed
    or      ah, ah
    jnz     short V9xPciReadNv3MmioBarFailed
    test    cl, 1
    jnz     short V9xPciReadNv3MmioBarFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      short V9xPciReadNv3MmioBarFailed
    cmp     eax, 0ff000000h
    jae     short V9xPciReadNv3MmioBarFailed
    ; 16 MiB, so 16 MiB aligned.
    test    eax, 00ffffffh
    jnz     short V9xPciReadNv3MmioBarFailed
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    mov     ax, 1
    jmp     short V9xPciReadNv3MmioBarDone
V9xPciReadNv3MmioBarFailed:
    xor     ax, ax
V9xPciReadNv3MmioBarDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIREADNV3MMIOBAR ENDP

; WORD FAR PASCAL V9xMiniNv3MmioMap(DWORD bar0, DWORD FAR *linear)
; V9XMINI_FN_NV3_MMIO_MAP: the mini-VDD maps BAR0, checks PMC_BOOT_0 names
; chip 3, and returns the linear window. On any refusal *linear is 0.
PUBLIC V9XMININV3MMIOMAP
V9XMININV3MMIOMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniNv3MmioMapFailed
    ; PASCAL pushes left to right: bar0 is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_NV3_MMIO_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniNv3MmioMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniNv3MmioMapDone
V9xMiniNv3MmioMapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniNv3MmioMapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMININV3MMIOMAP ENDP

; void FAR PASCAL V9xMiniGa1023dMap(DWORD bar1, DWORD FAR *video,
;                                   DWORD FAR *buffer)
; V9XMINI_FN_GA102_3D_MAP: the RTX 3080's 3D memory and its buffer of RAM.
; Both are 0 on a refusal. After V9xMiniNv3MmioMap, which found the API.
PUBLIC V9XMINIGA1023DMAP
V9XMINIGA1023DMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    es
    ; PASCAL pushes left to right: bar1 is the farthest argument.
    mov     ebx, dword ptr [bp+14]
    mov     eax, V9XMINI_FN_GA102_3D_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jnz     short V9xMiniGa1023dMapStore
    xor     ebx, ebx
    xor     ecx, ecx
V9xMiniGa1023dMapStore:
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+10]
    mov     es:[bx], edx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], ecx
    pop     es
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    12
V9XMINIGA1023DMAP ENDP

; void FAR PASCAL V9xMiniGa102Pages(DWORD linear, DWORD pages)
; V9XMINI_FN_GA102_PAGES: lists a locked block's pages for the 3D engine.
; After V9xMiniGa1023dMap. The answer is the record's, so none comes back.
PUBLIC V9XMINIGA102PAGES
V9XMINIGA102PAGES PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    ecx
    mov     ebx, dword ptr [bp+10]
    mov     ecx, dword ptr [bp+6]
    mov     eax, V9XMINI_FN_GA102_PAGES
    call    dword ptr V9xMiniApiEntry
    pop     ecx
    pop     ebx
    pop     bp
    retf    8
V9XMINIGA102PAGES ENDP

; WORD FAR PASCAL V9xNv3Selector(DWORD linear)
; Describe V9xEngineSel over all 16 MiB of BAR0, the window the mini-VDD
; mapped: NV3's registers span PMC at 0 to the USER area at 800000h, past
; anything V9xEngineSelector's WORD limit can describe. The low twelve bits
; of the limit are set, as DPMI 0008h needs for a page-granular one. AX is
; the selector, 0 on failure. Only this family calls it.
PUBLIC V9XNV3SELECTOR
V9XNV3SELECTOR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx

    cmp     dword ptr [bp+6], 0
    je      short V9xNv3SelectorFailed

    mov     ax, V9xEngineSel
    cmp     ax, 0
    jne     short V9xNv3SelectorDescribe
    xor     ax, ax
    mov     cx, 1
    int     31h
    jc      short V9xNv3SelectorFailed
    mov     V9xEngineSel, ax

V9xNv3SelectorDescribe:
    mov     bx, V9xEngineSel
    mov     dx, word ptr [bp+6]
    mov     cx, word ptr [bp+8]
    mov     ax, 0007h
    int     31h
    jc      short V9xNv3SelectorFree

    mov     bx, V9xEngineSel
    mov     cx, 00ffh
    mov     dx, 0ffffh
    mov     ax, 0008h
    int     31h
    jc      short V9xNv3SelectorFree

    mov     ax, V9xEngineSel
    jmp     short V9xNv3SelectorDone

V9xNv3SelectorFree:
    mov     bx, V9xEngineSel
    mov     ax, 0001h
    int     31h
    mov     V9xEngineSel, 0
V9xNv3SelectorFailed:
    xor     ax, ax
V9xNv3SelectorDone:
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XNV3SELECTOR ENDP

; DWORD FAR PASCAL V9xNv3Read(DWORD offset)
; One BAR0 dword through V9xNv3Selector's window, 0 with no selector. The C
; caller keeps the offset inside 16 MiB.
PUBLIC V9XNV3READ
V9XNV3READ PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    es

    xor     eax, eax
    mov     bx, V9xEngineSel
    or      bx, bx
    je      short V9xNv3ReadDone
    mov     es, bx
    mov     ebx, dword ptr [bp+6]
    mov     eax, es:[ebx]
V9xNv3ReadDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     ebx
    pop     bp
    retf    4
V9XNV3READ ENDP

; void FAR PASCAL V9xNv3Write(DWORD offset, DWORD value)
; One BAR0 dword store, or nothing with no selector. value is at [bp+6],
; offset above it at [bp+10].
PUBLIC V9XNV3WRITE
V9XNV3WRITE PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    es

    mov     bx, V9xEngineSel
    or      bx, bx
    je      short V9xNv3WriteDone
    mov     es, bx
    mov     ebx, dword ptr [bp+10]
    mov     eax, dword ptr [bp+6]
    mov     es:[ebx], eax
V9xNv3WriteDone:
    pop     es
    pop     ebx
    pop     bp
    retf    8
V9XNV3WRITE ENDP

; DWORD FAR PASCAL V9xNv3FbRead(DWORD offset)
; void FAR PASCAL V9xNv3FbWrite(DWORD offset, DWORD value)
; One dword of video memory through the framebuffer selector, for RAMIN at
; the top of it. The C caller keeps the offset inside the map's limit.
PUBLIC V9XNV3FBREAD
V9XNV3FBREAD PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    es

    xor     eax, eax
    mov     bx, V9xScreenSelector
    or      bx, bx
    je      short V9xNv3FbReadDone
    mov     es, bx
    mov     ebx, dword ptr [bp+6]
    mov     eax, es:[ebx]
V9xNv3FbReadDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     ebx
    pop     bp
    retf    4
V9XNV3FBREAD ENDP

PUBLIC V9XNV3FBWRITE
V9XNV3FBWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    ebx
    push    es

    mov     bx, V9xScreenSelector
    or      bx, bx
    je      short V9xNv3FbWriteDone
    mov     es, bx
    mov     ebx, dword ptr [bp+10]
    mov     eax, dword ptr [bp+6]
    mov     es:[ebx], eax
V9xNv3FbWriteDone:
    pop     es
    pop     ebx
    pop     bp
    retf    8
V9XNV3FBWRITE ENDP

; void FAR PASCAL V9xWcDrain(void)
; Empty the CPU's write-combining buffers: a locked operation on the stack
; serialises them, which is what the HAL's v9x_wc_drain does
; (ddhal_internal.h). The GT218's GDI arm writes its pushbuffer and IB entry
; through the write-combined framebuffer selector, and the chip must be
; able to read them before the kick (gdi_accel.c).
PUBLIC V9XWCDRAIN
V9XWCDRAIN PROC FAR
    push    bp
    mov     bp, sp
    lock or word ptr [bp], 0
    pop     bp
    retf
V9XWCDRAIN ENDP
ENDIF

IFDEF V9X_TDFX_FAMILY
; WORD FAR PASCAL V9xTdfxReadMemoryRegs(DWORD FAR *regs)
; The VSA-100's memory straps and linear/tiled boundary, through BAR2, the
; I/O window that mirrors the init registers (Napalm spec section 4; every
; init register read the same there as through BAR0 on the Voodoo4 4500,
; docs\decisions\2026-10-11-voodoo4-memory-registers-read-the-same-through-
; the-io-window.md). Fills regs[0] = dramInit0 (18h), regs[1] = tile
; control and regs[2] = tile compare, both through lfbMemoryConfig (0Ch).
;
; lfbMemoryConfig is two registers behind a selector: a write with bit 30
; set changes no tile data and only picks which a read returns (Napalm spec
; section 17.4 bit table; measured on two boards). The selector a plain read
; was answering from is written back, so the BIOS or a later reader sees
; what it saw before. Interrupts are off across the sequence so nothing
; reads the register in between.
;
; Returns 1, or 0 with regs untouched when the card or an I/O BAR2 is not
; found. A read-only config access; no stage code changes.
PUBLIC V9XTDFXREADMEMORYREGS
V9XTDFXREADMEMORYREGS PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    ecx
    push    edx
    push    si
    push    edi
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      V9xTdfxReadMemoryRegsFailed
    mov     di, 0018h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xTdfxReadMemoryRegsFailed
    or      ah, ah
    jnz     V9xTdfxReadMemoryRegsFailed
    ; Bit 0 set marks an I/O BAR; a memory BAR here is not this window.
    test    cl, 1
    jz      V9xTdfxReadMemoryRegsFailed
    ; 256 bytes at least, so the base is 256-byte aligned and not zero.
    and     cx, 0fffch
    jz      V9xTdfxReadMemoryRegsFailed
    test    cl, 0ffh
    jnz     V9xTdfxReadMemoryRegsFailed
    mov     si, cx

    les     bx, dword ptr [bp+6]
    pushf
    cli
    lea     dx, [si+18h]
    in      eax, dx
    mov     es:[bx], eax

    lea     dx, [si+0ch]
    in      eax, dx
    mov     edi, eax
    mov     eax, 40000000h
    out     dx, eax
    in      eax, dx
    mov     es:[bx+4], eax
    mov     eax, 60000000h
    out     dx, eax
    in      eax, dx
    mov     es:[bx+8], eax

    ; Control unless the plain read matched compare and not control.
    mov     eax, 40000000h
    cmp     edi, es:[bx+4]
    je      short V9xTdfxReadMemoryRegsRestore
    cmp     edi, es:[bx+8]
    jne     short V9xTdfxReadMemoryRegsRestore
    mov     eax, 60000000h
V9xTdfxReadMemoryRegsRestore:
    out     dx, eax
    popf
    mov     ax, 1
    jmp     short V9xTdfxReadMemoryRegsDone
V9xTdfxReadMemoryRegsFailed:
    xor     ax, ax
V9xTdfxReadMemoryRegsDone:
    pop     es
    pop     edi
    pop     si
    pop     edx
    pop     ecx
    pop     bx
    pop     bp
    retf    4
V9XTDFXREADMEMORYREGS ENDP

; WORD FAR PASCAL V9xPciReadTdfxMmioBar(DWORD FAR *base)
; The VSA-100's BAR0, its register space; the 2D block is at +100000h
; (C8000000h on A8U4I5). A read-only config access; a refusal changes no
; stage code, because a missing engine must not fail Enable.
PUBLIC V9XPCIREADTDFXMMIOBAR
V9XPCIREADTDFXMMIOBAR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadTdfxMmioBarFailed
    mov     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadTdfxMmioBarFailed
    or      ah, ah
    jnz     short V9xPciReadTdfxMmioBarFailed
    test    cl, 1
    jnz     short V9xPciReadTdfxMmioBarFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      short V9xPciReadTdfxMmioBarFailed
    cmp     eax, 0fe000000h
    ja      short V9xPciReadTdfxMmioBarFailed
    ; 32 MiB or larger on every VSA-100 board, so at least 32 MiB aligned.
    test    eax, 01ffffffh
    jnz     short V9xPciReadTdfxMmioBarFailed
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    mov     ax, 1
    jmp     short V9xPciReadTdfxMmioBarDone
V9xPciReadTdfxMmioBarFailed:
    xor     ax, ax
V9xPciReadTdfxMmioBarDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIREADTDFXMMIOBAR ENDP

; WORD FAR PASCAL V9xMiniTdfxMmioMap(DWORD bar0, DWORD FAR *linear)
; V9XMINI_FN_TDFX_MMIO_MAP: the mini-VDD maps BAR0's 2D block, checks it
; decodes, and returns the linear window. On any refusal *linear is 0.
PUBLIC V9XMINITDFXMMIOMAP
V9XMINITDFXMMIOMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniTdfxMmioMapFailed
    ; PASCAL pushes left to right: bar0 is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_TDFX_MMIO_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniTdfxMmioMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniTdfxMmioMapDone
V9xMiniTdfxMmioMapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniTdfxMmioMapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINITDFXMMIOMAP ENDP

; WORD FAR PASCAL V9xMiniTdfxBar0Map(DWORD bar0, DWORD FAR *linear)
; V9XMINI_FN_TDFX_BAR0_MAP: the mini-VDD maps BAR0's first 32 MiB for
; Glide's GETLINEARADDR, checks it decodes, and returns the linear base. On
; any refusal *linear is 0.
PUBLIC V9XMINITDFXBAR0MAP
V9XMINITDFXBAR0MAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniTdfxBar0MapFailed
    ; PASCAL pushes left to right: bar0 is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_TDFX_BAR0_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniTdfxBar0MapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniTdfxBar0MapDone
V9xMiniTdfxBar0MapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniTdfxBar0MapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINITDFXBAR0MAP ENDP

; WORD FAR PASCAL V9xMiniTdfxBar1Map(DWORD bar1, DWORD FAR *linear)
; V9XMINI_FN_TDFX_BAR1_MAP: the mini-VDD maps BAR1's first 32 MiB, the
; framebuffer from byte 0, for Glide's GETLINEARADDR, and returns the linear
; base. On any refusal *linear is 0.
PUBLIC V9XMINITDFXBAR1MAP
V9XMINITDFXBAR1MAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniTdfxBar1MapFailed
    ; PASCAL pushes left to right: bar1 is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_TDFX_BAR1_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniTdfxBar1MapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniTdfxBar1MapDone
V9xMiniTdfxBar1MapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniTdfxBar1MapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINITDFXBAR1MAP ENDP

; BAR2, the VSA-100's I/O window over the init and video registers, as
; V9xTdfxReadMemoryRegs finds it. Near; AX = the I/O base, or 0 when the card
; or an I/O BAR2 is not found. Clobbers BX, CX, DI.
V9xTdfxIoBase PROC NEAR
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xTdfxIoBaseFailed
    mov     di, 0018h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xTdfxIoBaseFailed
    or      ah, ah
    jnz     short V9xTdfxIoBaseFailed
    test    cl, 1
    jz      short V9xTdfxIoBaseFailed
    and     cx, 0fffch
    jz      short V9xTdfxIoBaseFailed
    test    cl, 0ffh
    jnz     short V9xTdfxIoBaseFailed
    mov     ax, cx
    ret
V9xTdfxIoBaseFailed:
    xor     ax, ax
    ret
V9xTdfxIoBase ENDP

; WORD FAR PASCAL V9xTdfxIoRead(WORD offset, DWORD FAR *value)
; One init or video register through BAR2. The offset must be a dword inside
; the 256-byte window; which registers to touch, and why, is the chip
; module's policy (tdfx_hw16.c). Returns 1, or 0 with *value untouched.
PUBLIC V9XTDFXIOREAD
V9XTDFXIOREAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xTdfxIoBase
    or      ax, ax
    jz      short V9xTdfxIoReadFailed
    mov     cx, ax
    mov     dx, word ptr [bp+10]
    test    dx, 0ff03h
    jnz     short V9xTdfxIoReadFailed
    add     dx, cx
    in      eax, dx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    mov     ax, 1
    jmp     short V9xTdfxIoReadDone
V9xTdfxIoReadFailed:
    xor     ax, ax
V9xTdfxIoReadDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    6
V9XTDFXIOREAD ENDP

; WORD FAR PASCAL V9xTdfxIoWrite(WORD offset, DWORD value)
; The write half of V9xTdfxIoRead, with the same bounds. Returns 1, or 0
; with nothing written.
PUBLIC V9XTDFXIOWRITE
V9XTDFXIOWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xTdfxIoBase
    or      ax, ax
    jz      short V9xTdfxIoWriteFailed
    mov     cx, ax
    mov     dx, word ptr [bp+10]
    test    dx, 0ff03h
    jnz     short V9xTdfxIoWriteFailed
    add     dx, cx
    mov     eax, dword ptr [bp+6]
    out     dx, eax
    mov     ax, 1
    jmp     short V9xTdfxIoWriteDone
V9xTdfxIoWriteFailed:
    xor     ax, ax
V9xTdfxIoWriteDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    6
V9XTDFXIOWRITE ENDP
ENDIF

IFDEF V9X_MGA_FAMILY
; WORD FAR PASCAL V9xPciReadMgaBarRaw(DWORD FAR *value, WORD bar_index)
; The raw dword of BAR0 or BAR1, flag bits included, for
; src\chipsets\matrox\mga_bars.c to decide which is the control aperture
; from the prefetchable bit: the order differs by chip and, on 102B:051A, by
; revision. Interprets nothing. Indexes other than 0 and 1 are refused. A
; read-only config access; a refusal changes no stage code, because a missing
; engine must not fail Enable.
PUBLIC V9XPCIREADMGABARRAW
V9XPCIREADMGABARRAW PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    ; PASCAL pushes left to right: bar_index is the nearer argument.
    cmp     word ptr [bp+6], 1
    ja      short V9xPciReadMgaBarRawFailed
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadMgaBarRawFailed
    mov     di, word ptr [bp+6]
    shl     di, 2
    add     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadMgaBarRawFailed
    or      ah, ah
    jnz     short V9xPciReadMgaBarRawFailed
    les     bx, dword ptr [bp+8]
    mov     es:[bx], ecx
    mov     ax, 1
    jmp     short V9xPciReadMgaBarRawDone
V9xPciReadMgaBarRawFailed:
    xor     ax, ax
V9xPciReadMgaBarRawDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    6
V9XPCIREADMGABARRAW ENDP

; WORD FAR PASCAL V9xMiniMgaMmioMap(DWORD control_bar, DWORD FAR *linear)
; V9XMINI_FN_MGA_MMIO_MAP: the mini-VDD maps the control aperture, checks it
; decodes, and returns the linear window. On any refusal *linear is 0.
PUBLIC V9XMINIMGAMMIOMAP
V9XMINIMGAMMIOMAP PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    edx
    push    es
    call    V9xMiniApiInitialize
    or      ax, ax
    jz      short V9xMiniMgaMmioMapFailed
    ; PASCAL pushes left to right: control_bar is the farther argument.
    mov     ebx, dword ptr [bp+10]
    mov     eax, V9XMINI_FN_MGA_MMIO_MAP
    call    dword ptr V9xMiniApiEntry
    or      ax, ax
    jz      short V9xMiniMgaMmioMapFailed
    ; Save EBX before `les bx`, which overwrites its low half.
    mov     edx, ebx
    les     bx, dword ptr [bp+6]
    mov     es:[bx], edx
    mov     ax, 1
    jmp     short V9xMiniMgaMmioMapDone
V9xMiniMgaMmioMapFailed:
    les     bx, dword ptr [bp+6]
    mov     dword ptr es:[bx], 0
    xor     ax, ax
V9xMiniMgaMmioMapDone:
    pop     es
    pop     edx
    pop     cx
    pop     bx
    pop     bp
    retf    8
V9XMINIMGAMMIOMAP ENDP

; DWORD FAR PASCAL V9xMgaScreenExchange(DWORD offset, DWORD value)
;
; One locked exchange at a byte offset of the framebuffer through the selector
; V9XMAPAPERTURE established: stores value and returns the dword that was
; there. XCHG with memory asserts LOCK, so the store cannot wait in a
; write-combining buffer behind the read that follows it. The memory walk in
; mga_hw16.c is the only caller; it keeps every offset inside the mapping
; (include\velocity9x\vram_probe.h), and this primitive, like V9xGmadrWrite,
; stays incapable of searching for a boundary. Returns 0, storing nothing,
; when there is no selector.
;
; PASCAL pushes left to right: value is at [bp+6], offset at [bp+10].
PUBLIC V9XMGASCREENEXCHANGE
V9XMGASCREENEXCHANGE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     eax, eax
    mov     bx, V9xScreenSelector
    or      bx, bx
    je      short V9xMgaScreenExchangeDone
    mov     es, bx
    mov     ebx, dword ptr [bp+10]
    mov     eax, dword ptr [bp+6]
    xchg    es:[ebx], eax
V9xMgaScreenExchangeDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     bx
    pop     bp
    retf    8
V9XMGASCREENEXCHANGE ENDP

; DWORD FAR PASCAL V9xMgaScreenRead(DWORD offset)
;
; One dword read at a byte offset of the framebuffer, under the same rules as
; V9xMgaScreenExchange. 0 when there is no selector.
PUBLIC V9XMGASCREENREAD
V9XMGASCREENREAD PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    es

    xor     eax, eax
    mov     bx, V9xScreenSelector
    or      bx, bx
    je      short V9xMgaScreenReadDone
    mov     es, bx
    mov     ebx, dword ptr [bp+6]
    mov     eax, es:[ebx]
V9xMgaScreenReadDone:
    mov     dx, ax
    shr     eax, 16
    xchg    ax, dx

    pop     es
    pop     bx
    pop     bp
    retf    4
V9XMGASCREENREAD ENDP
ENDIF

IFDEF V9X_INTEL_GMA_FAMILY
; WORD FAR PASCAL V9xPciReadIntelMmioBar(DWORD FAR *base)
; Fresh BAR0 config read for each Phase-1 capture. Unlike the framebuffer BAR
; helper above, this accepts the 512-KiB alignment of MMADR and changes no
; hardware-stage code because a diagnostic refusal must not fail Enable.
PUBLIC V9XPCIREADINTELMMIOBAR
V9XPCIREADINTELMMIOBAR PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadIntelMmioBarFailed
    mov     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadIntelMmioBarFailed
    or      ah, ah
    jnz     short V9xPciReadIntelMmioBarFailed
    test    cl, 1
    jnz     short V9xPciReadIntelMmioBarFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      short V9xPciReadIntelMmioBarFailed
    cmp     eax, 0fff80000h
    ja      short V9xPciReadIntelMmioBarFailed
    test    eax, 0007ffffh
    jnz     short V9xPciReadIntelMmioBarFailed
    les     bx, dword ptr [bp+6]
    mov     es:[bx], eax
    mov     ax, 1
    jmp     short V9xPciReadIntelMmioBarDone
V9xPciReadIntelMmioBarFailed:
    xor     ax, ax
V9xPciReadIntelMmioBarDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIREADINTELMMIOBAR ENDP

; WORD FAR PASCAL V9xPciReadIntelRevision(void)
; The selected 8086:27AE function's class/revision dword is a read-only
; config access. Return FFFFh on failure, never an inferred revision.
PUBLIC V9XPCIREADINTELREVISION
V9XPCIREADINTELREVISION PROC FAR
    push    bx
    push    cx
    push    dx
    ; SI is not scratch here. V9xFindPciDevice zeroes it for INT 1Ah AX=B102h,
    ; and Watcom's 16-bit convention requires a callee to preserve SI, which it
    ; uses to hold a live pointer offset across calls. Omitting this push made
    ; the caller's next SI-relative struct read return garbage: three armed
    ; Phase 4 boots refused with PreconditionCode 8 while every operand the
    ; same function published was correct (2026-09-14).
    push    si
    push    di
    call    V9xFindPciDevice
    or      ax, ax
    jz      short V9xPciReadIntelRevisionFailed
    mov     di, 0008h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadIntelRevisionFailed
    or      ah, ah
    jnz     short V9xPciReadIntelRevisionFailed
    movzx   eax, cl
    jmp     short V9xPciReadIntelRevisionDone
V9xPciReadIntelRevisionFailed:
    mov     ax, 0ffffh
V9xPciReadIntelRevisionDone:
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    retf
V9XPCIREADINTELREVISION ENDP

; WORD FAR PASCAL V9xPciReadIntelGttConfig(void)
; Fresh reads of the claimed Gen3 function-0 BAR2/3 and BSM, plus host-bridge
; GGC. On the Gen4 GM965 there is no BAR3, and v9x_i9xx_gtt_bar3 receives
; the GTT's physical base inside BAR0 instead (below). No PCI config write is
; issued. Results land in the Intel diagnostic's DGROUP globals only after
; the corresponding read validates.
PUBLIC V9XPCIREADINTELGTTCONFIG
V9XPCIREADINTELGTTCONFIG PROC FAR
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    mov     _v9x_i9xx_gmadr_bar2, 0
    mov     _v9x_i9xx_gtt_bar3, 0
    mov     _v9x_i9xx_bsm, 0
    mov     _v9x_i9xx_ggc, 0
    call    V9xFindPciDevice
    or      ax, ax
    jz      V9xPciReadIntelGttConfigFailed

    ; Gen4 (GM965 2A02) has no GTTADR BAR: GTTMMADR (10h) and GMADR (18h)
    ; are 64-bit, so 14h and 1Ch are their high dwords, and the GTT is the
    ; upper half of GTTMMADR's 1 MiB - datasheet 316273 21.1.10: "The base
    ; address of Global GTT is located in the Memory Base Address + 512 KB".
    ; Measured on TOMMOHP (docs\decisions\2026-10-20-gm965-tommohp-tier0-
    ; and-mmio.md). The rest of this driver reads the first 256 KiB of it,
    ; which maps the 256 MiB aperture.
    ;
    ; Gen5 (Ironlake 0042, mobile 0046) has the same two 64-bit BARs, and its GTT is at
    ; GTTMMADR + 2 MiB instead: Linux 6.6 intel-gtt.c, i9xx_setup() "case 5:
    ; gtt_phys_addr = reg_addr + MB(2)". Measured on W9QI2F4F, entries linear
    ; from BSM (docs\decisions\2026-10-22-ironlake-gen5-read-only-mmio.md).
    ;
    ; G4x (G45 2E22, Q45 2E12) has the same two 64-bit BARs, a 4 MiB BAR0,
    ; and its GTT at + 2 MiB as Ironlake's: intel-gtt.c i9xx_setup() takes
    ; IS_G4X down the "case 5" arm. From two DOS surveys only; nothing here
    ; has run on one (docs\decisions\2026-10-23-g4x-gma4500-from-surveys.md).
    ; The G41 (2E32) is IS_G4X too, from one survey with the G45's BARs
    ; (docs\decisions\2026-11-28-g41-gma-x4500-from-a-survey.md).
    ; The GM45 (2A42) is IS_G4X too, from one survey with the G45's BARs
    ; (docs\decisions\2026-11-04-gm45-gl40-from-a-survey.md).
    ; SI keeps the device id for the offset below; no BIOS call here uses it.
    mov     di, 0002h
    mov     ax, 0b109h
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    mov     si, cx
    cmp     cx, 2a02h
    je      V9xPciReadIntelGttConfigGen4
    cmp     cx, 0042h
    je      V9xPciReadIntelGttConfigGen4
    cmp     cx, 0046h
    je      V9xPciReadIntelGttConfigGen4
    cmp     cx, 2e22h
    je      V9xPciReadIntelGttConfigGen4
    cmp     cx, 2e12h
    je      V9xPciReadIntelGttConfigGen4
    cmp     cx, 2e32h
    je      V9xPciReadIntelGttConfigGen4
    cmp     cx, 2a42h
    je      V9xPciReadIntelGttConfigGen4

    mov     di, 0018h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    test    cl, 7
    jnz     V9xPciReadIntelGttConfigFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      V9xPciReadIntelGttConfigFailed
    test    eax, 0fffffffh
    jnz     V9xPciReadIntelGttConfigFailed
    mov     _v9x_i9xx_gmadr_bar2, eax
    jmp     V9xPciReadIntelGttConfigBar3

V9xPciReadIntelGttConfigGen4:
    ; GMADR: memory, 64-bit (bits 2:1 = 10b), below 4 GiB, 256 MiB aligned.
    mov     di, 0018h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    mov     al, cl
    and     al, 7
    cmp     al, 4
    jne     V9xPciReadIntelGttConfigFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      V9xPciReadIntelGttConfigFailed
    test    eax, 0fffffffh
    jnz     V9xPciReadIntelGttConfigFailed
    mov     _v9x_i9xx_gmadr_bar2, eax
    mov     di, 001ch
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    or      ecx, ecx
    jnz     V9xPciReadIntelGttConfigFailed

    ; GTTMMADR: memory, 64-bit, below 4 GiB, 1 MiB aligned.
    mov     di, 0014h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    or      ecx, ecx
    jnz     V9xPciReadIntelGttConfigFailed
    mov     di, 0010h
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    mov     al, cl
    and     al, 7
    cmp     al, 4
    jne     V9xPciReadIntelGttConfigFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      V9xPciReadIntelGttConfigFailed
    cmp     eax, 0fff00000h
    ja      V9xPciReadIntelGttConfigFailed
    test    eax, 000fffffh
    jnz     V9xPciReadIntelGttConfigFailed
    cmp     si, 0042h
    je      short V9xPciReadIntelGttConfigGen5
    cmp     si, 0046h
    je      short V9xPciReadIntelGttConfigGen5
    cmp     si, 2e22h
    je      short V9xPciReadIntelGttConfigGen5
    cmp     si, 2e12h
    je      short V9xPciReadIntelGttConfigGen5
    cmp     si, 2e32h
    je      short V9xPciReadIntelGttConfigGen5
    cmp     si, 2a42h
    je      short V9xPciReadIntelGttConfigGen5
    add     eax, 00080000h
    jmp     short V9xPciReadIntelGttConfigBar0Gtt
V9xPciReadIntelGttConfigGen5:
    ; The 4 MiB BAR: 2 MiB of registers, then the GTT.
    test    eax, 003fffffh
    jnz     V9xPciReadIntelGttConfigFailed
    add     eax, 00200000h
V9xPciReadIntelGttConfigBar0Gtt:
    mov     _v9x_i9xx_gtt_bar3, eax
    jmp     V9xPciReadIntelGttConfigBsm

V9xPciReadIntelGttConfigBar3:
    mov     di, 001ch
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    test    cl, 7
    jnz     V9xPciReadIntelGttConfigFailed
    mov     eax, ecx
    and     eax, 0fffffff0h
    cmp     eax, 01000000h
    jb      V9xPciReadIntelGttConfigFailed
    cmp     eax, 0fffC0000h
    ja      V9xPciReadIntelGttConfigFailed
    test    eax, 0003ffffh
    jnz     V9xPciReadIntelGttConfigFailed
    mov     _v9x_i9xx_gtt_bar3, eax

V9xPciReadIntelGttConfigBsm:
    mov     di, 005ch
    mov     ax, 0b10ah
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    mov     eax, ecx
    and     eax, 0fff00000h
    cmp     eax, 01000000h
    jb      V9xPciReadIntelGttConfigFailed
    mov     _v9x_i9xx_bsm, eax

    xor     bx, bx
    mov     di, 0052h
    mov     ax, 0b109h
    int     1ah
    jc      V9xPciReadIntelGttConfigFailed
    or      ah, ah
    jnz     V9xPciReadIntelGttConfigFailed
    mov     _v9x_i9xx_ggc, cx
    mov     ax, 1
    jmp     short V9xPciReadIntelGttConfigDone
V9xPciReadIntelGttConfigFailed:
    mov     _v9x_i9xx_gmadr_bar2, 0
    mov     _v9x_i9xx_gtt_bar3, 0
    mov     _v9x_i9xx_bsm, 0
    mov     _v9x_i9xx_ggc, 0
    xor     ax, ax
V9xPciReadIntelGttConfigDone:
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    retf
V9XPCIREADINTELGTTCONFIG ENDP

; WORD FAR PASCAL V9xPciReadIntelFlushPage(DWORD FAR *value)
; Read D0:F0 offset 60h on the measured 8086:27AC host bridge.  Linux names
; this I915_IFPADDR; here it is only a raw read for the Phase-4 plan file.
; Refuse a matching ID at any BDF other than 00:00.0.  No config write or
; access to the physical flush page is issued.
PUBLIC V9XPCIREADINTELFLUSHPAGE
V9XPCIREADINTELFLUSHPAGE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es

    mov     cx, 027ach
    mov     dx, 08086h
    xor     si, si
    mov     ax, 0b102h
    int     1ah
    jc      short V9xPciReadIntelFlushPageFailed
    or      ah, ah
    jnz     short V9xPciReadIntelFlushPageFailed
    or      bx, bx
    jnz     short V9xPciReadIntelFlushPageFailed

    mov     di, 0060h
    mov     ax, 0b10ah
    int     1ah
    jc      short V9xPciReadIntelFlushPageFailed
    or      ah, ah
    jnz     short V9xPciReadIntelFlushPageFailed
    les     bx, dword ptr [bp+6]
    mov     es:[bx], ecx
    mov     ax, 1
    jmp     short V9xPciReadIntelFlushPageDone
V9xPciReadIntelFlushPageFailed:
    xor     ax, ax
V9xPciReadIntelFlushPageDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIREADINTELFLUSHPAGE ENDP
ENDIF

; Read the vendor/device ids of the machine's first display-class PCI device
; into the DWORD the caller points at (vendor in the low word, device in the
; high word, as PCI config offset 0 lays them out). Returns 1 on success,
; 0 when there is no PCI BIOS, no display-class device, or the read fails.
;
; This exists for the tier-0 diagnostics on a card the family does not name:
; V9xFindPciDevice only searches the family's own list, so on an unclaimed
; card nothing else in the driver knows what silicon is actually present -
; and V9XHW.INI may be the only thing that comes back from a machine with no
; network. Class 030000h is the VGA-compatible display controller every
; primary adapter enumerates as.
PUBLIC V9XPCIDISPLAYID
V9XPCIDISPLAYID PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    di
    push    es

    mov     ax, 0b103h
    mov     ecx, 00030000h
    xor     si, si
    int     1ah
    jc      short V9xPciDisplayIdFailed
    or      ah, ah
    jne     short V9xPciDisplayIdFailed

    ; BH/BL carry the bus and device/function B103h found.
    mov     ax, 0b10ah
    xor     di, di
    int     1ah
    jc      short V9xPciDisplayIdFailed
    or      ah, ah
    jne     short V9xPciDisplayIdFailed

    les     bx, dword ptr 6[bp]
    mov     es:[bx], ecx
    mov     ax, 1
    jmp     short V9xPciDisplayIdDone

V9xPciDisplayIdFailed:
    xor     ax, ax
V9xPciDisplayIdDone:
    pop     es
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XPCIDISPLAYID ENDP

; Create C:\V9XDIAG once, so the diagnostic INI writers have somewhere to
; write. INT 21h AH=39h through the DPMI translation Win16 provides; errors
; are deliberately ignored - 5 is "already exists", 3 is a path problem the
; write itself will surface, and neither is worth failing the driver over.
; Callable from any C writer helper: the latch makes repeats free.
PUBLIC V9XENSUREDIAGDIR
V9XENSUREDIAGDIR PROC FAR
    cmp     V9xDiagDirDone, 0
    jne     short V9xEnsureDiagDirDone
    push    ax
    push    dx
    mov     dx, OFFSET V9xDiagDirName
    mov     ah, 39h
    int     21h
    mov     V9xDiagDirDone, 1
    pop     dx
    pop     ax
V9xEnsureDiagDirDone:
    retf
V9XENSUREDIAGDIR ENDP

; Read the DOS clock for the shared block's creation stamp (dd16.c): the date
; into the first DWORD the caller points at as year << 16 | month << 8 | day,
; the time into the second as hour << 24 | minute << 16 | second << 8 |
; hundredths. INT 21h AH=2Ah and 2Ch through the DPMI translation Win16
; provides, as V9XENSUREDIAGDIR uses it. Neither call can fail.
PUBLIC V9XDOSCLOCK
V9XDOSCLOCK PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    es

    mov     ah, 2ah
    int     21h
    les     bx, dword ptr 6[bp]
    mov     es:[bx], dx
    mov     es:[bx+2], cx

    mov     ah, 2ch
    int     21h
    les     bx, dword ptr 6[bp]
    mov     es:[bx+4], dx
    mov     es:[bx+6], cx

    pop     es
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    4
V9XDOSCLOCK ENDP

; WORD FAR PASCAL V9xTrailWrite(const char FAR *text, WORD length)
; Appends length bytes to C:\V9XDIAG\V9XTRAIL.TXT and commits the file
; (INT 21h AH=68h) before closing it. The first and only form of this
; instrument that M-GB8KRE booted with: the later forms (a line before
; DriverInit's first statement, disk resets, waits, a pre-sized file) hung
; that machine even on the vbe driver
; (docs\issues\2026-11-04-rs690-ati-build-black-screen-at-boot.md). Open,
; or create when absent; seek to the end; write; commit; close. AX=1 when
; every call succeeded. A diagnostic: only V9X_DURABLE_TRAIL builds have it.
IFDEF V9X_DURABLE_TRAIL
PUBLIC V9XTRAILWRITE
V9XTRAILWRITE PROC FAR
    push    bp
    mov     bp, sp
    push    bx
    push    cx
    push    dx
    push    si
    push    ds

    ; DS stays DGROUP for the file name; the text's far pointer is loaded
    ; only for the write.
    mov     si, 0
    mov     dx, OFFSET V9xTrailName
    mov     ax, 3d02h
    int     21h
    jnc     short V9xTrailWriteOpen
    mov     dx, OFFSET V9xTrailName
    xor     cx, cx
    mov     ah, 3ch
    int     21h
    jc      short V9xTrailWriteDone
V9xTrailWriteOpen:
    mov     bx, ax
    xor     cx, cx
    xor     dx, dx
    mov     ax, 4202h
    int     21h
    jc      short V9xTrailWriteClose
    ; PASCAL pushes left to right: text is the farther argument.
    mov     cx, word ptr [bp+6]
    lds     dx, dword ptr [bp+8]
    mov     ah, 40h
    int     21h
    pop     ds
    push    ds
    jc      short V9xTrailWriteClose
    cmp     ax, word ptr [bp+6]
    jne     short V9xTrailWriteClose
    mov     ah, 68h
    int     21h
    jc      short V9xTrailWriteClose
    mov     si, 1
V9xTrailWriteClose:
    mov     ah, 3eh
    int     21h
V9xTrailWriteDone:
    mov     ax, si
    pop     ds
    pop     si
    pop     dx
    pop     cx
    pop     bx
    pop     bp
    retf    6
V9XTRAILWRITE ENDP
ENDIF

; Map the aperture in _v9x_map_physical_base and return its selector in AX,
; or 0 on failure. Stages 4 to 7 of the enable sequence.
;
; Reuse is deliberate: if a selector is already live and the physical base has
; not moved, the same selector is returned. The DIB Engine caches this value
; inside the PDEVICE it builds and never reacquires it, so handing back a
; different one leaves the engine writing through a stale descriptor. See
; docs/issues/2026-08-14-hellbender-dibeng-gpf.md.
PUBLIC V9XMAPAPERTURE
V9XMAPAPERTURE PROC FAR
    push    bx
    push    cx
    push    dx
    push    si
    push    di

    mov     V9xEnableResult, 0
    mov     eax, _v9x_map_physical_base

    cmp     V9xScreenSelector, 0
    je      short V9xMapAllocate
    cmp     eax, V9xPhysicalBase
    je      short V9xMapReuse
    ; A live selector against a moved aperture cannot be reconciled here.
    ; Stage 11, because reporting it as whatever the C side last set - which
    ; is 3, the aperture read - sent one guest investigation after a BAR that
    ; had worked.
    mov     _v9x_hardware_stage_code, 11
    jmp     V9xMapDone
V9xMapReuse:
    mov     _v9x_hardware_stage_code, 0
    mov     ax, V9xScreenSelector
    mov     V9xEnableResult, ax
    jmp     V9xMapDone

V9xMapAllocate:
    mov     V9xPhysicalBase, eax
    xor     ax, ax
    mov     cx, 1
    int     31h
    jnc     short V9xMapSelectorAllocated
    ; Stage 4 - the selector allocation - for the same reason as stage 11
    ; above: this path set no code at all and inherited the aperture read's.
    mov     _v9x_hardware_stage_code, 4
    jmp     V9xMapFailed
V9xMapSelectorAllocated:
    mov     _v9x_hardware_stage_code, 5
    mov     V9xScreenSelector, ax

    mov     eax, V9xPhysicalBase
    mov     ebx, eax
    shr     ebx, 16
    mov     cx, ax
    mov     si, _v9x_map_pages_hi
    mov     di, _v9x_map_pages_lo
    mov     ax, 0800h
    int     31h
    jnc     short V9xMapPhysicalMapped
    ; DPMI 1.0 hosts return an 80xxh error code in AX; a 0.9 host may leave
    ; 0800h there, which then reads as "no reason given", not as a code.
    mov     _v9x_dpmi_map_error, ax
    jmp     short V9xMapFreeSelector
V9xMapPhysicalMapped:
    mov     word ptr V9xLinearAddress, cx
    mov     word ptr V9xLinearAddress+2, bx
    mov     _v9x_hardware_stage_code, 6

    mov     bx, V9xScreenSelector
    mov     dx, word ptr V9xLinearAddress
    mov     cx, word ptr V9xLinearAddress+2
    mov     ax, 0007h
    int     31h
    jc      short V9xMapUnmap
    mov     _v9x_hardware_stage_code, 7

    mov     bx, V9xScreenSelector
    mov     cx, _v9x_map_pages_hi
    mov     dx, _v9x_map_pages_lo
    mov     ax, 0008h
    int     31h
    jc      short V9xMapUnmap

    mov     _v9x_hardware_stage_code, 0
    mov     ax, V9xScreenSelector
    mov     V9xEnableResult, ax
    jmp     short V9xMapDone

V9xMapUnmap:
    mov     bx, word ptr V9xLinearAddress+2
    mov     cx, word ptr V9xLinearAddress
    mov     ax, 0801h
    int     31h
    mov     V9xLinearAddress, 0

V9xMapFreeSelector:
    mov     bx, V9xScreenSelector
    mov     ax, 0001h
    int     31h
    mov     V9xScreenSelector, 0

V9xMapFailed:
    mov     V9xPhysicalBase, 0

V9xMapDone:
    pop     di
    pop     si
    pop     dx
    pop     cx
    pop     bx
    mov     ax, V9xEnableResult
    retf
V9XMAPAPERTURE ENDP

PUBLIC V9XHARDWAREBASE
V9XHARDWAREBASE PROC FAR
    mov     ax, word ptr V9xPhysicalBase
    mov     dx, word ptr V9xPhysicalBase+2
    retf
V9XHARDWAREBASE ENDP

; Return the framebuffer to VGA text mode, but keep the LDT descriptor and
; the linear mapping that address it.
;
; Freeing the descriptor here used to change the framebuffer selector across
; every Disable/Enable cycle. The DIB Engine caches that selector inside the
; PDEVICE it builds, and it does not reacquire it on a later Enable, so once
; the value changed the engine was writing through a descriptor that had been
; returned to the LDT and could since belong to anything. That is the fault
; Hellbender hit: a general protection fault inside DIBENG's cursor code with
; ES holding the previous selector value. See
; docs/issues/2026-08-14-hellbender-dibeng-gpf.md.
;
; Enable already reuses a live selector (V9xHardwareReuse), and it re-enters
; the VBE mode and re-enables the linear aperture before that point, so
; holding one descriptor and one mapping for the driver's lifetime keeps the
; value stable without changing what Enable does.
PUBLIC V9XHARDWAREDISABLE
V9XHARDWAREDISABLE PROC FAR
    push    bx
    push    cx
    push    dx

    mov     ax, 0003h
    int     10h

    pop     dx
    pop     cx
    pop     bx
    retf
V9XHARDWAREDISABLE ENDP

END
