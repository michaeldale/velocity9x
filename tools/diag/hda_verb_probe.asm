; HD Audio codec verb probe VxD (RNHV): AMD vendor verbs through the
; controller's immediate command interface.
;
; GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6. With
; DP audio packets on and the stream running (docs\decisions\2026-12-02-
; cezanne-dp-audio-enabled.md), the monitor stays silent; Linux's codec
; driver sends a channel map through AMD vendor verbs that WDMHDA does not
; (sound/pci/hda/patch_hdmi.c, the ATI part). This sends such verbs to
; the 1002:1637 controller's codec and returns the responses.
;
; Interface: HD Audio specification 1.0a section 3.4.3, Immediate Command
; Output (ICOI, 60h), Immediate Response Input (IRII, 64h) and Immediate
; Command Status (ICS, 68h: bit 0 ICB busy, bit 1 IRV result valid, write
; 1 to clear). WDMHDA drives the codec through CORB/RIRB; the specification
; does not promise that both paths work at once, so each verb waits for
; ICB clear first, gives up after a bounded poll, and the result records
; every timeout. Interrupts stay enabled.
;
; Accepted verbs only: codec address 0, node 02h-0Dh, and a 12-bit verb
; in 770h-789h (the AMD set verbs), F70h-F89h (their gets) or F09h (Get
; Pin Sense: presence detect and ELD valid), with an 8-bit payload; the
; converter's standard controls Linux leaves differently from WDMHDA
; (2026-12-04): Set/Get Converter Stream, Channel (706h/F06h), Set Digital
; Converter 1 and 2 (70Dh/70Eh) and its get (F0Dh), and Get Converter
; Format (A00h, payload 0); and
; exactly two reads of the root node (node 0): Get Parameter (F00h)
; Vendor ID (00h) and Revision ID (02h), specification section 7.3.4.1-2.
; One controller write besides the verbs (2026-12-06): the pseudo-verb
; E000000th (codec address 0Eh, which no real verb here uses) sets the
; stream number of the first output stream descriptor to t (1-15). WDMHDA
; runs its stream as tag 5 where Linux uses 1; HD Audio 1.0a 3.3.35 lets
; any tag reach any converter, but AMD's codec sits inside the display
; block and the spec's promise is unmeasured there. The stream number may
; only change while RUN is clear (3.3.35), so the descriptor's RUN bit is
; cleared, polled clear, the tag written, and RUN restored, with
; interrupts off; byte accesses only, since the status byte at +3 is
; write-1-to-clear. The response is the control/status dword afterwards.
; Anything else refuses the whole list. Nothing else is written: BAR0 is
; mapped as in hda_dma_probe.asm (1002:1637, or 1002:AA68, the HD 5450's
; HDMI audio function, since 2026-12-02).

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device RNHV, 1, 0, HV_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

HV_MAGIC                equ 56484e52h ; "RNHV"
HV_DIOC_RUN             equ 1
HV_VENDOR_ATI           equ 1002h
HV_DEVICE_AUDIO         equ 1637h
HV_DEVICE_AUDIO_EG      equ 0aa68h
HV_ROOT_VENDOR          equ 000f0000h ; node 0, Get Parameter, Vendor ID
HV_ROOT_REVISION        equ 000f0002h ; node 0, Get Parameter, Revision ID
HV_CFG_BAR0             equ 10h
HV_CFG_BAR0_HIGH        equ 14h
HV_MMIO_BYTES           equ 00004000h
HV_BASE_ALIGN           equ 00003fffh
HV_BAR_IO               equ 00000001h
HV_BAR_TYPE_MASK        equ 00000006h
HV_BAR_TYPE_64          equ 00000004h
HV_ICOI                 equ 60h
HV_IRII                 equ 64h
HV_ICS                  equ 68h
HV_ICS_ICB              equ 0001h
HV_ICS_IRV              equ 0002h
HV_POLL_MAX             equ 2000000
HV_VERB_MAX             equ 32

; Verb word: CAd 31:28, NID 27:20, verb 19:8, payload 7:0.
HV_CAD_MASK             equ 0f0000000h
HV_NID_SHIFT            equ 20
HV_NID_MIN              equ 02h
HV_NID_MAX              equ 0dh
HV_VERB_SHIFT           equ 8
HV_SET_FIRST            equ 770h
HV_SET_LAST             equ 789h
HV_GET_FIRST            equ 0f70h
HV_GET_LAST             equ 0f89h
HV_GET_PIN_SENSE        equ 0f09h       ; HD Audio 7.3.3.15, read only
HV_SET_STREAM           equ 706h        ; 7.3.3.11
HV_GET_STREAM           equ 0f06h
HV_SET_DIGITAL_1        equ 70dh        ; 7.3.3.9
HV_SET_DIGITAL_2        equ 70eh
HV_GET_DIGITAL          equ 0f0dh
HV_GET_FORMAT           equ 0a00h       ; 7.3.3.8, 4-bit verb A, payload 0

; Stream retag pseudo-verb and the registers it touches (HD Audio 1.0a
; 3.3.2 GCAP, 3.3.35 SDnCTL).
HV_RETAG_MARK           equ 0e0000000h
HV_RETAG_MASK           equ 0fffffff0h
HV_RETAG_TAG            equ 0000000fh
HV_GCAP                 equ 00h
HV_GCAP_ISS_SHIFT       equ 8
HV_GCAP_ISS_MASK        equ 0fh
HV_SD_FIRST             equ 80h
HV_SD_STRIDE_SHIFT      equ 5           ; 20h bytes per descriptor
HV_SD_CTL0_RUN          equ 02h
HV_SD_CTL2              equ 2           ; byte 2: stream number in 7:4
HV_SD_CTL2_KEEP         equ 0fh

; Status bits returned to the publisher.
HV_ST_ATI               equ 00000001h
HV_ST_BASE_INVALID      equ 00000002h
HV_ST_MMIO_MAPPED       equ 00000004h
HV_ST_VERBS_REFUSED     equ 00000008h
HV_ST_NOT_AUDIO         equ 00000010h
HV_ST_ADDRESS_INVALID   equ 00000020h
HV_ST_RAN               equ 00000040h
HV_ST_TIMEOUT           equ 00000080h

; Per-verb flags.
HV_VF_SENT              equ 1
HV_VF_RESPONSE          equ 2
HV_VF_BUSY_TIMEOUT      equ 4
HV_VF_RESULT_TIMEOUT    equ 8

; Input: configuration address, count, verbs.
HV_IN_CONFIG            equ 0
HV_IN_COUNT             equ 4
HV_IN_VERBS             equ 8
HV_IN_MIN_BYTES         equ 8

; Output layout, in dwords. Must match struct v9x_rnhv_result in
; hda_verb_probe_win32.c.
HV_HEADER_DWORDS        equ 8
HV_RESULT_DWORDS        equ (HV_HEADER_DWORDS + HV_VERB_MAX * 3)

VxD_LOCKED_DATA_SEG
HVResult label dword
    dd HV_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR0 as read
    dd 0                        ; 04 verbs run
    dd 0                        ; 05 ICS before the first verb
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first refused verb's number + 1
HVVerbs      dd HV_VERB_MAX dup (0)
HVResponses  dd HV_VERB_MAX dup (0)
HVFlags      dd HV_VERB_MAX dup (0)
HVCount      dd 0
HVConfig     dd 0
HVMmio       dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc HV_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     HVResult[24], eax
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
EndProc HV_Pci_Read

; EAX = verb word. Returns CF clear if it may be sent.
BeginProc HV_Verb_Allowed
    push    eax
    push    edx
    cmp     eax, HV_ROOT_VENDOR
    je      HV_Verb_Yes
    cmp     eax, HV_ROOT_REVISION
    je      HV_Verb_Yes
    mov     edx, eax
    and     edx, HV_RETAG_MASK
    cmp     edx, HV_RETAG_MARK
    jne     short HV_Verb_Codec
    test    eax, HV_RETAG_TAG
    jnz     HV_Verb_Yes
    jmp     HV_Verb_No
HV_Verb_Codec:
    test    eax, HV_CAD_MASK
    jnz     HV_Verb_No
    mov     edx, eax
    shr     edx, HV_NID_SHIFT
    and     edx, 0ffh
    cmp     edx, HV_NID_MIN
    jb      short HV_Verb_No
    cmp     edx, HV_NID_MAX
    ja      short HV_Verb_No
    test    eax, 0ffh
    jnz     short HV_Verb_Payload
    mov     edx, eax
    shr     edx, HV_VERB_SHIFT
    and     edx, 0fffh
    cmp     edx, HV_GET_FORMAT
    je      short HV_Verb_Yes
HV_Verb_Payload:
    shr     eax, HV_VERB_SHIFT
    and     eax, 0fffh
    cmp     eax, HV_GET_PIN_SENSE
    je      short HV_Verb_Yes
    cmp     eax, HV_SET_STREAM
    je      short HV_Verb_Yes
    cmp     eax, HV_GET_STREAM
    je      short HV_Verb_Yes
    cmp     eax, HV_SET_DIGITAL_1
    je      short HV_Verb_Yes
    cmp     eax, HV_SET_DIGITAL_2
    je      short HV_Verb_Yes
    cmp     eax, HV_GET_DIGITAL
    je      short HV_Verb_Yes
    cmp     eax, HV_SET_FIRST
    jb      short HV_Verb_No
    cmp     eax, HV_SET_LAST
    jbe     short HV_Verb_Yes
    cmp     eax, HV_GET_FIRST
    jb      short HV_Verb_No
    cmp     eax, HV_GET_LAST
    ja      short HV_Verb_No
HV_Verb_Yes:
    pop     edx
    pop     eax
    clc
    ret
HV_Verb_No:
    pop     edx
    pop     eax
    stc
    ret
EndProc HV_Verb_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the verb list,
; refusing all of it if any verb is outside the accepted set.
BeginProc HV_Accept_Verbs
    pushad
    mov     HVCount, 0
    sub     ecx, HV_IN_VERBS
    shr     ecx, 2
    mov     ebx, [ebp+HV_IN_COUNT]
    cmp     ebx, HV_VERB_MAX
    ja      short HV_Accept_Refused
    cmp     ebx, ecx
    ja      short HV_Accept_Refused
    lea     esi, [ebp+HV_IN_VERBS]
    mov     edi, OFFSET32 HVVerbs
    xor     edx, edx
    mov     ecx, ebx
    jecxz   short HV_Accept_Done
HV_Accept_Next:
    inc     edx
    mov     eax, [esi]
    call    HV_Verb_Allowed
    jc      short HV_Accept_Refused_At
    mov     [edi], eax
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short HV_Accept_Next
HV_Accept_Done:
    mov     HVCount, ebx
    popad
    ret
HV_Accept_Refused_At:
    mov     HVResult[28], edx
HV_Accept_Refused:
    or      HVResult[4], HV_ST_VERBS_REFUSED
    popad
    ret
EndProc HV_Accept_Verbs

; Sends every accepted verb in order and records each response.
BeginProc HV_Run_Verbs
    pushad
    mov     esi, HVMmio
    movzx   eax, word ptr [esi+HV_ICS]
    mov     HVResult[20], eax
    xor     ebx, ebx
HV_Run_Next:
    cmp     ebx, HVCount
    jae     HV_Run_Done

    mov     eax, HVVerbs[ebx*4]
    and     eax, HV_RETAG_MASK
    cmp     eax, HV_RETAG_MARK
    jne     short HV_Run_Codec
    mov     eax, HVVerbs[ebx*4]
    call    HV_Retag
    jc      HV_Run_Done
    inc     ebx
    jmp     HV_Run_Next

HV_Run_Codec:
    ; Wait for the interface to be free.
    mov     ecx, HV_POLL_MAX
HV_Run_Wait_Free:
    test    word ptr [esi+HV_ICS], HV_ICS_ICB
    jz      short HV_Run_Send
    dec     ecx
    jnz     short HV_Run_Wait_Free
    mov     HVFlags[ebx*4], HV_VF_BUSY_TIMEOUT
    or      HVResult[4], HV_ST_TIMEOUT
    jmp     HV_Run_Done

HV_Run_Send:
    mov     word ptr [esi+HV_ICS], HV_ICS_IRV
    mov     eax, HVVerbs[ebx*4]
    mov     [esi+HV_ICOI], eax
    mov     word ptr [esi+HV_ICS], HV_ICS_ICB
    mov     HVFlags[ebx*4], HV_VF_SENT

    mov     ecx, HV_POLL_MAX
HV_Run_Wait_Result:
    test    word ptr [esi+HV_ICS], HV_ICS_IRV
    jnz     short HV_Run_Got
    dec     ecx
    jnz     short HV_Run_Wait_Result
    or      HVFlags[ebx*4], HV_VF_RESULT_TIMEOUT
    or      HVResult[4], HV_ST_TIMEOUT
    jmp     short HV_Run_Done

HV_Run_Got:
    mov     eax, [esi+HV_IRII]
    mov     HVResponses[ebx*4], eax
    or      HVFlags[ebx*4], HV_VF_RESPONSE
    mov     word ptr [esi+HV_ICS], HV_ICS_IRV
    inc     ebx
    jmp     HV_Run_Next

HV_Run_Done:
    mov     HVResult[16], ebx
    or      HVResult[4], HV_ST_RAN
    popad
    ret
EndProc HV_Run_Verbs

; EAX = retag pseudo-verb, EBX = its index, ESI = mapped BAR0. Sets the
; first output descriptor's stream number; CF set if RUN never read back
; clear (the descriptor is then left as it was, RUN included).
BeginProc HV_Retag
    pushad
    and     eax, HV_RETAG_TAG
    shl     eax, 4
    mov     ebp, eax

    movzx   edi, word ptr [esi+HV_GCAP]
    shr     edi, HV_GCAP_ISS_SHIFT
    and     edi, HV_GCAP_ISS_MASK
    shl     edi, HV_SD_STRIDE_SHIFT
    add     edi, HV_SD_FIRST
    add     edi, esi

    pushfd
    cli
    mov     dl, [edi]
    mov     al, dl
    and     al, NOT HV_SD_CTL0_RUN
    mov     [edi], al
    mov     ecx, HV_POLL_MAX
HV_Retag_Wait_Stop:
    test    byte ptr [edi], HV_SD_CTL0_RUN
    jz      short HV_Retag_Stopped
    dec     ecx
    jnz     short HV_Retag_Wait_Stop
    mov     [edi], dl
    popfd
    mov     HVFlags[ebx*4], HV_VF_SENT OR HV_VF_RESULT_TIMEOUT
    or      HVResult[4], HV_ST_TIMEOUT
    popad
    stc
    ret

HV_Retag_Stopped:
    mov     al, [edi+HV_SD_CTL2]
    and     al, HV_SD_CTL2_KEEP
    mov     ecx, ebp
    or      al, cl
    mov     [edi+HV_SD_CTL2], al
    mov     [edi], dl
    popfd
    mov     eax, [edi]
    mov     HVResponses[ebx*4], eax
    mov     HVFlags[ebx*4], HV_VF_SENT OR HV_VF_RESPONSE
    popad
    clc
    ret
EndProc HV_Retag

BeginProc HV_Capture
    pushad

    mov     eax, HVConfig
    test    eax, 80000000h
    jz      HV_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     HV_Capture_Bad_Address

    call    HV_Pci_Read
    mov     HVResult[8], eax
    cmp     ax, HV_VENDOR_ATI
    jne     HV_Capture_Bad_Base
    or      HVResult[4], HV_ST_ATI
    shr     eax, 16
    cmp     ax, HV_DEVICE_AUDIO
    je      short HV_Capture_Check_Base
    cmp     ax, HV_DEVICE_AUDIO_EG
    je      short HV_Capture_Check_Base
    or      HVResult[4], HV_ST_NOT_AUDIO
    jmp     HV_Capture_Done

HV_Capture_Check_Base:
    mov     eax, HVConfig
    or      eax, HV_CFG_BAR0
    call    HV_Pci_Read
    mov     HVResult[12], eax
    test    eax, HV_BAR_IO
    jnz     HV_Capture_Bad_Base
    mov     edx, eax
    and     edx, HV_BAR_TYPE_MASK
    jz      short HV_Capture_Low_Base
    cmp     edx, HV_BAR_TYPE_64
    jne     HV_Capture_Bad_Base
    mov     eax, HVConfig
    or      eax, HV_CFG_BAR0_HIGH
    call    HV_Pci_Read
    test    eax, eax
    jnz     HV_Capture_Bad_Base
    mov     eax, HVResult[12]

HV_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      HV_Capture_Bad_Base
    test    eax, HV_BASE_ALIGN
    jnz     HV_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,HV_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      HV_Capture_Done
    mov     HVMmio, eax
    or      HVResult[4], HV_ST_MMIO_MAPPED
    call    HV_Run_Verbs
    jmp     short HV_Capture_Done

HV_Capture_Bad_Address:
    or      HVResult[4], HV_ST_ADDRESS_INVALID
    jmp     short HV_Capture_Done
HV_Capture_Bad_Base:
    or      HVResult[4], HV_ST_BASE_INVALID
HV_Capture_Done:
    popad
    ret
EndProc HV_Capture

BeginProc HV_Reset_Result
    pushad
    mov     edi, OFFSET32 HVResult + 4
    mov     ecx, HV_HEADER_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     edi, OFFSET32 HVResponses
    mov     ecx, HV_VERB_MAX * 2
    rep     stosd
    mov     HVMmio, eax
    mov     HVCount, eax
    popad
    ret
EndProc HV_Reset_Result

BeginProc HV_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      HV_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      HV_Dioc_Ok
    cmp     ecx, HV_DIOC_RUN
    jne     HV_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short HV_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, HV_IN_MIN_BYTES
    jb      short HV_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short HV_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], HV_RESULT_DWORDS * 4
    jb      short HV_Dioc_Copy_Fail

    call    HV_Reset_Result
    mov     eax, [ebp+HV_IN_CONFIG]
    mov     HVConfig, eax
    call    HV_Accept_Verbs
    test    HVResult[4], HV_ST_VERBS_REFUSED
    jnz     short HV_Dioc_Copy_Out
    call    HV_Capture

HV_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 HVResult
    mov     ecx, HV_HEADER_DWORDS
    cld
    rep     movsd
    mov     esi, OFFSET32 HVVerbs
    mov     ecx, HV_VERB_MAX * 3
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short HV_Dioc_Copy_Done
    mov     dword ptr [eax], HV_RESULT_DWORDS * 4
HV_Dioc_Copy_Done:
    popad
HV_Dioc_Ok:
    xor     eax, eax
    ret

HV_Dioc_Copy_Fail:
    popad
HV_Dioc_Fail:
    mov     eax, 1
    ret
EndProc HV_W32_DeviceIoControl

BeginProc HV_Dynamic_Init
    clc
    ret
EndProc HV_Dynamic_Init

BeginProc HV_Dynamic_Exit
    clc
    ret
EndProc HV_Dynamic_Exit

Begin_Control_Dispatch HV
    Control_Dispatch Sys_Dynamic_Device_Init, HV_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, HV_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, HV_W32_DeviceIoControl
End_Control_Dispatch HV

VxD_LOCKED_CODE_ENDS

end
