; Gen2 (865G) read-only MMIO and GTT probe VxD.
;
; Phase 1 of docs\plans\intel-gen2-865g.md. Loaded dynamically by
; V9XG2MM.EXE, which passes the MMADR base it read from config space and a
; list of register offsets. This maps the 512 KB MMADR range (datasheet
; 252514-005 3.7.11), reads every listed offset twice and, when asked,
; copies the whole GTT.
;
; Writes: none, to the device or to device memory. 0CF8h is saved and
; restored around each configuration read. Mapping a physical range with
; _MapPhysToLinear changes no device state.
;
; The GTT is inside MMADR at +64 KB (Linux intel-agp.h I810_PTE_BASE), one
; dword per 4 KB page. The 865G's aperture is fixed at 128 MB (252514-005,
; GMADR), so the table is 32768 entries, 128 KB.
;
; Only 8086:2572 is accepted. The 830M, 845G and 85x are Gen2 too, but their
; host bridge registers differ and nobody has surveyed them for this.
;
; Offsets are accepted only inside G2Windows below. A CPU read of a disabled
; pipe's line counter (PIPExDSL, 70000h) or frame counter (70040h) hard-locked
; the 945GSE
; (docs\decisions\2026-10-15-a-disabled-pipes-counters-hang-the-945.md), so
; neither can be named here. Nor can anything of pipe B (61000h-6101Fh,
; 71000h-713FFh): the 865G has one pipe.
;
; G2_TEST_945 builds a rehearsal for the 945GSE: the same code with that
; chip's BARs. It is for the lab netbook only.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device G2MM, 1, 0, G2_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

G2_MAGIC                equ 4d4d3247h ; "G2MM"
G2_DIOC_CAPTURE         equ 1
G2_IGD_ADDRESS          equ 80001000h ; bus 0, device 2, function 0
G2_CFG_COMMAND          equ 04h
G2_CFG_PMCS             equ 0d4h      ; 252514-005 3.7.23
ifdef G2_TEST_945
G2_IGD_ID               equ 27ae8086h
G2_CFG_MMADR            equ 10h
else
G2_IGD_ID               equ 25728086h
G2_CFG_MMADR            equ 14h
endif
G2_CFG_GTTADR           equ 1ch       ; rehearsal only
G2_COMMAND_MEMORY       equ 00000002h
G2_PMCS_STATE           equ 00000003h
G2_MMIO_BYTES           equ 00080000h
G2_BASE_MASK            equ 0fff80000h
G2_GTT_OFFSET           equ 00010000h
G2_GTT_ENTRIES          equ 32768
G2_OFFSET_MAX           equ 96

; Request flags.
G2_WANT_GTT             equ 00000001h

; Status bits returned to the publisher.
G2_ST_IGD_KNOWN         equ 00000001h
G2_ST_BASE_INVALID      equ 00000002h
G2_ST_MMIO_MAPPED       equ 00000004h
G2_ST_OFFSETS_REFUSED   equ 00000010h
G2_ST_SNAPSHOT_TAKEN    equ 00000020h
G2_ST_GTT_READ          equ 00000040h
G2_ST_MEMORY_OFF        equ 00000080h
G2_ST_NOT_D0            equ 00000100h

; Input from V9XG2MM.EXE.
G2_IN_BASE              equ 0
G2_IN_FLAGS             equ 4
G2_IN_COUNT             equ 8
G2_IN_OFFSETS           equ 12
G2_IN_MIN_BYTES         equ 12

; Output layout, in dwords. Must match struct v9x_g2mm_result in
; gen2_mmio_probe_win32.c. The GTT follows the part kept here and is copied
; straight from the device to the caller's buffer.
G2_HEADER_DWORDS        equ 8
G2_KEPT_DWORDS          equ (G2_HEADER_DWORDS + G2_OFFSET_MAX * 3)
G2_RESULT_DWORDS        equ (G2_KEPT_DWORDS + G2_GTT_ENTRIES)

VxD_LOCKED_DATA_SEG
; Accepted windows: start, limit (exclusive). Each register in them is one
; Linux 4.4's i915 reads on Gen2, or a neighbour in the same block.
G2Windows label dword
ifndef G2_TEST_945
    dd 000070h, 000074h   ; HIC
endif
    dd 002000h, 002040h   ; fences, PGTBL_CTL, PGTBL_ER, PRB0
    dd 002080h, 002098h   ; HWS_PGA, IPEIR, IPEHR, INSTDONE, NOPID
    dd 0020a0h, 0020bch   ; IER, IIR, IMR, ISR, EIR, EMR, ESR
    dd 0020c0h, 0020c4h   ; INSTPM
    dd 0020c8h, 0020d4h   ; ACTHD, MEM_MODE, DMA_FADD
    dd 0020d8h, 0020e8h   ; FW_BLC, MI_STATE
    dd 006000h, 006018h   ; VGA0, VGA1, VGA_PD, DPLL_A
    dd 006040h, 006048h   ; FPA0, FPA1
    dd 006200h, 00620ch   ; DSPCLK and RENCLK gating
    dd 060000h, 060020h   ; pipe A timings, PIPEASRC
    dd 061100h, 061104h   ; ADPA
    dd 061120h, 061128h   ; DVOA
    dd 061140h, 061148h   ; DVOB
    dd 061160h, 061168h   ; DVOC
    dd 070008h, 07000ch   ; PIPEACONF
    dd 070024h, 070028h   ; PIPEASTAT
    dd 070030h, 070034h   ; DSPARB
    dd 070080h, 07008ch   ; cursor control, base, position
    dd 0700a0h, 0700a4h   ; CURSIZE
    dd 070180h, 070194h   ; plane A
    dd 071400h, 071404h   ; VGACNTRL
G2_WINDOW_COUNT         equ ($ - G2Windows) / 8

G2Result label dword
    dd G2_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 IGD vendor/device as read
    dd 0                        ; 03 base used
    dd 0                        ; 04 offsets accepted
    dd 0                        ; 05 first offset refused, if any
    dd 0                        ; 06 GTT entries copied
    dd 0                        ; 07 GTT physical address
G2Offsets    dd G2_OFFSET_MAX dup (0)
G2First      dd G2_OFFSET_MAX dup (0)
G2Second     dd G2_OFFSET_MAX dup (0)
G2Base       dd 0
G2Flags      dd 0
G2Mmio       dd 0
G2GttLinear  dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc G2_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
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
EndProc G2_Pci_Read

; EDX = offset. Returns CF clear if it lies in an accepted window.
BeginProc G2_Offset_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short G2_Offset_Refused
    mov     esi, OFFSET32 G2Windows
    mov     ecx, G2_WINDOW_COUNT
G2_Offset_Next:
    cmp     edx, [esi]
    jb      short G2_Offset_Skip
    cmp     edx, [esi+4]
    jb      short G2_Offset_Accepted
G2_Offset_Skip:
    add     esi, 8
    dec     ecx
    jnz     short G2_Offset_Next
G2_Offset_Refused:
    pop     esi
    pop     ecx
    stc
    ret
G2_Offset_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc G2_Offset_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the offset list,
; refusing the whole list if any entry is unaligned or outside the windows.
BeginProc G2_Accept_Offsets
    pushad
    sub     ecx, G2_IN_OFFSETS
    shr     ecx, 2
    mov     eax, [ebp+G2_IN_COUNT]
    cmp     eax, G2_OFFSET_MAX
    ja      short G2_Accept_Refused
    cmp     eax, ecx
    ja      short G2_Accept_Refused
    mov     ecx, eax
    lea     esi, [ebp+G2_IN_OFFSETS]
    mov     edi, OFFSET32 G2Offsets
    jecxz   short G2_Accept_Done
G2_Accept_Next:
    mov     edx, [esi]
    call    G2_Offset_Allowed
    jc      short G2_Accept_Refused_At
    mov     [edi], edx
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short G2_Accept_Next
G2_Accept_Done:
    mov     G2Result[16], eax
    popad
    ret
G2_Accept_Refused_At:
    mov     G2Result[20], edx
G2_Accept_Refused:
    or      G2Result[4], G2_ST_OFFSETS_REFUSED
    popad
    ret
EndProc G2_Accept_Offsets

; EDI = destination. Reads every accepted offset through the MMIO mapping.
BeginProc G2_Read_Snapshot
    pushad
    mov     ecx, G2Result[16]
    mov     ebx, OFFSET32 G2Offsets
    mov     esi, G2Mmio
    jecxz   short G2_Read_Snapshot_Done
G2_Read_Snapshot_Next:
    mov     eax, [ebx]
    mov     eax, [esi+eax]
    mov     [edi], eax
    add     ebx, 4
    add     edi, 4
    dec     ecx
    jnz     short G2_Read_Snapshot_Next
G2_Read_Snapshot_Done:
    popad
    ret
EndProc G2_Read_Snapshot

; Map the device and take the snapshot. Nothing is mapped unless the IGD is
; the expected one, decodes memory, is in D0 and owns the base passed in: a
; read from a range nothing decodes, or from a sleeping device, is the one
; way a read-only probe could do harm.
BeginProc G2_Capture
    pushad

    mov     eax, G2_IGD_ADDRESS
    call    G2_Pci_Read
    mov     G2Result[8], eax
    cmp     eax, G2_IGD_ID
    jne     G2_Capture_Done
    or      G2Result[4], G2_ST_IGD_KNOWN

    mov     eax, G2_IGD_ADDRESS + G2_CFG_COMMAND
    call    G2_Pci_Read
    test    eax, G2_COMMAND_MEMORY
    jnz     short G2_Capture_Check_Power
    or      G2Result[4], G2_ST_MEMORY_OFF
    jmp     G2_Capture_Done

G2_Capture_Check_Power:
    mov     eax, G2_IGD_ADDRESS + G2_CFG_PMCS
    call    G2_Pci_Read
    test    eax, G2_PMCS_STATE
    jz      short G2_Capture_Check_Base
    or      G2Result[4], G2_ST_NOT_D0
    jmp     G2_Capture_Done

G2_Capture_Check_Base:
    mov     eax, G2_IGD_ADDRESS + G2_CFG_MMADR
    call    G2_Pci_Read
    and     eax, G2_BASE_MASK
    jz      G2_Capture_Bad_Base
    cmp     eax, G2Base
    jne     G2_Capture_Bad_Base
    mov     G2Result[12], eax

    VMMcall _MapPhysToLinear,<eax,G2_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      G2_Capture_Done
    mov     G2Mmio, eax
    or      G2Result[4], G2_ST_MMIO_MAPPED

    mov     edi, OFFSET32 G2First
    call    G2_Read_Snapshot
    mov     edi, OFFSET32 G2Second
    call    G2_Read_Snapshot
    or      G2Result[4], G2_ST_SNAPSHOT_TAKEN

    test    G2Flags, G2_WANT_GTT
    jz      short G2_Capture_Done
ifdef G2_TEST_945
    mov     eax, G2_IGD_ADDRESS + G2_CFG_GTTADR
    call    G2_Pci_Read
    and     eax, 0fffffff0h
    jz      short G2_Capture_Bad_Base
    mov     G2Result[28], eax
    VMMcall _MapPhysToLinear,<eax,G2_GTT_ENTRIES*4,0>
    cmp     eax, 0ffffffffh
    je      short G2_Capture_Done
else
    mov     eax, G2Base
    add     eax, G2_GTT_OFFSET
    mov     G2Result[28], eax
    mov     eax, G2Mmio
    add     eax, G2_GTT_OFFSET
endif
    mov     G2GttLinear, eax
    jmp     short G2_Capture_Done

G2_Capture_Bad_Base:
    or      G2Result[4], G2_ST_BASE_INVALID
G2_Capture_Done:
    popad
    ret
EndProc G2_Capture

BeginProc G2_Reset_Result
    pushad
    mov     edi, OFFSET32 G2Result + 4
    mov     ecx, G2_KEPT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     G2Mmio, eax
    mov     G2GttLinear, eax
    popad
    ret
EndProc G2_Reset_Result

BeginProc G2_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      G2_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      G2_Dioc_Ok
    cmp     ecx, G2_DIOC_CAPTURE
    jne     G2_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      G2_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, G2_IN_MIN_BYTES
    jb      G2_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      G2_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], G2_RESULT_DWORDS * 4
    jb      G2_Dioc_Copy_Fail

    call    G2_Reset_Result
    mov     eax, [ebp+G2_IN_BASE]
    mov     G2Base, eax
    mov     eax, [ebp+G2_IN_FLAGS]
    mov     G2Flags, eax
    call    G2_Accept_Offsets
    test    G2Result[4], G2_ST_OFFSETS_REFUSED
    jnz     short G2_Dioc_Copy_Out
    call    G2_Capture

G2_Dioc_Copy_Out:
    cld
    mov     esi, G2GttLinear
    test    esi, esi
    jz      short G2_Dioc_Copy_Kept
    mov     edi, [ebx.lpvOutBuffer]
    add     edi, G2_KEPT_DWORDS * 4
    mov     ecx, G2_GTT_ENTRIES
    rep     movsd
    mov     G2Result[24], G2_GTT_ENTRIES
    or      G2Result[4], G2_ST_GTT_READ
G2_Dioc_Copy_Kept:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 G2Result
    mov     ecx, G2_KEPT_DWORDS
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short G2_Dioc_Copy_Done
    mov     dword ptr [eax], G2_RESULT_DWORDS * 4
G2_Dioc_Copy_Done:
    popad
G2_Dioc_Ok:
    xor     eax, eax
    ret

G2_Dioc_Copy_Fail:
    popad
G2_Dioc_Fail:
    mov     eax, 1
    ret
EndProc G2_W32_DeviceIoControl

BeginProc G2_Dynamic_Init
    clc
    ret
EndProc G2_Dynamic_Init

BeginProc G2_Dynamic_Exit
    clc
    ret
EndProc G2_Dynamic_Exit

Begin_Control_Dispatch G2
    Control_Dispatch Sys_Dynamic_Device_Init, G2_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, G2_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, G2_W32_DeviceIoControl
End_Control_Dispatch G2

VxD_LOCKED_CODE_ENDS

end
