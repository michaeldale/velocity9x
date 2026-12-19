; AMD Renoir/Cezanne (DCN 2.1) display-audio read-only register probe VxD.
;
; GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6: what
; the system BIOS (ReBIOS over UEFI GOP on M-VEYK4N) left in the display
; side of HDMI/DP audio; since 2026-12-06 also the scanout (HUBP/OTG) and,
; for docs\plans\ati-renoir-cezanne-gfx9.md Phase 2, the engines' and the
; memory controllers' state. Maps the 512 KiB register BAR (BAR5,
; configuration 24h, Linux amdgpu_device.c) and reads a caller's list of
; offsets, each twice; then, for each of the six audio endpoints Linux
; drives on DCN 2.1 (dcn21_resource.c audio_regs 0-5), the endpoint's
; indexed registers: pin sense, hot-plug control (AUDIO_ENABLED), the ELD
; (SINK_INFO0-8) and the short audio descriptors.
;
; Writes: one register per endpoint, AZALIA_F0_CODEC_ENDPOINT_INDEX, only
; to select the indexed register read through _DATA beside it (Linux
; dce_audio.c read_indirect_azalia_reg does the same). Each endpoint's index
; is read first and written back afterwards, interrupts off throughout;
; under the vbe package nothing else on Windows 98 uses it (the HD Audio
; driver reaches the codec through CORB verbs, not this port). Nothing else
; on the device or in memory is written. 0CF8h is saved and restored around
; each configuration read. Mapping a physical range with _MapPhysToLinear
; changes no device state.
;
; The caller names the device by its configuration address; the VxD reads
; the id and BAR5 itself and refuses anything that is not 1002:1638 with a
; 512 KiB-aligned 32-bit memory BAR5 below 4 GiB (M-VEYK4N: F0600000h).
;
; Identity check after mapping: the codec's root vendor and device id
; (AZALIA_F0_CODEC_ROOT_PARAMETER_VENDOR_AND_DEVICE_ID, E318h) must read
; 1002h in its high half. WDMHDA's log on this machine reads codec
; 1002AA01 through CORB. A window that decodes nothing reads FFFFFFFFh and
; fails it. The endpoint reads run only after it passes.
;
; Offsets are accepted only inside RAWindows below: exactly the registers
; the publisher names. The endpoint INDEX/DATA pairs are not in it; they
; are read only through RA_Endpoint_Read. Indexed registers left out
; because a read may have a side effect: 55h UNSOLICITED_RESPONSE_FORCE,
; 64h-66h the LPIB snapshot, 68h FORMAT_CHANGED, 6Ch-6Eh interrupt status.
;
; Offsets are Linux's asic_reg/dcn/dcn_2_1_0_offset.h register indices
; plus renoir_ip_offset.h DCN_BASE segments (12h, C0h, 34C0h), times four
; (Linux v6.12). Not checked against any AMD register guide: none for DCN
; was found.

.386p

.xlist
include VMM.INC
include VWIN32.INC
.list

Declare_Virtual_Device RNAU, 1, 0, RA_Control, \
                       Undefined_Device_ID, Undefined_Init_Order, , ,

RA_MAGIC                equ 55414e52h ; "RNAU"
RA_DIOC_CAPTURE         equ 1
RA_VENDOR_ATI           equ 1002h
RA_DEVICE_CEZANNE       equ 1638h
RA_CFG_BAR5             equ 24h
RA_MMIO_BYTES           equ 00080000h
RA_BASE_ALIGN           equ 0007ffffh
RA_BAR_IO               equ 00000001h
RA_BAR_TYPE_MASK        equ 00000006h
RA_CODEC_VENDOR         equ 0e318h
RA_OFFSET_MAX           equ 384

; The endpoints: AZF0ENDPOINT0_AZALIA_F0_CODEC_ENDPOINT_INDEX at E118h, the
; next endpoint 18h on, _DATA 4 bytes after its _INDEX.
RA_ENDPOINT_COUNT       equ 6
RA_ENDPOINT_INDEX0      equ 0e118h
RA_ENDPOINT_STRIDE      equ 18h
RA_ENDPOINT_DATA        equ 4

; Status bits returned to the publisher.
RA_ST_ATI               equ 00000001h
RA_ST_BASE_INVALID      equ 00000002h
RA_ST_MMIO_MAPPED       equ 00000004h
RA_ST_IDENTITY_MATCH    equ 00000008h
RA_ST_OFFSETS_REFUSED   equ 00000010h
RA_ST_SNAPSHOT_TAKEN    equ 00000020h
RA_ST_BAR_64            equ 00000040h
RA_ST_NOT_CEZANNE       equ 00000080h
RA_ST_ADDRESS_INVALID   equ 00000100h
RA_ST_ENDPOINTS_READ    equ 00000200h

; Input from V9XRNAU.EXE.
RA_IN_CONFIG            equ 0
RA_IN_COUNT             equ 4
RA_IN_OFFSETS           equ 8
RA_IN_MIN_BYTES         equ 8

VxD_LOCKED_DATA_SEG

; Accepted windows: start, limit (exclusive).
RAWindows label dword
    dd 0005ACh, 0005C0h ; DCCG_AUDIO_DTO_SOURCE .. DCCG_AUDIO_DTO1_MODULE
    dd 00E0C8h, 00E0CCh ; AZ_CLOCK_CNTL
    dd 00E208h, 00E218h ; AZALIA_CONTROLLER_CLOCK_GATING .. AZALIA_SOCCLK_CONTROL
    dd 00E24Ch, 00E254h ; AZALIA_GLOBAL_CAPABILITIES .. AZALIA_OUTPUT_PAYLOAD_CAPABILITY
    dd 00E2B8h, 00E2C0h ; AZALIA_MEM_PWR_CTRL .. AZALIA_MEM_PWR_STATUS
    dd 00E318h, 00E324h ; AZALIA_F0_CODEC_ROOT_PARAMETER_VENDOR_AND_DEVICE_ID .. AZALIA_F0_CODEC_CHANNEL_COUNT_CONTROL
    dd 00E32Ch, 00E33Ch ; AZALIA_F0_CODEC_FUNCTION_PARAMETER_SUPPORTED_SIZE_RATES .. AZALIA_F0_CODEC_FUNCTION_CONTROL_POWER_STATE
    ; The DIO's memory power (2026-12-06): Linux's dcn10_init_hw writes
    ; DIO_MEM_PWR_CTRL = 0 to "power AFMT HDMI memory", the encoders'
    ; audio memories; STATUS1 holds each AFMT's power state.
    dd 014E74h, 014E88h ; DIO_MEM_PWR_STATUS .. DIO_MEM_PWR_CTRL3
    dd 014EC0h, 014EC4h ; DIO_MEM_PWR_STATUS1
    dd 014EC8h, 014ECCh ; DIO_CLK_CNTL2
    ; The scanout (2026-12-06, the 800x600x16 picture): each HUBP's surface
    ; format, tiling, viewport, enable, pitch and address, and each OTG's
    ; totals and control. Named by dcn_2_1_0_offset.h index in the comment.
    dd 00EA94h, 00EA98h ; HUBP0 5e5 DCSURF_SURFACE_CONFIG
    dd 00EA9Ch, 00EAA0h ; HUBP0 5e7 DCSURF_TILING_CONFIG
    dd 00EAA4h, 00EAACh ; HUBP0 5e9 DCSURF_PRI_VIEWPORT_START, _DIMENSION
    dd 00EACCh, 00EAD0h ; HUBP0 5f3 DCHUBP_CNTL
    dd 00EB1Ch, 00EB20h ; HUBPREQ0 607 DCSURF_SURFACE_PITCH
    dd 00EB28h, 00EB2Ch ; HUBPREQ0 60a DCSURF_PRIMARY_SURFACE_ADDRESS
    dd 00EE04h, 00EE08h ; HUBP1 5e5
    dd 00EE0Ch, 00EE10h ; HUBP1 5e7
    dd 00EE14h, 00EE1Ch ; HUBP1 5e9
    dd 00EE3Ch, 00EE40h ; HUBP1 5f3
    dd 00EE8Ch, 00EE90h ; HUBPREQ1 607
    dd 00EE98h, 00EE9Ch ; HUBPREQ1 60a
    dd 00F174h, 00F178h ; HUBP2 5e5
    dd 00F17Ch, 00F180h ; HUBP2 5e7
    dd 00F184h, 00F18Ch ; HUBP2 5e9
    dd 00F1ACh, 00F1B0h ; HUBP2 5f3
    dd 00F1FCh, 00F200h ; HUBPREQ2 607
    dd 00F208h, 00F20Ch ; HUBPREQ2 60a
    dd 00F4E4h, 00F4E8h ; HUBP3 5e5
    dd 00F4ECh, 00F4F0h ; HUBP3 5e7
    dd 00F4F4h, 00F4FCh ; HUBP3 5e9
    dd 00F51Ch, 00F520h ; HUBP3 5f3
    dd 00F56Ch, 00F570h ; HUBPREQ3 607
    dd 00F578h, 00F57Ch ; HUBPREQ3 60a
    dd 013FA8h, 013FACh ; OTG0 1b2a OTG_H_TOTAL
    dd 013FBCh, 013FC0h ; OTG0 1b2f OTG_V_TOTAL
    dd 014004h, 014008h ; OTG0 1b41 OTG_CONTROL
    dd 0141A8h, 0141ACh ; OTG1 1b2a
    dd 0141BCh, 0141C0h ; OTG1 1b2f
    dd 014204h, 014208h ; OTG1 1b41
    dd 0143A8h, 0143ACh ; OTG2 1b2a
    dd 0143BCh, 0143C0h ; OTG2 1b2f
    dd 014404h, 014408h ; OTG2 1b41
    dd 0145A8h, 0145ACh ; OTG3 1b2a
    dd 0145BCh, 0145C0h ; OTG3 1b2f
    dd 014604h, 014608h ; OTG3 1b41
    ; Engine and memory state, Phase 2 of docs\plans\ati-renoir-cezanne-
    ; gfx9.md (2026-12-06): NBIO's memory size, SDMA0, GRBM/CP/RLC and the
    ; GC hub's MC view, the PSP mailbox, MMHUB's MC view. Linux v6.12
    ; gc_9_0, mmhub_1_0, sdma0_4_0, mp_12_0_0 and nbio_7_0 indices plus
    ; renoir_ip_offset.h segments (GC 2000h/A000h, SDMA0 1260h, MP0
    ; 16000h, MMHUB 1A000h, NBIF 0D20h), times four. Each a single read.
    dd 00378Ch, 003790h ; RCC_CONFIG_MEMSIZE
    dd 004980h, 004984h ; SDMA0_UCODE_ADDR
    dd 0049E8h, 0049ECh ; SDMA0_POWER_CNTL
    dd 0049F0h, 0049F4h ; SDMA0_CNTL
    dd 004A14h, 004A18h ; SDMA0_STATUS_REG
    dd 004A18h, 004A1Ch ; SDMA0_STATUS1_REG
    dd 004A28h, 004A2Ch ; SDMA0_F32_CNTL
    dd 004A54h, 004A58h ; SDMA0_VERSION
    dd 004B80h, 004B84h ; SDMA0_GFX_RB_CNTL
    dd 008008h, 00800Ch ; GRBM_STATUS2
    dd 008010h, 008014h ; GRBM_STATUS
    dd 008014h, 008018h ; GRBM_STATUS_SE0
    dd 008020h, 008024h ; GRBM_SOFT_RESET
    dd 008234h, 008238h ; CP_MEC_CNTL
    dd 008680h, 008684h ; CP_STAT
    dd 0086D8h, 0086DCh ; CP_ME_CNTL
    dd 0089BCh, 0089C0h ; CC_GC_SHADER_ARRAY_CONFIG
    dd 0098F8h, 0098FCh ; GB_ADDR_CONFIG
    dd 009908h, 00990Ch ; GB_ADDR_CONFIG_READ
    dd 00A100h, 00A104h ; GC_VM_L2_CNTL
    dd 00A200h, 00A204h ; GC_VM_CONTEXT0_CNTL
    dd 00A5ACh, 00A5B0h ; GC_MC_VM_FB_OFFSET
    dd 00A600h, 00A61Ch ; GC_MC_VM_FB_LOCATION_BASE .. SYSTEM_APERTURE_HIGH_ADDR
    dd 00C100h, 00C108h ; CP_RB0_BASE, CP_RB0_CNTL
    dd 030100h, 030104h ; SCRATCH_REG0
    dd 03B000h, 03B004h ; RLC_CNTL
    dd 03B010h, 03B018h ; RLC_STAT, RLC_SAFE_MODE
    dd 03B100h, 03B104h ; RLC_GPM_STAT
    dd 03B10Ch, 03B110h ; RLC_PG_CNTL
    dd 03B114h, 03B118h ; RLC_GPM_THREAD_ENABLE
    dd 03B120h, 03B128h ; RLC_CGTT_MGCG_OVERRIDE, RLC_CGCG_CGLS_CTRL
    dd 03E050h, 03E054h ; CP_PFP_UCODE_ADDR
    dd 03E058h, 03E05Ch ; CP_ME_RAM_WADDR
    dd 03E060h, 03E064h ; CP_CE_UCODE_ADDR
    dd 03E068h, 03E06Ch ; CP_MEC_ME1_UCODE_ADDR
    dd 03E0F0h, 03E0F4h ; RLC_GPM_UCODE_ADDR
    ; Direct3D Phase 0 (docs\plans\ati-cezanne-gfx9-3d.md, 2026-12-12): the
    ; RB, shader-array and CU configuration, the raster config, SQ and SPI
    ; state, and the CP's ring pointers. gc_9_0_offset.h index in the
    ; comment, GC segment 0 (2000h) unless marked seg1 (A000h). Status and
    ; configuration registers only; no DEBUG_READ or wave-indexed register,
    ; whose reads can have side effects. Banked registers read whichever
    ; SE/SH GRBM_GFX_INDEX selects; the probe does not write it.
    dd 008000h, 008004h ; GRBM_CNTL 000
    dd 008018h, 00801Ch ; GRBM_STATUS_SE1 006
    dd 008038h, 008040h ; GRBM_STATUS_SE2 00e, GRBM_STATUS_SE3 00f
    dd 008210h, 008214h ; CP_CPC_STATUS 084
    dd 00821Ch, 008220h ; CP_CPF_STATUS 087
    dd 008700h, 008704h ; CP_RB0_RPTR 1c0
    dd 008900h, 008908h ; CC_GC_PRIM_CONFIG 240, GC_USER_PRIM_CONFIG 241
    dd 0089C0h, 0089C4h ; GC_USER_SHADER_ARRAY_CONFIG 270
    dd 008C00h, 008C04h ; SQ_CONFIG 300
    dd 008C64h, 008C68h ; SQ_UTCL1_STATUS 319
    dd 00935Ch, 009360h ; SPI_PG_ENABLE_STATIC_CU_MASK 4d7
    dd 009830h, 009834h ; DB_DEBUG 60c
    dd 0098F4h, 0098F8h ; CC_RB_BACKEND_DISABLE 63d
    dd 009B7Ch, 009B80h ; GC_USER_RB_BACKEND_DISABLE 6df
    dd 00C150h, 00C154h ; CP_RB0_WPTR 1054
    dd 028350h, 028358h ; PA_SC_RASTER_CONFIG, _1 seg1 0d4, 0d5
    dd 030800h, 030804h ; GRBM_GFX_INDEX seg1 2200
    dd 031100h, 031104h ; SPI_CONFIG_CNTL seg1 2440
    dd 03B140h, 03B144h ; RLC_LB_ALWAYS_ACTIVE_CU_MASK seg1 4c50
    dd 03B14Ch, 03B150h ; RLC_PG_ALWAYS_ON_CU_MASK seg1 4c53
    dd 058184h, 058188h ; MP0_C2PMSG_33
    dd 05818Ch, 058194h ; MP0_C2PMSG_35, _36
    dd 0581E8h, 0581F0h ; MP0_C2PMSG_58, _59
    dd 058200h, 058210h ; MP0_C2PMSG_64 .. _67 (67: the KM ring's write pointer)
    dd 058214h, 058220h ; MP0_C2PMSG_69 .. _71
    dd 058244h, 058248h ; MP0_C2PMSG_81
    dd 058294h, 0582A0h ; MP0_C2PMSG_101 .. _103
    dd 069A00h, 069A04h ; MM_VM_L2_CNTL
    dd 069B00h, 069B04h ; MM_VM_CONTEXT0_CNTL
    dd 06A05Ch, 06A060h ; MM_MC_VM_FB_OFFSET
    dd 06A0B0h, 06A0D0h ; MM_MC_VM_FB_LOCATION_BASE .. MX_L1_TLB_CNTL
    dd 0154A0h, 0154A4h ; DIG0_DIG_FE_CNTL
    dd 0154C4h, 0154D4h ; DIG0_HDMI_CONTROL .. DIG0_HDMI_ACR_PACKET_CONTROL
    dd 0154D8h, 0154DCh ; DIG0_HDMI_INFOFRAME_CONTROL0
    dd 0154F0h, 0154F4h ; DIG0_AFMT_AUDIO_PACKET_CONTROL2
    dd 015578h, 015588h ; DIG0_AFMT_AUDIO_INFO0 .. DIG0_AFMT_60958_1
    dd 01558Ch, 015590h ; DIG0_AFMT_RAMP_CONTROL0
    dd 01559Ch, 0155A0h ; DIG0_AFMT_60958_2
    dd 0155A4h, 0155B8h ; DIG0_AFMT_STATUS .. DIG0_AFMT_AUDIO_SRC_CONTROL
    dd 0155BCh, 0155C4h ; DIG0_DIG_BE_CNTL .. DIG0_DIG_BE_EN_CNTL
    dd 015698h, 01569Ch ; DIG0_AFMT_CNTL
    dd 015720h, 015728h ; DP0_DP_LINK_CNTL .. DP0_DP_PIXEL_FORMAT
    dd 01572Ch, 015734h ; DP0_DP_CONFIG .. DP0_DP_VID_STREAM_CNTL
    dd 015744h, 01574Ch ; DP0_DP_VID_N .. DP0_DP_VID_M
    dd 0157ACh, 0157B4h ; DP0_DP_SEC_CNTL .. DP0_DP_SEC_CNTL1
    dd 0157C0h, 0157DCh ; DP0_DP_SEC_FRAMING4 .. DP0_DP_SEC_PACKET_CNTL
    dd 01584Ch, 015850h ; DP0_DP_SEC_CNTL2
    dd 015858h, 01585Ch ; DP0_DP_SEC_CNTL5
    dd 0158A0h, 0158A4h ; DIG1_DIG_FE_CNTL
    dd 0158C4h, 0158D4h ; DIG1_HDMI_CONTROL .. DIG1_HDMI_ACR_PACKET_CONTROL
    dd 0158D8h, 0158DCh ; DIG1_HDMI_INFOFRAME_CONTROL0
    dd 0158F0h, 0158F4h ; DIG1_AFMT_AUDIO_PACKET_CONTROL2
    dd 015978h, 015988h ; DIG1_AFMT_AUDIO_INFO0 .. DIG1_AFMT_60958_1
    dd 01598Ch, 015990h ; DIG1_AFMT_RAMP_CONTROL0
    dd 01599Ch, 0159A0h ; DIG1_AFMT_60958_2
    dd 0159A4h, 0159B8h ; DIG1_AFMT_STATUS .. DIG1_AFMT_AUDIO_SRC_CONTROL
    dd 0159BCh, 0159C4h ; DIG1_DIG_BE_CNTL .. DIG1_DIG_BE_EN_CNTL
    dd 015A98h, 015A9Ch ; DIG1_AFMT_CNTL
    dd 015B20h, 015B28h ; DP1_DP_LINK_CNTL .. DP1_DP_PIXEL_FORMAT
    dd 015B2Ch, 015B34h ; DP1_DP_CONFIG .. DP1_DP_VID_STREAM_CNTL
    dd 015B44h, 015B4Ch ; DP1_DP_VID_N .. DP1_DP_VID_M
    dd 015BACh, 015BB4h ; DP1_DP_SEC_CNTL .. DP1_DP_SEC_CNTL1
    dd 015BC0h, 015BDCh ; DP1_DP_SEC_FRAMING4 .. DP1_DP_SEC_PACKET_CNTL
    dd 015C4Ch, 015C50h ; DP1_DP_SEC_CNTL2
    dd 015C58h, 015C5Ch ; DP1_DP_SEC_CNTL5
    dd 015CA0h, 015CA4h ; DIG2_DIG_FE_CNTL
    dd 015CC4h, 015CD4h ; DIG2_HDMI_CONTROL .. DIG2_HDMI_ACR_PACKET_CONTROL
    dd 015CD8h, 015CDCh ; DIG2_HDMI_INFOFRAME_CONTROL0
    dd 015CF0h, 015CF4h ; DIG2_AFMT_AUDIO_PACKET_CONTROL2
    dd 015D78h, 015D88h ; DIG2_AFMT_AUDIO_INFO0 .. DIG2_AFMT_60958_1
    dd 015D8Ch, 015D90h ; DIG2_AFMT_RAMP_CONTROL0
    dd 015D9Ch, 015DA0h ; DIG2_AFMT_60958_2
    dd 015DA4h, 015DB8h ; DIG2_AFMT_STATUS .. DIG2_AFMT_AUDIO_SRC_CONTROL
    dd 015DBCh, 015DC4h ; DIG2_DIG_BE_CNTL .. DIG2_DIG_BE_EN_CNTL
    dd 015E98h, 015E9Ch ; DIG2_AFMT_CNTL
    dd 015F20h, 015F28h ; DP2_DP_LINK_CNTL .. DP2_DP_PIXEL_FORMAT
    dd 015F2Ch, 015F34h ; DP2_DP_CONFIG .. DP2_DP_VID_STREAM_CNTL
    dd 015F44h, 015F4Ch ; DP2_DP_VID_N .. DP2_DP_VID_M
    dd 015FACh, 015FB4h ; DP2_DP_SEC_CNTL .. DP2_DP_SEC_CNTL1
    dd 015FC0h, 015FDCh ; DP2_DP_SEC_FRAMING4 .. DP2_DP_SEC_PACKET_CNTL
    dd 01604Ch, 016050h ; DP2_DP_SEC_CNTL2
    dd 016058h, 01605Ch ; DP2_DP_SEC_CNTL5
    dd 0160A0h, 0160A4h ; DIG3_DIG_FE_CNTL
    dd 0160C4h, 0160D4h ; DIG3_HDMI_CONTROL .. DIG3_HDMI_ACR_PACKET_CONTROL
    dd 0160D8h, 0160DCh ; DIG3_HDMI_INFOFRAME_CONTROL0
    dd 0160F0h, 0160F4h ; DIG3_AFMT_AUDIO_PACKET_CONTROL2
    dd 016178h, 016188h ; DIG3_AFMT_AUDIO_INFO0 .. DIG3_AFMT_60958_1
    dd 01618Ch, 016190h ; DIG3_AFMT_RAMP_CONTROL0
    dd 01619Ch, 0161A0h ; DIG3_AFMT_60958_2
    dd 0161A4h, 0161B8h ; DIG3_AFMT_STATUS .. DIG3_AFMT_AUDIO_SRC_CONTROL
    dd 0161BCh, 0161C4h ; DIG3_DIG_BE_CNTL .. DIG3_DIG_BE_EN_CNTL
    dd 016298h, 01629Ch ; DIG3_AFMT_CNTL
    dd 016320h, 016328h ; DP3_DP_LINK_CNTL .. DP3_DP_PIXEL_FORMAT
    dd 01632Ch, 016334h ; DP3_DP_CONFIG .. DP3_DP_VID_STREAM_CNTL
    dd 016344h, 01634Ch ; DP3_DP_VID_N .. DP3_DP_VID_M
    dd 0163ACh, 0163B4h ; DP3_DP_SEC_CNTL .. DP3_DP_SEC_CNTL1
    dd 0163C0h, 0163DCh ; DP3_DP_SEC_FRAMING4 .. DP3_DP_SEC_PACKET_CNTL
    dd 01644Ch, 016450h ; DP3_DP_SEC_CNTL2
    dd 016458h, 01645Ch ; DP3_DP_SEC_CNTL5
    dd 0164A0h, 0164A4h ; DIG4_DIG_FE_CNTL
    dd 0164C4h, 0164D4h ; DIG4_HDMI_CONTROL .. DIG4_HDMI_ACR_PACKET_CONTROL
    dd 0164D8h, 0164DCh ; DIG4_HDMI_INFOFRAME_CONTROL0
    dd 0164F0h, 0164F4h ; DIG4_AFMT_AUDIO_PACKET_CONTROL2
    dd 016578h, 016588h ; DIG4_AFMT_AUDIO_INFO0 .. DIG4_AFMT_60958_1
    dd 01658Ch, 016590h ; DIG4_AFMT_RAMP_CONTROL0
    dd 01659Ch, 0165A0h ; DIG4_AFMT_60958_2
    dd 0165A4h, 0165B8h ; DIG4_AFMT_STATUS .. DIG4_AFMT_AUDIO_SRC_CONTROL
    dd 0165BCh, 0165C4h ; DIG4_DIG_BE_CNTL .. DIG4_DIG_BE_EN_CNTL
    dd 016698h, 01669Ch ; DIG4_AFMT_CNTL
    dd 016720h, 016728h ; DP4_DP_LINK_CNTL .. DP4_DP_PIXEL_FORMAT
    dd 01672Ch, 016734h ; DP4_DP_CONFIG .. DP4_DP_VID_STREAM_CNTL
    dd 016744h, 01674Ch ; DP4_DP_VID_N .. DP4_DP_VID_M
    dd 0167ACh, 0167B4h ; DP4_DP_SEC_CNTL .. DP4_DP_SEC_CNTL1
    dd 0167C0h, 0167DCh ; DP4_DP_SEC_FRAMING4 .. DP4_DP_SEC_PACKET_CNTL
    dd 01684Ch, 016850h ; DP4_DP_SEC_CNTL2
    dd 016858h, 01685Ch ; DP4_DP_SEC_CNTL5
    ; The overlay's Phase 0 (V9XRNAU /overlay, 2026-12-20,
    ; docs\decisions\2026-12-20-cezanne-dcn21-overlay-sequence.md): what
    ; pipe 1 needs and pipe 0 has. DPP1 (DPP_TOP1, CNVC1, DSCL1, CM1) is
    ; left out on purpose: a DPP register read with the DPP's clock off
    ; can hang the chip (Linux dccg21_update_dpp_dto), and whether DPP1 is
    ; clocked is what this read is to find out.
    dd 000564h, 00056Ch ; DPPCLK0_DTO_PARAM, DPPCLK1_DTO_PARAM
    dd 0005D8h, 0005DCh ; DPPCLK_DTO_CTRL
    dd 00D500h, 00D520h ; DOMAIN0..3_PG_CONFIG, _STATUS
    dd 00D5C8h, 00D5CCh ; DC_IP_REQUEST_CNTL
    dd 00EA94h, 00EAE0h ; HUBP0 surface config .. HUBPREQ_DEBUG
    dd 00EB1Ch, 00ECB4h ; HUBPREQ0 pitch .. HUBPRET0_HUBPRET_CONTROL
    dd 00EE04h, 00EE50h ; HUBP1 surface config .. HUBPREQ_DEBUG
    dd 00EE8Ch, 00F024h ; HUBPREQ1 pitch .. HUBPRET1_HUBPRET_CONTROL
    dd 010614h, 010618h ; DPP_TOP0_DPP_CONTROL
    dd 01063Ch, 010644h ; CNVC_CFG0 surface pixel format, format control
    dd 0106B0h, 010730h ; DSCL0 SCL_MODE .. MEM_PWR_CTRL
    dd 010768h, 0107A4h ; CM0 CM_CONTROL .. gamut remap control
    dd 0107DCh, 0107E0h ; CM0 CM_DGAM_CONTROL
    dd 010988h, 01098Ch ; CM0 CM_MEM_PWR_CTRL
    dd 011CC4h, 011D00h ; MPCC0 TOP_SEL .. STATUS
    dd 011D30h, 011D6Ch ; MPCC1 TOP_SEL .. STATUS
    dd 012114h, 012118h ; MPC_OUT0_MUX
    dd 0121B8h, 0121BCh ; MPCC_OGAM0_MPCC_OGAM_MODE
    dd 0122BCh, 0122C0h ; MPCC_OGAM1_MPCC_OGAM_MODE
    dd 01412Ch, 014130h ; OTG0_OTG_MASTER_UPDATE_LOCK
    dd 014140h, 014144h ; OTG0_OTG_GLOBAL_CONTROL0
; Counted from the table, not written by hand: a literal 178 outlived the
; Phase 0 windows added above it and the scan stopped short of DP3
; (2026-12-12, RefusedOffset=163C0).
RA_WINDOW_COUNT         equ ($ - RAWindows) / 8

; The indexed endpoint registers read, in this order, for every endpoint
; (dcn_2_1_0_offset.h ixAZF0ENDPOINT0_*).
RAIndices label dword
    dd 001h, 002h, 003h, 004h, 005h, 006h, 007h, 008h
    dd 009h, 00Ch, 00Dh, 00Eh, 020h, 021h, 022h, 023h
    dd 024h, 025h, 028h, 029h, 02Ah, 02Bh, 02Ch, 02Dh
    dd 02Eh, 02Fh, 030h, 031h, 032h, 033h, 034h, 035h
    dd 036h, 037h, 038h, 03Ah, 03Bh, 03Ch, 03Dh, 03Eh
    dd 03Fh, 040h, 041h, 042h, 054h, 056h, 057h, 058h
    dd 059h, 05Ah, 05Bh, 05Ch, 05Dh, 05Eh, 05Fh, 060h
    dd 061h, 062h, 063h, 067h, 069h, 06Ah, 06Bh
RA_INDEX_COUNT          equ 63

; Output layout, in dwords. Must match struct v9x_rnau_result in
; renoir_audio_probe_win32.c.
RA_HEADER_DWORDS        equ 16
RA_EP_VALUES            equ (RA_ENDPOINT_COUNT * RA_INDEX_COUNT)
RA_RESULT_DWORDS        equ (RA_HEADER_DWORDS + RA_OFFSET_MAX * 3 + 8 + RA_EP_VALUES)

RAResult label dword
    dd RA_MAGIC                 ; 00 magic
    dd 0                        ; 01 status
    dd 0                        ; 02 id dword at configuration 00h
    dd 0                        ; 03 BAR5 as read
    dd 0                        ; 04 offsets accepted
    dd 0                        ; 05 codec vendor and device id through the BAR
    dd 0                        ; 06 0CF8h found and restored
    dd 0                        ; 07 first offset refused, if any
    dd 0                        ; 08 configuration address used
    dd 0                        ; 09 endpoints read
    dd 0                        ; 10 indices per endpoint
    dd 0                        ; 11 reserved
    dd 0                        ; 12 reserved
    dd 0                        ; 13 reserved
    dd 0                        ; 14 reserved
    dd 0                        ; 15 reserved
RAOffsets    dd RA_OFFSET_MAX dup (0)
RAFirst      dd RA_OFFSET_MAX dup (0)
RASecond     dd RA_OFFSET_MAX dup (0)
RAIndexBefore dd 8 dup (0)
RAEpValues   dd RA_EP_VALUES dup (0)
RAConfig     dd 0
RAMmio       dd 0
VxD_LOCKED_DATA_ENDS

VxD_LOCKED_CODE_SEG

; EAX = PCI configuration address. Returns EAX = configuration dword.
; 0CF8h saved and restored with interrupts off.
BeginProc RA_Pci_Read
    push    ebx
    push    edx
    pushfd
    cli
    mov     ebx, eax
    mov     dx, 0cf8h
    in      eax, dx
    mov     RAResult[24], eax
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
EndProc RA_Pci_Read

; EDX = offset. Returns CF clear if it lies in an accepted window.
BeginProc RA_Offset_Allowed
    push    ecx
    push    esi
    test    edx, 3
    jnz     short RA_Offset_Refused
    mov     esi, OFFSET32 RAWindows
    mov     ecx, RA_WINDOW_COUNT
RA_Offset_Next:
    cmp     edx, [esi]
    jb      short RA_Offset_Skip
    cmp     edx, [esi+4]
    jb      short RA_Offset_Accepted
RA_Offset_Skip:
    add     esi, 8
    dec     ecx
    jnz     short RA_Offset_Next
RA_Offset_Refused:
    pop     esi
    pop     ecx
    stc
    ret
RA_Offset_Accepted:
    pop     esi
    pop     ecx
    clc
    ret
EndProc RA_Offset_Allowed

; EBP = DIOC input buffer, ECX = its byte count. Copies the offset list,
; refusing the whole list if any entry is unaligned or outside the windows.
BeginProc RA_Accept_Offsets
    pushad
    mov     RAResult[16], 0
    sub     ecx, RA_IN_OFFSETS
    shr     ecx, 2
    mov     eax, [ebp+RA_IN_COUNT]
    cmp     eax, RA_OFFSET_MAX
    ja      short RA_Accept_Refused
    cmp     eax, ecx
    ja      short RA_Accept_Refused
    mov     ecx, eax
    lea     esi, [ebp+RA_IN_OFFSETS]
    mov     edi, OFFSET32 RAOffsets
    jecxz   short RA_Accept_Done
RA_Accept_Next:
    mov     edx, [esi]
    call    RA_Offset_Allowed
    jc      short RA_Accept_Refused_At
    mov     [edi], edx
    add     esi, 4
    add     edi, 4
    dec     ecx
    jnz     short RA_Accept_Next
RA_Accept_Done:
    mov     eax, [ebp+RA_IN_COUNT]
    mov     RAResult[16], eax
    popad
    ret
RA_Accept_Refused_At:
    mov     RAResult[28], edx
RA_Accept_Refused:
    or      RAResult[4], RA_ST_OFFSETS_REFUSED
    popad
    ret
EndProc RA_Accept_Offsets

; EDI = destination. Reads every accepted offset through the mapping.
BeginProc RA_Read_Snapshot
    pushad
    mov     ecx, RAResult[16]
    mov     ebx, OFFSET32 RAOffsets
    mov     esi, RAMmio
    jecxz   short RA_Read_Snapshot_Done
RA_Read_Snapshot_Next:
    mov     eax, [ebx]
    mov     eax, [esi+eax]
    mov     [edi], eax
    add     ebx, 4
    add     edi, 4
    dec     ecx
    jnz     short RA_Read_Snapshot_Next
RA_Read_Snapshot_Done:
    popad
    ret
EndProc RA_Read_Snapshot

; Every endpoint's indexed registers through its _INDEX/_DATA pair. Each
; endpoint's index is saved first and put back last, interrupts off for
; the endpoint, so whatever pointed it elsewhere finds it where it left it.
BeginProc RA_Endpoint_Read
    pushad
    mov     esi, RAMmio
    add     esi, RA_ENDPOINT_INDEX0
    mov     edi, OFFSET32 RAEpValues
    mov     ebp, OFFSET32 RAIndexBefore
    mov     edx, RA_ENDPOINT_COUNT
RA_Endpoint_Next:
    pushfd
    cli
    mov     eax, [esi]
    mov     [ebp], eax
    mov     ebx, OFFSET32 RAIndices
    mov     ecx, RA_INDEX_COUNT
RA_Endpoint_Index_Next:
    mov     eax, [ebx]
    mov     [esi], eax
    mov     eax, [esi+RA_ENDPOINT_DATA]
    mov     [edi], eax
    add     ebx, 4
    add     edi, 4
    dec     ecx
    jnz     short RA_Endpoint_Index_Next
    mov     eax, [ebp]
    mov     [esi], eax
    popfd
    add     ebp, 4
    add     esi, RA_ENDPOINT_STRIDE
    dec     edx
    jnz     short RA_Endpoint_Next
    mov     RAResult[36], RA_ENDPOINT_COUNT
    mov     RAResult[40], RA_INDEX_COUNT
    or      RAResult[4], RA_ST_ENDPOINTS_READ
    popad
    ret
EndProc RA_Endpoint_Read

BeginProc RA_Capture
    pushad

    ; A configuration address: enable bit set, register field zero, and
    ; nothing in the reserved bits 30:24.
    mov     eax, RAConfig
    mov     RAResult[32], eax
    test    eax, 80000000h
    jz      RA_Capture_Bad_Address
    test    eax, 7f0000ffh
    jnz     RA_Capture_Bad_Address

    call    RA_Pci_Read
    mov     RAResult[8], eax
    cmp     ax, RA_VENDOR_ATI
    jne     RA_Capture_Bad_Base
    or      RAResult[4], RA_ST_ATI
    shr     eax, 16
    cmp     ax, RA_DEVICE_CEZANNE
    je      short RA_Capture_Check_Base
    or      RAResult[4], RA_ST_NOT_CEZANNE
    jmp     RA_Capture_Done

RA_Capture_Check_Base:
    mov     eax, RAConfig
    or      eax, RA_CFG_BAR5
    call    RA_Pci_Read
    mov     RAResult[12], eax
    test    eax, RA_BAR_IO
    jnz     RA_Capture_Bad_Base
    test    eax, RA_BAR_TYPE_MASK
    jz      short RA_Capture_Low_Base
    or      RAResult[4], RA_ST_BAR_64
    jmp     RA_Capture_Bad_Base

RA_Capture_Low_Base:
    and     eax, NOT 0fh
    jz      RA_Capture_Bad_Base
    test    eax, RA_BASE_ALIGN
    jnz     RA_Capture_Bad_Base

    VMMcall _MapPhysToLinear,<eax,RA_MMIO_BYTES,0>
    cmp     eax, 0ffffffffh
    je      RA_Capture_Done
    mov     RAMmio, eax
    or      RAResult[4], RA_ST_MMIO_MAPPED

    mov     edx, [eax+RA_CODEC_VENDOR]
    mov     RAResult[20], edx
    shr     edx, 16
    cmp     dx, RA_VENDOR_ATI
    jne     short RA_Capture_Done
    or      RAResult[4], RA_ST_IDENTITY_MATCH

    mov     edi, OFFSET32 RAFirst
    call    RA_Read_Snapshot
    mov     edi, OFFSET32 RASecond
    call    RA_Read_Snapshot
    or      RAResult[4], RA_ST_SNAPSHOT_TAKEN
    call    RA_Endpoint_Read
    jmp     short RA_Capture_Done

RA_Capture_Bad_Address:
    or      RAResult[4], RA_ST_ADDRESS_INVALID
    jmp     short RA_Capture_Done
RA_Capture_Bad_Base:
    or      RAResult[4], RA_ST_BASE_INVALID
RA_Capture_Done:
    popad
    ret
EndProc RA_Capture

BeginProc RA_Reset_Result
    pushad
    mov     edi, OFFSET32 RAResult + 4
    mov     ecx, RA_RESULT_DWORDS - 1
    xor     eax, eax
    cld
    rep     stosd
    mov     RAMmio, eax
    popad
    ret
EndProc RA_Reset_Result

BeginProc RA_W32_DeviceIoControl
    cmp     ecx, DIOC_OPEN
    je      RA_Dioc_Ok
    cmp     ecx, DIOC_CLOSEHANDLE
    je      RA_Dioc_Ok
    cmp     ecx, RA_DIOC_CAPTURE
    jne     RA_Dioc_Fail

    pushad
    mov     ebx, esi
    mov     ebp, [ebx.lpvInBuffer]
    test    ebp, ebp
    jz      short RA_Dioc_Copy_Fail
    mov     ecx, [ebx.cbInBuffer]
    cmp     ecx, RA_IN_MIN_BYTES
    jb      short RA_Dioc_Copy_Fail
    mov     edi, [ebx.lpvOutBuffer]
    test    edi, edi
    jz      short RA_Dioc_Copy_Fail
    cmp     [ebx.cbOutBuffer], RA_RESULT_DWORDS * 4
    jb      short RA_Dioc_Copy_Fail

    call    RA_Reset_Result
    mov     eax, [ebp+RA_IN_CONFIG]
    mov     RAConfig, eax
    call    RA_Accept_Offsets
    test    RAResult[4], RA_ST_OFFSETS_REFUSED
    jnz     short RA_Dioc_Copy_Out
    call    RA_Capture

RA_Dioc_Copy_Out:
    mov     edi, [ebx.lpvOutBuffer]
    mov     esi, OFFSET32 RAResult
    mov     ecx, RA_RESULT_DWORDS
    cld
    rep     movsd
    mov     eax, [ebx.lpcbBytesReturned]
    test    eax, eax
    jz      short RA_Dioc_Copy_Done
    mov     dword ptr [eax], RA_RESULT_DWORDS * 4
RA_Dioc_Copy_Done:
    popad
RA_Dioc_Ok:
    xor     eax, eax
    ret

RA_Dioc_Copy_Fail:
    popad
RA_Dioc_Fail:
    mov     eax, 1
    ret
EndProc RA_W32_DeviceIoControl

BeginProc RA_Dynamic_Init
    clc
    ret
EndProc RA_Dynamic_Init

BeginProc RA_Dynamic_Exit
    clc
    ret
EndProc RA_Dynamic_Exit

Begin_Control_Dispatch RA
    Control_Dispatch Sys_Dynamic_Device_Init, RA_Dynamic_Init
    Control_Dispatch Sys_Dynamic_Device_Exit, RA_Dynamic_Exit
    Control_Dispatch W32_DeviceIoControl, RA_W32_DeviceIoControl
End_Control_Dispatch RA

VxD_LOCKED_CODE_ENDS

end
