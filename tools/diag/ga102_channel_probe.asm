; NVIDIA GA102 (GeForce RTX 3080) host channel and copy engine probe VxD.
;
; Phase 3 of docs\plans\nvidia-ga102-rtx3080.md. Loaded dynamically by
; V9XGACH.EXE, which decides every access; this VxD only executes an op
; list against the card and refuses anything outside it. N5CH.VXD
; (nv50_channel_probe.asm) is the model.
;
; It finds PCI 10DE:2216 with configuration mechanism 1, requires BAR0 a
; 32-bit memory BAR aligned to 16 MiB and BAR1 a 64-bit memory BAR below
; 4 GiB aligned to 256 MiB, and refuses to run unless
;   - PMC_BOOT_0 names chipset 172h;
;   - BAR1 has no page table (B80F40h bit 31 clear), so it shows video
;     memory linearly;
;   - the runlist at C00400h has the channel table and the host unit
;     (PBDMA) the register probe read on this card
;     (docs\decisions\2026-12-27-ga102-register-probe.md). That runlist
;     feeds one copy engine and no graphics, and the write list below names
;     its registers by address.
; It maps all of BAR0 and a 4 MiB window of BAR1 at + 128 MiB. The display
; driver uses only the first 16 MiB, the size the BIOS reports.
;
;   MMIO read32    - the status and state registers in GCReadWindows.
;   MMIO write32   - the registers nouveau's ga100_runl_init, runlist
;                    commit, channel start and stop (fifo\ga100.c), the
;                    page table flush (mmu\vmmtu102.c) and the BAR flush
;                    write; nothing else. No interrupt enable is writable.
;   VRAM data      - a run of the request's data area into the window.
;   VRAM ops       - read, fill, read block, inside the window.
;   wait           - an MMIO dword under a mask equal to a value, or a
;                    window dword equal to a value, bounded.
;   delay          - a count of PTIMER reads.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device GACH, 1, 0, GC_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

GC_MAGIC                equ 48434147h ; "GACH"
GC_DIOC_RUN             equ 1
GC_ID                   equ 221610deh ; device 2216h, vendor 10DEh
GC_OP_MAX               equ 512
GC_BLOCK_DWORDS         equ 4000h     ; one 64 KiB test surface
GC_DATA_DWORDS          equ 8000h
GC_TIMEOUT              equ 0ffffffffh

GC_CFG_BAR0             equ 10h
GC_CFG_BAR1             equ 14h
GC_CFG_BAR1_HIGH        equ 18h
GC_BAR_IO               equ 00000001h
GC_BAR_TYPE_MASK        equ 00000006h
GC_BAR_TYPE_32          equ 00000000h
GC_BAR_TYPE_64          equ 00000004h
GC_MMIO_BYTES           equ 01000000h
GC_MMIO_ALIGN           equ 00ffffffh
GC_BAR1_ALIGN           equ 0fffffffh
GC_WINDOW_OFFSET        equ 08000000h
GC_WINDOW_BYTES         equ 00400000h
GC_BOOT_CHIPSET_MASK    equ 1ff00000h
GC_BOOT_CHIPSET_GA102   equ 17200000h
; What the register probe read, required again before anything is written.
GC_RL_CHANNELS          equ 0c00404h
GC_RL_CHANNELS_VALUE    equ 00c2200bh ; channel table C22000h, 2048 entries
GC_RL_PBDMA             equ 0c00410h
GC_RL_PBDMA_VALUE       equ 80041002h ; host unit 2, registers at 041000h
GC_BAR1_TABLE           equ 0b80f40h
GC_BAR1_TABLE_ON        equ 80000000h
GC_PTIMER_TIME          equ 9400h

; Ops.
GC_OP_MMIO_READ         equ 1   ; a offset
GC_OP_MMIO_WRITE        equ 2   ; a offset, b value
GC_OP_VRAM_DATA         equ 3   ; a window offset, b first data dword, c dwords
GC_OP_VRAM_READ         equ 4   ; a window offset
GC_OP_VRAM_FILL         equ 5   ; a window offset, b dwords, c value
GC_OP_VRAM_BLOCK        equ 6   ; a window offset, b dwords -> block area
GC_OP_WAIT_MMIO         equ 7   ; a offset, b mask, c value; limit fixed
GC_OP_WAIT_VRAM         equ 8   ; a window offset, b value, c limit
GC_OP_DELAY             equ 9   ; a PTIMER reads
GC_DELAY_MAX            equ 2000000
GC_WAIT_MMIO_LIMIT      equ 1000000
GC_OP_BYTES             equ 16

; Status bits.
GC_ST_FOUND             equ 00000001h
GC_ST_MAPPED            equ 00000002h
GC_ST_IDENTITY          equ 00000004h
GC_ST_REFUSED           equ 00000008h
GC_ST_COMPLETE          equ 00000010h
GC_ST_BAD_BAR           equ 00000020h
GC_ST_TIMEOUT           equ 00000040h
GC_ST_BAR1_PAGED        equ 00000080h
GC_ST_BAD_RUNLIST       equ 00000100h

; Input: count, then GC_OP_MAX ops, then a data count and the data area.
GC_IN_COUNT             equ 0
GC_IN_OPS               equ 4
GC_IN_DATA_COUNT        equ (GC_IN_OPS + GC_OP_MAX * GC_OP_BYTES)
GC_IN_DATA              equ (GC_IN_DATA_COUNT + 4)
GC_IN_BYTES             equ (GC_IN_DATA + GC_DATA_DWORDS * 4)

; Output layout, in dwords. Must match struct v9x_gach_result in
; ga102_channel_probe.h.
GC_HEADER_DWORDS        equ 16
GC_RESULT_DWORDS        equ (GC_HEADER_DWORDS + GC_OP_MAX + GC_BLOCK_DWORDS)

VxD_LOCKED_DATA_SEG

; Reads accepted: start, limit (exclusive).
GCReadWindows label dword
    dd 000000h, 000008h ; PMC_BOOT_0, PMC_BOOT_1
    dd 001700h, 001704h ; PRAMIN window
    dd 009400h, 009404h ; PTIMER time
    dd 041100h, 0411a4h ; PBDMA 2: interrupts, channel, status
    dd 070000h, 070004h ; BAR flush
    dd 104524h, 104530h ; copy engine 2 interrupt vectors
    dd 1fa80ch, 1fa810h ; memory protection
    dd 700000h, 800000h ; PRAMIN, the GPU's own view of video memory
    dd 0b80f40h, 0b80f54h ; BAR1 and BAR3 page tables
    dd 0b83080h, 0b830b4h ; last MMU fault, page table flush
    dd 0c00404h, 0c00418h ; runlist: channel table, PBDMAs
    dd 0c00480h, 0c0049ch ; runlist: submit, doorbell, block, preempt
    dd 0c00500h, 0c00504h ; runlist: interrupts
    dd 0c00520h, 0c00524h ; runlist: interrupt enables
    dd 0c00600h, 0c00640h ; runlist: engine status
    dd 0c00700h, 0c00704h ; runlist: doorbell enable
    dd 0c22004h, 0c22008h ; channel 1
GC_READ_WINDOW_COUNT    equ 17

; Writes accepted: start, limit (exclusive).
GCWriteWindows label dword
    dd 001700h, 001704h ; PRAMIN window, put back by the EXE
    dd 041108h, 04110ch ; PBDMA 2 interrupts, acknowledged
    dd 041148h, 04114ch
    dd 070000h, 070004h ; BAR flush (bar\g84.c)
    dd 0b830a0h, 0b830a8h ; page table flush: directory
    dd 0b830b0h, 0b830b4h ; page table flush: go
    dd 0bb0090h, 0bb0094h ; the user page's doorbell
    dd 0c00480h, 0c0048ch ; runlist address and count
    dd 0c00490h, 0c00494h ; the runlist's doorbell
    dd 0c00498h, 0c0049ch ; preempt
    dd 0c00500h, 0c00504h ; runlist interrupts, acknowledged
    dd 0c00700h, 0c00704h ; doorbell enable
    dd 0c22004h, 0c22008h ; channel 1
GC_WRITE_WINDOW_COUNT   equ 13

GCResult label dword
    dd GC_MAGIC                 ; 00 magic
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
GCOpResults  dd GC_OP_MAX dup (0)
GCBlock      dd GC_BLOCK_DWORDS dup (0)
GCConfig     dd 0
GCMmio       dd 0
GCWindow     dd 0
GCData       dd 0
GCDataCount  dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc GC_Pci_Read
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
EndProc GC_Pci_Read

; Scans buses 0-15, device slots 0-31, function 0, for 10DE:2216.
; Returns CF clear and EAX = configuration address, or CF set.
BeginProc GC_Find
    push    ebx
    mov     ebx, 80000000h
GC_Find_Next:
    mov     eax, ebx
    call    GC_Pci_Read
    cmp     eax, GC_ID
    je      short GC_Find_Found
    add     ebx, 800h
    cmp     ebx, 80100000h
    jb      short GC_Find_Next
    pop     ebx
    stc
    ret
GC_Find_Found:
    mov     GCResult[8], eax
    mov     eax, ebx
    pop     ebx
    clc
    ret
EndProc GC_Find

; Finds and maps the card once. Returns CF clear when both windows are
; mapped and the identity check passed.
BeginProc GC_Map
    pushad
    cmp     GCWindow, 0
    jne     GC_Map_Ok

    call    GC_Find
    jc      GC_Map_Fail
    mov     GCConfig, eax
    mov     GCResult[36], eax
    or      GCResult[4], GC_ST_FOUND

    ; BAR0: 32-bit memory, 16 MiB aligned.
    mov     eax, GCConfig
    or      eax, GC_CFG_BAR0
    call    GC_Pci_Read
    mov     GCResult[12], eax
    mov     esi, eax
    test    esi, GC_BAR_IO
    jnz     GC_Map_Bad_Bar
    mov     edx, esi
    and     edx, GC_BAR_TYPE_MASK
    cmp     edx, GC_BAR_TYPE_32
    jne     GC_Map_Bad_Bar
    and     esi, NOT 0fh
    jz      GC_Map_Bad_Bar
    test    esi, GC_MMIO_ALIGN
    jnz     GC_Map_Bad_Bar

    ; BAR1: 64-bit memory with the high half zero, 256 MiB aligned.
    mov     eax, GCConfig
    or      eax, GC_CFG_BAR1
    call    GC_Pci_Read
    mov     GCResult[16], eax
    mov     edi, eax
    mov     eax, GCConfig
    or      eax, GC_CFG_BAR1_HIGH
    call    GC_Pci_Read
    mov     GCResult[20], eax
    test    eax, eax
    jnz     GC_Map_Bad_Bar
    test    edi, GC_BAR_IO
    jnz     GC_Map_Bad_Bar
    mov     edx, edi
    and     edx, GC_BAR_TYPE_MASK
    cmp     edx, GC_BAR_TYPE_64
    jne     GC_Map_Bad_Bar
    and     edi, NOT 0fh
    jz      GC_Map_Bad_Bar
    test    edi, GC_BAR1_ALIGN
    jnz     GC_Map_Bad_Bar

    VMMcall _MapPhysToLinear,<esi,GC_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      GC_Map_Fail
    mov     GCMmio, eax

    ; The identity check before the window is mapped.
    mov     edx, [eax]
    mov     GCResult[24], edx
    and     edx, GC_BOOT_CHIPSET_MASK
    cmp     edx, GC_BOOT_CHIPSET_GA102
    jne     GC_Map_Fail
    or      GCResult[4], GC_ST_IDENTITY

    ; BAR1 must be linear, and the runlist the one this file names.
    mov     edx, [eax+GC_BAR1_TABLE]
    test    edx, GC_BAR1_TABLE_ON
    jnz     GC_Map_Paged
    cmp     dword ptr [eax+GC_RL_CHANNELS], GC_RL_CHANNELS_VALUE
    jne     GC_Map_Bad_Runlist
    cmp     dword ptr [eax+GC_RL_PBDMA], GC_RL_PBDMA_VALUE
    jne     GC_Map_Bad_Runlist

    add     edi, GC_WINDOW_OFFSET
    VMMcall _MapPhysToLinear,<edi,GC_WINDOW_BYTES,0>
    cmp     eax, 0ffffffffh
    je      GC_Map_Fail
    mov     GCWindow, eax
    or      GCResult[4], GC_ST_MAPPED

GC_Map_Ok:
    popad
    clc
    ret
GC_Map_Paged:
    or      GCResult[4], GC_ST_BAR1_PAGED
    jmp     short GC_Map_Fail
GC_Map_Bad_Runlist:
    or      GCResult[4], GC_ST_BAD_RUNLIST
    jmp     short GC_Map_Fail
GC_Map_Bad_Bar:
    or      GCResult[4], GC_ST_BAD_BAR
GC_Map_Fail:
    popad
    stc
    ret
EndProc GC_Map

; EDX = offset, ESI = window table, ECX = its count. CF clear if inside.
BeginProc GC_In_Windows
    push    ecx
    push    esi
    test    edx, 3
    jnz     short GC_Windows_Refused
GC_Windows_Next:
    cmp     edx, [esi]
    jb      short GC_Windows_Skip
    cmp     edx, [esi+4]
    jb      short GC_Windows_Accepted
GC_Windows_Skip:
    add     esi, 8
    dec     ecx
    jnz     short GC_Windows_Next
GC_Windows_Refused:
    pop     esi
    pop     ecx
    stc
    ret
GC_Windows_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc GC_In_Windows

BeginProc GC_Read_Allowed
    push    ecx
    push    esi
    mov     esi, OFFSET32 GCReadWindows
    mov     ecx, GC_READ_WINDOW_COUNT
    call    GC_In_Windows
    pop     esi
    pop     ecx
    ret
EndProc GC_Read_Allowed

BeginProc GC_Write_Allowed
    push    ecx
    push    esi
    mov     esi, OFFSET32 GCWriteWindows
    mov     ecx, GC_WRITE_WINDOW_COUNT
    call    GC_In_Windows
    pop     esi
    pop     ecx
    ret
EndProc GC_Write_Allowed

; EDX = window offset, ECX = dwords (at least 1). CF clear if the run lies
; inside the window and is aligned.
BeginProc GC_Vram_Allowed
    push    eax
    test    edx, 3
    jnz     short GC_Vram_Refused
    test    ecx, ecx
    jz      short GC_Vram_Refused
    cmp     ecx, GC_WINDOW_BYTES / 4
    ja      short GC_Vram_Refused
    cmp     edx, GC_WINDOW_BYTES
    jae     short GC_Vram_Refused
    mov     eax, ecx
    shl     eax, 2
    add     eax, edx
    cmp     eax, GC_WINDOW_BYTES
    ja      short GC_Vram_Refused
    pop     eax
    clc
    ret
GC_Vram_Refused:
    pop     eax
    stc
    ret
EndProc GC_Vram_Allowed

; ESI = op (four dwords). Returns EAX = the op's result, CF set if refused.
BeginProc GC_Execute
    push    ebx
    push    ecx
    push    edx
    push    edi
    mov     eax, [esi]
    mov     edx, [esi+4]

    cmp     eax, GC_OP_MMIO_READ
    jne     short GC_Exec_Not_Read
    call    GC_Read_Allowed
    jc      GC_Exec_Refused
    mov     ebx, GCMmio
    mov     eax, [ebx+edx]
    jmp     GC_Exec_Done
GC_Exec_Not_Read:

    cmp     eax, GC_OP_MMIO_WRITE
    jne     short GC_Exec_Not_Write
    call    GC_Write_Allowed
    jc      GC_Exec_Refused
    mov     ebx, GCMmio
    mov     eax, [esi+8]
    mov     [ebx+edx], eax
    ; Post the write before the next op.
    mov     eax, [ebx]
    xor     eax, eax
    jmp     GC_Exec_Done
GC_Exec_Not_Write:

    cmp     eax, GC_OP_VRAM_DATA
    jne     short GC_Exec_Not_Data
    mov     ecx, [esi+12]
    call    GC_Vram_Allowed
    jc      GC_Exec_Refused
    mov     ebx, [esi+8]
    cmp     ebx, GCDataCount
    jae     GC_Exec_Refused
    mov     eax, GCDataCount
    sub     eax, ebx
    cmp     ecx, eax
    ja      GC_Exec_Refused
    push    esi
    mov     esi, GCData
    lea     esi, [esi+ebx*4]
    mov     edi, GCWindow
    add     edi, edx
    cld
    rep     movsd
    pop     esi
    xor     eax, eax
    jmp     GC_Exec_Done
GC_Exec_Not_Data:

    cmp     eax, GC_OP_VRAM_READ
    jne     short GC_Exec_Not_Vram_Read
    mov     ecx, 1
    call    GC_Vram_Allowed
    jc      GC_Exec_Refused
    mov     ebx, GCWindow
    mov     eax, [ebx+edx]
    jmp     GC_Exec_Done
GC_Exec_Not_Vram_Read:

    cmp     eax, GC_OP_VRAM_FILL
    jne     short GC_Exec_Not_Fill
    mov     ecx, [esi+8]
    call    GC_Vram_Allowed
    jc      GC_Exec_Refused
    mov     edi, GCWindow
    add     edi, edx
    mov     eax, [esi+12]
    cld
    rep     stosd
    xor     eax, eax
    jmp     GC_Exec_Done
GC_Exec_Not_Fill:

    cmp     eax, GC_OP_VRAM_BLOCK
    jne     short GC_Exec_Not_Block
    mov     ecx, [esi+8]
    call    GC_Vram_Allowed
    jc      GC_Exec_Refused
    mov     eax, GCResult[40]
    mov     ebx, eax
    add     ebx, ecx
    cmp     ebx, GC_BLOCK_DWORDS
    ja      GC_Exec_Refused
    mov     GCResult[40], ebx
    push    esi
    mov     esi, GCWindow
    add     esi, edx
    lea     edi, GCBlock[eax*4]
    cld
    rep     movsd
    pop     esi
    jmp     GC_Exec_Done
GC_Exec_Not_Block:

    cmp     eax, GC_OP_WAIT_MMIO
    jne     short GC_Exec_Not_Wait_Mmio
    call    GC_Read_Allowed
    jc      GC_Exec_Refused
    mov     ebx, GCMmio
    add     ebx, edx
    xor     eax, eax
GC_Exec_Wait_Mmio_Next:
    mov     ecx, [ebx]
    and     ecx, [esi+8]
    cmp     ecx, [esi+12]
    je      GC_Exec_Done
    inc     eax
    cmp     eax, GC_WAIT_MMIO_LIMIT
    jb      short GC_Exec_Wait_Mmio_Next
    or      GCResult[4], GC_ST_TIMEOUT
    mov     eax, GC_TIMEOUT
    jmp     GC_Exec_Done
GC_Exec_Not_Wait_Mmio:

    cmp     eax, GC_OP_WAIT_VRAM
    jne     short GC_Exec_Not_Wait_Vram
    mov     ecx, 1
    call    GC_Vram_Allowed
    jc      GC_Exec_Refused
    mov     ebx, GCWindow
    add     ebx, edx
    mov     edx, [esi+8]
    mov     ecx, [esi+12]
    xor     eax, eax
GC_Exec_Wait_Vram_Next:
    cmp     [ebx], edx
    je      GC_Exec_Done
    inc     eax
    cmp     eax, ecx
    jb      short GC_Exec_Wait_Vram_Next
    or      GCResult[4], GC_ST_TIMEOUT
    mov     eax, GC_TIMEOUT
    jmp     GC_Exec_Done
GC_Exec_Not_Wait_Vram:

    cmp     eax, GC_OP_DELAY
    jne     short GC_Exec_Refused
    mov     ecx, edx
    test    ecx, ecx
    jz      short GC_Exec_Refused
    cmp     ecx, GC_DELAY_MAX
    ja      short GC_Exec_Refused
    mov     ebx, GCMmio
GC_Exec_Delay_Next:
    mov     eax, [ebx+GC_PTIMER_TIME]
    dec     ecx
    jnz     short GC_Exec_Delay_Next

GC_Exec_Done:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    clc
    ret
GC_Exec_Refused:
    pop     edi
    pop     edx
    pop     ecx
    pop     ebx
    stc
    ret
EndProc GC_Execute

; EBP = DIOC input buffer, ECX = its byte count.
BeginProc GC_Run
    pushad
    cmp     ecx, GC_IN_BYTES
    jb      short GC_Run_Refused
    mov     eax, [ebp+GC_IN_COUNT]
    cmp     eax, GC_OP_MAX
    ja      short GC_Run_Refused
    mov     eax, [ebp+GC_IN_DATA_COUNT]
    cmp     eax, GC_DATA_DWORDS
    ja      short GC_Run_Refused
    mov     GCDataCount, eax
    lea     eax, [ebp+GC_IN_DATA]
    mov     GCData, eax
    call    GC_Map
    jc      short GC_Run_Done

    mov     ecx, [ebp+GC_IN_COUNT]
    lea     esi, [ebp+GC_IN_OPS]
    mov     edi, OFFSET32 GCOpResults
    xor     ebx, ebx
    jecxz   short GC_Run_Complete
GC_Run_Next:
    call    GC_Execute
    jc      short GC_Run_Refused_At
    mov     [edi], eax
    inc     ebx
    mov     GCResult[28], ebx
    add     esi, GC_OP_BYTES
    add     edi, 4
    dec     ecx
    jnz     short GC_Run_Next
GC_Run_Complete:
    or      GCResult[4], GC_ST_COMPLETE
    jmp     short GC_Run_Done
GC_Run_Refused_At:
    mov     GCResult[32], ebx
GC_Run_Refused:
    or      GCResult[4], GC_ST_REFUSED
GC_Run_Done:
    popad
    ret
EndProc GC_Run

BeginProc GC_Reset_Result
    pushad
    mov     edi, OFFSET32 GCResult + 4
    mov     ecx, GC_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    popad
    ret
EndProc GC_Reset_Result

BeginProc GC_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      GC_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      GC_Dioc_Ok
    cmp     ecx, GC_DIOC_RUN
    jne     GC_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short GC_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, GC_IN_OPS
    jb      short GC_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short GC_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], GC_RESULT_DWORDS * 4
    jb      short GC_Dioc_Copy_Fail

    call    GC_Reset_Result
    mov     ecx, [ebx.cbInBuffer]
    call    GC_Run

    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 GCResult
    mov     ecx, GC_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short GC_Dioc_Copy_Done
    mov     dword ptr [eax], GC_RESULT_DWORDS * 4
GC_Dioc_Copy_Done:
    popad
GC_Dioc_Ok:
    xor     eax, eax
    ret

GC_Dioc_Copy_Fail:
    popad
GC_Dioc_Fail:
    mov     eax, 1
    ret
EndProc GC_W32_DeviceIoControl

BeginProc GC_Dynamic_Init
    clc
    ret
EndProc GC_Dynamic_Init

BeginProc GC_Dynamic_Exit
    clc
    ret
EndProc GC_Dynamic_Exit

Begin_Control_Dispatch GC
    Control_Dispatch Sys_Dynamic_Device_Init, GC_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, GC_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, GC_W32_DeviceIoControl
End_Control_Dispatch GC

VxD_LOCKED_CODE_ENDS

end
