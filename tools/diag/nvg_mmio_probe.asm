; NVIDIA GF108 (GeForce GT 630) and GA102 (GeForce RTX 3080) register probe
; VxD. Phase 1 of docs\plans\nvidia-gf108-gt630.md and
; docs\plans\nvidia-ga102-rtx3080.md.
;
; Maps BAR0, the 16 MiB register window, and reads a caller's list of
; offsets, each twice. The GeForce FX probe (nv34_mmio_probe.asm) is the
; model.
;
; Writes: nothing to the card, ever: not a register, not video memory, not
; configuration space. 0CF8h is saved and restored around each
; configuration read. Mapping a physical range with _MapPhysToLinear
; changes no device state.
;
; The caller names the device by its configuration address; the VxD reads
; the id and BAR0 itself and refuses anything that is not PCI 10DE:0F00 or
; 10DE:2216 with a 16 MiB-aligned memory BAR0. Once BAR0 is mapped,
; PMC_BOOT_0 must name that id's chipset in bits 28:20 (C1h or 172h,
; nouveau's nvkm/engine/device/base.c), or nothing else is read.
;
; Offsets are accepted only inside the chipset's own window list below, so
; a GF108 offset is refused on a GA102. Left out on purpose:
;   616330h/616334h, 616340h/616344h  the raster position pair: reading the
;                    line latches the column (nouveau gv100_head_rgpos);
;   falcon +180h-1DCh  code and data ports, which advance when read;
;   runlist +090h    the internal doorbell;
;   021000h-0213FFh  the fuses, which need a write first.
;
; The GA102's runlist registers have no fixed address: the chip's device
; table (022800h) names them. The VxD parses that table itself, by
; nouveau's ga100_top_parse, and accepts a runlist offset only under a base
; it found there; the caller's word is not taken for it.
;
; Bit 31 of an offset asks for a dword of video memory instead, one page
; mapped per dword: bit 30 set is BAR1, clear is the BIOS framebuffer
; behind BAR3 + 16 MiB (GF108 only; the GA102's framebuffer is BAR1 + 0).
; V9XNVG.EXE asks for these only under /bar1. A mapped page is never freed
; on Windows 98, so one such request costs up to 1 MiB of address space
; until the next restart.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device NVGMM, 1, 0, NVG_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

NVG_MAGIC               equ 3147564eh ; "NVG1"
NVG_DIOC_CAPTURE        equ 1
NVG_ID_GF108            equ 0f0010deh ; device 0F00h, vendor 10DEh
NVG_ID_GA102            equ 221610deh ; device 2216h, vendor 10DEh
NVG_CFG_REVISION        equ 08h
NVG_CFG_BAR0            equ 10h
NVG_CFG_BAR1_LOW        equ 14h
NVG_CFG_BAR1_HIGH       equ 18h
NVG_CFG_BAR3_LOW        equ 1ch
NVG_CFG_BAR3_HIGH       equ 20h
NVG_MMIO_BYTES          equ 01000000h
NVG_BASE_ALIGN          equ 00ffffffh
NVG_BAR_IO              equ 00000001h
NVG_BAR_TYPE_MASK       equ 00000006h
NVG_BAR_TYPE_64         equ 00000004h
NVG_BOOT_CHIPSET_MASK   equ 1ff00000h
NVG_BOOT_GF108          equ 0c100000h
NVG_BOOT_GA102          equ 17200000h
NVG_OFFSET_MAX          equ 256

; Video memory requests.
NVG_VRAM_FLAG           equ 80000000h
NVG_VRAM_BAR1           equ 40000000h
NVG_VRAM_OFFSET_MASK    equ 3fffffffh
NVG_VRAM_BAR1_LIMIT     equ 04000000h ; 64 MiB
NVG_VRAM_LFB_LIMIT      equ 00e00000h ; the VBE's 14 MiB
NVG_LFB_IN_BAR3         equ 01000000h ; BAR3 + 16 MiB, both VBE surveys
NVG_PAGE_BYTES          equ 1000h
NVG_PAGE_MASK           equ 0fffh

; The GA102 device table (nouveau ga100_top_parse).
NVG_TOP_SIZE            equ 0224fch   ; entries in 31:20
NVG_TOP_SIZE_SHIFT      equ 20
NVG_TOP_TABLE           equ 022800h
NVG_TOP_ENTRY_MAX       equ 64
NVG_TOP_MORE            equ 80000000h ; another dword of this device follows
NVG_TOP_RUNLIST_MASK    equ 00fffc00h ; third dword
NVG_RUNLIST_LOW_MASK    equ 000003ffh
NVG_RUNLIST_MAX         equ 32
NVG_PRI_ERROR_MASK      equ 0ffff0000h
NVG_PRI_ERROR           equ 0badf0000h

; Status bits returned to the publisher.
NVG_ST_ID_MATCH         equ 00000001h
NVG_ST_BASE_INVALID     equ 00000002h
NVG_ST_MMIO_MAPPED      equ 00000004h
NVG_ST_IDENTITY_MATCH   equ 00000008h
NVG_ST_OFFSETS_REFUSED  equ 00000010h
NVG_ST_SNAPSHOT_TAKEN   equ 00000020h
NVG_ST_MAP_FAILED       equ 00000040h
NVG_ST_NOT_OURS         equ 00000080h
NVG_ST_ADDRESS_INVALID  equ 00000100h

; Input from V9XNVG.EXE.
NVG_IN_CONFIG           equ 0
NVG_IN_COUNT            equ 4
NVG_IN_OFFSETS          equ 8
NVG_IN_MIN_BYTES        equ 8

; Output layout, in dwords. Must match struct v9x_nvg_result in
; nvg_mmio_probe_win32.c.
NVG_HEADER_DWORDS       equ 16
NVG_RESULT_DWORDS       equ (NVG_HEADER_DWORDS + NVG_OFFSET_MAX * 3)

; Header fields, byte offsets into NvgResult.
NVG_R_STATUS            equ 4
NVG_R_ID                equ 8
NVG_R_BAR0              equ 12
NVG_R_ACCEPTED          equ 16
NVG_R_BOOT0             equ 20
NVG_R_CF8               equ 24
NVG_R_REFUSED           equ 28
NVG_R_CONFIG            equ 32
NVG_R_BAR1              equ 36
NVG_R_CLASS             equ 40
NVG_R_BAR3              equ 44
NVG_R_RUNLISTS          equ 48

VxD_LOCKED_DATA_SEG
; Accepted BAR0 windows: start, limit (exclusive). Each file named is
; nouveau's, under drivers/gpu/drm/nouveau/nvkm.
NvgWindowsGf108 label dword
    dd 000000h, 000008h ; PMC_BOOT_0, PMC_BOOT_1
    dd 000100h, 000104h ; PMC_INTR
    dd 000140h, 000144h ; PMC_INTR_EN
    dd 000200h, 000208h ; PMC_ENABLE, PBDMA enables
    dd 001700h, 001708h ; PRAMIN window, BAR1 table (subdev/bar/gf100.c)
    dd 001714h, 00171ch ; BAR3's table, 1718h
    dd 002100h, 002104h ; PFIFO_INTR (engine/fifo/gf100.c)
    dd 002140h, 002144h ; PFIFO_INTR_EN
    dd 002200h, 002210h ; PFIFO enables
    dd 002254h, 002258h ; USERD's BAR1 address
    dd 002270h, 002280h ; runlist base, submit, pending
    dd 00252ch, 002530h ; PFIFO interrupt causes, not cleared by reading
    dd 00254ch, 002550h
    dd 00256ch, 002570h
    dd 00258ch, 002590h
    dd 00259ch, 0025a8h
    dd 002628h, 002638h ; engine event enables, runlist blocks, preempt
    dd 002640h, 002658h ; engine status 0-5
    dd 003000h, 003040h ; channels 0-7
    dd 009400h, 009404h ; PTIMER_TIME_0
    dd 009410h, 009414h ; PTIMER_TIME_1
    dd 00e104h, 00e10ch ; GPIO lines (subdev/gpio/g94.c)
    dd 00e280h, 00e288h
    dd 00e800h, 00e808h ; reference PLLs (subdev/clk/gf100.c)
    dd 00e820h, 00e828h
    dd 020400h, 020404h ; temperature (subdev/therm/g84.c)
    dd 022438h, 022440h ; memory partitions (subdev/fb/ramgf108.c)
    dd 022554h, 022558h ; memory partitions fused off
    dd 100800h, 100804h ; PFB
    dd 100c80h, 100c84h ; PFB MMU control
    dd 101000h, 101004h ; straps
    dd 104040h, 104048h ; copy engine falcon mailboxes
    dd 104100h, 104110h ; its control, boot vector, sizes, DMA control
    dd 10412ch, 104130h ; its version
    dd 11020ch, 110210h ; memory per partition 0-7 (ramgf100.c)
    dd 11120ch, 111210h
    dd 11220ch, 112210h
    dd 11320ch, 113210h
    dd 11420ch, 114210h
    dd 11520ch, 115210h
    dd 11620ch, 116210h
    dd 11720ch, 117210h
    dd 121c58h, 121c60h ; register ring interrupts (subdev/privring)
    dd 121c70h, 121c7ch ; hub, ROP and GPC counts
    dd 132000h, 132008h ; memory PLLs
    dd 132020h, 132028h
    dd 137000h, 137048h ; engine PLLs
    dd 1370e0h, 1370e8h
    dd 137100h, 137104h ; PLL or divider, one bit a clock
    dd 137120h, 137180h ; dividers and their sources
    dd 137180h, 137198h ; hub, copy, PMU and video clock sources
    dd 1371d0h, 137210h
    dd 137250h, 137290h
    dd 137300h, 137340h ; memory clock dividers
    dd 1373f0h, 1373f4h
    dd 17e8dch, 17e8e0h ; L2 slices (subdev/ltc/gf100.c)
    dd 400100h, 400104h ; PGRAPH_INTR (engine/gr/gf100.c)
    dd 400108h, 40010ch ; PGRAPH_TRAP
    dd 400110h, 400114h
    dd 400118h, 40011ch
    dd 40060ch, 400610h ; PGRAPH busy
    dd 400700h, 40070ch ; PGRAPH status, trapped address and data
    dd 409100h, 409110h ; FECS control, boot vector, sizes, DMA control
    dd 40912ch, 409130h
    dd 409604h, 409608h ; GPC and ROP counts
    dd 409614h, 409618h ; FECS and GPCCS resets
    dd 409800h, 409820h ; FECS scratch, where it reports
    dd 409b00h, 409b04h ; current channel
    dd 409c18h, 409c1ch ; FECS error state
    dd 41a100h, 41a110h ; GPCCS, as FECS
    dd 41a12ch, 41a130h
    dd 502608h, 50260ch ; TPC count, GPC 0-3
    dd 50a608h, 50a60ch
    dd 512608h, 51260ch
    dd 51a608h, 51a60ch
    dd 610010h, 610014h ; display instance memory (engine/disp/nv50.c)
    dd 610020h, 610034h ; display interrupts, ownership, supervisor
    dd 610184h, 610188h ; head, DAC and SOR counts
    dd 610200h, 610204h ; core channel
    dd 610a18h, 610bc0h ; the core channel's state, two copies
    dd 610f58h, 611098h ; the same for head 1
    dd 614004h, 614008h ; display capabilities
    dd 6194e8h, 6194ech ; VGA ownership
    dd 619f04h, 619f08h ; the BIOS image's place (subdev/bios/shadowramin.c)
    dd 700000h, 800000h ; PRAMIN, 1 MiB of video memory
NVG_WINDOWS_GF108       equ ($ - NvgWindowsGf108) / 8

NvgWindowsGa102 label dword
    dd 000000h, 000008h ; PMC_BOOT_0, PMC_BOOT_1
    dd 000200h, 000204h ; PMC_ENABLE
    dd 000600h, 000604h ; per-engine enables (subdev/mc/ga100.c)
    dd 001700h, 001704h ; PRAMIN window (subdev/instmem/nv50.c)
    dd 009400h, 009404h ; PTIMER_TIME_0
    dd 009410h, 009414h ; PTIMER_TIME_1
    dd 020460h, 020464h ; temperature (subdev/therm/gp100.c)
    dd 0224fch, 022500h ; device table size (subdev/top/ga100.c)
    dd 022800h, 022900h ; device table
    dd 100c80h, 100c84h ; PFB MMU control
    dd 100cc4h, 100cd0h ; PFB, copied to PGRAPH (engine/gr/ga102.c)
    dd 104028h, 10402ch ; copy engine map (engine/ce/gv100.c)
    dd 104424h, 104428h ; copy engine 0-4 interrupt vectors
    dd 10442ch, 104430h ; (engine/ce/ga100.c)
    dd 1044a4h, 1044a8h
    dd 1044ach, 1044b0h
    dd 104524h, 104528h
    dd 10452ch, 104530h
    dd 1045a4h, 1045a8h
    dd 1045ach, 1045b0h
    dd 104624h, 104628h
    dd 10462ch, 104630h
    dd 118128h, 11812ch ; boot firmware progress (devinit/tu102.c)
    dd 118234h, 118238h
    dd 1183a4h, 1183a8h ; memory size, MiB (subdev/fb/ga102.c)
    dd 1fa80ch, 1fa810h ; protected memory locked (subdev/fb/tu102.c)
    dd 1fa828h, 1fa834h ; protected ranges (subdev/gsp/tu102.c)
    dd 610010h, 610018h ; display instance memory (disp/tu102.c)
    dd 610060h, 610064h ; heads and outputs present (disp/gv100.c)
    dd 610074h, 61007ch ; how many
    dd 6254e8h, 6254ech ; display ownership
    dd 680200h, 680220h ; core channel state (disp/gv100.c)
    dd 680300h, 680380h ; outputs 0-3
    dd 681000h, 681100h ; windows 0-1
    dd 682000h, 6820b0h ; head 0
    dd 682400h, 6824b0h ; head 1
    dd 682800h, 6828b0h ; head 2
    dd 682c00h, 682cb0h ; head 3
    dd 688200h, 688220h ; the same, armed copy
    dd 688300h, 688380h
    dd 689000h, 689100h
    dd 68a000h, 68a0b0h
    dd 68a400h, 68a4b0h
    dd 68a800h, 68a8b0h
    dd 68ac00h, 68acb0h
    dd 690200h, 6902e0h ; window 0 state, then its armed copy
    dd 690a00h, 690ae0h
    dd 700000h, 800000h ; PRAMIN, 1 MiB of video memory
    dd 820c04h, 820c08h ; display fused off (devinit/ga100.c)
    dd 0b80f40h, 0b80f44h ; BAR1 table (subdev/bar/tu102.c)
    dd 0b80f48h, 0b80f4ch ; BAR3's table
    dd 0b80f50h, 0b80f54h ; both, pending
    dd 0b830b0h, 0b830b4h ; TLB flush pending (mmu/vmmtu102.c)
NVG_WINDOWS_GA102       equ ($ - NvgWindowsGa102) / 8

; Accepted offsets under a GA102 runlist base (engine/fifo/ga100.c).
NvgRunlistWindows label dword
    dd 004h, 00ch ; channel table, doorbell id
    dd 010h, 018h ; PBDMAs
    dd 080h, 090h ; runlist base, submit, pending
    dd 094h, 09ch ; blocked, preempt
    dd 100h, 104h ; interrupt state and enable
    dd 120h, 124h
    dd 160h, 164h ; interrupt vector
    dd 200h, 204h ; engine 0 and 1 status
    dd 240h, 244h
    dd 300h, 304h ; doorbell enable
NVG_RUNLIST_WINDOWS     equ ($ - NvgRunlistWindows) / 8

NvgResult label dword
    dd NVG_MAGIC                ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR0 as read
    dd 0                        ; 04 offsets accepted
    dd 0                        ; 05 PMC_BOOT_0 through the BAR
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first offset refused, if any
    dd 0                        ; 08 configuration address used
    dd 0                        ; 09 BAR1 as read, low dword
    dd 0                        ; 10 class and revision at 08h
    dd 0                        ; 11 BAR3 as read, low dword
    dd 0                        ; 12 runlist bases found
    dd 0                        ; 13 reserved
    dd 0                        ; 14 reserved
    dd 0                        ; 15 reserved
NvgOffsets   dd NVG_OFFSET_MAX dup (0)
NvgFirst     dd NVG_OFFSET_MAX dup (0)
NvgSecond    dd NVG_OFFSET_MAX dup (0)
; Where each accepted offset is mapped.
NvgLinear    dd NVG_OFFSET_MAX dup (0)
NvgRunlists  dd NVG_RUNLIST_MAX dup (0)
NvgConfig    dd 0
; BAR0's mapping, kept while the VxD is loaded, with the base it is for.
NvgMmio      dd 0
NvgMmioBase  dd 0
NvgBar1Base  dd 0                ; 0 = not usable
NvgLfbBase   dd 0                ; 0 = not usable
NvgWindows   dd 0                ; this chipset's list
NvgWindowCount dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc NVG_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     NvgResult[NVG_R_CF8], eax
    xchg    eax, ebx
    out     dx, eax
    mov     dx, 0cfch
    in      eax, dx
    xchg    eax, ebx
    mov     dx, 0cf8h
    out     dx, eax
    mov     eax, ebx
    popfd
    pop     edx
    pop     ebx
    ret
EndProc NVG_Pci_Read

; EDX = value, ESI = start/limit pairs, ECX = how many. Returns CF clear if
; it lies in one.
BeginProc NVG_In_Windows
    push    ecx
    push    esi
    jecxz   short NVG_In_Windows_No
NVG_In_Windows_Next:
    cmp     edx, [esi]
    jb      short NVG_In_Windows_Skip
    cmp     edx, [esi+4]
    jb      short NVG_In_Windows_Yes
NVG_In_Windows_Skip:
    add     esi, 8
    dec     ecx
    jnz     short NVG_In_Windows_Next
NVG_In_Windows_No:
    pop     esi
    pop     ecx
    stc
    ret
NVG_In_Windows_Yes:
    pop     esi
    pop     ecx
    clc
    ret
EndProc NVG_In_Windows

; EDX = offset. Returns CF clear if it may be read on this chipset.
BeginProc NVG_Offset_Allowed
    push    eax
    push    ecx
    push    edx
    push    esi
    test    edx, 3
    jnz     short NVG_Offset_Refused
    test    edx, NVG_VRAM_FLAG
    jnz     short NVG_Offset_Vram

    mov     esi, NvgWindows
    mov     ecx, NvgWindowCount
    call    NVG_In_Windows
    jnc     short NVG_Offset_Accepted

    ; A runlist register: its base must be one the device table names.
    mov     eax, edx
    and     eax, NOT NVG_RUNLIST_LOW_MASK
    mov     ecx, NvgResult[NVG_R_RUNLISTS]
    mov     esi, OFFSET32 NvgRunlists
    jecxz   short NVG_Offset_Refused
NVG_Offset_Runlist_Next:
    cmp     eax, [esi]
    je      short NVG_Offset_Runlist_Found
    add     esi, 4
    dec     ecx
    jnz     short NVG_Offset_Runlist_Next
    jmp     short NVG_Offset_Refused
NVG_Offset_Runlist_Found:
    and     edx, NVG_RUNLIST_LOW_MASK
    mov     esi, OFFSET32 NvgRunlistWindows
    mov     ecx, NVG_RUNLIST_WINDOWS
    call    NVG_In_Windows
    jnc     short NVG_Offset_Accepted

NVG_Offset_Refused:
    pop     esi
    pop     edx
    pop     ecx
    pop     eax
    stc
    ret

NVG_Offset_Vram:
    mov     eax, edx
    and     eax, NVG_VRAM_OFFSET_MASK
    test    edx, NVG_VRAM_BAR1
    jz      short NVG_Offset_Lfb
    cmp     NvgBar1Base, 0
    je      short NVG_Offset_Refused
    cmp     eax, NVG_VRAM_BAR1_LIMIT
    jae     short NVG_Offset_Refused
    jmp     short NVG_Offset_Accepted
NVG_Offset_Lfb:
    cmp     NvgLfbBase, 0
    je      short NVG_Offset_Refused
    cmp     eax, NVG_VRAM_LFB_LIMIT
    jae     short NVG_Offset_Refused
NVG_Offset_Accepted:
    pop     esi
    pop     edx
    pop     ecx
    pop     eax
    clc
    ret
EndProc NVG_Offset_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the offset list,
; refusing the whole list if any entry may not be read.
BeginProc NVG_Accept_Offsets
    pushad
    mov     NvgResult[NVG_R_ACCEPTED], 0
    sub     ecx, NVG_IN_OFFSETS
    shr     ecx, 2
    mov     eax, [ebp+NVG_IN_COUNT]
    cmp     eax, NVG_OFFSET_MAX
    ja      short NVG_Accept_Refused
    cmp     eax, ecx
    ja      short NVG_Accept_Refused
    mov     ecx, eax
    lea     esi, [ebp+NVG_IN_OFFSETS]
    mov     edi, OFFSET32 NvgOffsets
    jecxz   short NVG_Accept_Done
NVG_Accept_Next:
    mov     edx, [esi]
    call    NVG_Offset_Allowed
    jc      short NVG_Accept_Refused_At
    mov     [edi], edx
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short NVG_Accept_Next
NVG_Accept_Done:
    mov     eax, [ebp+NVG_IN_COUNT]
    mov     NvgResult[NVG_R_ACCEPTED], eax
    popad
    ret
NVG_Accept_Refused_At:
    mov     NvgResult[NVG_R_REFUSED], edx
NVG_Accept_Refused:
    or      NvgResult[NVG_R_STATUS], NVG_ST_OFFSETS_REFUSED
    popad
    ret
EndProc NVG_Accept_Offsets

; Fills NvgLinear for every accepted offset: a register is BAR0's mapping
; plus the offset, a video memory dword its own mapped page. Returns CF set
; if a page could not be mapped.
BeginProc NVG_Map_Offsets
    pushad
    xor     ebx, ebx
NVG_Map_Next:
    cmp     ebx, NvgResult[NVG_R_ACCEPTED]
    jae     short NVG_Map_Done
    mov     eax, NvgOffsets[ebx*4]
    test    eax, NVG_VRAM_FLAG
    jnz     short NVG_Map_Vram
    add     eax, NvgMmio
    jmp     short NVG_Map_Store
NVG_Map_Vram:
    mov     esi, NvgLfbBase
    test    eax, NVG_VRAM_BAR1
    jz      short NVG_Map_Vram_Base
    mov     esi, NvgBar1Base
NVG_Map_Vram_Base:
    and     eax, NVG_VRAM_OFFSET_MASK
    add     esi, eax
    mov     edi, esi
    and     edi, NVG_PAGE_MASK
    and     esi, NOT NVG_PAGE_MASK
    VMMcall _MapPhysToLinear,<esi,NVG_PAGE_BYTES,0>
    cmp     eax, 0ffffffffh
    je      short NVG_Map_Failed
    add     eax, edi
NVG_Map_Store:
    mov     NvgLinear[ebx*4], eax
    inc     ebx
    jmp     short NVG_Map_Next
NVG_Map_Done:
    popad
    clc
    ret
NVG_Map_Failed:
    popad
    stc
    ret
EndProc NVG_Map_Offsets

; EDI = destination. Reads every accepted offset once.
BeginProc NVG_Read_Snapshot
    pushad
    mov     ecx, NvgResult[NVG_R_ACCEPTED]
    mov     ebx, OFFSET32 NvgLinear
    jecxz   short NVG_Read_Snapshot_Done
NVG_Read_Snapshot_Next:
    mov     esi, [ebx]
    mov     eax, [esi]
    mov     [edi], eax
    add     ebx, 4
    add     edi, 4
    dec     ecx
    jnz     short NVG_Read_Snapshot_Next
NVG_Read_Snapshot_Done:
    popad
    ret
EndProc NVG_Read_Snapshot

; EAX = BAR as read. Returns CF clear and EAX = base if it is a 16 MiB-
; aligned, non-zero memory BAR.
BeginProc NVG_Memory_Base
    test    eax, NVG_BAR_IO
    jnz     short NVG_Memory_Base_Bad
    and     eax, NOT 0fh
    jz      short NVG_Memory_Base_Bad
    test    eax, NVG_BASE_ALIGN
    jnz     short NVG_Memory_Base_Bad
    clc
    ret
NVG_Memory_Base_Bad:
    stc
    ret
EndProc NVG_Memory_Base

; EAX = configuration offset of a 64-bit BAR's low dword; the high one
; follows it. Returns EDX = the low dword as read, EAX = base, or EAX = 0
; if it is not a 64-bit memory BAR below 4 GiB.
BeginProc NVG_Bar64_Base
    push    ebx
    mov     ebx, eax
    or      eax, NvgConfig
    call    NVG_Pci_Read
    mov     edx, eax
    lea     eax, [ebx+4]
    or      eax, NvgConfig
    call    NVG_Pci_Read
    test    eax, eax
    jnz     short NVG_Bar64_Bad
    mov     eax, edx
    and     eax, NVG_BAR_TYPE_MASK
    cmp     eax, NVG_BAR_TYPE_64
    jne     short NVG_Bar64_Bad
    mov     eax, edx
    call    NVG_Memory_Base
    jc      short NVG_Bar64_Bad
    pop     ebx
    ret
NVG_Bar64_Bad:
    xor     eax, eax
    pop     ebx
    ret
EndProc NVG_Bar64_Base

; Collects the runlist bases the GA102's device table names. A device is a
; run of dwords ended by one with bit 31 clear, the third naming its
; runlist; zero dwords between devices are skipped (ga100_top_parse).
BeginProc NVG_Find_Runlists
    pushad
    mov     NvgResult[NVG_R_RUNLISTS], 0
    mov     esi, NvgMmio
    mov     ecx, [esi+NVG_TOP_SIZE]
    mov     eax, ecx
    and     eax, NVG_PRI_ERROR_MASK
    cmp     eax, NVG_PRI_ERROR
    je      NVG_Find_Done
    shr     ecx, NVG_TOP_SIZE_SHIFT
    cmp     ecx, NVG_TOP_ENTRY_MAX
    jbe     short NVG_Find_Sized
    mov     ecx, NVG_TOP_ENTRY_MAX
NVG_Find_Sized:
    jecxz   short NVG_Find_Done
    add     esi, NVG_TOP_TABLE
    xor     ebx, ebx            ; dword within the device
NVG_Find_Next:
    mov     eax, [esi]
    mov     edx, eax
    and     edx, NVG_PRI_ERROR_MASK
    cmp     edx, NVG_PRI_ERROR
    je      short NVG_Find_Done
    test    eax, eax
    jnz     short NVG_Find_Entry
    test    ebx, ebx
    jz      short NVG_Find_Skip
NVG_Find_Entry:
    cmp     ebx, 2
    jne     short NVG_Find_Advance
    mov     edx, eax
    and     edx, NVG_TOP_RUNLIST_MASK
    jz      short NVG_Find_Advance
    mov     edi, NvgResult[NVG_R_RUNLISTS]
    cmp     edi, NVG_RUNLIST_MAX
    jae     short NVG_Find_Advance
    mov     NvgRunlists[edi*4], edx
    inc     NvgResult[NVG_R_RUNLISTS]
NVG_Find_Advance:
    inc     ebx
    test    eax, NVG_TOP_MORE
    jnz     short NVG_Find_Skip
    xor     ebx, ebx
NVG_Find_Skip:
    add     esi, 4
    dec     ecx
    jnz     short NVG_Find_Next
NVG_Find_Done:
    popad
    ret
EndProc NVG_Find_Runlists

; Identifies the device and maps BAR0. Returns CF clear with the chipset's
; windows selected if everything matches.
BeginProc NVG_Identify
    pushad
    mov     NvgWindowCount, 0
    mov     NvgBar1Base, 0
    mov     NvgLfbBase, 0

    ; A configuration address: enable bit set, register field zero, and
    ; nothing in the reserved bits 30:24.
    mov     eax, NvgConfig
    mov     NvgResult[NVG_R_CONFIG], eax
    test    eax, 80000000h
    jz      NVG_Identify_Bad_Address
    test    eax, 7f0000ffh
    jnz     NVG_Identify_Bad_Address

    call    NVG_Pci_Read
    mov     NvgResult[NVG_R_ID], eax
    mov     ebp, NVG_BOOT_GF108
    cmp     eax, NVG_ID_GF108
    je      short NVG_Identify_Check_Base
    mov     ebp, NVG_BOOT_GA102
    cmp     eax, NVG_ID_GA102
    je      short NVG_Identify_Check_Base
    or      NvgResult[NVG_R_STATUS], NVG_ST_NOT_OURS
    jmp     NVG_Identify_Fail

NVG_Identify_Check_Base:
    or      NvgResult[NVG_R_STATUS], NVG_ST_ID_MATCH
    mov     eax, NvgConfig
    or      eax, NVG_CFG_REVISION
    call    NVG_Pci_Read
    mov     NvgResult[NVG_R_CLASS], eax

    mov     eax, NvgConfig
    or      eax, NVG_CFG_BAR0
    call    NVG_Pci_Read
    mov     NvgResult[NVG_R_BAR0], eax
    call    NVG_Memory_Base
    jc      NVG_Identify_Bad_Base

    ; One mapping for the VxD's lifetime; made again only if BAR0 moved.
    mov     edi, eax
    cmp     eax, NvgMmioBase
    je      short NVG_Identify_Mapped
    VMMcall _MapPhysToLinear,<edi,NVG_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      NVG_Identify_Map_Failed
    mov     NvgMmio, eax
    mov     NvgMmioBase, edi
NVG_Identify_Mapped:
    or      NvgResult[NVG_R_STATUS], NVG_ST_MMIO_MAPPED

    ; PMC_BOOT_0 must name the chipset this id carries.
    mov     eax, NvgMmio
    mov     edx, [eax]
    mov     NvgResult[NVG_R_BOOT0], edx
    and     edx, NVG_BOOT_CHIPSET_MASK
    cmp     edx, ebp
    jne     NVG_Identify_Fail
    or      NvgResult[NVG_R_STATUS], NVG_ST_IDENTITY_MATCH

    mov     eax, NVG_CFG_BAR1_LOW
    call    NVG_Bar64_Base
    mov     NvgResult[NVG_R_BAR1], edx
    mov     NvgBar1Base, eax
    mov     eax, NVG_CFG_BAR3_LOW
    call    NVG_Bar64_Base
    mov     NvgResult[NVG_R_BAR3], edx

    cmp     ebp, NVG_BOOT_GA102
    je      short NVG_Identify_Ga102
    test    eax, eax
    jz      short NVG_Identify_No_Lfb
    add     eax, NVG_LFB_IN_BAR3
    mov     NvgLfbBase, eax
NVG_Identify_No_Lfb:
    mov     NvgWindows, OFFSET32 NvgWindowsGf108
    mov     NvgWindowCount, NVG_WINDOWS_GF108
    popad
    clc
    ret
NVG_Identify_Ga102:
    mov     NvgWindows, OFFSET32 NvgWindowsGa102
    mov     NvgWindowCount, NVG_WINDOWS_GA102
    call    NVG_Find_Runlists
    popad
    clc
    ret

NVG_Identify_Bad_Address:
    or      NvgResult[NVG_R_STATUS], NVG_ST_ADDRESS_INVALID
    jmp     short NVG_Identify_Fail
NVG_Identify_Bad_Base:
    or      NvgResult[NVG_R_STATUS], NVG_ST_BASE_INVALID
    jmp     short NVG_Identify_Fail
NVG_Identify_Map_Failed:
    or      NvgResult[NVG_R_STATUS], NVG_ST_MAP_FAILED
NVG_Identify_Fail:
    popad
    stc
    ret
EndProc NVG_Identify

BeginProc NVG_Capture
    pushad
    call    NVG_Map_Offsets
    jnc     short NVG_Capture_Read
    or      NvgResult[NVG_R_STATUS], NVG_ST_MAP_FAILED
    jmp     short NVG_Capture_Done
NVG_Capture_Read:
    mov     edi, OFFSET32 NvgFirst
    call    NVG_Read_Snapshot
    mov     edi, OFFSET32 NvgSecond
    call    NVG_Read_Snapshot
    or      NvgResult[NVG_R_STATUS], NVG_ST_SNAPSHOT_TAKEN
NVG_Capture_Done:
    popad
    ret
EndProc NVG_Capture

BeginProc NVG_Reset_Result
    pushad
    mov     edi, OFFSET32 NvgResult + 4
    mov     ecx, NVG_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    popad
    ret
EndProc NVG_Reset_Result

BeginProc NVG_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      NVG_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      NVG_Dioc_Ok
    cmp     ecx, NVG_DIOC_CAPTURE
    jne     NVG_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      NVG_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, NVG_IN_MIN_BYTES
    jb      NVG_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      NVG_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], NVG_RESULT_DWORDS * 4
    jb      NVG_Dioc_Copy_Fail

    ; Identify first: what may be read depends on the chip.
    call    NVG_Reset_Result
    mov     eax, [ebp+NVG_IN_CONFIG]
    mov     NvgConfig, eax
    call    NVG_Identify
    jc      short NVG_Dioc_Copy_Out
    mov     ecx, [ebx.cbInBuffer]
    call    NVG_Accept_Offsets
    test    NvgResult[NVG_R_STATUS], NVG_ST_OFFSETS_REFUSED
    jnz     short NVG_Dioc_Copy_Out
    call    NVG_Capture

NVG_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 NvgResult
    mov     ecx, NVG_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short NVG_Dioc_Copy_Done
    mov     dword ptr [eax], NVG_RESULT_DWORDS * 4
NVG_Dioc_Copy_Done:
    popad
NVG_Dioc_Ok:
    xor     eax, eax
    ret

NVG_Dioc_Copy_Fail:
    popad
NVG_Dioc_Fail:
    mov     eax, 1
    ret
EndProc NVG_W32_DeviceIoControl

BeginProc NVG_Dynamic_Init
    clc
    ret
EndProc NVG_Dynamic_Init

BeginProc NVG_Dynamic_Exit
    clc
    ret
EndProc NVG_Dynamic_Exit

Begin_Control_Dispatch NVG
    Control_Dispatch Sys_Dynamic_Device_Init, NVG_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, NVG_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, NVG_W32_DeviceIoControl
End_Control_Dispatch NVG

VxD_LOCKED_CODE_ENDS

end
