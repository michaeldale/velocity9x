; AMD Carrizo (Radeon R7E, GCN 3) read-only register probe VxD.
;
; Phase 2 of docs\plans\ati-carrizo-gfx8.md. Maps the 256 KiB register BAR
; (BAR5, at configuration 24h, on every GCN chip from Bonaire on: Linux
; amdgpu_device.c) and reads a caller's list of offsets, each twice. The
; Evergreen probe (evergreen_mmio_probe.asm) is the model.
;
; Writes: one register, the SMU's indirect index MP0PUB_IND_INDEX (600h),
; and only to read three dwords of the SMU firmware header through
; MP0PUB_IND_DATA (604h): its version, which engines' microcode it has
; loaded, and its signature (Linux smu8_smumgr.c smu8_check_fw_load_finish,
; smu8.h SMU8_Firmware_Header at 1001FF80h). The index is read first and
; written back afterwards, with interrupts off throughout; nothing else on
; Windows 98 uses it. Nothing else on the device or in memory is written.
; 0CF8h is saved and restored around each configuration read. Mapping a
; physical range with _MapPhysToLinear changes no device state.
;
; The caller names the device by its configuration address; the VxD reads
; the id and BAR5 itself and refuses anything that is not 1002:9874 with a
; 256 KiB-aligned 32-bit memory BAR5 below 4 GiB. BAR5 cannot be a 64-bit
; BAR (its high half would be 28h, the CardBus CIS pointer), so one that
; claims to be is refused.
;
; The identity check after mapping is Evergreen's: CONFIG_MEMSIZE (5428h,
; MiB, Linux gmc_v8_0.c gmc_v8_0_mc_init) must be non-zero and at most 4096.
; A window that decodes nothing reads FFFFFFFFh and fails it. The SMU reads
; run only after it passes.
;
; Offsets are accepted only inside CZWindows below, and only for the three
; display controllers Carrizo has (Linux dce_v11_0.c: num_crtc = 3 for
; CHIP_CARRIZO). Left out on purpose, because a read has a side effect or
; reads through an index:
;   0000h-001Bh  MM_INDEX / MM_DATA and MM_INDEX_HI (bif_5_0_d.h);
;   0314h, 031Ch VGA_TEST_DEBUG_INDEX / _DATA;
;   0600h-0607h  MP0PUB_IND_INDEX / _DATA, read only through CZ_Smu_Read;
;   5480h        HDP_MEM_COHERENCY_FLUSH_CNTL, a flush trigger;
;   6E84h-6E8Bh  CRTC_PIXEL_DATA_READBACK0/1;
;   D000h-D007h  SDMA0_UCODE_ADDR / _DATA, and SDMA1's at D800h;
;   D060h-D067h  SDMA_PGFSM_WRITE / _READ;
;   3E050h-3E0FFh the CP and RLC microcode address/data ports.
; Offsets are Linux amdgpu's register headers (dword indices times four;
; build\external\carrizo\linux\), not checked against any AMD register
; guide: none for these blocks was found.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device CZMM, 1, 0, CZ_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

CZ_MAGIC                equ 4d4d5a43h ; "CZMM"
CZ_DIOC_CAPTURE         equ 1
; The capture plus two SMU queries (Phase 1 of docs\plans\ati-carrizo-
; sclk-dpm.md): GetFeatureStatus and GetMaxSclkLevel through the SMU's
; message registers. Opt-in; code 1 stays read-only but for the SMU index.
CZ_DIOC_CAPTURE_QUERY   equ 2
; Phase 2: 10h + level enables sclk DPM (unless on) and pins sclk to that
; level, then captures, so [Clocks] reads the result. 10h-17h.
CZ_DIOC_PIN_BASE        equ 10h
CZ_DIOC_PIN_LAST        equ 17h
; 20h sends the one SMU message the input names after the offset list
; (message, argument), then captures. For trying amdgpu's other smu8
; messages one at a time without a rebuild.
CZ_DIOC_MESSAGE         equ 20h
CZ_IN_MESSAGE           equ (CZ_IN_OFFSETS + CZ_OFFSET_MAX * 4)
CZ_IN_MESSAGE_BYTES     equ (CZ_IN_MESSAGE + 8)
; Family 15h northbridge, bus 0 device 18h function 5: NB P-state control
; (170h) and status (174h), and its id (00h) as a control. Read only,
; around /msg; message 0 sends nothing and only reads. 170h and 174h lie
; above FFh, and CF8h extended access (EnableCf8ExtCfg) is off on
; M-XP7053 (both read 0 through it), so they are read through the MMIO
; configuration window whose base MSR C001_0058 holds (bit 0 enable,
; bits 39:20 base). Refused if the window is off or above 4 GiB.
CZ_PCI_D18F5_000        equ 8000c500h
CZ_MSR_MMIO_CFG_BASE    equ 0c0010058h
CZ_ECAM_D18F5           equ 0c5000h
; D18F2 is 3000h below D18F5 in the window: DRAM configuration high (94h,
; MemClkFreq for memory P-state 0) and its memory P-state 1 copy (2E0h).
CZ_ECAM_D18F2_FROM_F5   equ 3000h
; /msg:F170:value is not an SMU message: it writes D18F5x170 (NB P-state
; control) through the window instead, before the reads.
CZ_MSG_WRITE_D18F5_170  equ 0f170h
CZ_ECAM_BYTES           equ 1000h
CZ_VENDOR_ATI           equ 1002h
CZ_DEVICE_CARRIZO       equ 9874h
CZ_CFG_BAR5             equ 24h
CZ_MMIO_BYTES           equ 00040000h
CZ_BASE_ALIGN           equ 0003ffffh
CZ_BAR_IO               equ 00000001h
CZ_BAR_TYPE_MASK        equ 00000006h
CZ_CONFIG_MEMSIZE       equ 5428h
CZ_MEMSIZE_MAX_MIB      equ 4096
CZ_OFFSET_MAX           equ 256

; The SMU's indirect window and the firmware header behind it: smu8.h
; SMN_MP1_SRAM_START_ADDR 10000000h + SMU8_FIRMWARE_HEADER_LOCATION 1FF80h,
; then the fields' offsets in struct SMU8_Firmware_Header.
CZ_MP0PUB_IND_INDEX     equ 0600h
CZ_MP0PUB_IND_DATA      equ 0604h
CZ_SMU_HEADER           equ 1001ff80h
CZ_SMU_VERSION          equ 00h
CZ_SMU_LOAD_STATUS      equ 18h
CZ_SMU_SIGNATURE        equ 7ch
; The SMU's clock state, through the same window (amdgpu smu_8_0_d.h and
; smu8_hwmgr.c, as cz_dpm reads them for its current performance level):
; TARGET_AND_CURRENT_PROFILE_INDEX (the sclk level in use and wanted) and
; the GFX and NB rails' current VIDs.
CZ_SMC_PROFILE_INDEX    equ 0d0200014h
CZ_SMC_GFX_CURRENTVID   equ 0d8230048h
CZ_SMC_NB_CURRENTVID    equ 0d8230044h

; Status bits returned to the publisher.
CZ_ST_ATI               equ 00000001h
CZ_ST_BASE_INVALID      equ 00000002h
CZ_ST_MMIO_MAPPED       equ 00000004h
CZ_ST_IDENTITY_MATCH    equ 00000008h
CZ_ST_OFFSETS_REFUSED   equ 00000010h
CZ_ST_SNAPSHOT_TAKEN    equ 00000020h
CZ_ST_BAR_64            equ 00000040h
CZ_ST_NOT_CARRIZO       equ 00000080h
CZ_ST_ADDRESS_INVALID   equ 00000100h
CZ_ST_SMU_READ          equ 00000200h

; Input from V9XCZMM.EXE.
CZ_IN_CONFIG            equ 0
CZ_IN_COUNT             equ 4
CZ_IN_OFFSETS           equ 8
CZ_IN_MIN_BYTES         equ 8

; Output layout, in dwords. Must match struct v9x_czmm_result in
; carrizo_mmio_probe_win32.c.
CZ_HEADER_DWORDS        equ 16
CZ_QUERY_DWORDS         equ 14
CZ_RESULT_DWORDS        equ (CZ_HEADER_DWORDS + CZ_OFFSET_MAX * 3 + CZ_QUERY_DWORDS)

; The SMU's message registers (smu_8_0_d.h mmSMU_MP1_SRBM2P_MSG_0, _RESP_0,
; _ARG_0 at dwords 1C0h, 1D0h, 1E0h) and cz_ppsmc.h's two queries.
CZ_SMU_MSG              equ 0700h
CZ_SMU_RESP             equ 0740h
CZ_SMU_ARG              equ 0780h
CZ_MSG_GET_FEATURE      equ 02h
CZ_MSG_GET_MAX_SCLK     equ 3bh
CZ_MSG_ENABLE_FEATURES  equ 03h
CZ_MSG_SCLK_SOFT_MIN    equ 12h
CZ_MSG_SCLK_SOFT_MAX    equ 13h
; smu8: SCLK_DPM_MASK, the scoreboard's SclkDpmOn, CG_FREQ_TRAN_VOTING_0 and
; SMU8_VOTINGRIGHTSCLIENTS_DFLT0 (smu8_hwmgr.c smu8_program_voting_clients).
CZ_SCLK_DPM_MASK        equ 00080000h
CZ_SCLK_DPM_ON          equ 00200000h
CZ_SMC_FREQ_TRAN_VOTING equ 0d02001a8h
CZ_VOTING_DFLT0         equ 3fffc102h
CZ_Q_DPM_WAS_ON         equ 10h
CZ_Q_PIN_FAILED         equ 20h
CZ_SMU_POLLS            equ 1000000
; CZQuery[7] flags.
CZ_Q_ATTEMPTED          equ 1
CZ_Q_NOT_READY          equ 2
CZ_Q_TIMEOUT_FEATURE    equ 4
CZ_Q_TIMEOUT_MAX_SCLK   equ 8

VxD_LOCKED_DATA_SEG

; Accepted windows: start, limit (exclusive). The display blocks repeat at
; the controller offsets 0, 800h and 1000h (dce_11_0_d.h: DCP1_GRPH_ENABLE
; 1C00h and CRTC1_CRTC_CONTROL 1D9Ch, dword indices).
CZWindows label dword
    dd 0300h, 0314h     ; VGA_RENDER_CONTROL .. VGA_MEMORY_BASE_ADDRESS
    dd 0318h, 031ch     ; VGA_DISPBUF1_SURFACE_ADDR
    dd 0320h, 0340h     ; VGA_DISPBUF2 .. VGA_HW_DEBUG
    dd 0700h, 0704h     ; SMU_MP1_SRBM2P_MSG_0
    dd 0740h, 0744h     ; SMU_MP1_SRBM2P_RESP_0
    dd 0780h, 0784h     ; SMU_MP1_SRBM2P_ARG_0
    dd 0e4ch, 0e54h     ; SRBM_STATUS2, SRBM_STATUS
    dd 0e60h, 0e64h     ; SRBM_SOFT_RESET
    dd 1400h, 1404h     ; VM_L2_CNTL
    dd 1410h, 1414h     ; VM_CONTEXT0_CNTL
    dd 153ch, 1540h     ; VM_CONTEXT0_PAGE_TABLE_BASE_ADDR
    dd 155ch, 1560h     ; VM_CONTEXT0_PAGE_TABLE_START_ADDR
    dd 157ch, 1580h     ; VM_CONTEXT0_PAGE_TABLE_END_ADDR
    dd 2004h, 2008h     ; MC_SHARED_CHMAP
    dd 2024h, 2040h     ; MC_VM_FB_LOCATION, AGP_TOP/BOT/BASE, SYSTEM_APERTURE_*
    dd 2064h, 206ch     ; MC_VM_MX_L1_TLB_CNTL, MC_VM_FB_OFFSET
    dd 2760h, 2764h     ; MC_ARB_RAMCFG
    dd 2c04h, 2c10h     ; HDP_NONSURFACE_BASE/INFO/SIZE
    dd 5428h, 542ch     ; CONFIG_MEMSIZE
    dd 5490h, 5494h     ; BIF_FB_EN
    dd 8000h, 801ch     ; GRBM_CNTL .. GRBM_STATUS_SE1
    dd 8020h, 8024h     ; GRBM_SOFT_RESET
    dd 8210h, 8214h     ; CP_CPC_STATUS
    dd 821ch, 8220h     ; CP_CPF_STATUS
    dd 8234h, 8238h     ; CP_MEC_CNTL
    dd 8674h, 8678h     ; CP_STALLED_STAT1
    dd 867ch, 8684h     ; CP_BUSY_STAT, CP_STAT
    dd 86d8h, 86dch     ; CP_ME_CNTL
    dd 8700h, 8704h     ; CP_RB0_RPTR
    dd 8708h, 870ch     ; CP_RB_WPTR_POLL_CNTL
    dd 89bch, 89c4h     ; CC_GC_SHADER_ARRAY_CONFIG, GC_USER_SHADER_ARRAY_CONFIG
    dd 98f4h, 98fch     ; CC_RB_BACKEND_DISABLE, GB_ADDR_CONFIG
    dd 9910h, 99d0h     ; GB_TILE_MODE0-31, GB_MACROTILE_MODE0-15
    dd 0c100h, 0c118h   ; CP_RB0_BASE .. CP_RB0_WPTR
    dd 0c144h, 0c148h   ; CP_RB_VMID
    dd 0c1a8h, 0c1ach   ; CP_INT_CNTL_RING0
    dd 0c2c4h, 0c2c8h   ; CP_RB0_BASE_HI
    dd 0d010h, 0d01ch   ; SDMA0_CNTL, CHICKEN_BITS, TILING_CONFIG
    dd 0d034h, 0d03ch   ; SDMA0_STATUS_REG, STATUS1_REG
    dd 0d048h, 0d04ch   ; SDMA0_F32_CNTL
    dd 0d058h, 0d05ch   ; SDMA_POWER_GATING
    dd 0d070h, 0d078h   ; SDMA0_ID, SDMA0_VERSION
    dd 0d200h, 0d22ch   ; SDMA0_GFX_RB_CNTL .. SDMA0_GFX_IB_CNTL
    dd 0d248h, 0d24ch   ; SDMA0_GFX_DOORBELL
    dd 0d810h, 0d81ch   ; SDMA1 (+800h)
    dd 0d834h, 0d83ch
    dd 0d848h, 0d84ch
    dd 0d870h, 0d878h
    dd 0da00h, 0da2ch
    dd 0da48h, 0da4ch
    dd 30100h, 30120h   ; SCRATCH_REG0-7
    dd 30800h, 30804h   ; GRBM_GFX_INDEX
    dd 3b000h, 3b004h   ; RLC_CNTL
    dd 3b010h, 3b018h   ; RLC_STAT, RLC_SAFE_MODE
    dd 3b100h, 3b104h   ; RLC_GPM_STAT
    dd 3b10ch, 3b110h   ; RLC_PG_CNTL
    dd 3b114h, 3b118h   ; RLC_GPM_THREAD_ENABLE
    dd 3b124h, 3b128h   ; RLC_CGCG_CGLS_CTRL
    dd 3b14ch, 3b150h   ; RLC_PG_ALWAYS_ON_CU_MASK
    dd 3b184h, 3b190h   ; RLC_SERDES_CU_MASTER_BUSY .. RLC_GPM_GENERAL_0
    ; Controller 0
    dd 6800h, 6850h     ; GRPH_ENABLE .. GRPH_SURFACE_ADDRESS_INUSE
    dd 6998h, 69bch     ; CUR_CONTROL .. CUR_UPDATE
    dd 6d70h, 6d78h     ; VIEWPORT_START, VIEWPORT_SIZE
    dd 6e00h, 6e04h     ; CRTC_H_TOTAL
    dd 6e1ch, 6e20h     ; CRTC_V_TOTAL
    dd 6e34h, 6e38h     ; CRTC_V_BLANK_START_END
    dd 6e70h, 6e78h     ; CRTC_CONTROL, CRTC_BLANK_CONTROL
    dd 6e8ch, 6e9ch     ; CRTC_STATUS .. CRTC_STATUS_VF_COUNT
    dd 6ea0h, 6ea4h     ; CRTC_STATUS_HV_COUNT
    dd 6ed4h, 6ed8h     ; CRTC_UPDATE_LOCK
    dd 6ef4h, 6efch     ; CRTC_MASTER_UPDATE_LOCK, _MODE
    ; Controller 1 (+800h)
    dd 7000h, 7050h
    dd 7198h, 71bch
    dd 7570h, 7578h
    dd 7600h, 7604h
    dd 761ch, 7620h
    dd 7634h, 7638h
    dd 7670h, 7678h
    dd 768ch, 769ch
    dd 76a0h, 76a4h
    dd 76d4h, 76d8h
    dd 76f4h, 76fch
    ; Controller 2 (+1000h)
    dd 7800h, 7850h
    dd 7998h, 79bch
    dd 7d70h, 7d78h
    dd 7e00h, 7e04h
    dd 7e1ch, 7e20h
    dd 7e34h, 7e38h
    dd 7e70h, 7e78h
    dd 7e8ch, 7e9ch
    dd 7ea0h, 7ea4h
    dd 7ed4h, 7ed8h
    dd 7ef4h, 7efch
CZ_WINDOW_COUNT         equ 93

CZResult label dword
    dd CZ_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR5 as read
    dd 0                        ; 04 offsets accepted
    dd 0                        ; 05 CONFIG_MEMSIZE through the BAR
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first offset refused, if any
    dd 0                        ; 08 configuration address used
    dd 0                        ; 09 MP0PUB_IND_INDEX found and restored
    dd 0                        ; 10 SMU firmware header: Version
    dd 0                        ; 11 SMU firmware header: UcodeLoadStatus
    dd 0                        ; 12 SMU firmware header: Signature
    dd 0                        ; 13 SMC TARGET_AND_CURRENT_PROFILE_INDEX
    dd 0                        ; 14 SMC SMUSVI_GFX_CURRENTVID
    dd 0                        ; 15 SMC SMUSVI_NB_CURRENTVID
CZOffsets    dd CZ_OFFSET_MAX dup (0)
CZFirst      dd CZ_OFFSET_MAX dup (0)
CZSecond     dd CZ_OFFSET_MAX dup (0)
; 0 RESP before, 1-3 GetFeatureStatus RESP/ARG/polls, 4-6 GetMaxSclkLevel
; RESP/ARG/polls, 7 flags.
CZQuery      dd CZ_QUERY_DWORDS dup (0)
CZPinScratch dd 3 dup (0)
CZWantQuery  dd 0
CZWantPin    dd 0
CZWantMsg    dd 0
CZMsgId      dd 0
CZMsgArg     dd 0
CZConfig     dd 0
CZMmio       dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc CZ_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     CZResult[24], eax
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
EndProc CZ_Pci_Read

; EDX = offset. Returns CF clear if it lies in an accepted window.
BeginProc CZ_Offset_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short CZ_Offset_Refused
    mov     esi, OFFSET32 CZWindows
    mov     ecx, CZ_WINDOW_COUNT
CZ_Offset_Next:
    cmp     edx, [esi]
    jb      short CZ_Offset_Skip
    cmp     edx, [esi+4]
    jb      short CZ_Offset_Accepted
CZ_Offset_Skip:
    add     esi, 8
    dec     ecx
    jnz     short CZ_Offset_Next
CZ_Offset_Refused:
    pop     esi
    pop     ecx
    stc
    ret
CZ_Offset_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc CZ_Offset_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the offset list,
; refusing the whole list if any entry is unaligned or outside the windows.
BeginProc CZ_Accept_Offsets
    pushad
    mov     CZResult[16], 0
    sub     ecx, CZ_IN_OFFSETS
    shr     ecx, 2
    mov     eax, [ebp+CZ_IN_COUNT]
    cmp     eax, CZ_OFFSET_MAX
    ja      short CZ_Accept_Refused
    cmp     eax, ecx
    ja      short CZ_Accept_Refused
    mov     ecx, eax
    lea     esi, [ebp+CZ_IN_OFFSETS]
    mov     edi, OFFSET32 CZOffsets
    jecxz   short CZ_Accept_Done
CZ_Accept_Next:
    mov     edx, [esi]
    call    CZ_Offset_Allowed
    jc      short CZ_Accept_Refused_At
    mov     [edi], edx
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short CZ_Accept_Next
CZ_Accept_Done:
    mov     eax, [ebp+CZ_IN_COUNT]
    mov     CZResult[16], eax
    popad
    ret
CZ_Accept_Refused_At:
    mov     CZResult[28], edx
CZ_Accept_Refused:
    or      CZResult[4], CZ_ST_OFFSETS_REFUSED
    popad
    ret
EndProc CZ_Accept_Offsets

; EDI = destination. Reads every accepted offset through the mapping.
BeginProc CZ_Read_Snapshot
    pushad
    mov     ecx, CZResult[16]
    mov     ebx, OFFSET32 CZOffsets
    mov     esi, CZMmio
    jecxz   short CZ_Read_Snapshot_Done
CZ_Read_Snapshot_Next:
    mov     eax, [ebx]
    mov     eax, [esi+eax]
    mov     [edi], eax
    add     ebx, 4
    add     edi, 4
    dec     ecx
    jnz     short CZ_Read_Snapshot_Next
CZ_Read_Snapshot_Done:
    popad
    ret
EndProc CZ_Read_Snapshot

; The SMU firmware header's three fields through MP0PUB_IND_INDEX/_DATA.
; The index is saved first and put back last, interrupts off throughout,
; so whatever pointed it elsewhere finds it where it left it.
BeginProc CZ_Smu_Read
    pushad
    pushfd
    cli
    mov     esi, CZMmio
    mov     eax, [esi+CZ_MP0PUB_IND_INDEX]
    mov     CZResult[36], eax
    mov     ebx, eax

    mov     dword ptr [esi+CZ_MP0PUB_IND_INDEX], CZ_SMU_HEADER + CZ_SMU_VERSION
    mov     eax, [esi+CZ_MP0PUB_IND_DATA]
    mov     CZResult[40], eax
    mov     dword ptr [esi+CZ_MP0PUB_IND_INDEX], CZ_SMU_HEADER + CZ_SMU_LOAD_STATUS
    mov     eax, [esi+CZ_MP0PUB_IND_DATA]
    mov     CZResult[44], eax
    mov     dword ptr [esi+CZ_MP0PUB_IND_INDEX], CZ_SMU_HEADER + CZ_SMU_SIGNATURE
    mov     eax, [esi+CZ_MP0PUB_IND_DATA]
    mov     CZResult[48], eax
    mov     dword ptr [esi+CZ_MP0PUB_IND_INDEX], CZ_SMC_PROFILE_INDEX
    mov     eax, [esi+CZ_MP0PUB_IND_DATA]
    mov     CZResult[52], eax
    mov     dword ptr [esi+CZ_MP0PUB_IND_INDEX], CZ_SMC_GFX_CURRENTVID
    mov     eax, [esi+CZ_MP0PUB_IND_DATA]
    mov     CZResult[56], eax
    mov     dword ptr [esi+CZ_MP0PUB_IND_INDEX], CZ_SMC_NB_CURRENTVID
    mov     eax, [esi+CZ_MP0PUB_IND_DATA]
    mov     CZResult[60], eax

    mov     [esi+CZ_MP0PUB_IND_INDEX], ebx
    popfd
    or      CZResult[4], CZ_ST_SMU_READ
    popad
    ret
EndProc CZ_Smu_Read

; One SMU message, amdgpu's cz_send_msg_to_smc_with_parameter order: the
; argument, then RESP cleared, then the message; RESP polled until the SMU
; answers (1 OK, FFh failed, FEh unknown). In: EAX message, EDX argument,
; EDI the CZQuery slot for RESP (ARG and polls follow). Out: CF set on a
; timeout. ESI = CZMmio.
BeginProc CZ_Smu_Message
    mov     [esi+CZ_SMU_ARG], edx
    mov     dword ptr [esi+CZ_SMU_RESP], 0
    mov     [esi+CZ_SMU_MSG], eax
    mov     ecx, CZ_SMU_POLLS
CZ_Smu_Message_Poll:
    mov     eax, [esi+CZ_SMU_RESP]
    test    eax, eax
    jnz     short CZ_Smu_Message_Done
    dec     ecx
    jnz     short CZ_Smu_Message_Poll
    mov     [edi+8], ecx
    stc
    ret
CZ_Smu_Message_Done:
    mov     [edi], eax
    mov     eax, [esi+CZ_SMU_ARG]
    mov     [edi+4], eax
    mov     eax, CZ_SMU_POLLS
    sub     eax, ecx
    mov     [edi+8], eax
    clc
    ret
EndProc CZ_Smu_Message

; Phase 1: ask, change nothing. Nothing is sent unless RESP is non-zero
; first, i.e. the SMU has answered whatever was sent before (amdgpu waits
; for the same before every message).
BeginProc CZ_Smu_Query
    pushad
    mov     esi, CZMmio
    or      CZQuery[28], CZ_Q_ATTEMPTED
    mov     eax, [esi+CZ_SMU_RESP]
    mov     CZQuery[0], eax
    test    eax, eax
    jnz     short CZ_Smu_Query_Ready
    or      CZQuery[28], CZ_Q_NOT_READY
    jmp     short CZ_Smu_Query_Done
CZ_Smu_Query_Ready:
    mov     eax, CZ_MSG_GET_FEATURE
    xor     edx, edx
    mov     edi, OFFSET32 CZQuery + 4
    call    CZ_Smu_Message
    jnc     short CZ_Smu_Query_Second
    or      CZQuery[28], CZ_Q_TIMEOUT_FEATURE
    jmp     short CZ_Smu_Query_Done
CZ_Smu_Query_Second:
    mov     eax, CZ_MSG_GET_MAX_SCLK
    xor     edx, edx
    mov     edi, OFFSET32 CZQuery + 16
    call    CZ_Smu_Message
    jnc     short CZ_Smu_Query_Done
    or      CZQuery[28], CZ_Q_TIMEOUT_MAX_SCLK
CZ_Smu_Query_Done:
    popad
    ret
EndProc CZ_Smu_Query

; Phase 2: amdgpu's smu8 order. GetFeatureStatus first; the voting clients
; and EnableAllSmuFeatures(SCLK_DPM) only if sclk DPM is off ("renable will
; hang up SMU"); then SetSclkSoftMin and SetSclkSoftMax to the level.
; CZQuery: 0 RESP before, 1-2 GetFeatureStatus RESP/ARG, 3 voting value
; before, 4 Enable RESP, 5 SoftMin RESP, 6 SoftMax RESP, 7 flags. Stops at
; the first answer that is not 1.
BeginProc CZ_Smu_Pin
    pushad
    mov     esi, CZMmio
    or      CZQuery[28], CZ_Q_ATTEMPTED
    mov     eax, [esi+CZ_SMU_RESP]
    mov     CZQuery[0], eax
    test    eax, eax
    jnz     short CZ_Smu_Pin_Ready
    or      CZQuery[28], CZ_Q_NOT_READY
    jmp     CZ_Smu_Pin_Done
CZ_Smu_Pin_Ready:
    mov     eax, CZ_MSG_GET_FEATURE
    xor     edx, edx
    mov     edi, OFFSET32 CZQuery + 4
    call    CZ_Smu_Message
    jc      CZ_Smu_Pin_Fail
    cmp     CZQuery[4], 1
    jne     CZ_Smu_Pin_Fail
    test    CZQuery[8], CZ_SCLK_DPM_ON
    jz      short CZ_Smu_Pin_Enable
    or      CZQuery[28], CZ_Q_DPM_WAS_ON
    jmp     short CZ_Smu_Pin_Levels
CZ_Smu_Pin_Enable:
    pushfd
    cli
    mov     ebx, [esi+CZ_MP0PUB_IND_INDEX]
    mov     dword ptr [esi+CZ_MP0PUB_IND_INDEX], CZ_SMC_FREQ_TRAN_VOTING
    mov     eax, [esi+CZ_MP0PUB_IND_DATA]
    mov     CZQuery[12], eax
    mov     dword ptr [esi+CZ_MP0PUB_IND_DATA], CZ_VOTING_DFLT0
    mov     [esi+CZ_MP0PUB_IND_INDEX], ebx
    popfd
    mov     eax, CZ_MSG_ENABLE_FEATURES
    mov     edx, CZ_SCLK_DPM_MASK
    mov     CZPinScratch[0], 0
    mov     edi, OFFSET32 CZPinScratch
    call    CZ_Smu_Message
    mov     eax, CZPinScratch[0]
    mov     CZQuery[16], eax
    jc      short CZ_Smu_Pin_Fail
    cmp     eax, 1
    jne     short CZ_Smu_Pin_Fail
CZ_Smu_Pin_Levels:
    mov     eax, CZ_MSG_SCLK_SOFT_MIN
    mov     edx, CZWantPin
    and     edx, 7
    mov     CZPinScratch[0], 0
    mov     edi, OFFSET32 CZPinScratch
    call    CZ_Smu_Message
    mov     eax, CZPinScratch[0]
    mov     CZQuery[20], eax
    jc      short CZ_Smu_Pin_Fail
    cmp     eax, 1
    jne     short CZ_Smu_Pin_Fail
    mov     eax, CZ_MSG_SCLK_SOFT_MAX
    mov     edx, CZWantPin
    and     edx, 7
    mov     CZPinScratch[0], 0
    mov     edi, OFFSET32 CZPinScratch
    call    CZ_Smu_Message
    mov     eax, CZPinScratch[0]
    mov     CZQuery[24], eax
    jc      short CZ_Smu_Pin_Fail
    cmp     eax, 1
    je      short CZ_Smu_Pin_Done
CZ_Smu_Pin_Fail:
    or      CZQuery[28], CZ_Q_PIN_FAILED
CZ_Smu_Pin_Done:
    popad
    ret
EndProc CZ_Smu_Pin

; One SMU message (CZMsgId, CZMsgArg) when the SMU answered its last one.
; CZQuery: 0 RESP before, 1 RESP, 2 ARG after, 3 polls, 4-6 D18F5x170,
; x174 and x00 after it, 7 flags, 8-11 D18F5x160-16C (NB P-states 0-3),
; 12-13 D18F2x94 and x2E0.
BeginProc CZ_Smu_One
    pushad
    mov     esi, CZMmio
    or      CZQuery[28], CZ_Q_ATTEMPTED
    mov     eax, [esi+CZ_SMU_RESP]
    mov     CZQuery[0], eax
    test    eax, eax
    jnz     short CZ_Smu_One_Ready
    or      CZQuery[28], CZ_Q_NOT_READY
    jmp     short CZ_Smu_One_Done
CZ_Smu_One_Ready:
    cmp     CZMsgId, 0
    je      short CZ_Smu_One_Done
    cmp     CZMsgId, CZ_MSG_WRITE_D18F5_170
    je      short CZ_Smu_One_Done
    mov     eax, CZMsgId
    mov     edx, CZMsgArg
    mov     edi, OFFSET32 CZQuery + 4
    call    CZ_Smu_Message
    jnc     short CZ_Smu_One_Done
    or      CZQuery[28], CZ_Q_PIN_FAILED
CZ_Smu_One_Done:
    mov     ecx, CZ_MSR_MMIO_CFG_BASE
    db      0fh, 32h                ; rdmsr (the DDK assembler is in 386 mode)
    test    eax, 1
    jz      CZ_Smu_One_No_Ecam
    test    edx, edx
    jnz     CZ_Smu_One_No_Ecam
    and     eax, 0fff00000h
    add     eax, CZ_ECAM_D18F5
    VMMcall _MapPhysToLinear,<eax,CZ_ECAM_BYTES,0>
    cmp     eax, 0ffffffffh
    je      CZ_Smu_One_No_Ecam
    cmp     CZMsgId, CZ_MSG_WRITE_D18F5_170
    jne     short CZ_Smu_One_Read_Nb
    mov     edx, [eax+170h]
    mov     CZQuery[8], edx
    mov     edx, CZMsgArg
    mov     [eax+170h], edx
CZ_Smu_One_Read_Nb:
    mov     edx, [eax+170h]
    mov     CZQuery[16], edx
    mov     edx, [eax+174h]
    mov     CZQuery[20], edx
    mov     edx, [eax+160h]
    mov     CZQuery[32], edx
    mov     edx, [eax+164h]
    mov     CZQuery[36], edx
    mov     edx, [eax+168h]
    mov     CZQuery[40], edx
    mov     edx, [eax+16ch]
    mov     CZQuery[44], edx
    sub     eax, CZ_ECAM_D18F2_FROM_F5
    mov     edx, [eax+94h]
    mov     CZQuery[48], edx
    mov     edx, [eax+2e0h]
    mov     CZQuery[52], edx
    jmp     short CZ_Smu_One_Id
CZ_Smu_One_No_Ecam:
    mov     CZQuery[16], 0ffffffffh
    mov     CZQuery[20], 0ffffffffh
CZ_Smu_One_Id:
    mov     eax, CZ_PCI_D18F5_000
    call    CZ_Pci_Read
    mov     CZQuery[24], eax
    popad
    ret
EndProc CZ_Smu_One

BeginProc CZ_Capture
    pushad

    ; A configuration address: enable bit set, register field zero, and
    ; nothing in the reserved bits 30:24.
    mov     eax, CZConfig
    mov     CZResult[32], eax
    test    eax, 80000000h
    jz      CZ_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     CZ_Capture_Bad_Address

    call    CZ_Pci_Read
    mov     CZResult[8], eax
    cmp     ax, CZ_VENDOR_ATI
    jne     CZ_Capture_Bad_Base
    or      CZResult[4], CZ_ST_ATI
    shr     eax, 16
    cmp     ax, CZ_DEVICE_CARRIZO
    je      short CZ_Capture_Check_Base
    or      CZResult[4], CZ_ST_NOT_CARRIZO
    jmp     CZ_Capture_Done

CZ_Capture_Check_Base:
    mov     eax, CZConfig
    or      eax, CZ_CFG_BAR5
    call    CZ_Pci_Read
    mov     CZResult[12], eax
    test    eax, CZ_BAR_IO
    jnz     CZ_Capture_Bad_Base
    test    eax, CZ_BAR_TYPE_MASK
    jz      short CZ_Capture_Low_Base
    or      CZResult[4], CZ_ST_BAR_64
    jmp     CZ_Capture_Bad_Base

CZ_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      CZ_Capture_Bad_Base
    test    eax, CZ_BASE_ALIGN
    jnz     CZ_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,CZ_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      CZ_Capture_Done
    mov     CZMmio, eax
    or      CZResult[4], CZ_ST_MMIO_MAPPED

    mov     edx, [eax+CZ_CONFIG_MEMSIZE]
    mov     CZResult[20], edx
    test    edx, edx
    jz      short CZ_Capture_Done
    cmp     edx, CZ_MEMSIZE_MAX_MIB
    ja      short CZ_Capture_Done
    or      CZResult[4], CZ_ST_IDENTITY_MATCH

    mov     edi, OFFSET32 CZFirst
    call    CZ_Read_Snapshot
    mov     edi, OFFSET32 CZSecond
    call    CZ_Read_Snapshot
    or      CZResult[4], CZ_ST_SNAPSHOT_TAKEN
    cmp     CZWantPin, 0
    je      short CZ_Capture_No_Pin
    call    CZ_Smu_Pin
CZ_Capture_No_Pin:
    cmp     CZWantMsg, 0
    je      short CZ_Capture_No_Msg
    call    CZ_Smu_One
CZ_Capture_No_Msg:
    call    CZ_Smu_Read
    cmp     CZWantQuery, 0
    je      short CZ_Capture_Done
    call    CZ_Smu_Query
    jmp     short CZ_Capture_Done

CZ_Capture_Bad_Address:
    or      CZResult[4], CZ_ST_ADDRESS_INVALID
    jmp     short CZ_Capture_Done
CZ_Capture_Bad_Base:
    or      CZResult[4], CZ_ST_BASE_INVALID
CZ_Capture_Done:
    popad
    ret
EndProc CZ_Capture

BeginProc CZ_Reset_Result
    pushad
    mov     edi, OFFSET32 CZResult + 4
    mov     ecx, CZ_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     CZMmio, eax
    popad
    ret
EndProc CZ_Reset_Result

BeginProc CZ_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      CZ_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      CZ_Dioc_Ok
    mov     CZWantQuery, 0
    mov     CZWantPin, 0
    mov     CZWantMsg, 0
    cmp     ecx, CZ_DIOC_MESSAGE
    jne     short CZ_Dioc_Not_Msg
    mov     eax, [esi.cbInBuffer]
    cmp     eax, CZ_IN_MESSAGE_BYTES
    jb      CZ_Dioc_Fail
    mov     eax, [esi.lpvInBuffer]
    test    eax, eax
    jz      CZ_Dioc_Fail
    mov     edx, [eax+CZ_IN_MESSAGE]
    mov     CZMsgId, edx
    mov     edx, [eax+CZ_IN_MESSAGE+4]
    mov     CZMsgArg, edx
    mov     CZWantMsg, 1
    jmp     short CZ_Dioc_Take
CZ_Dioc_Not_Msg:
    cmp     ecx, CZ_DIOC_PIN_BASE
    jb      short CZ_Dioc_Not_Pin
    cmp     ecx, CZ_DIOC_PIN_LAST
    ja      short CZ_Dioc_Not_Pin
    mov     CZWantPin, ecx
    jmp     short CZ_Dioc_Take
CZ_Dioc_Not_Pin:
    cmp     ecx, CZ_DIOC_CAPTURE
    je      short CZ_Dioc_Take
    cmp     ecx, CZ_DIOC_CAPTURE_QUERY
    jne     CZ_Dioc_Fail
    mov     CZWantQuery, 1
CZ_Dioc_Take:

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short CZ_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, CZ_IN_MIN_BYTES
    jb      short CZ_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short CZ_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], CZ_RESULT_DWORDS * 4
    jb      short CZ_Dioc_Copy_Fail

    call    CZ_Reset_Result
    mov     eax, [ebp+CZ_IN_CONFIG]
    mov     CZConfig, eax
    call    CZ_Accept_Offsets
    test    CZResult[4], CZ_ST_OFFSETS_REFUSED
    jnz     short CZ_Dioc_Copy_Out
    call    CZ_Capture

CZ_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 CZResult
    mov     ecx, CZ_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short CZ_Dioc_Copy_Done
    mov     dword ptr [eax], CZ_RESULT_DWORDS * 4
CZ_Dioc_Copy_Done:
    popad
CZ_Dioc_Ok:
    xor     eax, eax
    ret

CZ_Dioc_Copy_Fail:
    popad
CZ_Dioc_Fail:
    mov     eax, 1
    ret
EndProc CZ_W32_DeviceIoControl

BeginProc CZ_Dynamic_Init
    clc
    ret
EndProc CZ_Dynamic_Init

BeginProc CZ_Dynamic_Exit
    clc
    ret
EndProc CZ_Dynamic_Exit

Begin_Control_Dispatch CZ
    Control_Dispatch Sys_Dynamic_Device_Init, CZ_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, CZ_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, CZ_W32_DeviceIoControl
End_Control_Dispatch CZ

VxD_LOCKED_CODE_ENDS

end
