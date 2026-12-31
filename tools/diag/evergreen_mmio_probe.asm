; AMD Evergreen (Radeon HD 5450 Cedar, HD 7470 Caicos, HD 5770 Juniper)
; and Trinity (HD 7660D, the A10-5700's graphics) read-only register probe
; VxD.
;
; Phase 2 of docs\plans\ati-evergreen-cedar.md, Phase 1 of
; docs\plans\ati-evergreen-juniper-caicos.md and of
; docs\plans\ati-trinity-hd7660d.md. Maps the 128 KiB register
; BAR (BAR2, a 64-bit memory BAR) and reads a caller's list of offsets, each
; twice. The Rage 128 probe (r128_mmio_probe.asm) is the model.
;
; Writes: none to memory. 0CF8h is saved and restored around each
; configuration read. Mapping a physical range with _MapPhysToLinear changes
; no device state. On the device, one register only, and only for an
; offset the caller marks with EG_SMC_FLAG on Trinity: TN_SMC_IND_INDEX_0
; (200h, Linux evergreen_reg.h), set to the SMC address, TN_SMC_IND_DATA_0
; (204h) read, and the index put back as found, with interrupts off. Those
; addresses must lie in the SMU's sclk DPM block (trinityd.h:
; SMU_SCLK_DPM_STATE_0_CNTL_0 1F000h, eight states 20h apart,
; SMU_SCLK_DPM_CNTL 1F100h and the registers up to SMU_S_PG_CNTL 1F118h),
; which Linux trinity_dpm.c reads the same way (RREG32_SMC). Nothing in
; this driver uses the SMC index, so there is no reader to race.
; And DIOC 2 (EG_Set_Sclk, V9XEGMM /sclk:XX): the engine clock's divider
; ID written to 600h with the VBIOS's own handshake, Trinity only, only
; the two IDs at the boot voltage.
; (docs\decisions\2026-11-19-trinity-engine-clock-200mhz.md)
;
; The caller names the device by its configuration address; the VxD reads
; the id and BAR2 itself and refuses anything that is not 1002:68F9, 6778,
; 68B8 or 9901 with a 128 KiB-aligned memory BAR2 below 4 GiB. Trinity
; (Linux CHIP_ARUBA) keeps its registers in BAR2 as Evergreen does: Linux
; radeon_device.c maps BAR5 only from Bonaire on. A 64-bit BAR (type bits 2:1 =
; 10b) must read 0 in its high half at 1Ch, or nothing is mapped: half of a
; BAR above 4 GiB would map some other physical range.
;
; Evergreen keeps no copy of configuration space in the register file that
; any source to hand names, so the identity check after mapping is weaker
; than the Rage 128's: CONFIG_MEMSIZE (5428h, MiB on Evergreen, Linux
; evergreen.c evergreen_mc_init) must be non-zero and at most 4096. A
; window that decodes nothing reads FFFFFFFFh and fails it.
;
; Offsets are accepted only inside EGWindows below: the display audio
; block's (all six DIG encoders, 2026-12-02), and otherwise only for the four
; display controllers Cedar and Caicos have (Linux radeon_asic.c: num_crtc
; = 4 for CHIP_CEDAR and CHIP_CAICOS; Juniper's fifth and sixth are not
; read yet). Left out on purpose, because a read has a side effect or
; reads through an index:
;   0000h-001Bh  MM_INDEX / MM_DATA, the PIF PHY index/data pairs, and
;                MM_INDEX_HI (evergreen_reg.h);
;   0100h-0107h  RCU_IND_INDEX / RCU_IND_DATA, where Juniper's backend
;                fuses are (evergreen_gpu_init reads them through it);
;   08F8h-08FFh  CG_IND_ADDR / CG_IND_DATA;
;   5480h        HDP_MEM_COHERENCY_FLUSH_CNTL, a flush trigger;
;   69E8h-69F3h  DC_LUT_SEQ_COLOR, DC_LUT_PWL_DATA, DC_LUT_30_COLOR: the
;                palette data ports, whose access advances the LUT index.
; Offsets are Linux radeon's evergreend.h, evergreen_reg.h, r600d.h and nid.h
; (build\external\evergreen\linux-radeon\), not checked against any AMD
; register guide: none for these blocks was found.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device EGMM, 1, 0, EG_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

EG_MAGIC                equ 4d4d4745h ; "EGMM"
EG_DIOC_CAPTURE         equ 1
EG_VENDOR_ATI           equ 1002h
EG_DEVICE_CEDAR         equ 68f9h
EG_DEVICE_CAICOS        equ 6778h
EG_DEVICE_JUNIPER       equ 68b8h
EG_DEVICE_TRINITY       equ 9901h
EG_DEVICE_TURKS         equ 675dh
EG_CFG_BAR2            equ 18h
EG_CFG_BAR2_HIGH        equ 1ch
EG_MMIO_BYTES           equ 00020000h
EG_BASE_ALIGN           equ 0001ffffh
EG_BAR_IO               equ 00000001h
EG_BAR_TYPE_MASK        equ 00000006h
EG_BAR_TYPE_64          equ 00000004h
EG_CONFIG_MEMSIZE       equ 5428h
EG_MEMSIZE_MAX_MIB      equ 4096
EG_OFFSET_MAX           equ 256
EG_SMC_FLAG             equ 80000000h
EG_SMC_INDEX            equ 0200h
EG_SMC_DATA             equ 0204h
EG_SMC_FIRST            equ 1f000h
EG_SMC_LIMIT            equ 1f120h
EG_SMC_GNB_TEMP         equ 1f390h  ; TN_CURRENT_GNB_TEMP (nid.h)

; Status bits returned to the publisher.
EG_ST_ATI               equ 00000001h
EG_ST_BASE_INVALID      equ 00000002h
EG_ST_MMIO_MAPPED       equ 00000004h
EG_ST_IDENTITY_MATCH    equ 00000008h
EG_ST_OFFSETS_REFUSED   equ 00000010h
EG_ST_SNAPSHOT_TAKEN    equ 00000020h
EG_ST_BAR_64            equ 00000040h
EG_ST_NOT_ACCEPTED      equ 00000080h
EG_ST_ADDRESS_INVALID   equ 00000100h
EG_ST_BAR_ABOVE_4G      equ 00000200h
EG_ST_SMC_NOT_TRINITY   equ 00000400h

; Input from V9XEGMM.EXE.
EG_IN_CONFIG            equ 0
EG_IN_COUNT             equ 4
EG_IN_OFFSETS           equ 8
EG_IN_MIN_BYTES         equ 8

; Output layout, in dwords. Must match struct v9x_egmm_result in
; evergreen_mmio_probe_win32.c.
EG_HEADER_DWORDS        equ 16
EG_RESULT_DWORDS        equ (EG_HEADER_DWORDS + EG_OFFSET_MAX * 3)

VxD_LOCKED_DATA_SEG

; Accepted windows: start, limit (exclusive). The display blocks repeat at
; the CRTC offsets 0, 0C00h, 9800h and A400h (evergreen_reg.h).
EGWindows label dword
    dd 0300h, 0340h     ; VGA_RENDER_CONTROL, VGA memory base, D1/D2 VGA control
    dd 0600h, 0608h     ; Trinity: the engine clock's divider ID and its
                        ; ready bit, as the VBIOS's GetEngineClock and
                        ; SetEngineClock use them (EG_DIOC_SCLK below)
    dd 0670h, 0674h     ; GENERAL_PWRMGT (trinityd.h)
    dd 0684h, 0688h     ; TARGET_AND_CURRENT_PROFILE_INDEX (trinityd.h)
    dd 0e50h, 0e54h     ; SRBM_STATUS
    dd 0e60h, 0e64h     ; SRBM_SOFT_RESET
    dd 0ec4h, 0ec8h     ; SRBM_STATUS2
    dd 1400h, 1404h     ; VM_L2_CNTL
    dd 1410h, 1414h     ; VM_CONTEXT0_CNTL
    dd 2004h, 2008h     ; MC_SHARED_CHMAP
    dd 2024h, 2040h     ; MC_VM_FB_LOCATION, AGP_TOP/BOT/BASE, SYSTEM_APERTURE_*
    dd 2760h, 2764h     ; MC_ARB_RAMCFG
    dd 28c8h, 28cch     ; MC_SEQ_SUP_CNTL (nid.h)
    dd 29d0h, 29d4h     ; MC_IO_PAD_CNTL_D0 (nid.h)
    dd 2a00h, 2a04h     ; MC_SEQ_MISC0 (nid.h)
    dd 2c04h, 2c10h     ; HDP_NONSURFACE_BASE/INFO/SIZE
    dd 2f48h, 2f4ch     ; HDP_ADDR_CONFIG
    dd 3f00h, 3f04h     ; RLC_CNTL
    dd 3f10h, 3f1ch     ; TN_RLC_SAVE_AND_RESTORE_BASE, TN_RLC_LB_CNTR_MAX/INIT
    dd 3f20h, 3f24h     ; TN_RLC_CLEAR_STATE_RESTORE_BASE
    dd 3f88h, 3f8ch     ; CC_SYS_RB_BACKEND_DISABLE
    dd 3fc4h, 3fc8h     ; RLC_GFX_INDEX (nid.h)
    dd 3fe4h, 3ff0h     ; TN_RLC_LB_INIT_SIMD_MASK .. TN_RLC_LB_PARAMS
    dd 5420h, 542ch     ; BUS_CNTL, CONFIG_CNTL, CONFIG_MEMSIZE
    dd 5490h, 5494h     ; BIF_FB_EN
    dd 8010h, 8018h     ; GRBM_STATUS, GRBM_STATUS_SE0
    dd 8020h, 8024h     ; GRBM_SOFT_RESET
    dd 802ch, 8030h     ; GRBM_GFX_INDEX (nid.h)
    dd 8680h, 8684h     ; CP_STAT
    dd 86d8h, 86dch     ; CP_ME_CNTL
    dd 86f8h, 8704h     ; CP_RB2_RPTR, CP_RB1_RPTR, CP_RB0_RPTR (nid.h)
    dd 8950h, 8958h     ; CC_GC_SHADER_PIPE_CONFIG, GC_USER_SHADER_PIPE_CONFIG
    dd 98f4h, 98fch     ; CC_RB_BACKEND_DISABLE, GB_ADDR_CONFIG
    dd 9b7ch, 9b80h     ; GC_USER_RB_BACKEND_DISABLE
    dd 0c100h, 0c118h   ; CP_RB_BASE, CP_RB_CNTL .. CP_RB_WPTR
    dd 0c180h, 0c1a8h   ; CP_RB1_BASE .. CP_RB2_WPTR (nid.h)
    dd 0d000h, 0d038h   ; DMA_RB_CNTL .. DMA_STATUS_REG
    dd 0d800h, 0d838h   ; the second DMA engine's (DMA1_REGISTER_OFFSET, nid.h)
    dd 0d044h, 0d04ch   ; DMA_SEM_*_TIMER_CNTL
    dd 0d0b8h, 0d0c0h   ; DMA_TILING_CONFIG, DMA_MODE
    ; CRTC0
    dd 6800h, 684ch     ; GRPH_ENABLE .. GRPH_FLIP_CONTROL
    dd 6998h, 69bch     ; CUR_CONTROL .. CUR_UPDATE
    dd 69e0h, 69e8h     ; DC_LUT_RW_MODE, DC_LUT_RW_INDEX
    dd 69f4h, 6a1ch     ; DC_LUT_VGA_ACCESS_ENABLE .. DC_LUT_WHITE_OFFSET_RED
    dd 6d70h, 6d78h     ; VIEWPORT_START, VIEWPORT_SIZE
    dd 6e34h, 6e38h     ; CRTC_V_BLANK_START_END
    dd 6e70h, 6e78h     ; CRTC_CONTROL, CRTC_BLANK_CONTROL
    dd 6e8ch, 6e94h     ; CRTC_STATUS, CRTC_STATUS_POSITION
    dd 6ea0h, 6ea4h     ; CRTC_STATUS_HV_COUNT
    dd 6ed4h, 6ed8h     ; CRTC_UPDATE_LOCK
    dd 6ef4h, 6efch     ; MASTER_UPDATE_LOCK, MASTER_UPDATE_MODE
    ; CRTC1 (+0C00h)
    dd 7400h, 744ch
    dd 7598h, 75bch
    dd 75e0h, 75e8h
    dd 75f4h, 761ch
    dd 7970h, 7978h
    dd 7a34h, 7a38h
    dd 7a70h, 7a78h
    dd 7a8ch, 7a94h
    dd 7aa0h, 7aa4h
    dd 7ad4h, 7ad8h
    dd 7af4h, 7afch
    ; CRTC2 (+9800h)
    dd 10000h, 1004ch
    dd 10198h, 101bch
    dd 101e0h, 101e8h
    dd 101f4h, 1021ch
    dd 10570h, 10578h
    dd 10634h, 10638h
    dd 10670h, 10678h
    dd 1068ch, 10694h
    dd 106a0h, 106a4h
    dd 106d4h, 106d8h
    dd 106f4h, 106fch
    ; CRTC3 (+A400h)
    dd 10c00h, 10c4ch
    dd 10d98h, 10dbch
    dd 10de0h, 10de8h
    dd 10df4h, 10e1ch
    dd 11170h, 11178h
    dd 11234h, 11238h
    dd 11270h, 11278h
    dd 1128ch, 11294h
    dd 112a0h, 112a4h
    dd 112d4h, 112d8h
    dd 112f4h, 112fch
    ; The scaler and border, and the output timing (V9XEGMM /fit,
    ; docs\plans\ati-image-size.md): 6D00h-6D8Fh, 6E00h-6E3Fh, each display
    ; controller's.
    dd 6d00h, 6d90h
    dd 6e00h, 6e40h
    dd 7900h, 7990h
    dd 7a00h, 7a40h
    dd 10500h, 10590h
    dd 10600h, 10640h
    dd 11100h, 11190h
    dd 11200h, 11240h
    ; Display audio (V9XEGMM /audio, docs\plans\display-audio-hdmi-dp.md
    ; Phase 0): the audio DTOs, the azalia pin registers DCE4 keeps as
    ; plain MMIO (evergreend.h; Linux radeon_audio.c dce4_funcs reads them
    ; with RREG32, no index), and each of the six DIG encoders' HDMI, AFMT
    ; and DP secondary-stream registers (Linux radeon_afmt_init: six AFMT
    ; blocks on DCE4 other than DCE4.1; DIG offsets NI_DIG0-5, DP offsets
    ; EVERGREEN_DP0-5 in evergreen_reg.h). Status registers only read.
    dd 05ach, 05b8h     ; DCCG_AUDIO_DTO_SOURCE, DTO0_PHASE, DTO0_MODULE
    dd 05bch, 05c8h     ; DCCG_AUDIO_DTO0_CNTL, DTO1_PHASE, DTO1_MODULE
    dd 05cch, 05d0h     ; DCCG_AUDIO_DTO1_CNTL
    dd 5e78h, 5e7ch     ; AZ_HOT_PLUG_CONTROL
    dd 5f78h, 5f7ch     ; AZ_F0_CODEC_PIN0_CONTROL_CHANNEL_SPEAKER
    dd 5f84h, 5fbch     ; AZ_F0_CODEC_PIN0_CONTROL_AUDIO_DESCRIPTOR0-13
    dd 5fe4h, 5ff0h     ; AZ_CHANNEL_COUNT_CONTROL, _RESPONSE_LIPSYNC, _HBR
    dd 5ff4h, 6000h     ; _RESPONSE_AV_ASSOCIATION0/1, _AV_NUMBER
    ; DIG0 (+0h)
    dd 7000h, 7004h     ; DIG_FE_CNTL
    dd 7030h, 7050h     ; HDMI_CONTROL .. HDMI_GENERIC_PACKET_CONTROL
    dd 7058h, 7060h     ; HDMI_GC, AFMT_AUDIO_PACKET_CONTROL2
    dd 70dch, 710ch     ; HDMI_ACR_32_0 .. AFMT_60958_1
    dd 7120h, 7124h     ; AFMT_60958_2
    dd 7128h, 7138h     ; AFMT_STATUS .. AFMT_INFOFRAME_CONTROL0
    dd 7140h, 7148h     ; DIG_BE_CNTL, DIG_BE_EN_CNTL
    dd 7280h, 7284h     ; DP_SEC_CNTL
    dd 7294h, 7298h     ; DP_SEC_AUD_N
    dd 72a4h, 72a8h     ; DP_SEC_TIMESTAMP
    dd 730ch, 7310h     ; DP_VID_STREAM_CNTL
    ; DIG1 (+0C00h)
    dd 7c00h, 7c04h
    dd 7c30h, 7c50h
    dd 7c58h, 7c60h
    dd 7cdch, 7d0ch
    dd 7d20h, 7d24h
    dd 7d28h, 7d38h
    dd 7d40h, 7d48h
    dd 7e80h, 7e84h
    dd 7e94h, 7e98h
    dd 7ea4h, 7ea8h
    dd 7f0ch, 7f10h
    ; DIG2 (+9800h)
    dd 10800h, 10804h
    dd 10830h, 10850h
    dd 10858h, 10860h
    dd 108dch, 1090ch
    dd 10920h, 10924h
    dd 10928h, 10938h
    dd 10940h, 10948h
    dd 10a80h, 10a84h
    dd 10a94h, 10a98h
    dd 10aa4h, 10aa8h
    dd 10b0ch, 10b10h
    ; DIG3 (+0A400h)
    dd 11400h, 11404h
    dd 11430h, 11450h
    dd 11458h, 11460h
    dd 114dch, 1150ch
    dd 11520h, 11524h
    dd 11528h, 11538h
    dd 11540h, 11548h
    dd 11680h, 11684h
    dd 11694h, 11698h
    dd 116a4h, 116a8h
    dd 1170ch, 11710h
    ; DIG4 (+0B000h)
    dd 12000h, 12004h
    dd 12030h, 12050h
    dd 12058h, 12060h
    dd 120dch, 1210ch
    dd 12120h, 12124h
    dd 12128h, 12138h
    dd 12140h, 12148h
    dd 12280h, 12284h
    dd 12294h, 12298h
    dd 122a4h, 122a8h
    dd 1230ch, 12310h
    ; DIG5 (+0BC00h)
    dd 12c00h, 12c04h
    dd 12c30h, 12c50h
    dd 12c58h, 12c60h
    dd 12cdch, 12d0ch
    dd 12d20h, 12d24h
    dd 12d28h, 12d38h
    dd 12d40h, 12d48h
    dd 12e80h, 12e84h
    dd 12e94h, 12e98h
    dd 12ea4h, 12ea8h
    dd 12f0ch, 12f10h
EG_WINDOW_COUNT         equ 158

EGResult label dword
    dd EG_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR2 as read
    dd 0                        ; 04 offsets accepted
    dd 0                        ; 05 CONFIG_MEMSIZE through the BAR
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first offset refused, if any
    dd 0                        ; 08 configuration address used
    dd 0                        ; 09 BAR2 high dword (1Ch), 64-bit BARs only
    dd 0                        ; 10 reserved
    dd 0                        ; 11 reserved
    dd 0                        ; 12 reserved
    dd 0                        ; 13 reserved
    dd 0                        ; 14 reserved
    dd 0                        ; 15 reserved
EGOffsets    dd EG_OFFSET_MAX dup (0)
EGFirst      dd EG_OFFSET_MAX dup (0)
EGSecond     dd EG_OFFSET_MAX dup (0)
EGConfig     dd 0
EGMmio       dd 0
EGSmcCount   dd 0
EGSclk       dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc EG_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     EGResult[24], eax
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
EndProc EG_Pci_Read

; EDX = offset. Returns CF clear if it lies in an accepted window.
BeginProc EG_Offset_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short EG_Offset_Refused
    ; An SMC address: only inside the SMU's sclk DPM block, or the GNB
    ; temperature that shows the pair decodes; counted so EG_Capture can
    ; refuse the list on anything but Trinity.
    test    edx, EG_SMC_FLAG
    jz      short EG_Offset_Mmio
    mov     ecx, edx
    and     ecx, NOT EG_SMC_FLAG
    cmp     ecx, EG_SMC_GNB_TEMP
    je      short EG_Offset_Smc
    cmp     ecx, EG_SMC_FIRST
    jb      short EG_Offset_Refused
    cmp     ecx, EG_SMC_LIMIT
    jae     short EG_Offset_Refused
EG_Offset_Smc:
    inc     EGSmcCount
    pop     esi
    pop     ecx
    clc
    ret
EG_Offset_Mmio:
    mov     esi, OFFSET32 EGWindows
    mov     ecx, EG_WINDOW_COUNT
EG_Offset_Next:
    cmp     edx, [esi]
    jb      short EG_Offset_Skip
    cmp     edx, [esi+4]
    jb      short EG_Offset_Accepted
EG_Offset_Skip:
    add     esi, 8
    dec     ecx
    jnz     short EG_Offset_Next
EG_Offset_Refused:
    pop     esi
    pop     ecx
    stc
    ret
EG_Offset_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc EG_Offset_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the offset list,
; refusing the whole list if any entry is unaligned or outside the windows.
BeginProc EG_Accept_Offsets
    pushad
    mov     EGResult[16], 0
    sub     ecx, EG_IN_OFFSETS
    shr     ecx, 2
    mov     eax, [ebp+EG_IN_COUNT]
    cmp     eax, EG_OFFSET_MAX
    ja      short EG_Accept_Refused
    cmp     eax, ecx
    ja      short EG_Accept_Refused
    mov     ecx, eax
    lea     esi, [ebp+EG_IN_OFFSETS]
    mov     edi, OFFSET32 EGOffsets
    jecxz   short EG_Accept_Done
EG_Accept_Next:
    mov     edx, [esi]
    call    EG_Offset_Allowed
    jc      short EG_Accept_Refused_At
    mov     [edi], edx
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short EG_Accept_Next
EG_Accept_Done:
    mov     eax, [ebp+EG_IN_COUNT]
    mov     EGResult[16], eax
    popad
    ret
EG_Accept_Refused_At:
    mov     EGResult[28], edx
EG_Accept_Refused:
    or      EGResult[4], EG_ST_OFFSETS_REFUSED
    popad
    ret
EndProc EG_Accept_Offsets

; EDI = destination. Reads every accepted offset through the mapping.
BeginProc EG_Read_Snapshot
    pushad
    mov     ecx, EGResult[16]
    mov     ebx, OFFSET32 EGOffsets
    mov     esi, EGMmio
    jecxz   short EG_Read_Snapshot_Done
EG_Read_Snapshot_Next:
    mov     eax, [ebx]
    test    eax, EG_SMC_FLAG
    jnz     short EG_Read_Snapshot_Smc
    mov     eax, [esi+eax]
    mov     [edi], eax
    jmp     short EG_Read_Snapshot_Step
EG_Read_Snapshot_Smc:
    ; The index as found, the address, the data, the index put back; no
    ; interrupt in between.
    and     eax, NOT EG_SMC_FLAG
    pushfd
    cli
    mov     edx, [esi+EG_SMC_INDEX]
    mov     [esi+EG_SMC_INDEX], eax
    mov     eax, [esi+EG_SMC_DATA]
    mov     [esi+EG_SMC_INDEX], edx
    popfd
    mov     [edi], eax
EG_Read_Snapshot_Step:
    add     ebx, 4
    add     edi, 4
    dec     ecx
    jnz     short EG_Read_Snapshot_Next
EG_Read_Snapshot_Done:
    popad
    ret
EndProc EG_Read_Snapshot

BeginProc EG_Capture
    pushad

    ; A configuration address: enable bit set, register field zero, and
    ; nothing in the reserved bits 30:24.
    mov     eax, EGConfig
    mov     EGResult[32], eax
    test    eax, 80000000h
    jz      EG_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     EG_Capture_Bad_Address

    call    EG_Pci_Read
    mov     EGResult[8], eax
    cmp     ax, EG_VENDOR_ATI
    jne     EG_Capture_Bad_Base
    or      EGResult[4], EG_ST_ATI
    shr     eax, 16
    cmp     ax, EG_DEVICE_TRINITY
    je      short EG_Capture_Check_Base
    cmp     ax, EG_DEVICE_CEDAR
    je      short EG_Capture_Not_Trinity
    cmp     ax, EG_DEVICE_CAICOS
    je      short EG_Capture_Not_Trinity
    cmp     ax, EG_DEVICE_JUNIPER
    je      short EG_Capture_Not_Trinity
    cmp     ax, EG_DEVICE_TURKS
    je      short EG_Capture_Not_Trinity
    or      EGResult[4], EG_ST_NOT_ACCEPTED
    jmp     EG_Capture_Done

    ; The SMC index pair is Trinity's (TN_SMC_IND_*): a list naming SMC
    ; addresses on any other chip is refused whole, before anything maps.
EG_Capture_Not_Trinity:
    cmp     EGSmcCount, 0
    je      short EG_Capture_Check_Base
    or      EGResult[4], EG_ST_SMC_NOT_TRINITY OR EG_ST_OFFSETS_REFUSED
    jmp     EG_Capture_Done

EG_Capture_Check_Base:
    mov     eax, EGConfig
    or      eax, EG_CFG_BAR2
    call    EG_Pci_Read
    mov     EGResult[12], eax
    test    eax, EG_BAR_IO
    jnz     EG_Capture_Bad_Base
    mov     edx, eax
    and     edx, EG_BAR_TYPE_MASK
    cmp     edx, EG_BAR_TYPE_64
    jne     short EG_Capture_Low_Base

    ; A 64-bit BAR: its high half must be zero.
    or      EGResult[4], EG_ST_BAR_64
    push    eax
    mov     eax, EGConfig
    or      eax, EG_CFG_BAR2_HIGH
    call    EG_Pci_Read
    mov     EGResult[36], eax
    test    eax, eax
    pop     eax
    jz      short EG_Capture_Low_Base
    or      EGResult[4], EG_ST_BAR_ABOVE_4G
    jmp     EG_Capture_Bad_Base

EG_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      EG_Capture_Bad_Base
    test    eax, EG_BASE_ALIGN
    jnz     EG_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,EG_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      EG_Capture_Done
    mov     EGMmio, eax
    or      EGResult[4], EG_ST_MMIO_MAPPED

    mov     edx, [eax+EG_CONFIG_MEMSIZE]
    mov     EGResult[20], edx
    test    edx, edx
    jz      short EG_Capture_Done
    cmp     edx, EG_MEMSIZE_MAX_MIB
    ja      short EG_Capture_Done
    or      EGResult[4], EG_ST_IDENTITY_MATCH

    mov     edi, OFFSET32 EGFirst
    call    EG_Read_Snapshot
    mov     edi, OFFSET32 EGSecond
    call    EG_Read_Snapshot
    or      EGResult[4], EG_ST_SNAPSHOT_TAKEN
    jmp     short EG_Capture_Done

EG_Capture_Bad_Address:
    or      EGResult[4], EG_ST_ADDRESS_INVALID
    jmp     short EG_Capture_Done
EG_Capture_Bad_Base:
    or      EGResult[4], EG_ST_BASE_INVALID
EG_Capture_Done:
    popad
    ret
EndProc EG_Capture

BeginProc EG_Reset_Result
    pushad
    mov     edi, OFFSET32 EGResult + 4
    mov     ecx, EG_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     EGMmio, eax
    mov     EGSmcCount, eax
    popad
    ret
EndProc EG_Reset_Result

; DIOC 2, Trinity's engine clock: the VBIOS's SetEngineClock replayed
; (simulated against M-D7TFW4's VBIOS: ComputeMemoryEnginePLL turns the
; clock into a dentist divider ID, then the table waits for 604h bit 0,
; writes the ID to 600h and waits again; docs\decisions\2026-11-19-
; trinity-engine-clock-200mhz.md). The input is the capture's, with no
; offsets, and the ID at EG_IN_SCLK_DID. Refused, with nothing written,
; unless the capture mapped a Trinity with its identity check passed, the
; ID is one of the two at the boot voltage (46h, 200 MHz; 32h, 304 MHz, by
; trinity_convert_did_to_freq from the 3800 MHz VCO), and 604h is ready
; first. Bits above the ID's byte in 600h are kept as read.
; Out, in the header's spare dwords: 10 the ID asked for, 11 and 12 600h
; before and after, 13 604h before, 14 the polls to the first ready, 15 to
; the second.
EG_DIOC_SCLK            equ 2
EG_IN_SCLK_DID          equ 8
EG_IN_SCLK_BYTES        equ 12
EG_SCLK_DID_REG         equ 0600h
EG_SCLK_READY_REG       equ 0604h
EG_SCLK_READY           equ 00000001h
EG_SCLK_DID_200         equ 46h
EG_SCLK_DID_304         equ 32h
EG_SCLK_POLLS           equ 1000000
EG_ST_SCLK_REFUSED      equ 00000800h
EG_ST_SCLK_WRITTEN      equ 00001000h
EG_ST_SCLK_READY_AFTER  equ 00002000h

; EBP = DIOC input. After EG_Capture with no offsets.
BeginProc EG_Set_Sclk
    pushad
    mov     eax, [ebp+EG_IN_SCLK_DID]
    mov     EGResult[40], eax
    test    EGResult[4], EG_ST_IDENTITY_MATCH
    jz      EG_Set_Sclk_Refused
    mov     edx, EGResult[8]
    shr     edx, 16
    cmp     dx, EG_DEVICE_TRINITY
    jne     EG_Set_Sclk_Refused
    cmp     eax, EG_SCLK_DID_200
    je      short EG_Set_Sclk_Allowed
    cmp     eax, EG_SCLK_DID_304
    jne     EG_Set_Sclk_Refused
EG_Set_Sclk_Allowed:
    mov     esi, EGMmio
    mov     edx, [esi+EG_SCLK_DID_REG]
    mov     EGResult[44], edx
    mov     edx, [esi+EG_SCLK_READY_REG]
    mov     EGResult[52], edx
    xor     ecx, ecx
EG_Set_Sclk_Wait1:
    test    dword ptr [esi+EG_SCLK_READY_REG], EG_SCLK_READY
    jnz     short EG_Set_Sclk_Write
    inc     ecx
    cmp     ecx, EG_SCLK_POLLS
    jb      short EG_Set_Sclk_Wait1
    mov     EGResult[56], ecx
    jmp     short EG_Set_Sclk_Refused
EG_Set_Sclk_Write:
    mov     EGResult[56], ecx
    mov     edx, [esi+EG_SCLK_DID_REG]
    and     edx, NOT 0ffh
    or      edx, eax
    mov     [esi+EG_SCLK_DID_REG], edx
    or      EGResult[4], EG_ST_SCLK_WRITTEN
    xor     ecx, ecx
EG_Set_Sclk_Wait2:
    test    dword ptr [esi+EG_SCLK_READY_REG], EG_SCLK_READY
    jnz     short EG_Set_Sclk_Ready
    inc     ecx
    cmp     ecx, EG_SCLK_POLLS
    jb      short EG_Set_Sclk_Wait2
    jmp     short EG_Set_Sclk_After
EG_Set_Sclk_Ready:
    or      EGResult[4], EG_ST_SCLK_READY_AFTER
EG_Set_Sclk_After:
    mov     EGResult[60], ecx
    mov     edx, [esi+EG_SCLK_DID_REG]
    mov     EGResult[48], edx
    popad
    ret
EG_Set_Sclk_Refused:
    or      EGResult[4], EG_ST_SCLK_REFUSED
    popad
    ret
EndProc EG_Set_Sclk

BeginProc EG_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      EG_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      EG_Dioc_Ok
    cmp     ecx, EG_DIOC_SCLK
    je      short EG_Dioc_Clock_Request
    cmp     ecx, EG_DIOC_CAPTURE
    jne     EG_Dioc_Fail
    mov     EGSclk, 0
    jmp     short EG_Dioc_Go
EG_Dioc_Clock_Request:
    mov     EGSclk, 1

EG_Dioc_Go:
    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      EG_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, EG_IN_MIN_BYTES
    jb      EG_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      EG_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], EG_RESULT_DWORDS * 4
    jb      EG_Dioc_Copy_Fail

    call    EG_Reset_Result
    mov     eax, [ebp+EG_IN_CONFIG]
    mov     EGConfig, eax
    cmp     EGSclk, 0
    je      short EG_Dioc_Offsets
    ; The clock request: no offsets, and room for the ID.
    cmp     ecx, EG_IN_SCLK_BYTES
    jb      short EG_Dioc_Sclk_Refused
    cmp     dword ptr [ebp+EG_IN_COUNT], 0
    jne     short EG_Dioc_Sclk_Refused
    call    EG_Capture
    call    EG_Set_Sclk
    jmp     short EG_Dioc_Copy_Out
EG_Dioc_Sclk_Refused:
    or      EGResult[4], EG_ST_SCLK_REFUSED
    jmp     short EG_Dioc_Copy_Out
EG_Dioc_Offsets:
    call    EG_Accept_Offsets
    test    EGResult[4], EG_ST_OFFSETS_REFUSED
    jnz     short EG_Dioc_Copy_Out
    call    EG_Capture

EG_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 EGResult
    mov     ecx, EG_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short EG_Dioc_Copy_Done
    mov     dword ptr [eax], EG_RESULT_DWORDS * 4
EG_Dioc_Copy_Done:
    popad
EG_Dioc_Ok:
    xor     eax, eax
    ret

EG_Dioc_Copy_Fail:
    popad
EG_Dioc_Fail:
    mov     eax, 1
    ret
EndProc EG_W32_DeviceIoControl

BeginProc EG_Dynamic_Init
    clc
    ret
EndProc EG_Dynamic_Init

BeginProc EG_Dynamic_Exit
    clc
    ret
EndProc EG_Dynamic_Exit

Begin_Control_Dispatch EG
    Control_Dispatch Sys_Dynamic_Device_Init, EG_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, EG_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, EG_W32_DeviceIoControl
End_Control_Dispatch EG

VxD_LOCKED_CODE_ENDS

end
