; AMD Evergreen (Radeon HD 5450, Cedar) HDMI audio enable probe VxD.
;
; docs\plans\display-audio-hdmi-dp.md Phase 0, after
; docs\decisions\2026-12-02-hd5450-wdmhda-26d-silent.md showed the VBIOS
; mode set leaving DIG3's HDMI packets, the audio DTO and the azalia pin
; all off. This VxD runs a caller's list of register operations, in order,
; with interrupts off: reads, and read-modify-writes ((old AND keep) OR
; set, then read back). The sequence itself lives in V9XEGAE.EXE
; (evergreen_audio_enable_win32.c), which cites Linux for each step; this
; side only refuses anything outside the windows below, the whole list at
; once, before anything is written.
;
; Accepted, through BAR2 (first 128 KiB mapped; device 1002:68F9 only, a
; 128 KiB-aligned memory BAR below 4 GiB, as EGMM.VXD):
;   DCCG audio DTOs 5ACh-5B7h, 5BCh-5C7h, 5CCh (not the LOAD registers);
;   the azalia pin registers DCE4 keeps as plain MMIO: AZ_HOT_PLUG_CONTROL
;   5E78h, _CHANNEL_SPEAKER 5F78h, the audio descriptors 5F84h-5FBBh,
;   _RESPONSE_LIPSYNC 5FE8h;
;   for each of the six DIG encoders (offsets 0, C00h, 9800h, A400h,
;   B000h, BC00h from DIG0): HDMI_CONTROL, HDMI_AUDIO_PACKET_CONTROL ..
;   HDMI_GENERIC_PACKET_CONTROL, HDMI_GC, AFMT_AUDIO_PACKET_CONTROL2,
;   AFMT_AVI_INFO0-3, HDMI_ACR_32_0 .. HDMI_ACR_48_1, AFMT_AUDIO_INFO0/1,
;   AFMT_60958_0-2, AFMT_RAMP_CONTROL0-3 (the formatter's test-signal
;   generator), AFMT_AUDIO_PACKET_CONTROL, AFMT_VBI_PACKET_CONTROL,
;   AFMT_INFOFRAME_CONTROL0, and the encoder-mode registers the VBIOS's
;   DIGxEncoderControl (table 4) writes when it sets up HDMI rather than
;   DVI, found by running that table in docs\probe\oland-clocks-2026-11-18\
;   atom_sim.py against this card's ROM: DIG_FE_CNTL (mode in bits 14:12,
;   DIG_START bit 10), DIG_CLOCK_PATTERN, TMDS_CNTL, TMDS_CTL_BITS (names
;   from amdgpu dce_6_0_d.h): read and write; HDMI_STATUS,
;   HDMI_ACR_STATUS_0/1 and AFMT_STATUS: read only (status bits that
;   clear on a written 1 are never written);
;   CRTC0's CRTC_H_TOTAL (6E00h), CRTC_V_TOTAL (6E1Ch) and CRTC_CONTROL
;   (6E70h): read only.
; Offsets are Linux radeon's evergreend.h and evergreen_reg.h (in
; build\external\evergreen\linux-radeon\); the CRTC totals are amdgpu's
; dce_6_0_d.h, whose DCE6 layout matches DCE4 at every register both name.
;
; Identity check before any operation: CONFIG_MEMSIZE (5428h) must be
; non-zero and at most 4096 MiB, as EGMM.VXD checks it.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device EGAE, 1, 0, EA_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

EA_MAGIC                equ 45414745h ; "EGAE"
EA_DIOC_RUN             equ 1
EA_VENDOR_ATI           equ 1002h
EA_DEVICE_CEDAR         equ 68f9h
EA_CFG_BAR2             equ 18h
EA_CFG_BAR2_HIGH        equ 1ch
EA_MMIO_BYTES           equ 00020000h
EA_BASE_ALIGN           equ 0001ffffh
EA_BAR_IO               equ 00000001h
EA_BAR_TYPE_MASK        equ 00000006h
EA_BAR_TYPE_64          equ 00000004h
EA_CONFIG_MEMSIZE       equ 5428h
EA_MEMSIZE_MAX_MIB      equ 4096
EA_OP_MAX               equ 64
EA_DIG_COUNT            equ 6

; Operation kinds.
EA_OP_READ              equ 0
EA_OP_RMW               equ 1

; Status bits returned to the publisher.
EA_ST_ATI               equ 00000001h
EA_ST_BASE_INVALID      equ 00000002h
EA_ST_MMIO_MAPPED       equ 00000004h
EA_ST_IDENTITY_MATCH    equ 00000008h
EA_ST_OPS_REFUSED       equ 00000010h
EA_ST_OPS_RUN           equ 00000020h
EA_ST_BAR_64            equ 00000040h
EA_ST_NOT_CEDAR         equ 00000080h
EA_ST_ADDRESS_INVALID   equ 00000100h
EA_ST_BAR_ABOVE_4G      equ 00000200h

; Input from V9XEGAE.EXE: config, count, then count operations of four
; dwords: kind, offset, keep mask, set mask.
EA_IN_CONFIG            equ 0
EA_IN_COUNT             equ 4
EA_IN_OPS               equ 8
EA_IN_MIN_BYTES         equ 8
EA_OP_DWORDS            equ 4

; Output: header, then per operation before and after.
EA_HEADER_DWORDS        equ 8
EA_RESULT_DWORDS        equ (EA_HEADER_DWORDS + EA_OP_MAX * 2)

VxD_LOCKED_DATA_SEG

; Plain windows: start, limit (exclusive), writable.
EAPlain label dword
    dd 05ach, 05b8h, 1      ; DCCG_AUDIO_DTO_SOURCE, DTO0_PHASE, DTO0_MODULE
    dd 05bch, 05c8h, 1      ; DCCG_AUDIO_DTO0_CNTL, DTO1_PHASE, DTO1_MODULE
    dd 05cch, 05d0h, 1      ; DCCG_AUDIO_DTO1_CNTL
    dd 5e78h, 5e7ch, 1      ; AZ_HOT_PLUG_CONTROL
    dd 5f78h, 5f7ch, 1      ; AZ_F0_CODEC_PIN0_CONTROL_CHANNEL_SPEAKER
    dd 5f84h, 5fbch, 1      ; AZ_F0_CODEC_PIN0_CONTROL_AUDIO_DESCRIPTOR0-13
    dd 5fe8h, 5fech, 1      ; AZ_F0_CODEC_PIN0_CONTROL_RESPONSE_LIPSYNC
    dd 6e00h, 6e04h, 0      ; CRTC0 CRTC_H_TOTAL
    dd 6e1ch, 6e20h, 0      ; CRTC0 CRTC_V_TOTAL
    dd 6e70h, 6e74h, 0      ; CRTC0 CRTC_CONTROL
    dd 6e04h, 6e08h, 0      ; CRTC0 CRTC_H_BLANK_START_END
    dd 6e34h, 6e38h, 0      ; CRTC0 CRTC_V_BLANK_START_END
    dd 6e98h, 6e9ch, 0      ; CRTC0 CRTC_STATUS_FRAME_COUNT
    dd 0400h, 0500h, 0      ; pixel PLLs (r500_reg.h's AVIVO P1PLL/P2PLL block)
EA_PLAIN_COUNT          equ 14

; Per-encoder windows at DIG0's offsets: start, limit, writable.
EAEncoder label dword
    dd 7000h, 7004h, 1      ; DIG_FE_CNTL (DCE4 keeps the encoder mode here)
    dd 700ch, 7010h, 1      ; DIG_CLOCK_PATTERN
    dd 7030h, 7034h, 1      ; HDMI_CONTROL
    dd 7034h, 7038h, 0      ; HDMI_STATUS
    dd 7038h, 7050h, 1      ; HDMI_AUDIO_PACKET_CONTROL .. GENERIC_PACKET_CONTROL
    dd 7058h, 7060h, 1      ; HDMI_GC, AFMT_AUDIO_PACKET_CONTROL2
    dd 7084h, 7094h, 1      ; AFMT_AVI_INFO0-3
    dd 70dch, 70f4h, 1      ; HDMI_ACR_32_0 .. HDMI_ACR_48_1
    dd 70f4h, 70fch, 0      ; HDMI_ACR_STATUS_0/1
    dd 70fch, 710ch, 1      ; AFMT_AUDIO_INFO0/1, AFMT_60958_0/1
    dd 7110h, 7120h, 1      ; AFMT_RAMP_CONTROL0-3 (the test generator)
    dd 7120h, 7124h, 1      ; AFMT_60958_2
    dd 7128h, 712ch, 0      ; AFMT_STATUS
    dd 712ch, 7138h, 1      ; AFMT_AUDIO_PACKET_CONTROL .. AFMT_INFOFRAME_CONTROL0
    dd 71f0h, 71f4h, 1      ; TMDS_CNTL
    dd 720ch, 7210h, 1      ; TMDS_CTL_BITS
EA_ENCODER_COUNT        equ 16

; The DIG blocks' offsets from DIG0 (evergreen_reg.h NI_DIG0-5).
EADigOffsets label dword
    dd 00000h, 00c00h, 09800h, 0a400h, 0b000h, 0bc00h

EAResult label dword
    dd EA_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR2 as read
    dd 0                        ; 04 operations run
    dd 0                        ; 05 CONFIG_MEMSIZE through the BAR
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first refused operation's number + 1
EABefore     dd EA_OP_MAX dup (0)
EAAfter      dd EA_OP_MAX dup (0)
EAOps        dd EA_OP_MAX * EA_OP_DWORDS dup (0)
EACount      dd 0
EAConfig     dd 0
EAMmio       dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc EA_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     EAResult[24], eax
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
EndProc EA_Pci_Read

; ESI = window table, ECX = entries, EDX = offset, EBX = 1 if the operation
; writes. Returns CF clear if a window holds EDX and allows the access.
BeginProc EA_Window_Allowed
    push    ecx
    push    esi
EA_Window_Next:
    cmp     edx, [esi]
    jb      short EA_Window_Skip
    cmp     edx, [esi+4]
    jae     short EA_Window_Skip
    test    ebx, ebx
    jz      short EA_Window_Yes
    cmp     dword ptr [esi+8], 0
    jne     short EA_Window_Yes
EA_Window_Skip:
    add     esi, 12
    dec     ecx
    jnz     short EA_Window_Next
    pop     esi
    pop     ecx
    stc
    ret
EA_Window_Yes:
    pop     esi
    pop     ecx
    clc
    ret
EndProc EA_Window_Allowed

; EDI = one operation. Returns CF clear if it may run: a plain window, or
; one DIG's window once that DIG's offset is taken off.
BeginProc EA_Op_Allowed
    pushad
    mov     eax, [edi]
    mov     edx, [edi+4]
    cmp     eax, EA_OP_RMW
    ja      short EA_Op_No
    mov     ebx, eax
    test    edx, 3
    jnz     short EA_Op_No
    mov     esi, OFFSET32 EAPlain
    mov     ecx, EA_PLAIN_COUNT
    call    EA_Window_Allowed
    jnc     short EA_Op_Yes
    mov     ebp, OFFSET32 EADigOffsets
    mov     eax, EA_DIG_COUNT
EA_Op_Dig_Next:
    push    edx
    sub     edx, [ebp]
    jb      short EA_Op_Dig_Skip
    mov     esi, OFFSET32 EAEncoder
    mov     ecx, EA_ENCODER_COUNT
    call    EA_Window_Allowed
    jnc     short EA_Op_Dig_Yes
EA_Op_Dig_Skip:
    pop     edx
    add     ebp, 4
    dec     eax
    jnz     short EA_Op_Dig_Next
EA_Op_No:
    popad
    stc
    ret
EA_Op_Dig_Yes:
    pop     edx
EA_Op_Yes:
    popad
    clc
    ret
EndProc EA_Op_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the operation list,
; refusing all of it if any operation is outside the windows.
BeginProc EA_Accept_Ops
    pushad
    mov     EACount, 0
    sub     ecx, EA_IN_OPS
    mov     eax, [ebp+EA_IN_COUNT]
    cmp     eax, EA_OP_MAX
    ja      short EA_Accept_Refused
    imul    edx, eax, EA_OP_DWORDS * 4
    cmp     edx, ecx
    ja      short EA_Accept_Refused
    lea     esi, [ebp+EA_IN_OPS]
    mov     edi, OFFSET32 EAOps
    mov     ecx, edx
    shr     ecx, 2
    cld
    rep     movsd
    mov     ecx, eax
    mov     edi, OFFSET32 EAOps
    xor     edx, edx
    jecxz   short EA_Accept_Done
EA_Accept_Next:
    inc     edx
    call    EA_Op_Allowed
    jc      short EA_Accept_Refused_At
    add     edi, EA_OP_DWORDS * 4
    dec     ecx
    jnz     short EA_Accept_Next
EA_Accept_Done:
    mov     EACount, eax
    popad
    ret
EA_Accept_Refused_At:
    mov     EAResult[28], edx
EA_Accept_Refused:
    or      EAResult[4], EA_ST_OPS_REFUSED
    popad
    ret
EndProc EA_Accept_Ops

; Runs every accepted operation in order, interrupts off throughout.
BeginProc EA_Run_Ops
    pushad
    pushfd
    cli
    mov     ecx, EACount
    mov     edi, OFFSET32 EAOps
    xor     ebx, ebx
    test    ecx, ecx
    jz      short EA_Run_Done
EA_Run_Next:
    mov     esi, EAMmio
    add     esi, [edi+4]
    mov     edx, [esi]
    mov     EABefore[ebx*4], edx
    cmp     dword ptr [edi], EA_OP_RMW
    jne     short EA_Run_Read
    and     edx, [edi+8]
    or      edx, [edi+12]
    mov     [esi], edx
EA_Run_Read:
    mov     edx, [esi]
    mov     EAAfter[ebx*4], edx
    add     edi, EA_OP_DWORDS * 4
    inc     ebx
    dec     ecx
    jnz     short EA_Run_Next
EA_Run_Done:
    mov     EAResult[16], ebx
    popfd
    or      EAResult[4], EA_ST_OPS_RUN
    popad
    ret
EndProc EA_Run_Ops

BeginProc EA_Capture
    pushad

    ; A configuration address: enable bit set, register field zero, and
    ; nothing in the reserved bits 30:24.
    mov     eax, EAConfig
    test    eax, 80000000h
    jz      EA_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     EA_Capture_Bad_Address

    call    EA_Pci_Read
    mov     EAResult[8], eax
    cmp     ax, EA_VENDOR_ATI
    jne     EA_Capture_Bad_Base
    or      EAResult[4], EA_ST_ATI
    shr     eax, 16
    cmp     ax, EA_DEVICE_CEDAR
    je      short EA_Capture_Check_Base
    or      EAResult[4], EA_ST_NOT_CEDAR
    jmp     EA_Capture_Done

EA_Capture_Check_Base:
    mov     eax, EAConfig
    or      eax, EA_CFG_BAR2
    call    EA_Pci_Read
    mov     EAResult[12], eax
    test    eax, EA_BAR_IO
    jnz     EA_Capture_Bad_Base
    mov     edx, eax
    and     edx, EA_BAR_TYPE_MASK
    cmp     edx, EA_BAR_TYPE_64
    jne     short EA_Capture_Low_Base

    ; A 64-bit BAR: its high half must be zero.
    or      EAResult[4], EA_ST_BAR_64
    push    eax
    mov     eax, EAConfig
    or      eax, EA_CFG_BAR2_HIGH
    call    EA_Pci_Read
    test    eax, eax
    pop     eax
    jz      short EA_Capture_Low_Base
    or      EAResult[4], EA_ST_BAR_ABOVE_4G
    jmp     EA_Capture_Bad_Base

EA_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      EA_Capture_Bad_Base
    test    eax, EA_BASE_ALIGN
    jnz     EA_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,EA_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      EA_Capture_Done
    mov     EAMmio, eax
    or      EAResult[4], EA_ST_MMIO_MAPPED

    mov     edx, [eax+EA_CONFIG_MEMSIZE]
    mov     EAResult[20], edx
    test    edx, edx
    jz      short EA_Capture_Done
    cmp     edx, EA_MEMSIZE_MAX_MIB
    ja      short EA_Capture_Done
    or      EAResult[4], EA_ST_IDENTITY_MATCH
    call    EA_Run_Ops
    jmp     short EA_Capture_Done

EA_Capture_Bad_Address:
    or      EAResult[4], EA_ST_ADDRESS_INVALID
    jmp     short EA_Capture_Done
EA_Capture_Bad_Base:
    or      EAResult[4], EA_ST_BASE_INVALID
EA_Capture_Done:
    popad
    ret
EndProc EA_Capture

BeginProc EA_Reset_Result
    pushad
    mov     edi, OFFSET32 EAResult + 4
    mov     ecx, EA_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     EAMmio, eax
    mov     EACount, eax
    popad
    ret
EndProc EA_Reset_Result

BeginProc EA_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      EA_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      EA_Dioc_Ok
    cmp     ecx, EA_DIOC_RUN
    jne     EA_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short EA_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, EA_IN_MIN_BYTES
    jb      short EA_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short EA_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], EA_RESULT_DWORDS * 4
    jb      short EA_Dioc_Copy_Fail

    call    EA_Reset_Result
    mov     eax, [ebp+EA_IN_CONFIG]
    mov     EAConfig, eax
    call    EA_Accept_Ops
    test    EAResult[4], EA_ST_OPS_REFUSED
    jnz     short EA_Dioc_Copy_Out
    call    EA_Capture

EA_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 EAResult
    mov     ecx, EA_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short EA_Dioc_Copy_Done
    mov     dword ptr [eax], EA_RESULT_DWORDS * 4
EA_Dioc_Copy_Done:
    popad
EA_Dioc_Ok:
    xor     eax, eax
    ret

EA_Dioc_Copy_Fail:
    popad
EA_Dioc_Fail:
    mov     eax, 1
    ret
EndProc EA_W32_DeviceIoControl

BeginProc EA_Dynamic_Init
    clc
    ret
EndProc EA_Dynamic_Init

BeginProc EA_Dynamic_Exit
    clc
    ret
EndProc EA_Dynamic_Exit

Begin_Control_Dispatch EA
    Control_Dispatch Sys_Dynamic_Device_Init, EA_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, EA_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, EA_W32_DeviceIoControl
End_Control_Dispatch EA

VxD_LOCKED_CODE_ENDS

end
