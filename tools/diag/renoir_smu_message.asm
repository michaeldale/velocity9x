; AMD Renoir/Cezanne VBIOS SMU message VxD (RNSM).
;
; GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6. Linux
; sends the SMU message UpdatePmeRestore before the first audio stream on
; Renoir (dc/clk_mgr/dcn21/rn_clk_mgr_vbios_smu.c rn_vbios_smu_enable_pme_wa,
; called from dce110_hwseq.c dce110_enable_audio_stream through
; clk_mgr->funcs->enable_pme_wa, "to wake AZ from D3"). Under Windows 98
; nothing sends it. This sends one VBIOS SMU message and returns the
; response.
;
; Protocol, as rn_vbios_smu_send_msg_with_param: wait for the response
; register (MP1_SMN_C2PMSG_91) to be non-zero, write it 0, write the
; parameter (C2PMSG_83), write the message id (C2PMSG_67), wait for the
; response again; the result is the response and C2PMSG_83 read back.
; Offsets: mp_12_0_0_offset.h C2PMSG_67 283h, _83 293h, _91 29Bh, base
; index 0, through MP0_BASE segment 0 (16000h, renoir_ip_offset.h; Linux's
; REG() in that file uses MP0_BASE), times four: 58A0Ch, 58A4Ch, 58A6Ch in
; BAR5. Not checked against an AMD document.
;
; Accepted messages only: 1 TestMessage, 2 GetSmuVersion, 0Eh
; UpdatePmeRestore, each with parameter 0 (the value Linux sends for
; UpdatePmeRestore).
;
; Mailbox 1 is the driver's (PPSMC) mailbox instead, for the Cezanne PSP
; plan's SDMA0 power-up: renoir_ppt.c sets msg_reg C2PMSG_66 (282h),
; param_reg C2PMSG_82 (292h), resp_reg C2PMSG_90 (29Ah), so 58A08h,
; 58A48h, 58A68h in BAR5; smu_cmn.c's protocol is the same as above
; (response 1 = PPSMC_Result_OK). Accepted there: 1 TestMessage, 2
; GetSmuVersion, 0Eh PowerUpSdma (smu_v12_0_ppsmc.h; sent with no
; parameter by smu_v12_0_powergate_sdma, which sdma_v4_0_hw_init calls on
; an APU before the start sequence), 08h DisableGfxOff (smu_v12_0's
; gfx_off_control(false), which Linux's GFXOFF request count holds in
; force from init until the driver allows it), parameter 0.
;
; If the response register is still 0 (busy) after the
; bounded first wait, nothing is written. Device 1002:1638, BAR5 32-bit,
; 512 KiB aligned, mapped 512 KiB; identity check as RNAU.VXD (codec id
; at E318h reads 1002h in its high half).

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device RNSM, 1, 0, SM_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

SM_MAGIC                equ 4d534e52h ; "RNSM"
SM_DIOC_SEND            equ 1
SM_VENDOR_ATI           equ 1002h
SM_DEVICE_CEZANNE       equ 1638h
SM_CFG_BAR5             equ 24h
SM_MMIO_BYTES           equ 00080000h
SM_BASE_ALIGN           equ 0007ffffh
SM_BAR_IO               equ 00000001h
SM_BAR_TYPE_MASK        equ 00000006h
SM_CODEC_VENDOR         equ 0e318h
SM_C2PMSG_67            equ 58a0ch      ; message id
SM_C2PMSG_83            equ 58a4ch      ; parameter / result
SM_C2PMSG_91            equ 58a6ch      ; response
SM_C2PMSG_66            equ 58a08h      ; driver mailbox: message id
SM_C2PMSG_82            equ 58a48h      ; driver mailbox: parameter
SM_C2PMSG_90            equ 58a68h      ; driver mailbox: response
SM_POLL_MAX             equ 4000000
SM_MSG_TEST             equ 1
SM_MSG_VERSION          equ 2
SM_MSG_PME_RESTORE      equ 0eh         ; VBIOS mailbox
SM_MSG_POWER_UP_SDMA    equ 0eh         ; driver mailbox
SM_MSG_DISABLE_GFXOFF   equ 08h         ; driver mailbox
SM_MAILBOX_VBIOS        equ 0
SM_MAILBOX_DRIVER       equ 1

; Status bits returned to the publisher.
SM_ST_ATI               equ 00000001h
SM_ST_BASE_INVALID      equ 00000002h
SM_ST_MMIO_MAPPED       equ 00000004h
SM_ST_IDENTITY_MATCH    equ 00000008h
SM_ST_MSG_REFUSED       equ 00000010h
SM_ST_SENT              equ 00000020h
SM_ST_BAR_64            equ 00000040h
SM_ST_NOT_CEZANNE       equ 00000080h
SM_ST_ADDRESS_INVALID   equ 00000100h
SM_ST_BUSY_BEFORE       equ 00000200h
SM_ST_TIMEOUT           equ 00000400h

; Input: configuration address, message id, mailbox.
SM_IN_CONFIG            equ 0
SM_IN_MSG               equ 4
SM_IN_MAILBOX           equ 8
SM_IN_BYTES             equ 12

; Output, in dwords. Must match struct v9x_rnsm_result in
; renoir_smu_message_win32.c.
SM_RESULT_DWORDS        equ 12

VxD_LOCKED_DATA_SEG
SMResult label dword
    dd SM_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR5 as read
    dd 0                        ; 04 codec id through the BAR
    dd 0                        ; 05 0CF8h found and restored
    dd 0                        ; 06 message sent
    dd 0                        ; 07 response before
    dd 0                        ; 08 parameter register before
    dd 0                        ; 09 response after
    dd 0                        ; 10 parameter register after
    dd 0                        ; 11 polls used waiting for the response
SMConfig     dd 0
SMMsg        dd 0
SMMailbox    dd 0
SMMmio       dd 0
SMMsgReg     dd SM_C2PMSG_67
SMParamReg   dd SM_C2PMSG_83
SMRespReg    dd SM_C2PMSG_91
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc SM_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     SMResult[20], eax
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
EndProc SM_Pci_Read

; The message exchange on the mailbox in SMMsgReg/SMParamReg/SMRespReg.
BeginProc SM_Send
    pushad
    mov     esi, SMMmio
    mov     ebx, esi
    add     ebx, SMRespReg              ; EBX = response register
    mov     edi, esi
    add     edi, SMParamReg             ; EDI = parameter register
    add     esi, SMMsgReg               ; ESI = message register
    mov     eax, [ebx]
    mov     SMResult[28], eax
    mov     eax, [edi]
    mov     SMResult[32], eax

    ; Wait for the SMU to be idle (response non-zero).
    mov     ecx, SM_POLL_MAX
SM_Send_Wait_Idle:
    cmp     dword ptr [ebx], 0
    jne     short SM_Send_Idle
    dec     ecx
    jnz     short SM_Send_Wait_Idle
    or      SMResult[4], SM_ST_BUSY_BEFORE
    jmp     short SM_Send_Done

SM_Send_Idle:
    mov     dword ptr [ebx], 0
    mov     dword ptr [edi], 0
    mov     eax, SMMsg
    mov     [esi], eax
    mov     SMResult[24], eax
    or      SMResult[4], SM_ST_SENT

    xor     edx, edx
    mov     ecx, SM_POLL_MAX
SM_Send_Wait_Result:
    inc     edx
    mov     eax, [ebx]
    test    eax, eax
    jnz     short SM_Send_Got
    dec     ecx
    jnz     short SM_Send_Wait_Result
    or      SMResult[4], SM_ST_TIMEOUT
SM_Send_Got:
    mov     SMResult[36], eax
    mov     SMResult[44], edx
    mov     eax, [edi]
    mov     SMResult[40], eax
SM_Send_Done:
    popad
    ret
EndProc SM_Send

BeginProc SM_Capture
    pushad

    ; Pick the mailbox; on each, only its accepted messages.
    mov     eax, SMMsg
    cmp     SMMailbox, SM_MAILBOX_VBIOS
    je      short SM_Capture_Vbios
    cmp     SMMailbox, SM_MAILBOX_DRIVER
    jne     short SM_Capture_Refuse
    mov     SMMsgReg, SM_C2PMSG_66
    mov     SMParamReg, SM_C2PMSG_82
    mov     SMRespReg, SM_C2PMSG_90
    cmp     eax, SM_MSG_TEST
    je      short SM_Capture_Msg_Ok
    cmp     eax, SM_MSG_VERSION
    je      short SM_Capture_Msg_Ok
    cmp     eax, SM_MSG_POWER_UP_SDMA
    je      short SM_Capture_Msg_Ok
    cmp     eax, SM_MSG_DISABLE_GFXOFF
    je      short SM_Capture_Msg_Ok
    jmp     short SM_Capture_Refuse

SM_Capture_Vbios:
    mov     SMMsgReg, SM_C2PMSG_67
    mov     SMParamReg, SM_C2PMSG_83
    mov     SMRespReg, SM_C2PMSG_91
    cmp     eax, SM_MSG_TEST
    je      short SM_Capture_Msg_Ok
    cmp     eax, SM_MSG_VERSION
    je      short SM_Capture_Msg_Ok
    cmp     eax, SM_MSG_PME_RESTORE
    je      short SM_Capture_Msg_Ok
SM_Capture_Refuse:
    or      SMResult[4], SM_ST_MSG_REFUSED
    jmp     SM_Capture_Done

SM_Capture_Msg_Ok:
    mov     eax, SMConfig
    test    eax, 80000000h
    jz      SM_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     SM_Capture_Bad_Address

    call    SM_Pci_Read
    mov     SMResult[8], eax
    cmp     ax, SM_VENDOR_ATI
    jne     SM_Capture_Bad_Base
    or      SMResult[4], SM_ST_ATI
    shr     eax, 16
    cmp     ax, SM_DEVICE_CEZANNE
    je      short SM_Capture_Check_Base
    or      SMResult[4], SM_ST_NOT_CEZANNE
    jmp     SM_Capture_Done

SM_Capture_Check_Base:
    mov     eax, SMConfig
    or      eax, SM_CFG_BAR5
    call    SM_Pci_Read
    mov     SMResult[12], eax
    test    eax, SM_BAR_IO
    jnz     SM_Capture_Bad_Base
    test    eax, SM_BAR_TYPE_MASK
    jz      short SM_Capture_Low_Base
    or      SMResult[4], SM_ST_BAR_64
    jmp     SM_Capture_Bad_Base

SM_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      SM_Capture_Bad_Base
    test    eax, SM_BASE_ALIGN
    jnz     SM_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,SM_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      SM_Capture_Done
    mov     SMMmio, eax
    or      SMResult[4], SM_ST_MMIO_MAPPED

    mov     edx, [eax+SM_CODEC_VENDOR]
    mov     SMResult[16], edx
    shr     edx, 16
    cmp     dx, SM_VENDOR_ATI
    jne     short SM_Capture_Done
    or      SMResult[4], SM_ST_IDENTITY_MATCH
    call    SM_Send
    jmp     short SM_Capture_Done

SM_Capture_Bad_Address:
    or      SMResult[4], SM_ST_ADDRESS_INVALID
    jmp     short SM_Capture_Done
SM_Capture_Bad_Base:
    or      SMResult[4], SM_ST_BASE_INVALID
SM_Capture_Done:
    popad
    ret
EndProc SM_Capture

BeginProc SM_Reset_Result
    pushad
    mov     edi, OFFSET32 SMResult + 4
    mov     ecx, SM_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     SMMmio, eax
    popad
    ret
EndProc SM_Reset_Result

BeginProc SM_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      SM_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      SM_Dioc_Ok
    cmp     ecx, SM_DIOC_SEND
    jne     SM_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short SM_Dioc_Copy_Fail
    cmp     [ebx.cbInBuffer], SM_IN_BYTES
    jb      short SM_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short SM_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], SM_RESULT_DWORDS * 4
    jb      short SM_Dioc_Copy_Fail

    call    SM_Reset_Result
    mov     eax, [ebp+SM_IN_CONFIG]
    mov     SMConfig, eax
    mov     eax, [ebp+SM_IN_MSG]
    mov     SMMsg, eax
    mov     eax, [ebp+SM_IN_MAILBOX]
    mov     SMMailbox, eax
    call    SM_Capture

    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 SMResult
    mov     ecx, SM_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short SM_Dioc_Copy_Done
    mov     dword ptr [eax], SM_RESULT_DWORDS * 4
SM_Dioc_Copy_Done:
    popad
SM_Dioc_Ok:
    xor     eax, eax
    ret

SM_Dioc_Copy_Fail:
    popad
SM_Dioc_Fail:
    mov     eax, 1
    ret
EndProc SM_W32_DeviceIoControl

BeginProc SM_Dynamic_Init
    clc
    ret
EndProc SM_Dynamic_Init

BeginProc SM_Dynamic_Exit
    clc
    ret
EndProc SM_Dynamic_Exit

Begin_Control_Dispatch SM
    Control_Dispatch Sys_Dynamic_Device_Init, SM_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, SM_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, SM_W32_DeviceIoControl
End_Control_Dispatch SM

VxD_LOCKED_CODE_ENDS

end
