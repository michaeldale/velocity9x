; AMD Renoir/Cezanne PSP probe VxD (RNPS): the PSP's kernel-mode (GPCOM)
; ring, and through it the TMR and SDMA0's microcode.
;
; docs\plans\ati-cezanne-psp-loading.md, Linux v6.12 psp_v12_0.c and
; amdgpu_psp.c. Two modes, both fixed sequences (no caller registers):
;
;   1  Phase 1. psp_v12_0_ring_create without psp_v12_0_reroute_ih
;      (Windows 98 has no IH ring): C2PMSG_69/70 = the ring's GPU address,
;      C2PMSG_71 = its size (1000h), C2PMSG_64 =
;      GFX_CTRL_CMD_ID_INIT_GPCOM_RING (20000h); about 20 ms; poll C2PMSG_64
;      for bit 31 with bits 15:0 (status) zero. Then psp_v12_0_ring_stop:
;      C2PMSG_64 = GFX_CTRL_CMD_ID_DESTROY_RINGS (30000h), wait, poll.
;   2  Phase 2. The same ring create; then two commands through the ring,
;      psp_ring_cmd_submit's way (one 64-byte psp_gfx_rb_frame per command,
;      the write pointer in dwords to C2PMSG_67, completion when the fence
;      value lands in the fence buffer, then the response status at +864
;      of the 1024-byte psp_gfx_cmd_resp):
;        GFX_CMD_ID_SETUP_TMR (5): 4 MiB at carve-out offset 64 MiB, its GPU
;          address, virt_phy_addr = 1 and its system physical address
;          (amdgpu_gmc_vram_pa: MC_VM_FB_OFFSET << 24 plus the offset);
;        GFX_CMD_ID_LOAD_IP_FW (6), GFX_FW_TYPE_SDMA0 (9): the caller's image
;          payload (green_sardine_sdma.bin from ucode_array_offset_bytes,
;          ucode_size_bytes long), copied to carve-out offset 73 MiB;
;      then SDMA0's state is read, and the ring destroyed as in mode 1. The
;      TMR and the loaded microcode stay until the next restart; SDMA0
;      stays halted.
;
; Written, and nothing else: MP0 C2PMSG_64, 67, 69, 70, 71 (BAR5
; 58200h-5821Ch; mp_12_0_0_offset.h indices in MP0_BASE segment 16000h,
; times four); NBIO HDP_MEM_COHERENCY_FLUSH_CNTL (BAR5 385Ch, nbio_7_0
; index F7h in segment D20h: the HDP write flush hdp_v4_0_flush_hdp does
; through its remap page, which Linux sets up and this does not) and HDP
; HDP_READ_CACHE_INVALIDATE (BAR5 3FC4h, hdp_4_0 index D1h in segment
; F20h); the carve-out through BAR0 at 72 MiB (ring, command and fence
; buffers, 12 KiB, zeroed first) and, in mode 2, at 73 MiB (the image,
; at most 32 KiB). Read beside them: C2PMSG_81, MMHUB's
; MC_VM_FB_LOCATION_BASE and MC_VM_FB_OFFSET (BAR5 6A0B0h, 6A05Ch), and
; SDMA0's UCODE_ADDR, STATUS_REG, F32_CNTL and VERSION (BAR5 4980h-4A54h).
; Refused before any write: a device other than 1002:1638, a BAR0 that is
; not a 64-bit memory BAR below 4 GiB, a BAR5 that is not 32-bit, an FB
; base or offset of 0 or all ones, C2PMSG_64 without its ready flag, or in
; mode 2 an image of 0 or more than 32 KiB, or not a whole number of
; dwords.
;
; Interrupts stay enabled; every wait is a bounded register-read loop.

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

; BAR5 pages, and offsets within them.
PS_PAGE_BYTES           equ 1000h
PS_HDP_PAGE             equ 00003000h
PS_HDP_FLUSH            equ 085ch       ; 385Ch
PS_HDP_INVALIDATE       equ 0fc4h       ; 3FC4h
PS_SDMA_PAGE            equ 00004000h
PS_SDMA0_UCODE_ADDR     equ 0980h
PS_SDMA0_STATUS_REG     equ 0a14h
PS_SDMA0_F32_CNTL       equ 0a28h
PS_SDMA0_VERSION        equ 0a54h
PS_MP0_PAGE             equ 00058000h
PS_MP0_C2PMSG_64        equ 0200h
PS_MP0_C2PMSG_67        equ 020ch
PS_MP0_C2PMSG_69        equ 0214h
PS_MP0_C2PMSG_70        equ 0218h
PS_MP0_C2PMSG_71        equ 021ch
PS_MP0_C2PMSG_81        equ 0244h
PS_MM_PAGE              equ 0006a000h
PS_MM_FB_OFFSET         equ 005ch
PS_MM_FB_LOCATION_BASE  equ 00b0h

; The carve-out: buffers at 72 MiB (ring, command, fence), the image at
; 73 MiB, the TMR at 64 MiB.
PS_BUF_OFFSET           equ 04800000h
PS_BUF_BYTES            equ 3000h
PS_RING_BYTES           equ 1000h
PS_CMD_AT               equ 1000h
PS_FENCE_AT             equ 2000h
PS_FW_OFFSET            equ 04900000h
PS_FW_MAX               equ 8000h
PS_TMR_OFFSET           equ 04000000h
PS_TMR_BYTES            equ 00400000h

; psp_gfx_if.h / amdgpu_psp.h.
PS_CMD_INIT_GPCOM_RING  equ 00020000h  ; PSP_RING_TYPE__KM (2) << 16
PS_CMD_DESTROY_RINGS    equ 00030000h
PS_RESPONSE_FLAG        equ 80000000h
PS_RESPONSE_MASK        equ 8000ffffh
PS_GFX_SETUP_TMR        equ 5
PS_GFX_LOAD_IP_FW       equ 6
PS_FW_TYPE_SDMA0        equ 9
PS_TMR_VIRT_PHY_ADDR    equ 2           ; tmr_flags bit 1
PS_CMD_ID_AT            equ 8           ; psp_gfx_cmd_resp.cmd_id
PS_CMD_FIELDS_AT        equ 28          ; .cmd
PS_RESP_STATUS_AT       equ 864         ; .resp.status
PS_RESP_FW_LO_AT        equ 872         ; .resp.fw_addr_lo
PS_RESP_FW_HI_AT        equ 876
PS_FRAME_DWORDS         equ 16          ; psp_gfx_rb_frame, 64 bytes
PS_RING_DWORDS          equ 400h

; Linux's mdelay(20), as register reads of C2PMSG_81 (about 1 us each over
; PCIe), and its waits, generously bounded.
PS_SETTLE_READS         equ 20000
PS_POLL_MAX             equ 4000000
PS_FENCE_POLL_MAX       equ 2000000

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
PS_ST_IMAGE_INVALID     equ 00001000h
PS_ST_TMR_TIMEOUT       equ 00002000h
PS_ST_TMR_OK            equ 00004000h
PS_ST_LOAD_TIMEOUT      equ 00008000h
PS_ST_LOAD_OK           equ 00010000h
PS_ST_MODE_INVALID      equ 00020000h

; Input: configuration address, mode, image bytes, image.
PS_IN_CONFIG            equ 0
PS_IN_MODE              equ 4
PS_IN_FW_BYTES          equ 8
PS_IN_FW                equ 12
PS_IN_MIN_BYTES         equ 12

; Output, in dwords. Must match renoir_psp_ring_win32.c's key table.
PS_RESULT_DWORDS        equ 48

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
    dd 0                        ; 26 first ring dword after
    dd 0                        ; 27 fence dword after
    dd 0                        ; 28 mode
    dd 0                        ; 29 MM_MC_VM_FB_OFFSET
    dd 0                        ; 30 TMR GPU address low
    dd 0                        ; 31 TMR GPU address high
    dd 0                        ; 32 TMR system address low
    dd 0                        ; 33 TMR system address high
    dd 0                        ; 34 SETUP_TMR fence polls
    dd 0                        ; 35 SETUP_TMR response status
    dd 0                        ; 36 C2PMSG_67 after SETUP_TMR
    dd 0                        ; 37 image bytes copied
    dd 0                        ; 38 LOAD_IP_FW fence polls
    dd 0                        ; 39 LOAD_IP_FW response status
    dd 0                        ; 40 LOAD_IP_FW response fw_addr low
    dd 0                        ; 41 LOAD_IP_FW response fw_addr high
    dd 0                        ; 42 SDMA0_UCODE_ADDR before
    dd 0                        ; 43 SDMA0_F32_CNTL before
    dd 0                        ; 44 SDMA0_UCODE_ADDR after
    dd 0                        ; 45 SDMA0_STATUS_REG after
    dd 0                        ; 46 SDMA0_F32_CNTL after
    dd 0                        ; 47 SDMA0_VERSION after
PSConfig     dd 0
PSMode       dd 0
PSFwBytes    dd 0
PSFwSource   dd 0
PSMp0        dd 0
PSMm         dd 0
PSHdp        dd 0
PSSdma       dd 0
PSBuf        dd 0
PSFw         dd 0
PSFence      dd 0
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

; EAX = physical address, ECX = bytes. Returns EAX = linear, CF set on
; failure.
BeginProc PS_Map
    push    ecx
    push    edx
    VMMcall _MapPhysToLinear,<eax,ecx,0>
    pop     edx
    pop     ecx
    cmp     eax, 0ffffffffh
    je      short PS_Map_Failed
    clc
    ret
PS_Map_Failed:
    stc
    ret
EndProc PS_Map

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

; ESI = MP0 page. Polls C2PMSG_64 until its response flag is set. Returns
; EAX = the last value, ECX = reads taken, CF set on timeout.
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

; The command buffer is filled. Writes one frame at the PSP's write
; pointer, flushes HDP, advances the pointer and waits for the fence.
; ESI = MP0 page. Returns ECX = fence polls, CF set on timeout.
BeginProc PS_Submit
    push    eax
    push    edx
    push    edi

    ; The frame slot: C2PMSG_67 is in dwords, 16 per frame.
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    and     eax, PS_RING_DWORDS - 1
    mov     edx, eax
    shl     eax, 2
    mov     edi, PSBuf
    add     edi, eax
    push    edi
    push    ecx
    mov     ecx, PS_FRAME_DWORDS
    xor     eax, eax
    cld
    rep     stosd
    pop     ecx
    pop     edi
    ; Command and fence buffer GPU addresses: the ring's plus their offset.
    mov     eax, PSResult[32]
    add     eax, PS_CMD_AT
    mov     [edi+0], eax
    mov     eax, PSResult[36]
    mov     [edi+4], eax
    mov     eax, PSResult[32]
    add     eax, PS_FENCE_AT
    mov     [edi+12], eax
    mov     eax, PSResult[36]
    mov     [edi+16], eax
    inc     PSFence
    mov     eax, PSFence
    mov     [edi+20], eax

    ; hdp_v4_0_flush_hdp: the frame and command reach memory before the
    ; PSP is told.
    mov     edi, PSHdp
    mov     dword ptr [edi+PS_HDP_FLUSH], 0
    mov     eax, [edi+PS_HDP_FLUSH]

    add     edx, PS_FRAME_DWORDS
    and     edx, PS_RING_DWORDS - 1
    mov     [esi+PS_MP0_C2PMSG_67], edx

    ; Wait for the fence, invalidating HDP's read cache each time
    ; (psp_cmd_submit_buf's amdgpu_device_invalidate_hdp).
    xor     ecx, ecx
    mov     edx, PSBuf
PS_Submit_Wait:
    inc     ecx
    mov     edi, PSHdp
    mov     dword ptr [edi+PS_HDP_INVALIDATE], 1
    mov     eax, [edx+PS_FENCE_AT]
    cmp     eax, PSFence
    je      short PS_Submit_Done
    cmp     ecx, PS_FENCE_POLL_MAX
    jb      short PS_Submit_Wait
    pop     edi
    pop     edx
    pop     eax
    stc
    ret
PS_Submit_Done:
    pop     edi
    pop     edx
    pop     eax
    clc
    ret
EndProc PS_Submit

; Zeroes the command buffer (1 KiB, psp_cmd_submit_buf's memset) and
; writes cmd_id = EAX. Returns EDI = the command buffer.
BeginProc PS_Cmd_Begin
    push    eax
    push    ecx
    mov     edi, PSBuf
    add     edi, PS_CMD_AT
    push    edi
    mov     ecx, 400h / 4
    xor     eax, eax
    cld
    rep     stosd
    pop     edi
    pop     ecx
    pop     eax
    mov     [edi+PS_CMD_ID_AT], eax
    ret
EndProc PS_Cmd_Begin

; Mode 2's commands, after a good ring create. ESI = MP0 page.
BeginProc PS_Load_Sdma
    pushad

    ; GFX_CMD_ID_SETUP_TMR (psp_prep_tmr_cmd_buf).
    mov     eax, PS_GFX_SETUP_TMR
    call    PS_Cmd_Begin
    mov     eax, PSResult[120]
    mov     [edi+PS_CMD_FIELDS_AT+0], eax
    mov     eax, PSResult[124]
    mov     [edi+PS_CMD_FIELDS_AT+4], eax
    mov     dword ptr [edi+PS_CMD_FIELDS_AT+8], PS_TMR_BYTES
    mov     dword ptr [edi+PS_CMD_FIELDS_AT+12], PS_TMR_VIRT_PHY_ADDR
    mov     eax, PSResult[128]
    mov     [edi+PS_CMD_FIELDS_AT+16], eax
    mov     eax, PSResult[132]
    mov     [edi+PS_CMD_FIELDS_AT+20], eax
    call    PS_Submit
    mov     PSResult[136], ecx
    mov     eax, [esi+PS_MP0_C2PMSG_67]
    mov     PSResult[144], eax
    jnc     short PS_Load_Tmr_Done
    or      PSResult[4], PS_ST_TMR_TIMEOUT
    jmp     PS_Load_Exit
PS_Load_Tmr_Done:
    mov     edi, PSBuf
    mov     eax, [edi+PS_CMD_AT+PS_RESP_STATUS_AT]
    mov     PSResult[140], eax
    test    eax, eax
    jnz     PS_Load_Exit
    or      PSResult[4], PS_ST_TMR_OK

    ; The image, to 73 MiB, then GFX_CMD_ID_LOAD_IP_FW SDMA0
    ; (psp_prep_load_ip_fw_cmd_buf).
    push    esi
    mov     esi, PSFwSource
    mov     edi, PSFw
    mov     ecx, PSFwBytes
    shr     ecx, 2
    cld
    rep     movsd
    pop     esi
    mov     eax, PSFwBytes
    mov     PSResult[148], eax

    mov     eax, PS_GFX_LOAD_IP_FW
    call    PS_Cmd_Begin
    mov     eax, PSResult[32]
    sub     eax, PS_BUF_OFFSET
    mov     edx, PSResult[36]
    sbb     edx, 0
    add     eax, PS_FW_OFFSET
    adc     edx, 0
    mov     [edi+PS_CMD_FIELDS_AT+0], eax
    mov     [edi+PS_CMD_FIELDS_AT+4], edx
    mov     eax, PSFwBytes
    mov     [edi+PS_CMD_FIELDS_AT+8], eax
    mov     dword ptr [edi+PS_CMD_FIELDS_AT+12], PS_FW_TYPE_SDMA0
    call    PS_Submit
    mov     PSResult[152], ecx
    jnc     short PS_Load_Fw_Done
    or      PSResult[4], PS_ST_LOAD_TIMEOUT
    jmp     short PS_Load_Exit
PS_Load_Fw_Done:
    mov     edi, PSBuf
    mov     eax, [edi+PS_CMD_AT+PS_RESP_STATUS_AT]
    mov     PSResult[156], eax
    mov     edx, [edi+PS_CMD_AT+PS_RESP_FW_LO_AT]
    mov     PSResult[160], edx
    mov     edx, [edi+PS_CMD_AT+PS_RESP_FW_HI_AT]
    mov     PSResult[164], edx
    test    eax, eax
    jnz     short PS_Load_Exit
    or      PSResult[4], PS_ST_LOAD_OK

PS_Load_Exit:
    ; SDMA0 afterwards, loaded or not.
    mov     edi, PSSdma
    mov     eax, [edi+PS_SDMA0_UCODE_ADDR]
    mov     PSResult[176], eax
    mov     eax, [edi+PS_SDMA0_STATUS_REG]
    mov     PSResult[180], eax
    mov     eax, [edi+PS_SDMA0_F32_CNTL]
    mov     PSResult[184], eax
    mov     eax, [edi+PS_SDMA0_VERSION]
    mov     PSResult[188], eax
    popad
    ret
EndProc PS_Load_Sdma

BeginProc PS_Run
    pushad

    mov     eax, PSMode
    mov     PSResult[112], eax
    cmp     eax, 1
    je      short PS_Run_Mode_Ok
    cmp     eax, 2
    je      short PS_Run_Check_Image
    or      PSResult[4], PS_ST_MODE_INVALID
    jmp     PS_Run_Done
PS_Run_Check_Image:
    mov     eax, PSFwBytes
    test    eax, eax
    jz      short PS_Run_Bad_Image
    cmp     eax, PS_FW_MAX
    ja      short PS_Run_Bad_Image
    test    eax, 3
    jz      short PS_Run_Mode_Ok
PS_Run_Bad_Image:
    or      PSResult[4], PS_ST_IMAGE_INVALID
    jmp     PS_Run_Done

PS_Run_Mode_Ok:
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
    mov     ebx, eax

    ; The BAR5 pages.
    mov     ecx, PS_PAGE_BYTES
    lea     eax, [ebx+PS_MP0_PAGE]
    call    PS_Map
    jc      PS_Run_Done
    mov     PSMp0, eax
    lea     eax, [ebx+PS_MM_PAGE]
    call    PS_Map
    jc      PS_Run_Done
    mov     PSMm, eax
    lea     eax, [ebx+PS_HDP_PAGE]
    call    PS_Map
    jc      PS_Run_Done
    mov     PSHdp, eax
    lea     eax, [ebx+PS_SDMA_PAGE]
    call    PS_Map
    jc      PS_Run_Done
    mov     PSSdma, eax
    ; The carve-out buffers and the image staging.
    mov     ebx, PSResult[12]
    and     ebx, NOT 0fh
    lea     eax, [ebx+PS_BUF_OFFSET]
    mov     ecx, PS_BUF_BYTES
    call    PS_Map
    jc      PS_Run_Done
    mov     PSBuf, eax
    lea     eax, [ebx+PS_FW_OFFSET]
    mov     ecx, PS_FW_MAX
    call    PS_Map
    jc      PS_Run_Done
    mov     PSFw, eax
    or      PSResult[4], PS_ST_MAPPED

    ; The carve-out's GPU address: FB_LOCATION_BASE in 16 MiB units
    ; (mmhub_v1_0: base << 24); its system address: FB_OFFSET << 24
    ; (gfxhub_v1_0_get_mc_fb_offset).
    mov     edi, PSMm
    mov     eax, [edi+PS_MM_FB_LOCATION_BASE]
    mov     PSResult[28], eax
    test    eax, eax
    jz      PS_Run_Bad_Fb
    cmp     eax, 0ffffffffh
    je      PS_Run_Bad_Fb
    mov     edx, eax
    shr     edx, 8
    shl     eax, 24
    push    eax
    push    edx
    add     eax, PS_BUF_OFFSET
    adc     edx, 0
    mov     PSResult[32], eax
    mov     PSResult[36], edx
    pop     edx
    pop     eax
    add     eax, PS_TMR_OFFSET
    adc     edx, 0
    mov     PSResult[120], eax
    mov     PSResult[124], edx

    mov     eax, [edi+PS_MM_FB_OFFSET]
    mov     PSResult[116], eax
    test    eax, eax
    jz      PS_Run_Bad_Fb
    cmp     eax, 0ffffffffh
    je      PS_Run_Bad_Fb
    mov     edx, eax
    shr     edx, 8
    shl     eax, 24
    add     eax, PS_TMR_OFFSET
    adc     edx, 0
    mov     PSResult[128], eax
    mov     PSResult[132], edx

    ; SDMA0 before.
    mov     edi, PSSdma
    mov     eax, [edi+PS_SDMA0_UCODE_ADDR]
    mov     PSResult[168], eax
    mov     eax, [edi+PS_SDMA0_F32_CNTL]
    mov     PSResult[172], eax

    ; The mailbox before.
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
    mov     PSFence, 0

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

    ; Mode 2: the commands, only through a ring the PSP took.
    cmp     PSMode, 2
    jne     short PS_Run_Destroy
    test    PSResult[4], PS_ST_CREATED
    jz      short PS_Run_Destroy
    call    PS_Load_Sdma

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
    mov     eax, [edi+PS_FENCE_AT]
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
    mov     PSHdp, eax
    mov     PSSdma, eax
    mov     PSBuf, eax
    mov     PSFw, eax
    mov     PSFence, eax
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
    jz      PS_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, PS_IN_MIN_BYTES
    jb      PS_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      PS_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], PS_RESULT_DWORDS * 4
    jb      PS_Dioc_Copy_Fail

    call    PS_Reset_Result
    mov     eax, [ebp+PS_IN_CONFIG]
    mov     PSConfig, eax
    mov     eax, [ebp+PS_IN_MODE]
    mov     PSMode, eax
    ; The image must lie inside the caller's buffer.
    mov     eax, [ebp+PS_IN_FW_BYTES]
    sub     ecx, PS_IN_FW
    cmp     eax, ecx
    jbe     short PS_Dioc_Image_Fits
    xor     eax, eax
PS_Dioc_Image_Fits:
    mov     PSFwBytes, eax
    lea     eax, [ebp+PS_IN_FW]
    mov     PSFwSource, eax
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
