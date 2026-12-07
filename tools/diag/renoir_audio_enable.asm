; AMD Renoir/Cezanne (DCN 2.1) DP audio enable probe VxD.
;
; GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6,
; after docs\decisions\2026-12-02-cezanne-dp-audio-left-off.md showed the
; DP link live on one encoder with its audio packets, the DP audio DTO,
; AUDIO_ENABLED and the ELD all off. This VxD runs a caller's list of
; register operations, in order, with interrupts off: reads, and
; read-modify-writes ((old AND keep) OR set, then read back). The
; sequence itself lives in V9XRNAE.EXE (renoir_audio_enable_win32.c),
; which cites Linux for each step; this side only refuses anything
; outside the lists below.
;
; Accepted, through BAR5 (first 128 KiB mapped; device 1002:1638, 32-bit
; 128 KiB-aligned memory BAR5, as RNAU.VXD):
;   DCCG audio DTO registers 5ACh-5BFh: read and write;
;   for each of the five stream encoders (DIG0/DP0 offsets plus n * 400h,
;   n 0-4): the AFMT audio registers and DP_SEC_CNTL / _FRAMING4 /
;   _AUD_N / _TIMESTAMP, read and write; DIG_BE_CNTL, DIG_BE_EN_CNTL and
;   DP_VID_STREAM_CNTL, read only;
;   for audio endpoints 0-5, the indexed registers 54h
;   (AZALIA_F0_CODEC_PIN_CONTROL_HOT_PLUG_CONTROL) and 25h (_CHANNEL_SPEAKER,
;   which dce_audio.c dce_aud_az_configure writes), 36h, 57h and 58h
;   (_MULTICHANNEL_ENABLE, _ENABLE2, _MODE: the channel map Linux's
;   sound/pci/hda/patch_hdmi.c sets through the ATI vendor verbs 777h-789h),
;   3Ah-42h (_SINK_INFO0-8, the ELD's sink fields dce_aud_az_configure
;   writes), and 23h (pin sense, read only), through the endpoint's
;   INDEX/DATA pair;
;   the index is saved before and put back after each such operation.
; Offsets are Linux v6.12 dcn_2_1_0_offset.h plus renoir_ip_offset.h
; DCN_BASE, times four, as renoir_audio_probe.asm.
;
; Identity check before any operation: the codec vendor/device id at
; E318h must read 1002h in its high half (1002AA01 on M-VEYK4N).

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device RNAE, 1, 0, RE_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

RE_MAGIC                equ 45414e52h ; "RNAE"
RE_DIOC_RUN             equ 1
RE_VENDOR_ATI           equ 1002h
RE_DEVICE_CEZANNE       equ 1638h
RE_CFG_BAR5             equ 24h
RE_MMIO_BYTES           equ 00020000h
RE_BASE_ALIGN           equ 0001ffffh
RE_BAR_IO               equ 00000001h
RE_BAR_TYPE_MASK        equ 00000006h
RE_CODEC_VENDOR         equ 0e318h
RE_OP_MAX               equ 48

; Stream encoders: DIG0 at 154A0h, each next one 400h on (dcn_2_1_0_offset.h
; DIG1_DIG_FE_CNTL 158A0h; DP3_DP_SEC_CNTL 163ACh = 157ACh + 3 * 400h).
RE_ENC_FIRST            equ 154a0h
RE_ENC_STRIDE           equ 400h
RE_ENC_COUNT            equ 5

; Audio endpoints: INDEX at E118h, each next one 18h on, DATA after it.
RE_EP_COUNT             equ 6
RE_EP_INDEX0            equ 0e118h
RE_EP_STRIDE            equ 18h
RE_EP_DATA              equ 4
RE_IX_HOT_PLUG          equ 54h
RE_IX_CHANNEL_SPEAKER   equ 25h
RE_IX_MULTICHANNEL      equ 36h
RE_IX_MULTICHANNEL2     equ 57h
RE_IX_MULTICHANNEL_MODE equ 58h
RE_IX_SINK_INFO_FIRST   equ 3ah
RE_IX_SINK_INFO_LAST    equ 42h
RE_IX_PIN_SENSE         equ 23h

; Operation kinds.
RE_OP_READ              equ 0
RE_OP_RMW               equ 1
RE_OP_IX_READ           equ 2
RE_OP_IX_RMW            equ 3

; Status bits returned to the publisher.
RE_ST_ATI               equ 00000001h
RE_ST_BASE_INVALID      equ 00000002h
RE_ST_MMIO_MAPPED       equ 00000004h
RE_ST_IDENTITY_MATCH    equ 00000008h
RE_ST_OPS_REFUSED       equ 00000010h
RE_ST_OPS_RUN           equ 00000020h
RE_ST_BAR_64            equ 00000040h
RE_ST_NOT_CEZANNE       equ 00000080h
RE_ST_ADDRESS_INVALID   equ 00000100h

; Input from V9XRNAE.EXE: config, count, then count operations of five
; dwords: kind, offset (or endpoint), index, keep mask, set mask.
RE_IN_CONFIG            equ 0
RE_IN_COUNT             equ 4
RE_IN_OPS               equ 8
RE_IN_MIN_BYTES         equ 8
RE_OP_DWORDS            equ 5

; Output: header, then per operation before and after.
RE_HEADER_DWORDS        equ 8
RE_RESULT_DWORDS        equ (RE_HEADER_DWORDS + RE_OP_MAX * 2)

VxD_LOCKED_DATA_SEG

; Plain windows: start, limit (exclusive), writable.
REPlain label dword
    dd 0005ach, 0005c0h, 1  ; DCCG_AUDIO_DTO_SOURCE .. DCCG_AUDIO_DTO1_MODULE
    ; Linux's dcn10_init_hw writes 0 here to "power AFMT HDMI memory"
    ; (2026-12-06); ReBIOS leaves 6DB6D800h.
    dd 014e78h, 014e7ch, 1  ; DIO_MEM_PWR_CTRL
    ; SDMA0's microcode address port (sdma0_4_0 index 0 in SDMA0_BASE
    ; segment 1260h, times four), for one question (2026-12-06): does a
    ; write take, or has the PSP blocked direct loading? SDMA0 is halted
    ; (F32_CNTL 1); the address alone loads nothing (the DATA port beside
    ; it is not in this list).
    dd 004980h, 004984h, 1  ; SDMA0_UCODE_ADDR
RE_PLAIN_COUNT          equ 3

; Per-encoder windows at encoder 0's offsets: start, limit, writable.
REEncoder label dword
    dd 0154f0h, 0154f4h, 1  ; AFMT_AUDIO_PACKET_CONTROL2
    dd 015580h, 015584h, 1  ; AFMT_60958_0
    dd 0155a8h, 0155ach, 1  ; AFMT_AUDIO_PACKET_CONTROL
    dd 0155b0h, 0155b8h, 1  ; AFMT_INFOFRAME_CONTROL0, AFMT_AUDIO_SRC_CONTROL
    dd 0155bch, 0155c4h, 0  ; DIG_BE_CNTL, DIG_BE_EN_CNTL
    dd 015698h, 01569ch, 1  ; AFMT_CNTL
    dd 015730h, 015734h, 0  ; DP_VID_STREAM_CNTL
    dd 0157ach, 0157b0h, 1  ; DP_SEC_CNTL
    dd 0157c0h, 0157c4h, 1  ; DP_SEC_FRAMING4
    dd 0157c4h, 0157c8h, 1  ; DP_SEC_AUD_N
    dd 0157d4h, 0157d8h, 1  ; DP_SEC_TIMESTAMP
RE_ENCODER_COUNT        equ 11

REResult label dword
    dd RE_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR5 as read
    dd 0                        ; 04 operations run
    dd 0                        ; 05 codec vendor and device id
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first refused operation's number + 1
REBefore     dd RE_OP_MAX dup (0)
REAfter      dd RE_OP_MAX dup (0)
REOps        dd RE_OP_MAX * RE_OP_DWORDS dup (0)
RECount      dd 0
REConfig     dd 0
REMmio       dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc RE_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     REResult[24], eax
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
EndProc RE_Pci_Read

; ESI = window table, ECX = entries, EDX = offset, EBX = 1 if the operation
; writes. Returns CF clear if a window holds EDX and allows the access.
BeginProc RE_Window_Allowed
    push    ecx
    push    esi
RE_Window_Next:
    cmp     edx, [esi]
    jb      short RE_Window_Skip
    cmp     edx, [esi+4]
    jae     short RE_Window_Skip
    test    ebx, ebx
    jz      short RE_Window_Yes
    cmp     dword ptr [esi+8], 0
    jne     short RE_Window_Yes
RE_Window_Skip:
    add     esi, 12
    dec     ecx
    jnz     short RE_Window_Next
    pop     esi
    pop     ecx
    stc
    ret
RE_Window_Yes:
    pop     esi
    pop     ecx
    clc
    ret
EndProc RE_Window_Allowed

; EDI = one operation. Returns CF clear if it may run.
BeginProc RE_Op_Allowed
    pushad
    mov     eax, [edi]
    mov     edx, [edi+4]
    xor     ebx, ebx
    cmp     eax, RE_OP_RMW
    jne     short RE_Op_Kind_Read
    inc     ebx
RE_Op_Kind_Read:
    cmp     eax, RE_OP_RMW
    ja      short RE_Op_Indexed

    test    edx, 3
    jnz     RE_Op_No
    mov     esi, OFFSET32 REPlain
    mov     ecx, RE_PLAIN_COUNT
    call    RE_Window_Allowed
    jnc     short RE_Op_Yes
    cmp     edx, RE_ENC_FIRST
    jb      short RE_Op_No
    sub     edx, RE_ENC_FIRST
    cmp     edx, RE_ENC_STRIDE * RE_ENC_COUNT
    jae     short RE_Op_No
    and     edx, RE_ENC_STRIDE - 1
    add     edx, RE_ENC_FIRST
    mov     esi, OFFSET32 REEncoder
    mov     ecx, RE_ENCODER_COUNT
    call    RE_Window_Allowed
    jnc     short RE_Op_Yes
    jmp     short RE_Op_No

RE_Op_Indexed:
    cmp     eax, RE_OP_IX_RMW
    ja      short RE_Op_No
    cmp     edx, RE_EP_COUNT
    jae     short RE_Op_No
    mov     ecx, [edi+8]
    cmp     ecx, RE_IX_HOT_PLUG
    je      short RE_Op_Yes
    cmp     ecx, RE_IX_CHANNEL_SPEAKER
    je      short RE_Op_Yes
    cmp     ecx, RE_IX_MULTICHANNEL
    je      short RE_Op_Yes
    cmp     ecx, RE_IX_MULTICHANNEL2
    je      short RE_Op_Yes
    cmp     ecx, RE_IX_MULTICHANNEL_MODE
    je      short RE_Op_Yes
    cmp     ecx, RE_IX_SINK_INFO_FIRST
    jb      short RE_Op_Not_Sink
    cmp     ecx, RE_IX_SINK_INFO_LAST
    jbe     short RE_Op_Yes
RE_Op_Not_Sink:
    cmp     eax, RE_OP_IX_READ
    jne     short RE_Op_No
    cmp     ecx, RE_IX_PIN_SENSE
    je      short RE_Op_Yes
RE_Op_No:
    popad
    stc
    ret
RE_Op_Yes:
    popad
    clc
    ret
EndProc RE_Op_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the operation list,
; refusing all of it if any operation is outside the lists.
BeginProc RE_Accept_Ops
    pushad
    mov     RECount, 0
    sub     ecx, RE_IN_OPS
    mov     eax, [ebp+RE_IN_COUNT]
    cmp     eax, RE_OP_MAX
    ja      short RE_Accept_Refused
    imul    edx, eax, RE_OP_DWORDS * 4
    cmp     edx, ecx
    ja      short RE_Accept_Refused
    lea     esi, [ebp+RE_IN_OPS]
    mov     edi, OFFSET32 REOps
    mov     ecx, edx
    shr     ecx, 2
    cld
    rep     movsd
    mov     ecx, eax
    mov     edi, OFFSET32 REOps
    xor     edx, edx
    jecxz   short RE_Accept_Done
RE_Accept_Next:
    inc     edx
    call    RE_Op_Allowed
    jc      short RE_Accept_Refused_At
    add     edi, RE_OP_DWORDS * 4
    dec     ecx
    jnz     short RE_Accept_Next
RE_Accept_Done:
    mov     RECount, eax
    popad
    ret
RE_Accept_Refused_At:
    mov     REResult[28], edx
RE_Accept_Refused:
    or      REResult[4], RE_ST_OPS_REFUSED
    popad
    ret
EndProc RE_Accept_Ops

; Runs every accepted operation in order, interrupts off throughout.
BeginProc RE_Run_Ops
    pushad
    pushfd
    cli
    mov     ecx, RECount
    mov     edi, OFFSET32 REOps
    xor     ebx, ebx
    test    ecx, ecx
    jz      RE_Run_Done
RE_Run_Next:
    mov     esi, REMmio
    mov     eax, [edi]
    cmp     eax, RE_OP_RMW
    ja      short RE_Run_Indexed

    add     esi, [edi+4]
    mov     edx, [esi]
    mov     REBefore[ebx*4], edx
    cmp     eax, RE_OP_RMW
    jne     short RE_Run_Plain_Read
    and     edx, [edi+12]
    or      edx, [edi+16]
    mov     [esi], edx
RE_Run_Plain_Read:
    mov     edx, [esi]
    mov     REAfter[ebx*4], edx
    jmp     short RE_Run_Step

RE_Run_Indexed:
    push    ecx
    imul    ecx, [edi+4], RE_EP_STRIDE
    add     esi, ecx
    add     esi, RE_EP_INDEX0
    mov     ecx, [esi]
    mov     edx, [edi+8]
    mov     [esi], edx
    mov     edx, [esi+RE_EP_DATA]
    mov     REBefore[ebx*4], edx
    cmp     eax, RE_OP_IX_RMW
    jne     short RE_Run_Indexed_Read
    and     edx, [edi+12]
    or      edx, [edi+16]
    mov     [esi+RE_EP_DATA], edx
RE_Run_Indexed_Read:
    mov     edx, [esi+RE_EP_DATA]
    mov     REAfter[ebx*4], edx
    mov     [esi], ecx
    pop     ecx

RE_Run_Step:
    add     edi, RE_OP_DWORDS * 4
    inc     ebx
    dec     ecx
    jnz     RE_Run_Next
RE_Run_Done:
    mov     REResult[16], ebx
    popfd
    or      REResult[4], RE_ST_OPS_RUN
    popad
    ret
EndProc RE_Run_Ops

BeginProc RE_Capture
    pushad

    ; A configuration address: enable bit set, register field zero, and
    ; nothing in the reserved bits 30:24.
    mov     eax, REConfig
    test    eax, 80000000h
    jz      RE_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     RE_Capture_Bad_Address

    call    RE_Pci_Read
    mov     REResult[8], eax
    cmp     ax, RE_VENDOR_ATI
    jne     RE_Capture_Bad_Base
    or      REResult[4], RE_ST_ATI
    shr     eax, 16
    cmp     ax, RE_DEVICE_CEZANNE
    je      short RE_Capture_Check_Base
    or      REResult[4], RE_ST_NOT_CEZANNE
    jmp     RE_Capture_Done

RE_Capture_Check_Base:
    mov     eax, REConfig
    or      eax, RE_CFG_BAR5
    call    RE_Pci_Read
    mov     REResult[12], eax
    test    eax, RE_BAR_IO
    jnz     RE_Capture_Bad_Base
    test    eax, RE_BAR_TYPE_MASK
    jz      short RE_Capture_Low_Base
    or      REResult[4], RE_ST_BAR_64
    jmp     RE_Capture_Bad_Base

RE_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      RE_Capture_Bad_Base
    test    eax, RE_BASE_ALIGN
    jnz     RE_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,RE_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      RE_Capture_Done
    mov     REMmio, eax
    or      REResult[4], RE_ST_MMIO_MAPPED

    mov     edx, [eax+RE_CODEC_VENDOR]
    mov     REResult[20], edx
    shr     edx, 16
    cmp     dx, RE_VENDOR_ATI
    jne     short RE_Capture_Done
    or      REResult[4], RE_ST_IDENTITY_MATCH
    call    RE_Run_Ops
    jmp     short RE_Capture_Done

RE_Capture_Bad_Address:
    or      REResult[4], RE_ST_ADDRESS_INVALID
    jmp     short RE_Capture_Done
RE_Capture_Bad_Base:
    or      REResult[4], RE_ST_BASE_INVALID
RE_Capture_Done:
    popad
    ret
EndProc RE_Capture

BeginProc RE_Reset_Result
    pushad
    mov     edi, OFFSET32 REResult + 4
    mov     ecx, RE_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     REMmio, eax
    mov     RECount, eax
    popad
    ret
EndProc RE_Reset_Result

BeginProc RE_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      RE_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      RE_Dioc_Ok
    cmp     ecx, RE_DIOC_RUN
    jne     RE_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short RE_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, RE_IN_MIN_BYTES
    jb      short RE_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short RE_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], RE_RESULT_DWORDS * 4
    jb      short RE_Dioc_Copy_Fail

    call    RE_Reset_Result
    mov     eax, [ebp+RE_IN_CONFIG]
    mov     REConfig, eax
    call    RE_Accept_Ops
    test    REResult[4], RE_ST_OPS_REFUSED
    jnz     short RE_Dioc_Copy_Out
    call    RE_Capture

RE_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 REResult
    mov     ecx, RE_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short RE_Dioc_Copy_Done
    mov     dword ptr [eax], RE_RESULT_DWORDS * 4
RE_Dioc_Copy_Done:
    popad
RE_Dioc_Ok:
    xor     eax, eax
    ret

RE_Dioc_Copy_Fail:
    popad
RE_Dioc_Fail:
    mov     eax, 1
    ret
EndProc RE_W32_DeviceIoControl

BeginProc RE_Dynamic_Init
    clc
    ret
EndProc RE_Dynamic_Init

BeginProc RE_Dynamic_Exit
    clc
    ret
EndProc RE_Dynamic_Exit

Begin_Control_Dispatch RE
    Control_Dispatch Sys_Dynamic_Device_Init, RE_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, RE_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, RE_W32_DeviceIoControl
End_Control_Dispatch RE

VxD_LOCKED_CODE_ENDS

end
