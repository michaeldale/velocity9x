; AMD Renoir/Cezanne (DCN 2.1) overlay plane probe VxD.
;
; Phase 2 of docs\plans\ati-cezanne-dcn21-overlay.md: put a surface up on
; display pipe 1, above the desktop's pipe 0, outside DirectDraw. This VxD
; runs a caller's list of register operations, in order, with interrupts
; off: reads, read-modify-writes ((old AND keep) OR set), copies (the
; destination gets (source AND keep) OR set), and waits (poll until
; (value AND keep) = set, up to a count). The sequence itself lives in
; V9XOVL.EXE (cezanne_overlay_probe_win32.c), which cites Linux for each
; step; this side only refuses anything outside the windows below.
;
; Writes reach pipe 1 alone (HUBP1, HUBPREQ1, HUBPRET1, DPP1, MPCC1), the
; OPP 0 output mux, and OTG 0's master update lock. Pipe 0, the timing
; generator's own registers and the power gates are read only: a mistake
; can lose the overlay, not the desktop's own plane.
;
; Offsets: Linux v6.12 dcn_2_1_0_offset.h plus renoir_ip_offset.h DCN_BASE
; (12h, C0h, 34C0h), times four, as renoir_audio_probe.asm; named in
; docs\decisions\2026-12-20-cezanne-dcn21-overlay-sequence.md.
;
; Identity check before any operation: the codec vendor/device id at E318h
; must read 1002h in its high half (1002AA01 on M-VEYK4N), as RNAE.VXD.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device OVL, 1, 0, OV_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

OV_MAGIC                equ 4c56454fh ; "OEVL"
OV_DIOC_RUN             equ 1
OV_VENDOR_ATI           equ 1002h
OV_DEVICE_CEZANNE       equ 1638h
OV_CFG_BAR5             equ 24h
OV_MMIO_BYTES           equ 00020000h
OV_BASE_ALIGN           equ 0001ffffh
OV_BAR_IO               equ 00000001h
OV_BAR_TYPE_MASK        equ 00000006h
OV_CODEC_VENDOR         equ 0e318h
OV_OP_MAX               equ 192
; A wait's count is capped: each poll is one MMIO read, about a
; microsecond, so this bounds a wait near 50 ms with interrupts off.
OV_WAIT_MAX             equ 50000

; Operation kinds.
OV_OP_READ              equ 0
OV_OP_RMW               equ 1
OV_OP_COPY              equ 2
OV_OP_WAIT              equ 3

; Status bits returned to the publisher.
OV_ST_ATI               equ 00000001h
OV_ST_BASE_INVALID      equ 00000002h
OV_ST_MMIO_MAPPED       equ 00000004h
OV_ST_IDENTITY_MATCH    equ 00000008h
OV_ST_OPS_REFUSED       equ 00000010h
OV_ST_OPS_RUN           equ 00000020h
OV_ST_BAR_64            equ 00000040h
OV_ST_NOT_CEZANNE       equ 00000080h
OV_ST_ADDRESS_INVALID   equ 00000100h
OV_ST_WAIT_TIMED_OUT    equ 00000200h

; Input from V9XOVL.EXE: config, count, then count operations of five
; dwords: kind, offset, index (a copy's source, a wait's count), keep, set.
OV_IN_CONFIG            equ 0
OV_IN_COUNT             equ 4
OV_IN_OPS               equ 8
OV_IN_MIN_BYTES         equ 8
OV_OP_DWORDS            equ 5

; Output: header, then per operation before and after. A wait's before is
; the polls it took; a copy's before is the source as read.
OV_HEADER_DWORDS        equ 8
OV_RESULT_DWORDS        equ (OV_HEADER_DWORDS + OV_OP_MAX * 2)

VxD_LOCKED_DATA_SEG

; Windows: start, limit (exclusive), writable.
OVWindows label dword
    dd 000564h, 00056ch, 0  ; DPPCLK0_DTO_PARAM, DPPCLK1_DTO_PARAM
    dd 0005d8h, 0005dch, 0  ; DPPCLK_DTO_CTRL
    dd 00d500h, 00d520h, 0  ; DOMAIN0-3 PG_CONFIG, PG_STATUS
    dd 00ea94h, 00eae0h, 0  ; HUBP0
    dd 00eb1ch, 00ecb4h, 0  ; HUBPREQ0, HUBPRET0 control
    dd 00ee04h, 00ee50h, 1  ; HUBP1
    dd 00ee8ch, 00f024h, 1  ; HUBPREQ1, HUBPRET1 control
    dd 010614h, 01098ch, 0  ; DPP0: DPP_TOP0 .. CM0_CM_MEM_PWR_CTRL
    dd 010bc0h, 010f38h, 1  ; DPP1: DPP_TOP1 .. CM1_CM_MEM_PWR_CTRL
    dd 011cc4h, 011d00h, 0  ; MPCC0
    dd 011d30h, 011d6ch, 1  ; MPCC1
    dd 012114h, 012118h, 1  ; MPC_OUT0_MUX
    dd 01412ch, 014130h, 1  ; OTG0_OTG_MASTER_UPDATE_LOCK
    dd 014140h, 014144h, 0  ; OTG0_OTG_GLOBAL_CONTROL0
OV_WINDOW_COUNT         equ ($ - OVWindows) / 12

OVResult label dword
    dd OV_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR5 as read
    dd 0                        ; 04 operations run
    dd 0                        ; 05 codec vendor and device id
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first refused operation's number + 1
OVBefore     dd OV_OP_MAX dup (0)
OVAfter      dd OV_OP_MAX dup (0)
OVOps        dd OV_OP_MAX * OV_OP_DWORDS dup (0)
OVCount      dd 0
OVConfig     dd 0
OVMmio       dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc OV_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     OVResult[24], eax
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
EndProc OV_Pci_Read

; EDX = offset, EBX = 1 if the access writes. Returns CF clear if a window
; holds EDX, the offset is aligned, and the window allows the access.
BeginProc OV_Offset_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short OV_Offset_No
    mov     esi, OFFSET32 OVWindows
    mov     ecx, OV_WINDOW_COUNT
OV_Offset_Next:
    cmp     edx, [esi]
    jb      short OV_Offset_Skip
    cmp     edx, [esi+4]
    jae     short OV_Offset_Skip
    test    ebx, ebx
    jz      short OV_Offset_Yes
    cmp     dword ptr [esi+8], 0
    jne     short OV_Offset_Yes
OV_Offset_Skip:
    add     esi, 12
    dec     ecx
    jnz     short OV_Offset_Next
OV_Offset_No:
    pop     esi
    pop     ecx
    stc
    ret
OV_Offset_Yes:
    pop     esi
    pop     ecx
    clc
    ret
EndProc OV_Offset_Allowed

; EDI = one operation. Returns CF clear if it may run.
BeginProc OV_Op_Allowed
    pushad
    mov     eax, [edi]
    mov     edx, [edi+4]
    xor     ebx, ebx
    cmp     eax, OV_OP_READ
    je      short OV_Op_Check_Target
    cmp     eax, OV_OP_WAIT
    je      short OV_Op_Check_Wait
    cmp     eax, OV_OP_COPY
    ja      short OV_Op_No
    inc     ebx
    cmp     eax, OV_OP_COPY
    jne     short OV_Op_Check_Target

    ; A copy also reads its source.
    push    edx
    push    ebx
    mov     edx, [edi+8]
    xor     ebx, ebx
    call    OV_Offset_Allowed
    pop     ebx
    pop     edx
    jc      short OV_Op_No
    jmp     short OV_Op_Check_Target

OV_Op_Check_Wait:
    mov     ecx, [edi+8]
    jecxz   short OV_Op_No
    cmp     ecx, OV_WAIT_MAX
    ja      short OV_Op_No

OV_Op_Check_Target:
    call    OV_Offset_Allowed
    jc      short OV_Op_No
    popad
    clc
    ret
OV_Op_No:
    popad
    stc
    ret
EndProc OV_Op_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the operation list,
; refusing all of it if any operation is outside the windows.
BeginProc OV_Accept_Ops
    pushad
    mov     OVCount, 0
    sub     ecx, OV_IN_OPS
    mov     eax, [ebp+OV_IN_COUNT]
    cmp     eax, OV_OP_MAX
    ja      short OV_Accept_Refused
    imul    edx, eax, OV_OP_DWORDS * 4
    cmp     edx, ecx
    ja      short OV_Accept_Refused
    lea     esi, [ebp+OV_IN_OPS]
    mov     edi, OFFSET32 OVOps
    mov     ecx, edx
    shr     ecx, 2
    cld
    rep     movsd
    mov     ecx, eax
    mov     edi, OFFSET32 OVOps
    xor     edx, edx
    jecxz   short OV_Accept_Done
OV_Accept_Next:
    inc     edx
    call    OV_Op_Allowed
    jc      short OV_Accept_Refused_At
    add     edi, OV_OP_DWORDS * 4
    dec     ecx
    jnz     short OV_Accept_Next
OV_Accept_Done:
    mov     OVCount, eax
    popad
    ret
OV_Accept_Refused_At:
    mov     OVResult[28], edx
OV_Accept_Refused:
    or      OVResult[4], OV_ST_OPS_REFUSED
    popad
    ret
EndProc OV_Accept_Ops

; Runs every accepted operation in order, interrupts off throughout. A
; wait that runs out records OV_ST_WAIT_TIMED_OUT and the list goes on:
; the caller's lists end with the unlock, which must still happen.
BeginProc OV_Run_Ops
    pushad
    pushfd
    cli
    mov     ecx, OVCount
    mov     edi, OFFSET32 OVOps
    xor     ebx, ebx
    test    ecx, ecx
    jz      OV_Run_Done
OV_Run_Next:
    mov     esi, OVMmio
    add     esi, [edi+4]
    mov     eax, [edi]
    cmp     eax, OV_OP_COPY
    je      short OV_Run_Copy
    cmp     eax, OV_OP_WAIT
    je      short OV_Run_Wait

    mov     edx, [esi]
    mov     OVBefore[ebx*4], edx
    cmp     eax, OV_OP_RMW
    jne     short OV_Run_Read_Back
    and     edx, [edi+12]
    or      edx, [edi+16]
    mov     [esi], edx
    jmp     short OV_Run_Read_Back

OV_Run_Copy:
    mov     edx, OVMmio
    add     edx, [edi+8]
    mov     edx, [edx]
    mov     OVBefore[ebx*4], edx
    and     edx, [edi+12]
    or      edx, [edi+16]
    mov     [esi], edx
    jmp     short OV_Run_Read_Back

OV_Run_Wait:
    push    ecx
    xor     ecx, ecx
OV_Run_Wait_Poll:
    inc     ecx
    mov     edx, [esi]
    and     edx, [edi+12]
    cmp     edx, [edi+16]
    je      short OV_Run_Wait_Met
    cmp     ecx, [edi+8]
    jb      short OV_Run_Wait_Poll
    or      OVResult[4], OV_ST_WAIT_TIMED_OUT
OV_Run_Wait_Met:
    mov     OVBefore[ebx*4], ecx
    pop     ecx

OV_Run_Read_Back:
    mov     edx, [esi]
    mov     OVAfter[ebx*4], edx
    add     edi, OV_OP_DWORDS * 4
    inc     ebx
    dec     ecx
    jnz     OV_Run_Next
OV_Run_Done:
    mov     OVResult[16], ebx
    popfd
    or      OVResult[4], OV_ST_OPS_RUN
    popad
    ret
EndProc OV_Run_Ops

BeginProc OV_Capture
    pushad

    ; A configuration address: enable bit set, register field zero, and
    ; nothing in the reserved bits 30:24.
    mov     eax, OVConfig
    test    eax, 80000000h
    jz      OV_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     OV_Capture_Bad_Address

    call    OV_Pci_Read
    mov     OVResult[8], eax
    cmp     ax, OV_VENDOR_ATI
    jne     OV_Capture_Bad_Base
    or      OVResult[4], OV_ST_ATI
    shr     eax, 16
    cmp     ax, OV_DEVICE_CEZANNE
    je      short OV_Capture_Check_Base
    or      OVResult[4], OV_ST_NOT_CEZANNE
    jmp     OV_Capture_Done

OV_Capture_Check_Base:
    mov     eax, OVConfig
    or      eax, OV_CFG_BAR5
    call    OV_Pci_Read
    mov     OVResult[12], eax
    test    eax, OV_BAR_IO
    jnz     OV_Capture_Bad_Base
    test    eax, OV_BAR_TYPE_MASK
    jz      short OV_Capture_Low_Base
    or      OVResult[4], OV_ST_BAR_64
    jmp     OV_Capture_Bad_Base

OV_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      OV_Capture_Bad_Base
    test    eax, OV_BASE_ALIGN
    jnz     OV_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,OV_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      OV_Capture_Done
    mov     OVMmio, eax
    or      OVResult[4], OV_ST_MMIO_MAPPED

    mov     edx, [eax+OV_CODEC_VENDOR]
    mov     OVResult[20], edx
    shr     edx, 16
    cmp     dx, OV_VENDOR_ATI
    jne     short OV_Capture_Done
    or      OVResult[4], OV_ST_IDENTITY_MATCH
    call    OV_Run_Ops
    jmp     short OV_Capture_Done

OV_Capture_Bad_Address:
    or      OVResult[4], OV_ST_ADDRESS_INVALID
    jmp     short OV_Capture_Done
OV_Capture_Bad_Base:
    or      OVResult[4], OV_ST_BASE_INVALID
OV_Capture_Done:
    popad
    ret
EndProc OV_Capture

BeginProc OV_Reset_Result
    pushad
    mov     edi, OFFSET32 OVResult + 4
    mov     ecx, OV_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     OVMmio, eax
    mov     OVCount, eax
    popad
    ret
EndProc OV_Reset_Result

BeginProc OV_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      OV_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      OV_Dioc_Ok
    cmp     ecx, OV_DIOC_RUN
    jne     OV_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short OV_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, OV_IN_MIN_BYTES
    jb      short OV_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short OV_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], OV_RESULT_DWORDS * 4
    jb      short OV_Dioc_Copy_Fail

    call    OV_Reset_Result
    mov     eax, [ebp+OV_IN_CONFIG]
    mov     OVConfig, eax
    call    OV_Accept_Ops
    test    OVResult[4], OV_ST_OPS_REFUSED
    jnz     short OV_Dioc_Copy_Out
    call    OV_Capture

OV_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 OVResult
    mov     ecx, OV_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short OV_Dioc_Copy_Done
    mov     dword ptr [eax], OV_RESULT_DWORDS * 4
OV_Dioc_Copy_Done:
    popad
OV_Dioc_Ok:
    xor     eax, eax
    ret

OV_Dioc_Copy_Fail:
    popad
OV_Dioc_Fail:
    mov     eax, 1
    ret
EndProc OV_W32_DeviceIoControl

BeginProc OV_Dynamic_Init
    clc
    ret
EndProc OV_Dynamic_Init

BeginProc OV_Dynamic_Exit
    clc
    ret
EndProc OV_Dynamic_Exit

Begin_Control_Dispatch OV
    Control_Dispatch Sys_Dynamic_Device_Init, OV_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, OV_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, OV_W32_DeviceIoControl
End_Control_Dispatch OV

VxD_LOCKED_CODE_ENDS

end
