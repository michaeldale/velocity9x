; NVIDIA GF108 (GeForce GT 630) host channel and copy engine probe VxD.
;
; Phase 3 of docs\plans\nvidia-gf108-gt630.md. Loaded dynamically by
; V9XGFCH.EXE, which decides every access; this VxD only executes an op
; list against the card and refuses anything outside it. GACH.VXD
; (ga102_channel_probe.asm) is the model.
;
; It finds PCI 10DE:0F00 with configuration mechanism 1, requires BAR0 a
; 32-bit memory BAR aligned to 16 MiB and BAR1 a 64-bit memory BAR below
; 4 GiB aligned to 128 MiB, and refuses to run unless
;   - PMC_BOOT_0 names chipset C1h;
;   - the card's interrupts are masked at the top (000140h zero), so nothing
;     started here can raise one that no driver answers;
;   - BAR1 has no page table (001704h bit 31 clear), so it shows video
;     memory linearly;
;   - large pages are 64 KiB (100C80h bit 0), the size the builder's page
;     tables are laid out for.
; All four are as the register probe read them on this card
; (docs\decisions\2026-12-27-gf108-register-probe.md). It maps all of BAR0
; and an 8 MiB window of BAR1 at + 96 MiB. The display driver uses BAR1's
; first 64 MiB.
;
;   MMIO read32    - the status and state registers in GFReadWindows.
;   MMIO write32   - the registers nouveau's gf100_fifo_init, channel and
;                    runlist code (fifo\gf100.c), falcon loader
;                    (engine\falcon.c), page table flush (mmu\vmmgf100.c)
;                    and BAR flush write, and PRAMIN; for Phase 4 the
;                    graphics engine's own registers and the two others
;                    its start-up writes; nothing else. The master
;                    interrupt enable is not writable.
;   engine enable  - 000200h, bits 6 (copy engine 0), 8 (host unit) and 12
;                    (graphics), and any that was off when this VxD first
;                    saw the card, by an op that keeps every other bit.
;   BAR1's table  - 001704h, off, or on with an instance block inside the
;                    window; the caller chooses only which page of it.
;   MMIO stream    - a run of dwords to or from the microcontroller's two
;                    upload ports, which step their own address.
;   VRAM data      - a run of the request's data area into the window.
;   VRAM ops       - read, fill, read block, inside the window.
;   wait           - an MMIO dword under a mask equal to a value, or a
;                    window dword equal to a value, bounded. The first that
;                    runs out ends the list, so a hung engine costs one
;                    wait and not one for every op queued behind it.
;   delay          - a count of PTIMER reads.
;
; With GF_HOST defined only the executor is assembled, for
; tools\diag\gf108_channel_vxdtest.c to run against plain memory.

.386p

IFNDEF GF_HOST
.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device GFCH, 1, 0, GF_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,
ELSE
.model flat
OFFSET32 equ <OFFSET FLAT:>
BeginProc macro name
name proc near
endm
EndProc macro name
name endp
endm
VxD_LOCKED_DATA_SEG macro
.data
endm
VxD_LOCKED_DATA_ENDS macro
endm
VxD_LOCKED_CODE_SEG macro
.code
endm
VxD_LOCKED_CODE_ENDS macro
endm
ENDIF

GF_MAGIC                equ 48434647h ; "GFCH"
GF_DIOC_RUN             equ 1
GF_ID                   equ 0f0010deh ; device 0F00h, vendor 10DEh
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
GF_MMIO_BYTES           equ 01000000h
GF_MMIO_ALIGN           equ 00ffffffh
GF_BAR1_ALIGN           equ 07ffffffh
GF_WINDOW_OFFSET        equ 06000000h
GF_WINDOW_BYTES         equ 00800000h
GF_BOOT_CHIPSET_MASK    equ 1ff00000h
GF_BOOT_CHIPSET_GF108   equ 0c100000h
; What the register probe read, required again before anything is written.
GF_INTR_MASTER          equ 140h
GF_BAR1_TABLE           equ 1704h
GF_BAR1_TABLE_ON        equ 80000000h
GF_MMU_CONTROL          equ 100c80h
GF_MMU_LARGE_64K        equ 1
; The engine enables, and the three of them this probe may switch.
GF_ENABLE               equ 200h
GF_ENABLE_MASK          equ 1140h
; The copy engine's upload ports: code and data.
GF_CODE_PORT            equ 104184h
GF_DATA_PORT            equ 1041c4h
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
GF_OP_ENABLE            equ 10  ; a bits of GF_ENABLE_MASK, b the value
GF_OP_STREAM_WRITE      equ 11  ; a port, b first data dword, c dwords
GF_OP_STREAM_READ       equ 12  ; a port, b dwords -> block area
GF_OP_BAR1_TABLE        equ 13  ; a 1 on or 0 off, b window offset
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
GF_ST_BAR1_PAGED        equ 00000080h
GF_ST_BAD_STATE         equ 00000100h

; Input: count, then GF_OP_MAX ops, then a data count and the data area.
GF_IN_COUNT             equ 0
GF_IN_OPS               equ 4
GF_IN_DATA_COUNT        equ (GF_IN_OPS + GF_OP_MAX * GF_OP_BYTES)
GF_IN_DATA              equ (GF_IN_DATA_COUNT + 4)
GF_IN_BYTES             equ (GF_IN_DATA + GF_DATA_DWORDS * 4)

; Output layout, in dwords. Must match struct v9x_gfch_result in
; gf108_channel_probe.h.
GF_HEADER_DWORDS        equ 16
GF_RESULT_DWORDS        equ (GF_HEADER_DWORDS + GF_OP_MAX + GF_BLOCK_DWORDS)

VxD_LOCKED_DATA_SEG

; Reads accepted: start, limit (exclusive).
GFReadWindows label dword
    dd 000000h, 000008h ; PMC_BOOT_0, PMC_BOOT_1
    dd 000100h, 000104h ; PMC_INTR
    dd 000140h, 000144h ; PMC_INTR_EN
    dd 000200h, 000208h ; engine and host unit enables
    dd 000260h, 000264h ; held at 0 while graphics is set up
    dd 001700h, 00171ch ; PRAMIN window, BAR tables
    dd 002100h, 002104h ; PFIFO interrupts
    dd 002140h, 002144h
    dd 002200h, 002220h ; PFIFO control, host units, assignment
    dd 002254h, 002258h ; the USERD span
    dd 002270h, 002280h ; runlist
    dd 002390h, 00239ch ; engine each host unit is on
    dd 00252ch, 002530h ; PFIFO errors
    dd 00254ch, 002550h
    dd 00256ch, 002570h
    dd 00258ch, 002590h
    dd 00259ch, 0025c0h ; units with faults, errors, events
    dd 002628h, 002658h ; engine status
    dd 002680h, 0026a0h ; engine channels
    dd 0026c0h, 0026c4h
    dd 002790h, 002800h
    dd 002800h, 002980h ; MMU faults, by unit
    dd 002a00h, 002a30h ; runlist interrupts, timeouts
    dd 003000h, 003010h ; channels 0 and 1
    dd 009400h, 009404h ; PTIMER time
    dd 009410h, 009414h
    dd 022430h, 022438h ; the most clusters and shader units
    dd 040000h, 040150h ; host unit 0
    dd 042040h, 042150h ; host unit 1
    dd 044040h, 044150h ; host unit 2
    dd 070000h, 070004h ; BAR flush
    dd 100800h, 100804h ; memory partitions
    dd 100c80h, 100c84h ; MMU control
    dd 100cb8h, 100cc0h ; page table flush
    dd 104000h, 104064h ; copy engine 0: interrupts, errors, channel
    dd 104084h, 104088h ; which copy engine it is
    dd 104100h, 104130h ; its processor: control, sizes, version
    dd 104180h, 10418ch ; code upload
    dd 1041c0h, 1041c8h ; data upload
    dd 121c4ch, 121c50h ; register ring command
    dd 121c58h, 121c60h ; register ring errors
    dd 121c70h, 121c7ch ; its hubs, memory partitions and clusters
    dd 122120h, 12212ch ; the access that failed: hub, partition, cluster
    dd 124120h, 12412ch
    dd 128120h, 12812ch
    dd 17e91ch, 17e920h ; second-level cache, ways
    dd 400000h, 409504h ; graphics: shared, ROPs, all clusters, but not
    dd 409508h, 420000h ; 409504h, whose read stops FECS answering
    dd 500000h, 508000h ; graphics: cluster 0
    dd 700000h, 800000h ; PRAMIN, the GPU's own view of video memory
GF_READ_WINDOW_COUNT    equ ($ - GFReadWindows) / 8

; Writes accepted: start, limit (exclusive). 000200h is not here: see
; GF_OP_ENABLE.
GFWriteWindows label dword
    dd 000204h, 000208h ; host unit enables
    dd 000260h, 000264h ; held at 0 while graphics is set up
    dd 001700h, 001704h ; PRAMIN window, put back by the EXE
    dd 002100h, 002104h ; PFIFO interrupts, acknowledged
    dd 002200h, 002220h ; PFIFO control, host units, assignment
    dd 002254h, 002258h ; the USERD span
    dd 002270h, 002278h ; runlist address and count
    dd 002630h, 002638h ; engines blocked, preempt
    dd 002a00h, 002a08h ; runlist interrupts, acknowledged; 2A04
    dd 003008h, 003010h ; channel 1
    dd 040108h, 04010ch ; host unit interrupts, acknowledged
    dd 04013ch, 040140h
    dd 042108h, 04210ch
    dd 04213ch, 042140h
    dd 044108h, 04410ch
    dd 04413ch, 044140h
    dd 070000h, 070004h ; BAR flush (bar\g84.c)
    dd 100cb8h, 100cc0h ; page table flush
    dd 104004h, 104008h ; copy engine interrupts, acknowledged
    dd 104014h, 104018h ; copy engine interrupts, masked
    dd 104048h, 10404ch ; methods and channel switches allowed
    dd 104084h, 104088h ; which copy engine it is
    dd 104100h, 104110h ; its processor: start, entry
    dd 104180h, 104184h ; code upload address
    dd 104188h, 10418ch ; code upload tag
    dd 1041c0h, 1041c4h ; data upload address
    dd 121c4ch, 121c50h ; ring errors, acknowledged (privring\gf100.c)
    dd 17e91ch, 17e920h ; second-level cache, ways (gr\ctxgf100.c)
    dd 400000h, 420000h ; graphics (gr\gf100.c, ctxgf100.c)
    dd 500000h, 508000h ; its cluster 0
    dd 700000h, 800000h ; PRAMIN; the EXE keeps to the window's memory
GF_WRITE_WINDOW_COUNT   equ ($ - GFWriteWindows) / 8

IFDEF GF_HOST
public _GfHostResult
_GfHostResult label dword
ENDIF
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
    dd 0                        ; 11 reserved
    dd 0                        ; 12 reserved
    dd 0                        ; 13 reserved
    dd 0                        ; 14 reserved
    dd 0                        ; 15 reserved
GFOpResults  dd GF_OP_MAX dup (0)
GFBlock      dd GF_BLOCK_DWORDS dup (0)
GFConfig     dd 0
GFMmio       dd 0
GFWindow     dd 0
GFTimedOut   dd 0
; 000200h as this VxD found it: what was on then is not its to switch,
; the three of GF_ENABLE_MASK apart.
IFDEF GF_HOST
public _GfHostEnable
_GfHostEnable label dword
ENDIF
GFEnableFirst dd 0ffffffffh
GFData       dd 0
GFDataCount  dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

IFNDEF GF_HOST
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

; Scans buses 0-15, device slots 0-31, function 0, for 10DE:0F00.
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

    ; BAR1: 64-bit memory with the high half zero, 128 MiB aligned.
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

    ; The identity check before the window is mapped.
    mov     edx, [eax]
    mov     GFResult[24], edx
    and     edx, GF_BOOT_CHIPSET_MASK
    cmp     edx, GF_BOOT_CHIPSET_GF108
    jne     GF_Map_Fail
    or      GFResult[4], GF_ST_IDENTITY

    ; Interrupts masked, BAR1 linear, 64 KiB large pages.
    cmp     dword ptr [eax+GF_INTR_MASTER], 0
    jne     GF_Map_Bad_State
    mov     edx, [eax+GF_BAR1_TABLE]
    test    edx, GF_BAR1_TABLE_ON
    jnz     GF_Map_Paged
    test    dword ptr [eax+GF_MMU_CONTROL], GF_MMU_LARGE_64K
    jz      GF_Map_Bad_State

    mov     edx, [eax+GF_ENABLE]
    mov     GFEnableFirst, edx

    add     edi, GF_WINDOW_OFFSET
    VMMcall _MapPhysToLinear,<edi,GF_WINDOW_BYTES,0>
    cmp     eax, 0ffffffffh
    je      GF_Map_Fail
    mov     GFWindow, eax
    or      GFResult[4], GF_ST_MAPPED

GF_Map_Ok:
    popad
    clc
    ret
GF_Map_Paged:
    or      GFResult[4], GF_ST_BAR1_PAGED
    jmp     short GF_Map_Fail
GF_Map_Bad_State:
    or      GFResult[4], GF_ST_BAD_STATE
    jmp     short GF_Map_Fail
GF_Map_Bad_Bar:
    or      GFResult[4], GF_ST_BAD_BAR
GF_Map_Fail:
    popad
    stc
    ret
EndProc GF_Map
ELSE
; The test sets GFMmio and GFWindow itself.
BeginProc GF_Map
    clc
    ret
EndProc GF_Map
ENDIF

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

; EDX = offset. CF clear if it is one of the two upload ports.
BeginProc GF_Port_Allowed
    cmp     edx, GF_CODE_PORT
    je      short GF_Port_Accepted
    cmp     edx, GF_DATA_PORT
    je      short GF_Port_Accepted
    stc
    ret
GF_Port_Accepted:
    clc
    ret
EndProc GF_Port_Allowed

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
    mov     GFTimedOut, 1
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
    mov     GFTimedOut, 1
    mov     eax, GF_TIMEOUT
    jmp     GF_Exec_Done
GF_Exec_Not_Wait_Vram:

    cmp     eax, GF_OP_ENABLE
    jne     short GF_Exec_Not_Enable
    test    edx, edx
    jz      GF_Exec_Refused
    mov     eax, GFEnableFirst
    and     eax, NOT GF_ENABLE_MASK
    test    edx, eax
    jnz     GF_Exec_Refused
    mov     ecx, [esi+8]
    and     ecx, edx
    mov     ebx, GFMmio
    mov     eax, [ebx+GF_ENABLE]
    not     edx
    and     eax, edx
    or      eax, ecx
    mov     [ebx+GF_ENABLE], eax
    mov     eax, [ebx+GF_ENABLE]
    jmp     GF_Exec_Done
GF_Exec_Not_Enable:

    cmp     eax, GF_OP_BAR1_TABLE
    jne     short GF_Exec_Not_Table
    xor     eax, eax
    test    edx, edx
    jz      short GF_Exec_Table_Write
    cmp     edx, 1
    jne     GF_Exec_Refused
    mov     eax, [esi+8]
    test    eax, 0fffh
    jnz     GF_Exec_Refused
    cmp     eax, GF_WINDOW_BYTES
    jae     GF_Exec_Refused
    add     eax, GF_WINDOW_OFFSET
    shr     eax, 12
    or      eax, GF_BAR1_TABLE_ON
GF_Exec_Table_Write:
    mov     ebx, GFMmio
    mov     [ebx+GF_BAR1_TABLE], eax
    mov     eax, [ebx+GF_BAR1_TABLE]
    jmp     GF_Exec_Done
GF_Exec_Not_Table:

    cmp     eax, GF_OP_STREAM_WRITE
    jne     short GF_Exec_Not_Stream_Write
    call    GF_Port_Allowed
    jc      GF_Exec_Refused
    mov     ecx, [esi+12]
    test    ecx, ecx
    jz      GF_Exec_Refused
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
    mov     edi, GFMmio
    add     edi, edx
    cld
GF_Exec_Stream_Write_Next:
    lodsd
    mov     [edi], eax
    dec     ecx
    jnz     short GF_Exec_Stream_Write_Next
    pop     esi
    mov     ebx, GFMmio
    mov     eax, [ebx]
    xor     eax, eax
    jmp     GF_Exec_Done
GF_Exec_Not_Stream_Write:

    cmp     eax, GF_OP_STREAM_READ
    jne     short GF_Exec_Not_Stream_Read
    call    GF_Port_Allowed
    jc      GF_Exec_Refused
    mov     ecx, [esi+8]
    test    ecx, ecx
    jz      GF_Exec_Refused
    cmp     ecx, GF_BLOCK_DWORDS
    ja      GF_Exec_Refused
    mov     eax, GFResult[40]
    mov     ebx, eax
    add     ebx, ecx
    cmp     ebx, GF_BLOCK_DWORDS
    ja      GF_Exec_Refused
    mov     GFResult[40], ebx
    push    eax
    lea     edi, GFBlock[eax*4]
    mov     ebx, GFMmio
    add     ebx, edx
    cld
GF_Exec_Stream_Read_Next:
    mov     eax, [ebx]
    stosd
    dec     ecx
    jnz     short GF_Exec_Stream_Read_Next
    pop     eax
    jmp     GF_Exec_Done
GF_Exec_Not_Stream_Read:

    cmp     eax, GF_OP_DELAY
    jne     GF_Exec_Refused
    mov     ecx, edx
    test    ecx, ecx
    jz      GF_Exec_Refused
    cmp     ecx, GF_DELAY_MAX
    ja      GF_Exec_Refused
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
    lea     eax, [ebp+GF_IN_DATA]
    mov     GFData, eax
    call    GF_Map
    jc      short GF_Run_Done

    mov     ecx, [ebp+GF_IN_COUNT]
    lea     esi, [ebp+GF_IN_OPS]
    mov     edi, OFFSET32 GFOpResults
    xor     ebx, ebx
    mov     GFTimedOut, ebx
    jecxz   short GF_Run_Complete
GF_Run_Next:
    call    GF_Execute
    jc      short GF_Run_Refused_At
    mov     [edi], eax
    inc     ebx
    mov     GFResult[28], ebx
    cmp     GFTimedOut, 0
    jne     short GF_Run_Complete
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

IFNDEF GF_HOST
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
ELSE
; void __cdecl GfHostRun(void *mmio, void *window, void *request)
public _GfHostRun
_GfHostRun proc near
    push    ebp
    push    ebx
    push    esi
    push    edi
    mov     eax, [esp+20]
    mov     GFMmio, eax
    mov     eax, [esp+24]
    mov     GFWindow, eax
    mov     ebp, [esp+28]
    call    GF_Reset_Result
    mov     ecx, GF_IN_BYTES
    call    GF_Run
    pop     edi
    pop     esi
    pop     ebx
    pop     ebp
    ret
_GfHostRun endp
ENDIF

VxD_LOCKED_CODE_ENDS

end
