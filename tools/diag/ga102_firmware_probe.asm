; NVIDIA GA102 (GeForce RTX 3080) signed firmware probe VxD.
;
; "What 3D would need" in docs\plans\nvidia-ga102-rtx3080.md. Loaded
; dynamically by V9XGAFW.EXE, which decides every access; this VxD only
; executes an op list against the card and refuses anything outside it. Made
; from GACH.VXD (ga102_channel_probe.asm).
;
; It finds PCI 10DE:2216 with configuration mechanism 1, requires BAR0 a
; 32-bit memory BAR aligned to 16 MiB, and refuses to run unless PMC_BOOT_0
; names chipset 172h and BAR1 has no page table, so that it shows video
; memory as it is. It maps BAR0 and 16 MiB of BAR1 at + 128 MiB, which
; docs\decisions\2026-12-27-ga102-copy-engine.md found unused. A BAR's size
; is a power of two and memory at + 128 MiB answered through this one, so it
; holds at least 256 MiB. It allocates one contiguous 64 KiB buffer of
; system memory that the card's processors read files from. The buffer is
; never freed: a processor that did not stop may still read it.
;
;   MMIO read32    - the status registers in GFReadWindows.
;   MMIO write32   - the video decoder's processor (NVDEC0, 848000h), SEC2
;                    (840000h) and the GSP (110000h), the registers
;                    nouveau's reset, load and start write
;                    (falcon\gm200.c, gp102.c, ga102.c); SEC2's message
;                    queues; the graphics engine's registers in the lists
;                    48 to 51 of gr/NET_img, and the start and command
;                    registers of its two processors (engine\gr\gf100.c);
;                    what include\velocity9x\ga102_gr.h writes to set the
;                    engine up; the page table flush; and for a channel on
;                    the graphics runlist (C00000h) what GACH.VXD writes
;                    on the copy engine's: the runlist, channel 1's table
;                    entry and the two host units' interrupt status. No
;                    interrupt enable of theirs; nothing else.
;   MMIO mask      - a register's bits under a mask, by the same rule.
;   MMIO copy      - one register, by the read rule, or a value, into
;                    another, by the write rule.
;   buffer data    - a run of the request's data area into the buffer.
;   buffer ops     - read, fill, read block, inside the buffer.
;   video data     - a run of the data area into the BAR1 window.
;   video block    - read a run of the BAR1 window.
;   video fill     - a run of the BAR1 window set to one value.
;   look           - how many of a MiB's dwords, every fourth one, are not
;                    zero, from 16 to 144 MiB. The part below the window is
;                    mapped by the first of these.
;   source         - the buffer's physical address + b, >> 8, into the
;                    source register of NVDEC0 (a = 0), SEC2 (1) or the
;                    GSP (2), and nowhere else.
;   reset          - one bit of PMC 600h, from this card's device table:
;                    NVDEC0's off (a = 0) or on (1), SEC2's (2, 3), the
;                    graphics engine's (4, 5).
;   wait           - an MMIO dword under a mask equal to a value, bounded.
;   wait or stuck  - the same, but once one has run out, the list's later
;                    ones do not wait at all.
;   video wait     - a dword of the BAR1 window equal to a value, bounded,
;                    and stuck by the same rule.
;   delay          - a count of PTIMER reads.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device GAFW, 1, 0, GF_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

GF_MAGIC                equ 57464147h ; "GAFW"
GF_DIOC_RUN             equ 1
GF_ID                   equ 221610deh ; device 2216h, vendor 10DEh
GF_OP_MAX               equ 512
GF_BLOCK_DWORDS         equ 4000h     ; one 64 KiB test surface
GF_DATA_DWORDS          equ 8000h
GF_TIMEOUT              equ 0ffffffffh

GF_CFG_BAR0             equ 10h
GF_CFG_BAR1             equ 14h
GF_CFG_BAR1_HIGH        equ 18h
GF_BAR_IO               equ 00000001h
GF_BAR_TYPE_MASK        equ 00000006h
GF_BAR_TYPE_32          equ 00000000h
GF_BAR_TYPE_64          equ 00000004h
GF_BAR1_ALIGN           equ 0fffffffh
GF_BAR1_TABLE           equ 0b80f40h
GF_BAR1_TABLE_ON        equ 80000000h
GF_VIDEO_OFFSET         equ 08000000h
GF_VIDEO_BYTES          equ 01000000h
GF_LOOK_FIRST           equ 16        ; MiB
GF_LOOK_LIMIT           equ 144
GF_LOOK_OFFSET          equ 01000000h
GF_LOOK_BYTES           equ (GF_VIDEO_OFFSET - GF_LOOK_OFFSET)
GF_LOOK_COUNT           equ 10000h    ; reads in a MiB, 16 bytes apart
GF_MMIO_BYTES           equ 01000000h
GF_MMIO_ALIGN           equ 00ffffffh
GF_WINDOW_BYTES         equ 00010000h
GF_WINDOW_PAGES         equ 16
GF_PAGE_MAX_PHYS        equ 0fffffh     ; page numbers below 4 GiB
GF_BOOT_CHIPSET_MASK    equ 1ff00000h
GF_BOOT_CHIPSET_GA102   equ 17200000h
; NVDEC0's bit in PMC 600h: the card's device table, 022828h =
; C083000Fh (docs\probe\m-y594fb-ga102-2026-12-27\V9XNVG.INI).
GF_PMC_ENGINES          equ 000600h
GF_NVDEC_BIT            equ 00008000h
; SEC2's: 022810h = C0087001 in the same table, bit 1.
GF_SEC2_BIT             equ 00000002h
; The graphics engine's: 022804h = C040000C, bit 12.
GF_GRAPHICS_BIT         equ 00001000h
GF_RESET_OP_MAX         equ 5
GF_PTIMER_TIME          equ 9400h

; Ops.
GF_OP_MMIO_READ         equ 1   ; a offset
GF_OP_MMIO_WRITE        equ 2   ; a offset, b value
GF_OP_VRAM_DATA         equ 3   ; a window offset, b first data dword, c dwords
GF_OP_VRAM_READ         equ 4   ; a window offset
GF_OP_VRAM_FILL         equ 5   ; a window offset, b dwords, c value
GF_OP_VRAM_BLOCK        equ 6   ; a window offset, b dwords -> block area
GF_OP_WAIT_MMIO         equ 7   ; a offset, b mask, c value; limit fixed
GF_OP_WAIT_VRAM         equ 8   ; a window offset, b value, c limit
GF_OP_DELAY             equ 9   ; a PTIMER reads
GF_OP_SOURCE            equ 10  ; a processor, b buffer offset
GF_OP_RESET             equ 11  ; a NVDEC 0 off, 1 on; SEC2 2, 3; GR 4, 5
GF_OP_VIDEO_DATA        equ 12  ; a window offset, b first dword, c dwords
GF_OP_VIDEO_BLOCK       equ 13  ; a window offset, b dwords -> block area
GF_OP_MASK              equ 14  ; a offset, b mask, c value; gives the old
GF_OP_COPY              equ 15  ; a offset, b source offset, c bits to add
GF_OP_VIDEO_FILL        equ 16  ; a window offset, b dwords, c value
GF_OP_LOOK              equ 17  ; a MiB
GF_OP_WAIT_STUCK        equ 18  ; a offset, b mask, c value
GF_OP_VIDEO_WAIT        equ 19  ; a window offset, b value, c limit
GF_DELAY_MAX            equ 2000000
GF_WAIT_MMIO_LIMIT      equ 1000000
GF_OP_BYTES             equ 16

; Status bits.
GF_ST_FOUND             equ 00000001h
GF_ST_MAPPED            equ 00000002h
GF_ST_IDENTITY          equ 00000004h
GF_ST_REFUSED           equ 00000008h
GF_ST_COMPLETE          equ 00000010h
GF_ST_BAD_BAR           equ 00000020h
GF_ST_TIMEOUT           equ 00000040h
GF_ST_NO_MEMORY         equ 00000080h
GF_ST_BAR1_PAGED        equ 00000100h

; Input: count, then GF_OP_MAX ops, then a data count and the data area.
GF_IN_COUNT             equ 0
GF_IN_OPS               equ 4
GF_IN_DATA_COUNT        equ (GF_IN_OPS + GF_OP_MAX * GF_OP_BYTES)
GF_IN_DATA              equ (GF_IN_DATA_COUNT + 4)
GF_IN_BYTES             equ (GF_IN_DATA + GF_DATA_DWORDS * 4)

; Output layout, in dwords. Must match struct v9x_gafw_result in
; ga102_firmware_probe_win32.c.
GF_HEADER_DWORDS        equ 16
GF_RESULT_DWORDS        equ (GF_HEADER_DWORDS + GF_OP_MAX + GF_BLOCK_DWORDS)

VxD_LOCKED_DATA_SEG

; Reads accepted: start, limit (exclusive).
GFReadWindows label dword
    dd 000000h, 000008h ; PMC_BOOT_0, PMC_BOOT_1
    dd 000200h, 000204h ; PMC_ENABLE
    dd 000600h, 000604h ; PMC engines
    dd 009400h, 009404h ; PTIMER time
    dd 110000h, 110700h ; GSP processor
    dd 111000h, 111700h
    dd 118128h, 11812ch ; BIOS start-up state
    dd 118234h, 118238h
    dd 1183a4h, 1183a8h ; memory size
    dd 1fa80ch, 1fa838h ; memory protection and its ranges
    dd 409000h, 409c28h ; graphics processors
    dd 41a000h, 41ac00h
    dd 824100h, 824200h ; fuse versions
    dd 840000h, 840700h ; SEC2 processor
    dd 841000h, 841700h
    dd 848000h, 848700h ; NVDEC0 processor
    dd 849c00h, 849f00h
    dd 0b80f40h, 0b80f44h ; BAR1 page table
    dd 100c80h, 100c84h ; memory translation, copied to the GPCs
    dd 100cc4h, 100cd0h
    dd 400080h, 40014ch ; graphics engine: its register lists
    dd 400500h, 400504h
    dd 404000h, 404758h
    dd 405800h, 405be0h
    dd 406018h, 406518h
    dd 407010h, 4078c0h
    dd 408000h, 408088h
    dd 40a0c8h, 40a7f8h
    dd 418000h, 418f0ch
    dd 419000h, 419fc4h
    dd 41bc00h, 41bfe4h
    dd 481b00h, 481bc8h
    dd 40060ch, 400610h ; graphics engine: busy
    dd 400700h, 40070ch
    dd 840ac0h, 840ac8h ; SEC2: its message memory and queues
    dd 840c00h, 840c40h
    dd 840c80h, 840cc0h
    dd 400110h, 400168h ; its interrupt numbers
    dd 500000h, 538000h ; each GPC's registers
    dd 100800h, 100804h ; memory caches in use
    dd 020460h, 020464h ; temperature
    dd 088000h, 089000h ; the card's own PCI configuration
    dd 070000h, 070004h ; writes through BAR1 done
    dd 0b81000h, 0b81614h ; interrupts pending and allowed
    dd 0b83080h, 0b83098h ; the last memory fault
    dd 0b830b0h, 0b830b4h ; page table flush
    dd 0c00004h, 0c00018h ; graphics runlist: channel table, host units
    dd 0c00080h, 0c000a0h ; its list, doorbell, preempt
    dd 0c00100h, 0c00104h ; its interrupts, seen and enabled
    dd 0c00120h, 0c00124h
    dd 0c00160h, 0c00164h ; its interrupt number
    dd 0c00200h, 0c00304h ; its engines, doorbell enable
    dd 0c20004h, 0c20008h ; channel 1's table entry
    dd 040100h, 0401a4h ; its two host units
    dd 040900h, 0409a4h
GF_READ_WINDOW_COUNT    equ 55

; Each processor's transfer source register, as GF_OP_SOURCE numbers them.
GFSources label dword
    dd 848110h, 840110h, 110110h
GF_SOURCE_COUNT         equ 3

; GF_OP_RESET's bits, two op numbers each.
GFResetBits label dword
    dd GF_NVDEC_BIT, GF_SEC2_BIT, GF_GRAPHICS_BIT

; Writes accepted: start, limit (exclusive).
GFWriteWindows label dword
    dd 848014h, 848018h ; interrupts off
    dd 848040h, 848044h ; mailbox 0
    dd 848048h, 84804ch ; interface enable
    dd 848084h, 848088h ; chip identity
    dd 848100h, 848108h ; start, start address
    dd 84810ch, 848110h ; memory transfer control
    dd 848114h, 848120h ; transfer: destination, command, source offset
    dd 848128h, 84812ch ; transfer source, high
    dd 848600h, 848604h ; transfer target
    dd 848624h, 848628h
    dd 849d80h, 849d84h ; signature check: algorithm
    dd 849d98h, 849da0h ; signature check: file, engine
    dd 849e10h, 849e14h ; signature check: where the signature is
    dd 840014h, 840018h ; the same registers of SEC2
    dd 840040h, 840044h
    dd 840048h, 84004ch
    dd 840084h, 840088h
    dd 840100h, 840108h
    dd 84010ch, 840110h
    dd 840114h, 840120h
    dd 840128h, 84012ch
    dd 8403c0h, 8403c4h ; its own reset
    dd 840600h, 840604h
    dd 840624h, 840628h
    dd 841180h, 841184h
    dd 841198h, 8411a0h
    dd 841210h, 841214h
    dd 841668h, 84166ch ; which of its two cores is in use
    dd 110014h, 110018h ; and of the GSP
    dd 110040h, 110044h
    dd 110048h, 11004ch
    dd 110084h, 110088h
    dd 110100h, 110108h
    dd 11010ch, 110110h
    dd 110114h, 110120h
    dd 110128h, 11012ch
    dd 1103c0h, 1103c4h
    dd 110600h, 110604h
    dd 110624h, 110628h
    dd 111180h, 111184h
    dd 111198h, 1111a0h
    dd 111210h, 111214h
    dd 111668h, 11166ch
    dd 400080h, 40014ch ; graphics engine: its register lists
    dd 400500h, 400504h
    dd 404000h, 404758h
    dd 405800h, 405be0h
    dd 406018h, 406518h
    dd 407010h, 4078c0h
    dd 408000h, 408088h
    dd 40a0c8h, 40a7f8h
    dd 418000h, 418f0ch
    dd 419000h, 419fc4h
    dd 41bc00h, 41bfe4h
    dd 481b00h, 481bc8h
    dd 409100h, 409104h ; FECS: start, transfers off, commands
    dd 40910ch, 409110h
    dd 409130h, 409134h
    dd 409500h, 409508h
    dd 409800h, 409804h
    dd 41a100h, 41a104h ; GPCCS: start, transfers off
    dd 41a10ch, 41a110h
    dd 41a130h, 41a134h
    dd 840004h, 840008h ; SEC2: interrupt seen, start, messages
    dd 840130h, 840134h
    dd 8401c0h, 8401c8h
    dd 840ac0h, 840ac8h
    dd 840c00h, 840c40h
    dd 840c80h, 840cc0h
    dd 400200h, 400210h ; graphics engine: bundles
    dd 409614h, 409618h ; FECS and GPCCS: context switching reset
    dd 41a614h, 41a618h
    dd 409b00h, 409b04h ; FECS: the current channel
    dd 409c24h, 409c28h ; FECS: which errors interrupt
    dd 41ac94h, 41ac98h
    dd 500000h, 538000h ; each GPC's registers
    dd 070000h, 070004h ; writes through BAR1 done
    dd 0b830a0h, 0b830a8h ; page table flush
    dd 0b830b0h, 0b830b4h
    dd 0c00080h, 0c0008ch ; graphics runlist: address, count
    dd 0c00090h, 0c00094h ; doorbell
    dd 0c00098h, 0c0009ch ; preempt
    dd 0c00100h, 0c00104h ; interrupts seen
    dd 0c00300h, 0c00304h ; doorbell enable
    dd 0c20004h, 0c20008h ; channel 1's table entry
    dd 040108h, 04010ch ; its two host units: interrupts seen
    dd 040148h, 04014ch
    dd 040908h, 04090ch
    dd 040948h, 04094ch
GF_WRITE_WINDOW_COUNT   equ 89

GFResult label dword
    dd GF_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id
    dd 0                        ; 03 BAR0
    dd 0                        ; 04 BAR1
    dd 0                        ; 05 BAR1 high
    dd 0                        ; 06 PMC_BOOT_0
    dd 0                        ; 07 ops done
    dd 0                        ; 08 op refused, if any
    dd 0                        ; 09 configuration address
    dd 0                        ; 10 block dwords used
    dd 0                        ; 11 the buffer, physical
    dd 0                        ; 12 reserved
    dd 0                        ; 13 reserved
    dd 0                        ; 14 reserved
    dd 0                        ; 15 reserved
GFOpResults  dd GF_OP_MAX dup (0)
GFBlock      dd GF_BLOCK_DWORDS dup (0)
GFConfig     dd 0
GFPhys       dd 0
GFMmio       dd 0
GFWindow     dd 0
GFVideo      dd 0
GFBar1       dd 0
GFLook       dd 0
GFStuck      dd 0
GFData       dd 0
GFDataCount  dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc GF_Pci_Read
    push    ebx
    push    ecx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     ecx, eax
    mov     eax, ebx
    out     dx, eax
    mov     dx, 0cfch
    in      eax, dx
    mov     ebx, eax
    mov     dx, 0cf8h
    mov     eax, ecx
    out     dx, eax
    mov     eax, ebx
    popfd
    pop     edx
    pop     ecx
    pop     ebx
    ret
EndProc GF_Pci_Read

; Scans buses 0-15, device slots 0-31, function 0, for 10DE:2216.
; Returns CF clear and EAX = configuration address, or CF set.
BeginProc GF_Find
    push    ebx
    mov     ebx, 80000000h
GF_Find_Next:
    mov     eax, ebx
    call    GF_Pci_Read
    cmp     eax, GF_ID
    je      short GF_Find_Found
    add     ebx, 800h
    cmp     ebx, 80100000h
    jb      short GF_Find_Next
    pop     ebx
    stc
    ret
GF_Find_Found:
    mov     GFResult[8], eax
    mov     eax, ebx
    pop     ebx
    clc
    ret
EndProc GF_Find

; Finds and maps the card once. Returns CF clear when both windows are
; mapped and the identity check passed.
BeginProc GF_Map
    pushad
    cmp     GFWindow, 0
    jne     GF_Map_Ok

    call    GF_Find
    jc      GF_Map_Fail
    mov     GFConfig, eax
    mov     GFResult[36], eax
    or      GFResult[4], GF_ST_FOUND

    ; BAR0: 32-bit memory, 16 MiB aligned.
    mov     eax, GFConfig
    or      eax, GF_CFG_BAR0
    call    GF_Pci_Read
    mov     GFResult[12], eax
    mov     esi, eax
    test    esi, GF_BAR_IO
    jnz     GF_Map_Bad_Bar
    mov     edx, esi
    and     edx, GF_BAR_TYPE_MASK
    cmp     edx, GF_BAR_TYPE_32
    jne     GF_Map_Bad_Bar
    and     esi, NOT 0fh
    jz      GF_Map_Bad_Bar
    test    esi, GF_MMIO_ALIGN
    jnz     GF_Map_Bad_Bar

    ; BAR1: 64-bit memory with the high half zero, 256 MiB aligned.
    mov     eax, GFConfig
    or      eax, GF_CFG_BAR1
    call    GF_Pci_Read
    mov     GFResult[16], eax
    mov     edi, eax
    mov     eax, GFConfig
    or      eax, GF_CFG_BAR1_HIGH
    call    GF_Pci_Read
    mov     GFResult[20], eax
    test    eax, eax
    jnz     GF_Map_Bad_Bar
    test    edi, GF_BAR_IO
    jnz     GF_Map_Bad_Bar
    mov     edx, edi
    and     edx, GF_BAR_TYPE_MASK
    cmp     edx, GF_BAR_TYPE_64
    jne     GF_Map_Bad_Bar
    and     edi, NOT 0fh
    jz      GF_Map_Bad_Bar
    test    edi, GF_BAR1_ALIGN
    jnz     GF_Map_Bad_Bar

    VMMcall _MapPhysToLinear,<esi,GF_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      GF_Map_Fail
    mov     GFMmio, eax

    ; The identity check before anything else.
    mov     edx, [eax]
    mov     GFResult[24], edx
    and     edx, GF_BOOT_CHIPSET_MASK
    cmp     edx, GF_BOOT_CHIPSET_GA102
    jne     GF_Map_Fail
    or      GFResult[4], GF_ST_IDENTITY

    test    dword ptr [eax+GF_BAR1_TABLE], GF_BAR1_TABLE_ON
    jnz     GF_Map_Paged
    mov     GFBar1, edi
    add     edi, GF_VIDEO_OFFSET
    VMMcall _MapPhysToLinear,<edi,GF_VIDEO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      GF_Map_Fail
    mov     GFVideo, eax

    VMMcall _PageAllocate,<GF_WINDOW_PAGES,PG_SYS,0,0,0,GF_PAGE_MAX_PHYS,<OFFSET32 GFPhys>,PAGEFIXED+PAGEUSEALIGN+PAGECONTIG+PAGEZEROINIT>
    test    eax, eax
    jz      short GF_Map_No_Memory
    mov     GFWindow, edx
    or      GFResult[4], GF_ST_MAPPED
GF_Map_Ok:
    mov     eax, GFPhys
    mov     GFResult[44], eax
    popad
    clc
    ret
GF_Map_Paged:
    or      GFResult[4], GF_ST_BAR1_PAGED
    jmp     short GF_Map_Fail
GF_Map_No_Memory:
    or      GFResult[4], GF_ST_NO_MEMORY
    jmp     short GF_Map_Fail
GF_Map_Bad_Bar:
    or      GFResult[4], GF_ST_BAD_BAR
GF_Map_Fail:
    popad
    stc
    ret
EndProc GF_Map

; EDX = offset, ESI = window table, ECX = its count. CF clear if inside.
BeginProc GF_In_Windows
    push    ecx
    push    esi
    test    edx, 3
    jnz     short GF_Windows_Refused
GF_Windows_Next:
    cmp     edx, [esi]
    jb      short GF_Windows_Skip
    cmp     edx, [esi+4]
    jb      short GF_Windows_Accepted
GF_Windows_Skip:
    add     esi, 8
    dec     ecx
    jnz     short GF_Windows_Next
GF_Windows_Refused:
    pop     esi
    pop     ecx
    stc
    ret
GF_Windows_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc GF_In_Windows

BeginProc GF_Read_Allowed
    push    ecx
    push    esi
    mov     esi, OFFSET32 GFReadWindows
    mov     ecx, GF_READ_WINDOW_COUNT
    call    GF_In_Windows
    pop     esi
    pop     ecx
    ret
EndProc GF_Read_Allowed

BeginProc GF_Write_Allowed
    push    ecx
    push    esi
    mov     esi, OFFSET32 GFWriteWindows
    mov     ecx, GF_WRITE_WINDOW_COUNT
    call    GF_In_Windows
    pop     esi
    pop     ecx
    ret
EndProc GF_Write_Allowed

; EDX = window offset, ECX = dwords (at least 1). CF clear if the run lies
; inside the window and is aligned.
BeginProc GF_Vram_Allowed
    push    eax
    test    edx, 3
    jnz     short GF_Vram_Refused
    test    ecx, ecx
    jz      short GF_Vram_Refused
    cmp     ecx, GF_WINDOW_BYTES / 4
    ja      short GF_Vram_Refused
    cmp     edx, GF_WINDOW_BYTES
    jae     short GF_Vram_Refused
    mov     eax, ecx
    shl     eax, 2
    add     eax, edx
    cmp     eax, GF_WINDOW_BYTES
    ja      short GF_Vram_Refused
    pop     eax
    clc
    ret
GF_Vram_Refused:
    pop     eax
    stc
    ret
EndProc GF_Vram_Allowed

; EDX = offset in the BAR1 window, ECX = dwords (at least 1). CF clear if
; the run lies inside it and is aligned.
BeginProc GF_Video_Allowed
    push    eax
    test    edx, 3
    jnz     short GF_Video_Refused
    test    ecx, ecx
    jz      short GF_Video_Refused
    cmp     ecx, GF_VIDEO_BYTES / 4
    ja      short GF_Video_Refused
    cmp     edx, GF_VIDEO_BYTES
    jae     short GF_Video_Refused
    mov     eax, ecx
    shl     eax, 2
    add     eax, edx
    cmp     eax, GF_VIDEO_BYTES
    ja      short GF_Video_Refused
    pop     eax
    clc
    ret
GF_Video_Refused:
    pop     eax
    stc
    ret
EndProc GF_Video_Allowed

; ESI = op (four dwords). Returns EAX = the op's result, CF set if refused.
BeginProc GF_Execute
    push    ebx
    push    ecx
    push    edx
    push    edi
    mov     eax, [esi]
    mov     edx, [esi+4]

    cmp     eax, GF_OP_MMIO_READ
    jne     short GF_Exec_Not_Read
    call    GF_Read_Allowed
    jc      GF_Exec_Refused
    mov     ebx, GFMmio
    mov     eax, [ebx+edx]
    jmp     GF_Exec_Done
GF_Exec_Not_Read:

    cmp     eax, GF_OP_MMIO_WRITE
    jne     short GF_Exec_Not_Write
    call    GF_Write_Allowed
    jc      GF_Exec_Refused
    mov     ebx, GFMmio
    mov     eax, [esi+8]
    mov     [ebx+edx], eax
    ; Post the write before the next op.
    mov     eax, [ebx]
    xor     eax, eax
    jmp     GF_Exec_Done
GF_Exec_Not_Write:

    cmp     eax, GF_OP_VRAM_DATA
    jne     short GF_Exec_Not_Data
    mov     ecx, [esi+12]
    call    GF_Vram_Allowed
    jc      GF_Exec_Refused
    mov     ebx, [esi+8]
    cmp     ebx, GFDataCount
    jae     GF_Exec_Refused
    mov     eax, GFDataCount
    sub     eax, ebx
    cmp     ecx, eax
    ja      GF_Exec_Refused
    push    esi
    mov     esi, GFData
    lea     esi, [esi+ebx*4]
    mov     edi, GFWindow
    add     edi, edx
    cld
    rep     movsd
    pop     esi
    xor     eax, eax
    jmp     GF_Exec_Done
GF_Exec_Not_Data:

    cmp     eax, GF_OP_VRAM_READ
    jne     short GF_Exec_Not_Vram_Read
    mov     ecx, 1
    call    GF_Vram_Allowed
    jc      GF_Exec_Refused
    mov     ebx, GFWindow
    mov     eax, [ebx+edx]
    jmp     GF_Exec_Done
GF_Exec_Not_Vram_Read:

    cmp     eax, GF_OP_VRAM_FILL
    jne     short GF_Exec_Not_Fill
    mov     ecx, [esi+8]
    call    GF_Vram_Allowed
    jc      GF_Exec_Refused
    mov     edi, GFWindow
    add     edi, edx
    mov     eax, [esi+12]
    cld
    rep     stosd
    xor     eax, eax
    jmp     GF_Exec_Done
GF_Exec_Not_Fill:

    cmp     eax, GF_OP_VRAM_BLOCK
    jne     short GF_Exec_Not_Block
    mov     ecx, [esi+8]
    call    GF_Vram_Allowed
    jc      GF_Exec_Refused
    mov     eax, GFResult[40]
    mov     ebx, eax
    add     ebx, ecx
    cmp     ebx, GF_BLOCK_DWORDS
    ja      GF_Exec_Refused
    mov     GFResult[40], ebx
    push    esi
    mov     esi, GFWindow
    add     esi, edx
    lea     edi, GFBlock[eax*4]
    cld
    rep     movsd
    pop     esi
    jmp     GF_Exec_Done
GF_Exec_Not_Block:

    cmp     eax, GF_OP_WAIT_MMIO
    jne     short GF_Exec_Not_Wait_Mmio
    call    GF_Read_Allowed
    jc      GF_Exec_Refused
    mov     ebx, GFMmio
    add     ebx, edx
    xor     eax, eax
GF_Exec_Wait_Mmio_Next:
    mov     ecx, [ebx]
    and     ecx, [esi+8]
    cmp     ecx, [esi+12]
    je      GF_Exec_Done
    inc     eax
    cmp     eax, GF_WAIT_MMIO_LIMIT
    jb      short GF_Exec_Wait_Mmio_Next
    or      GFResult[4], GF_ST_TIMEOUT
    mov     eax, GF_TIMEOUT
    jmp     GF_Exec_Done
GF_Exec_Not_Wait_Mmio:

    cmp     eax, GF_OP_WAIT_VRAM
    jne     short GF_Exec_Not_Wait_Vram
    mov     ecx, 1
    call    GF_Vram_Allowed
    jc      GF_Exec_Refused
    mov     ebx, GFWindow
    add     ebx, edx
    mov     edx, [esi+8]
    mov     ecx, [esi+12]
    xor     eax, eax
GF_Exec_Wait_Vram_Next:
    cmp     [ebx], edx
    je      GF_Exec_Done
    inc     eax
    cmp     eax, ecx
    jb      short GF_Exec_Wait_Vram_Next
    or      GFResult[4], GF_ST_TIMEOUT
    mov     eax, GF_TIMEOUT
    jmp     GF_Exec_Done
GF_Exec_Not_Wait_Vram:
    cmp     eax, GF_OP_SOURCE
    jne     short GF_Exec_Not_Source
    cmp     edx, GF_SOURCE_COUNT
    jae     GF_Exec_Refused
    mov     eax, [esi+8]
    cmp     eax, GF_WINDOW_BYTES
    jae     GF_Exec_Refused
    test    eax, 0ffh
    jnz     GF_Exec_Refused
    add     eax, GFPhys
    shr     eax, 8
    mov     ecx, GFSources[edx*4]
    mov     ebx, GFMmio
    mov     [ebx+ecx], eax
    mov     eax, [ebx]
    xor     eax, eax
    jmp     GF_Exec_Done

GF_Exec_Not_Source:
    cmp     eax, GF_OP_RESET
    jne     short GF_Exec_Not_Reset
    cmp     edx, GF_RESET_OP_MAX
    ja      GF_Exec_Refused
    mov     ecx, edx
    shr     ecx, 1
    mov     ecx, GFResetBits[ecx*4]
    mov     ebx, GFMmio
    mov     eax, [ebx+GF_PMC_ENGINES]
    or      eax, ecx
    test    edx, 1
    jnz     short GF_Exec_Reset_Write
    xor     eax, ecx
GF_Exec_Reset_Write:
    mov     [ebx+GF_PMC_ENGINES], eax
    ; Read twice, as nouveau's ga100_mc_device_disable does.
    mov     eax, [ebx+GF_PMC_ENGINES]
    mov     eax, [ebx+GF_PMC_ENGINES]
    jmp     GF_Exec_Done

GF_Exec_Not_Reset:

    cmp     eax, GF_OP_VIDEO_DATA
    jne     short GF_Exec_Not_Video_Data
    mov     ecx, [esi+12]
    call    GF_Video_Allowed
    jc      GF_Exec_Refused
    mov     ebx, [esi+8]
    cmp     ebx, GFDataCount
    jae     GF_Exec_Refused
    mov     eax, GFDataCount
    sub     eax, ebx
    cmp     ecx, eax
    ja      GF_Exec_Refused
    push    esi
    mov     esi, GFData
    lea     esi, [esi+ebx*4]
    mov     edi, GFVideo
    add     edi, edx
    cld
    rep     movsd
    pop     esi
    xor     eax, eax
    jmp     GF_Exec_Done
GF_Exec_Not_Video_Data:

    cmp     eax, GF_OP_VIDEO_BLOCK
    jne     short GF_Exec_Not_Video_Block
    mov     ecx, [esi+8]
    call    GF_Video_Allowed
    jc      GF_Exec_Refused
    mov     eax, GFResult[40]
    mov     ebx, eax
    add     ebx, ecx
    cmp     ebx, GF_BLOCK_DWORDS
    ja      GF_Exec_Refused
    mov     GFResult[40], ebx
    push    esi
    mov     esi, GFVideo
    add     esi, edx
    lea     edi, GFBlock[eax*4]
    cld
    rep     movsd
    pop     esi
    jmp     GF_Exec_Done
GF_Exec_Not_Video_Block:

    cmp     eax, GF_OP_MASK
    jne     short GF_Exec_Not_Mask
    call    GF_Write_Allowed
    jc      GF_Exec_Refused
    mov     ebx, GFMmio
    add     edx, ebx
    mov     eax, [edx]
    mov     ecx, [esi+8]
    not     ecx
    and     ecx, eax
    or      ecx, [esi+12]
    mov     [edx], ecx
    mov     ecx, [ebx]
    jmp     GF_Exec_Done
GF_Exec_Not_Mask:

    cmp     eax, GF_OP_COPY
    jne     short GF_Exec_Not_Copy
    call    GF_Write_Allowed
    jc      GF_Exec_Refused
    mov     edi, edx
    mov     edx, [esi+8]
    call    GF_Read_Allowed
    jc      GF_Exec_Refused
    mov     ebx, GFMmio
    mov     eax, [ebx+edx]
    or      eax, [esi+12]
    mov     [ebx+edi], eax
    mov     ecx, [ebx]
    jmp     GF_Exec_Done
GF_Exec_Not_Copy:

    cmp     eax, GF_OP_VIDEO_FILL
    jne     short GF_Exec_Not_Video_Fill
    mov     ecx, [esi+8]
    call    GF_Video_Allowed
    jc      GF_Exec_Refused
    mov     edi, GFVideo
    add     edi, edx
    mov     eax, [esi+12]
    cld
    rep     stosd
    xor     eax, eax
    jmp     GF_Exec_Done
GF_Exec_Not_Video_Fill:

    cmp     eax, GF_OP_LOOK
    jne     GF_Exec_Not_Look
    cmp     edx, GF_LOOK_FIRST
    jb      GF_Exec_Refused
    cmp     edx, GF_LOOK_LIMIT
    jae     GF_Exec_Refused
    shl     edx, 20
    mov     ebx, GFVideo
    sub     edx, GF_VIDEO_OFFSET
    jae     short GF_Exec_Look_Count
    add     edx, GF_LOOK_BYTES
    mov     ebx, GFLook
    test    ebx, ebx
    jnz     short GF_Exec_Look_Count
    mov     edi, edx
    mov     ebx, GFBar1
    add     ebx, GF_LOOK_OFFSET
    VMMcall _MapPhysToLinear,<ebx,GF_LOOK_BYTES,0>
    cmp     eax, 0ffffffffh         ; also what the caller is told
    je      GF_Exec_Done
    mov     GFLook, eax
    mov     ebx, eax
    mov     edx, edi
GF_Exec_Look_Count:
    add     ebx, edx
    mov     ecx, GF_LOOK_COUNT
    xor     eax, eax
GF_Exec_Look_Next:
    cmp     dword ptr [ebx], 0
    je      short GF_Exec_Look_Zero
    inc     eax
GF_Exec_Look_Zero:
    add     ebx, 16
    dec     ecx
    jnz     short GF_Exec_Look_Next
    jmp     GF_Exec_Done
GF_Exec_Not_Look:

    cmp     eax, GF_OP_WAIT_STUCK
    jne     short GF_Exec_Not_Wait_Stuck
    call    GF_Read_Allowed
    jc      GF_Exec_Refused
    mov     eax, GF_TIMEOUT
    cmp     GFStuck, 0
    jne     GF_Exec_Done
    mov     ebx, GFMmio
    add     ebx, edx
    xor     eax, eax
GF_Exec_Wait_Stuck_Next:
    mov     ecx, [ebx]
    and     ecx, [esi+8]
    cmp     ecx, [esi+12]
    je      GF_Exec_Done
    inc     eax
    cmp     eax, GF_WAIT_MMIO_LIMIT
    jb      short GF_Exec_Wait_Stuck_Next
    or      GFResult[4], GF_ST_TIMEOUT
    mov     GFStuck, 1
    mov     eax, GF_TIMEOUT
    jmp     GF_Exec_Done
GF_Exec_Not_Wait_Stuck:

    cmp     eax, GF_OP_VIDEO_WAIT
    jne     short GF_Exec_Not_Video_Wait
    mov     ecx, 1
    call    GF_Video_Allowed
    jc      GF_Exec_Refused
    mov     ecx, [esi+12]
    cmp     ecx, GF_WAIT_MMIO_LIMIT
    ja      GF_Exec_Refused
    mov     eax, GF_TIMEOUT
    cmp     GFStuck, 0
    jne     GF_Exec_Done
    mov     ebx, GFVideo
    add     ebx, edx
    mov     edx, [esi+8]
    xor     eax, eax
GF_Exec_Video_Wait_Next:
    cmp     [ebx], edx
    je      GF_Exec_Done
    inc     eax
    cmp     eax, ecx
    jb      short GF_Exec_Video_Wait_Next
    or      GFResult[4], GF_ST_TIMEOUT
    mov     GFStuck, 1
    mov     eax, GF_TIMEOUT
    jmp     GF_Exec_Done
GF_Exec_Not_Video_Wait:

    cmp     eax, GF_OP_DELAY
    jne     short GF_Exec_Refused
    mov     ecx, edx
    test    ecx, ecx
    jz      short GF_Exec_Refused
    cmp     ecx, GF_DELAY_MAX
    ja      short GF_Exec_Refused
    mov     ebx, GFMmio
GF_Exec_Delay_Next:
    mov     eax, [ebx+GF_PTIMER_TIME]
    dec     ecx
    jnz     short GF_Exec_Delay_Next

GF_Exec_Done:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    clc
    ret
GF_Exec_Refused:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    stc
    ret
EndProc GF_Execute

; EBP = DIOC input buffer, ECX = its byte count.
BeginProc GF_Run
    pushad
    cmp     ecx, GF_IN_BYTES
    jb      short GF_Run_Refused
    mov     eax, [ebp+GF_IN_COUNT]
    cmp     eax, GF_OP_MAX
    ja      short GF_Run_Refused
    mov     eax, [ebp+GF_IN_DATA_COUNT]
    cmp     eax, GF_DATA_DWORDS
    ja      short GF_Run_Refused
    mov     GFDataCount, eax
    mov     GFStuck, 0
    lea     eax, [ebp+GF_IN_DATA]
    mov     GFData, eax
    call    GF_Map
    jc      short GF_Run_Done

    mov     ecx, [ebp+GF_IN_COUNT]
    lea     esi, [ebp+GF_IN_OPS]
    mov     edi, OFFSET32 GFOpResults
    xor     ebx, ebx
    jecxz   short GF_Run_Complete
GF_Run_Next:
    call    GF_Execute
    jc      short GF_Run_Refused_At
    mov     [edi], eax
    inc     ebx
    mov     GFResult[28], ebx
    add     esi, GF_OP_BYTES
    add     edi, 4
    dec     ecx
    jnz     short GF_Run_Next
GF_Run_Complete:
    or      GFResult[4], GF_ST_COMPLETE
    jmp     short GF_Run_Done
GF_Run_Refused_At:
    mov     GFResult[32], ebx
GF_Run_Refused:
    or      GFResult[4], GF_ST_REFUSED
GF_Run_Done:
    popad
    ret
EndProc GF_Run

BeginProc GF_Reset_Result
    pushad
    mov     edi, OFFSET32 GFResult + 4
    mov     ecx, GF_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    popad
    ret
EndProc GF_Reset_Result

BeginProc GF_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      GF_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      GF_Dioc_Ok
    cmp     ecx, GF_DIOC_RUN
    jne     GF_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short GF_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, GF_IN_OPS
    jb      short GF_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short GF_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], GF_RESULT_DWORDS * 4
    jb      short GF_Dioc_Copy_Fail

    call    GF_Reset_Result
    mov     ecx, [ebx.cbInBuffer]
    call    GF_Run

    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 GFResult
    mov     ecx, GF_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short GF_Dioc_Copy_Done
    mov     dword ptr [eax], GF_RESULT_DWORDS * 4
GF_Dioc_Copy_Done:
    popad
GF_Dioc_Ok:
    xor     eax, eax
    ret

GF_Dioc_Copy_Fail:
    popad
GF_Dioc_Fail:
    mov     eax, 1
    ret
EndProc GF_W32_DeviceIoControl

BeginProc GF_Dynamic_Init
    clc
    ret
EndProc GF_Dynamic_Init

BeginProc GF_Dynamic_Exit
    clc
    ret
EndProc GF_Dynamic_Exit

Begin_Control_Dispatch GF
    Control_Dispatch Sys_Dynamic_Device_Init, GF_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, GF_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, GF_W32_DeviceIoControl
End_Control_Dispatch GF

VxD_LOCKED_CODE_ENDS

end
