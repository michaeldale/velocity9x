; AMD Renoir/Cezanne PSP ring probe VxD (RNPS): create the PSP's kernel-mode
; (GPCOM) ring and destroy it again.
;
; Phase 1 of docs\plans\ati-cezanne-psp-loading.md. Linux v6.12
; psp_v12_0_ring_create, without psp_v12_0_reroute_ih (Windows 98 has no IH
; ring): C2PMSG_69 = the ring's GPU address low, C2PMSG_70 = high,
; C2PMSG_71 = its size (1000h), C2PMSG_64 = GFX_CTRL_CMD_ID_INIT_GPCOM_RING
; (20000h); wait about 20 ms; poll C2PMSG_64 until bit 31 is set and bits
; 15:0 (the status) are zero. Then psp_v12_0_ring_stop:
; C2PMSG_64 = GFX_CTRL_CMD_ID_DESTROY_RINGS (30000h), wait, poll bit 31.
; No command goes through the ring: this proves only that the PSP takes a
; ring from Windows 98 and gives it back, leaving it as found.
;
; A fixed sequence, not a caller's register list. Written, and nothing else:
; MP0 C2PMSG_64, 69, 70 and 71 (BAR5 58200h-5821Ch; mp_12_0_0_offset.h
; indices in MP0_BASE segment 16000h, times four), and 3 x 4 KiB of the
; carve-out at offset 72 MiB through BAR0 (ring, command and fence buffers,
; zeroed; the plan's layout), well past the 16 MiB the driver maps. Read:
; C2PMSG_67 and 81 beside them, and MMHUB's MC_VM_FB_LOCATION_BASE
; (BAR5 6A0B0h) for the carve-out's GPU address, so the ring address is
; derived, not assumed. Refused before any write: a device other than
; 1002:1638, a BAR0 that is not a 64-bit memory BAR below 4 GiB, a BAR5
; that is not 32-bit, an FB base of 0 or all ones, or C2PMSG_64 without its
; ready bit (a PSP that is busy or already failed).
;
; Interrupts stay enabled; the waits are bounded register-read loops.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device RNPS, 1, 0, PS_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

PS_MAGIC                equ 53504e52h ; "RNPS"
PS_DIOC_RUN             equ 1
PS_VENDOR_ATI           equ 1002h
PS_DEVICE_CEZANNE       equ 1638h
PS_CFG_BAR0             equ 10h
PS_CFG_BAR0_HIGH        equ 14h
PS_CFG_BAR5             equ 24h
PS_BAR_IO               equ 00000001h
PS_BAR_TYPE_MASK        equ 00000006h
PS_BAR_TYPE_64          equ 00000004h

; BAR5 windows: the MP0 mailbox page and the MMHUB MC page.
PS_MP0_PAGE             equ 00058000h
PS_MP0_C2PMSG_64        equ 0200h
PS_MP0_C2PMSG_67        equ 020ch
PS_MP0_C2PMSG_69        equ 0214h
PS_MP0_C2PMSG_70        equ 0218h
PS_MP0_C2PMSG_71        equ 021ch
PS_MP0_C2PMSG_81        equ 0244h
PS_MM_PAGE              equ 0006a000h
PS_MM_FB_LOCATION_BASE  equ 00b0h
PS_PAGE_BYTES           equ 1000h

; The carve-out buffers, BAR0 + 72 MiB: ring, command, fence.
PS_BUF_OFFSET           equ 04800000h
PS_BUF_BYTES            equ 3000h
PS_RING_BYTES           equ 1000h

; psp_gfx_if.h / amdgpu_psp.h.
PS_CMD_INIT_GPCOM_RING  equ 00020000h  ; PSP_RING_TYPE__KM (2) << 16
PS_CMD_DESTROY_RINGS    equ 00030000h
PS_RESPONSE_FLAG        equ 80000000h
PS_RESPONSE_MASK        equ 8000ffffh

; Linux's mdelay(20), as register reads of C2PMSG_81 (about 1 us each over
; PCIe), and its psp_wait_for bound, generously.
PS_SETTLE_READS         equ 20000
PS_POLL_MAX             equ 4000000

; Status bits.
PS_ST_ATI               equ 00000001h
PS_ST_NOT_CEZANNE       equ 00000002h
PS_ST_BASE_INVALID      equ 00000004h
PS_ST_MAPPED            equ 00000008h
PS_ST_FB_INVALID        equ 00000010h
PS_ST_NOT_READY         equ 00000020h
PS_ST_CREATE_TIMEOUT    equ 00000040h
PS_ST_CREATE_ERROR      equ 00000080h
PS_ST_CREATED           equ 00000100h
PS_ST_DESTROY_TIMEOUT   equ 00000200h
PS_ST_DESTROYED         equ 00000400h
PS_ST_ADDRESS_INVALID   equ 00000800h

; Input: configuration address.
PS_IN_CONFIG            equ 0
PS_IN_MIN_BYTES         equ 4

; Output, in dwords. Must match struct v9x_rnps_result in
; renoir_psp_ring_win32.c.
PS_RESULT_DWORDS        equ 28

VxD_LOCKED_DATA_SEG
PSResult label dword
    dd PS_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR0 low
    dd 0                        ; 04 BAR0 high
    dd 0                        ; 05 BAR5
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 MM_MC_VM_FB_LOCATION_BASE
    dd 0                        ; 08 ring GPU address low
    dd 0                        ; 09 ring GPU address high
    dd 0                        ; 10 C2PMSG_64 before
    dd 0                        ; 11 C2PMSG_67 before
    dd 0                        ; 12 C2PMSG_69 before
    dd 0                        ; 13 C2PMSG_70 before
    dd 0                        ; 14 C2PMSG_71 before
    dd 0                        ; 15 C2PMSG_81 before
    dd 0                        ; 16 C2PMSG_64 after create
    dd 0                        ; 17 polls for create
    dd 0                        ; 18 C2PMSG_67 after create
    dd 0                        ; 19 C2PMSG_69 after create
    dd 0                        ; 20 C2PMSG_70 after create
    dd 0                        ; 21 C2PMSG_71 after create
    dd 0                        ; 22 C2PMSG_64 after destroy
    dd 0                        ; 23 polls for destroy
    dd 0                        ; 24 C2PMSG_67 after destroy
    dd 0                        ; 25 C2PMSG_81 after
    dd 0                        ; 26 first ring dword after (the PSP's view)
    dd 0                        ; 27 first fence dword after
PSConfig     dd 0
PSMp0        dd 0
PSMm         dd 0
PSBuf        dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc PS_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     PSResult[24], eax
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
EndProc PS_Pci_Read

; ESI = MP0 page. Reads C2PMSG_81 PS_SETTLE_READS times (Linux's 20 ms).
BeginProc PS_Settle
    push    eax
    push    ecx
    mov     ecx, PS_SETTLE_READS
PS_Settle_Next:
    mov     eax, [esi+PS_MP0_C2PMSG_81]
    dec     ecx
    jnz     short PS_Settle_Next
    pop     ecx
    pop     eax
    ret
EndProc PS_Settle

; ESI = MP0 page, EDX = mask. Polls C2PMSG_64 until its response flag is
; set. Returns EAX = the last value, ECX = reads taken, CF set on timeout.
BeginProc PS_Wait_Response
    xor     ecx, ecx
PS_Wait_Next:
    inc     ecx
    mov     eax, [esi+PS_MP0_C2PMSG_64]
    test    eax, PS_RESPONSE_FLAG
    jnz     short PS_Wait_Done
    cmp     ecx, PS_POLL_MAX
    jb      short PS_Wait_Next
    stc
    ret
PS_Wait_Done:
    clc
    ret
EndProc PS_Wait_Response

BeginProc PS_Run
    pushad

    mov     eax, PSConfig
    test    eax, 80000000h
    jz      PS_Run_Bad_Address
    test    eax, 7f0000ffh
    jnz     PS_Run_Bad_Address

    call    PS_Pci_Read
    mov     PSResult[8], eax
    cmp     ax, PS_VENDOR_ATI
    jne     PS_Run_Bad_Base
    or      PSResult[4], PS_ST_ATI
    shr     eax, 16
    cmp     ax, PS_DEVICE_CEZANNE
    je      short PS_Run_Bars
    or      PSResult[4], PS_ST_NOT_CEZANNE
    jmp     PS_Run_Done

PS_Run_Bars:
    ; BAR0: 64-bit memory, high half zero.
    mov     eax, PSConfig
    or      eax, PS_CFG_BAR0
    call    PS_Pci_Read
    mov     PSResult[12], eax
    test    eax, PS_BAR_IO
    jnz     PS_Run_Bad_Base
    and     eax, PS_BAR_TYPE_MASK
    cmp     eax, PS_BAR_TYPE_64
    jne     PS_Run_Bad_Base
    mov     eax, PSConfig
    or      eax, PS_CFG_BAR0_HIGH
    call    PS_Pci_Read
    mov     PSResult[16], eax
    test    eax, eax
    jnz     PS_Run_Bad_Base
    ; BAR5: 32-bit memory.
    mov     eax, PSConfig
    or      eax, PS_CFG_BAR5
    call    PS_Pci_Read
    mov     PSResult[20], eax
    test    eax, PS_BAR_IO OR PS_BAR_TYPE_MASK
    jnz     PS_Run_Bad_Base
    and     eax, NOT 0fh
    jz      PS_Run_Bad_Base

    ; The two BAR5 pages.
    mov     ebx, eax
    add     eax, PS_MP0_PAGE
    VMMcall _MapPhysToLinear,<eax,PS_PAGE_BYTES,0>
    cmp     eax, 0ffffffffh
    je      PS_Run_Done
    mov     PSMp0, eax
    mov     eax, ebx
    add     eax, PS_MM_PAGE
    VMMcall _MapPhysToLinear,<eax,PS_PAGE_BYTES,0>
    cmp     eax, 0ffffffffh
    je      PS_Run_Done
    mov     PSMm, eax
    ; The carve-out buffers.
    mov     eax, PSResult[12]
    and     eax, NOT 0fh
    add     eax, PS_BUF_OFFSET
    VMMcall _MapPhysToLinear,<eax,PS_BUF_BYTES,0>
    cmp     eax, 0ffffffffh
    je      PS_Run_Done
    mov     PSBuf, eax
    or      PSResult[4], PS_ST_MAPPED

    ; The carve-out's GPU address: FB_LOCATION_BASE in 16 MiB units
    ; (gmc_v9_0 / mmhub_v1_0: base << 24), plus the buffers' offset.
    mov     edi, PSMm
    mov     eax, [edi+PS_MM_FB_LOCATION_BASE]
    mov     PSResult[28], eax
    test    eax, eax
    jz      PS_Run_Bad_Fb
    cmp     eax, 0ffffffffh
    je      PS_Run_Bad_Fb
    mov     edx, eax
    shr     edx, 8                      ; high dword: base >> 8
    shl     eax, 24                     ; low dword: (base & FFh) << 24
    add     eax, PS_BUF_OFFSET
    adc     edx, 0
    mov     PSResult[32], eax
    mov     PSResult[36], edx

    ; Before.
    mov     esi, PSMp0
    mov     eax, [esi+PS_MP0_C2PMSG_64]
    mov     PSResult[40], eax
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    mov     PSResult[44], eax
    mov     eax, [esi+PS_MP0_C2PMSG_69]
    mov     PSResult[48], eax
    mov     eax, [esi+PS_MP0_C2PMSG_70]
    mov     PSResult[52], eax
    mov     eax, [esi+PS_MP0_C2PMSG_71]
    mov     PSResult[56], eax
    mov     eax, [esi+PS_MP0_C2PMSG_81]
    mov     PSResult[60], eax
    test    PSResult[40], PS_RESPONSE_FLAG
    jnz     short PS_Run_Ready
    or      PSResult[4], PS_ST_NOT_READY
    jmp     PS_Run_Done

PS_Run_Ready:
    ; Zero the ring, command and fence buffers.
    mov     edi, PSBuf
    mov     ecx, PS_BUF_BYTES / 4
    xor     eax, eax
    cld
    rep     stosd

    ; psp_v12_0_ring_create, KM ring.
    mov     eax, PSResult[32]
    mov     [esi+PS_MP0_C2PMSG_69], eax
    mov     eax, PSResult[36]
    mov     [esi+PS_MP0_C2PMSG_70], eax
    mov     dword ptr [esi+PS_MP0_C2PMSG_71], PS_RING_BYTES
    mov     dword ptr [esi+PS_MP0_C2PMSG_64], PS_CMD_INIT_GPCOM_RING
    call    PS_Settle
    call    PS_Wait_Response
    mov     PSResult[64], eax
    mov     PSResult[68], ecx
    jnc     short PS_Run_Created
    or      PSResult[4], PS_ST_CREATE_TIMEOUT
    jmp     short PS_Run_Destroy
PS_Run_Created:
    and     eax, PS_RESPONSE_MASK
    cmp     eax, PS_RESPONSE_FLAG
    je      short PS_Run_Create_Ok
    or      PSResult[4], PS_ST_CREATE_ERROR
    jmp     short PS_Run_Read_After_Create
PS_Run_Create_Ok:
    or      PSResult[4], PS_ST_CREATED
PS_Run_Read_After_Create:
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    mov     PSResult[72], eax
    mov     eax, [esi+PS_MP0_C2PMSG_69]
    mov     PSResult[76], eax
    mov     eax, [esi+PS_MP0_C2PMSG_70]
    mov     PSResult[80], eax
    mov     eax, [esi+PS_MP0_C2PMSG_71]
    mov     PSResult[84], eax

PS_Run_Destroy:
    ; psp_v12_0_ring_stop: sent whatever the create answered, so a ring
    ; the PSP half-took is not left behind.
    mov     dword ptr [esi+PS_MP0_C2PMSG_64], PS_CMD_DESTROY_RINGS
    call    PS_Settle
    call    PS_Wait_Response
    mov     PSResult[88], eax
    mov     PSResult[92], ecx
    jnc     short PS_Run_Destroyed
    or      PSResult[4], PS_ST_DESTROY_TIMEOUT
    jmp     short PS_Run_After
PS_Run_Destroyed:
    or      PSResult[4], PS_ST_DESTROYED
PS_Run_After:
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    mov     PSResult[96], eax
    mov     eax, [esi+PS_MP0_C2PMSG_81]
    mov     PSResult[100], eax
    mov     edi, PSBuf
    mov     eax, [edi]
    mov     PSResult[104], eax
    mov     eax, [edi+2000h]
    mov     PSResult[108], eax
    jmp     short PS_Run_Done

PS_Run_Bad_Fb:
    or      PSResult[4], PS_ST_FB_INVALID
    jmp     short PS_Run_Done
PS_Run_Bad_Address:
    or      PSResult[4], PS_ST_ADDRESS_INVALID
    jmp     short PS_Run_Done
PS_Run_Bad_Base:
    or      PSResult[4], PS_ST_BASE_INVALID
PS_Run_Done:
    popad
    ret
EndProc PS_Run

BeginProc PS_Reset_Result
    pushad
    mov     edi, OFFSET32 PSResult + 4
    mov     ecx, PS_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     PSMp0, eax
    mov     PSMm, eax
    mov     PSBuf, eax
    popad
    ret
EndProc PS_Reset_Result

BeginProc PS_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      PS_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      PS_Dioc_Ok
    cmp     ecx, PS_DIOC_RUN
    jne     PS_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short PS_Dioc_Copy_Fail
    cmp     [ebx.cbInBuffer], PS_IN_MIN_BYTES
    jb      short PS_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short PS_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], PS_RESULT_DWORDS * 4
    jb      short PS_Dioc_Copy_Fail

    call    PS_Reset_Result
    mov     eax, [ebp+PS_IN_CONFIG]
    mov     PSConfig, eax
    call    PS_Run

    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 PSResult
    mov     ecx, PS_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short PS_Dioc_Copy_Done
    mov     dword ptr [eax], PS_RESULT_DWORDS * 4
PS_Dioc_Copy_Done:
    popad
PS_Dioc_Ok:
    xor     eax, eax
    ret

PS_Dioc_Copy_Fail:
    popad
PS_Dioc_Fail:
    mov     eax, 1
    ret
EndProc PS_W32_DeviceIoControl

BeginProc PS_Dynamic_Init
    clc
    ret
EndProc PS_Dynamic_Init

BeginProc PS_Dynamic_Exit
    clc
    ret
EndProc PS_Dynamic_Exit

Begin_Control_Dispatch PS
    Control_Dispatch Sys_Dynamic_Device_Init, PS_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, PS_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, PS_W32_DeviceIoControl
End_Control_Dispatch PS

VxD_LOCKED_CODE_ENDS

end
