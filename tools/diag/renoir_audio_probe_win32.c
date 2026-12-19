/*
 * V9XRNAU.EXE: AMD Renoir/Cezanne (DCN 2.1) display-audio read-only
 * register snapshot.
 *
 * GitHub 38 / WDMHDA#104, docs\plans\display-audio-hdmi-dp.md Phase 6. The
 * WDMHDA log on M-VEYK4N shows the HD Audio side streaming to codec
 * 1002:AA01 with no sound at the monitor; this records what the display
 * side holds after the system BIOS and VBE set the mode: each stream
 * encoder's DP secondary-data (audio) and AFMT state, each DIG back end's
 * mode, the DCCG audio DTOs, and each audio endpoint's pin sense,
 * AUDIO_ENABLED bit and ELD.
 *
 * Finds 1002:1638 by a PCI scan (configuration mechanism #1, CF8h restored
 * after each read), loads RNAU.VXD and asks it for the registers below,
 * each read twice, and for the six endpoints' indexed registers. Writes
 * C:\V9XDIAG\V9XRNAU.INI:
 *
 *   [Report]     build, the device found, its BARs, the VxD's status;
 *   [Mmio]       R<offset>=first[,second if it moved], Name.<offset>;
 *   [Endpoint0]-[Endpoint5]  IndexBefore and one key per indexed register.
 *
 * Decoding is left to the reader (the field layouts are in Linux's
 * dcn_2_1_0_sh_mask.h), so a wrong field guess here cannot hide a value.
 * The VxD writes only each endpoint's index register and puts it back
 * (renoir_audio_probe.asm).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_RNAU_PATH        V9X_DIAG_PATH("V9XRNAU.INI")
#define V9X_RNAU_VXD         "\\\\.\\RNAU.VXD"
#define V9X_RNAU_MAGIC       0x55414e52ul
#define V9X_RNAU_CAPTURE     1u
#define V9X_RNAU_OFFSET_MAX  384u
#define V9X_RNAU_HEADER      16u
#define V9X_RNAU_ENDPOINTS   6u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_CEZANNE   0x1638ul

#define V9X_ST_SNAPSHOT_TAKEN  0x00000020ul
#define V9X_ST_ENDPOINTS_READ  0x00000200ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_rnau_register {
    DWORD offset;
    const char *name;
};

/* Linux v6.12 dcn_2_1_0_offset.h register indices plus the
 * renoir_ip_offset.h DCN_BASE segment, times four. The VxD's RAWindows
 * accept exactly these. */
static const struct v9x_rnau_register v9x_registers[] = {
    { 0x005ACul, "DCCG_AUDIO_DTO_SOURCE" },
    { 0x005B0ul, "DCCG_AUDIO_DTO0_PHASE" },
    { 0x005B4ul, "DCCG_AUDIO_DTO0_MODULE" },
    { 0x005B8ul, "DCCG_AUDIO_DTO1_PHASE" },
    { 0x005BCul, "DCCG_AUDIO_DTO1_MODULE" },
    { 0x0E0C8ul, "AZ_CLOCK_CNTL" },
    { 0x0E208ul, "AZALIA_CONTROLLER_CLOCK_GATING" },
    { 0x0E20Cul, "AZALIA_AUDIO_DTO" },
    { 0x0E210ul, "AZALIA_AUDIO_DTO_CONTROL" },
    { 0x0E214ul, "AZALIA_SOCCLK_CONTROL" },
    { 0x0E24Cul, "AZALIA_GLOBAL_CAPABILITIES" },
    { 0x0E250ul, "AZALIA_OUTPUT_PAYLOAD_CAPABILITY" },
    { 0x0E2B8ul, "AZALIA_MEM_PWR_CTRL" },
    { 0x0E2BCul, "AZALIA_MEM_PWR_STATUS" },
    { 0x0E318ul, "AZALIA_F0_CODEC_ROOT_PARAMETER_VENDOR_AND_DEVICE_ID" },
    { 0x0E31Cul, "AZALIA_F0_CODEC_ROOT_PARAMETER_REVISION_ID" },
    { 0x0E320ul, "AZALIA_F0_CODEC_CHANNEL_COUNT_CONTROL" },
    { 0x0E32Cul, "AZALIA_F0_CODEC_FUNCTION_PARAMETER_SUPPORTED_SIZE_RATES" },
    { 0x0E330ul, "AZALIA_F0_CODEC_FUNCTION_PARAMETER_STREAM_FORMATS" },
    { 0x0E334ul, "AZALIA_F0_CODEC_FUNCTION_PARAMETER_POWER_STATES" },
    { 0x0E338ul, "AZALIA_F0_CODEC_FUNCTION_CONTROL_POWER_STATE" },
    /* Linux's dcn10_init_hw powers the AFMT memories with
     * DIO_MEM_PWR_CTRL = 0 (2026-12-06). */
    /* The scanout: what the display hardware fetches and at what pitch
     * (2026-12-06, the 800x600x16 picture). */
    { 0x0EA94ul, "HUBP0_DCSURF_SURFACE_CONFIG" },
    { 0x0EA9Cul, "HUBP0_DCSURF_TILING_CONFIG" },
    { 0x0EAA4ul, "HUBP0_DCSURF_PRI_VIEWPORT_START" },
    { 0x0EAA8ul, "HUBP0_DCSURF_PRI_VIEWPORT_DIMENSION" },
    { 0x0EACCul, "HUBP0_DCHUBP_CNTL" },
    { 0x0EB1Cul, "HUBPREQ0_DCSURF_SURFACE_PITCH" },
    { 0x0EB28ul, "HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS" },
    { 0x0EE04ul, "HUBP1_DCSURF_SURFACE_CONFIG" },
    { 0x0EE0Cul, "HUBP1_DCSURF_TILING_CONFIG" },
    { 0x0EE14ul, "HUBP1_DCSURF_PRI_VIEWPORT_START" },
    { 0x0EE18ul, "HUBP1_DCSURF_PRI_VIEWPORT_DIMENSION" },
    { 0x0EE3Cul, "HUBP1_DCHUBP_CNTL" },
    { 0x0EE8Cul, "HUBPREQ1_DCSURF_SURFACE_PITCH" },
    { 0x0EE98ul, "HUBPREQ1_DCSURF_PRIMARY_SURFACE_ADDRESS" },
    { 0x0F174ul, "HUBP2_DCSURF_SURFACE_CONFIG" },
    { 0x0F17Cul, "HUBP2_DCSURF_TILING_CONFIG" },
    { 0x0F184ul, "HUBP2_DCSURF_PRI_VIEWPORT_START" },
    { 0x0F188ul, "HUBP2_DCSURF_PRI_VIEWPORT_DIMENSION" },
    { 0x0F1ACul, "HUBP2_DCHUBP_CNTL" },
    { 0x0F1FCul, "HUBPREQ2_DCSURF_SURFACE_PITCH" },
    { 0x0F208ul, "HUBPREQ2_DCSURF_PRIMARY_SURFACE_ADDRESS" },
    { 0x0F4E4ul, "HUBP3_DCSURF_SURFACE_CONFIG" },
    { 0x0F4ECul, "HUBP3_DCSURF_TILING_CONFIG" },
    { 0x0F4F4ul, "HUBP3_DCSURF_PRI_VIEWPORT_START" },
    { 0x0F4F8ul, "HUBP3_DCSURF_PRI_VIEWPORT_DIMENSION" },
    { 0x0F51Cul, "HUBP3_DCHUBP_CNTL" },
    { 0x0F56Cul, "HUBPREQ3_DCSURF_SURFACE_PITCH" },
    { 0x0F578ul, "HUBPREQ3_DCSURF_PRIMARY_SURFACE_ADDRESS" },
    { 0x13FA8ul, "OTG0_OTG_H_TOTAL" },
    { 0x13FBCul, "OTG0_OTG_V_TOTAL" },
    { 0x14004ul, "OTG0_OTG_CONTROL" },
    { 0x141A8ul, "OTG1_OTG_H_TOTAL" },
    { 0x141BCul, "OTG1_OTG_V_TOTAL" },
    { 0x14204ul, "OTG1_OTG_CONTROL" },
    { 0x143A8ul, "OTG2_OTG_H_TOTAL" },
    { 0x143BCul, "OTG2_OTG_V_TOTAL" },
    { 0x14404ul, "OTG2_OTG_CONTROL" },
    { 0x145A8ul, "OTG3_OTG_H_TOTAL" },
    { 0x145BCul, "OTG3_OTG_V_TOTAL" },
    { 0x14604ul, "OTG3_OTG_CONTROL" },
    /* Engine and memory state (Phase 2 of docs\plans\ati-renoir-cezanne-
     * gfx9.md): Linux v6.12 gc_9_0, mmhub_1_0, sdma0_4_0, mp_12_0_0 and
     * nbio_7_0 indices with renoir_ip_offset.h's segments, times four. */
    { 0x0378Cul, "RCC_CONFIG_MEMSIZE" },
    { 0x04980ul, "SDMA0_UCODE_ADDR" },
    { 0x049E8ul, "SDMA0_POWER_CNTL" },
    { 0x049F0ul, "SDMA0_CNTL" },
    { 0x04A14ul, "SDMA0_STATUS_REG" },
    { 0x04A18ul, "SDMA0_STATUS1_REG" },
    { 0x04A28ul, "SDMA0_F32_CNTL" },
    { 0x04A54ul, "SDMA0_VERSION" },
    { 0x04B80ul, "SDMA0_GFX_RB_CNTL" },
    { 0x08008ul, "GRBM_STATUS2" },
    { 0x08010ul, "GRBM_STATUS" },
    { 0x08014ul, "GRBM_STATUS_SE0" },
    { 0x08020ul, "GRBM_SOFT_RESET" },
    { 0x08234ul, "CP_MEC_CNTL" },
    { 0x08680ul, "CP_STAT" },
    { 0x086D8ul, "CP_ME_CNTL" },
    { 0x089BCul, "CC_GC_SHADER_ARRAY_CONFIG" },
    { 0x098F8ul, "GB_ADDR_CONFIG" },
    { 0x09908ul, "GB_ADDR_CONFIG_READ" },
    { 0x0A100ul, "GC_VM_L2_CNTL" },
    { 0x0A200ul, "GC_VM_CONTEXT0_CNTL" },
    { 0x0A5ACul, "GC_MC_VM_FB_OFFSET" },
    { 0x0A600ul, "GC_MC_VM_FB_LOCATION_BASE" },
    { 0x0A604ul, "GC_MC_VM_FB_LOCATION_TOP" },
    { 0x0A608ul, "GC_MC_VM_AGP_TOP" },
    { 0x0A60Cul, "GC_MC_VM_AGP_BOT" },
    { 0x0A610ul, "GC_MC_VM_AGP_BASE" },
    { 0x0A614ul, "GC_MC_VM_SYSTEM_APERTURE_LOW_ADDR" },
    { 0x0A618ul, "GC_MC_VM_SYSTEM_APERTURE_HIGH_ADDR" },
    { 0x0C100ul, "CP_RB0_BASE" },
    { 0x0C104ul, "CP_RB0_CNTL" },
    { 0x30100ul, "SCRATCH_REG0" },
    { 0x3B000ul, "RLC_CNTL" },
    { 0x3B010ul, "RLC_STAT" },
    { 0x3B014ul, "RLC_SAFE_MODE" },
    { 0x3B100ul, "RLC_GPM_STAT" },
    { 0x3B10Cul, "RLC_PG_CNTL" },
    { 0x3B114ul, "RLC_GPM_THREAD_ENABLE" },
    { 0x3B120ul, "RLC_CGTT_MGCG_OVERRIDE" },
    { 0x3B124ul, "RLC_CGCG_CGLS_CTRL" },
    { 0x3E050ul, "CP_PFP_UCODE_ADDR" },
    { 0x3E058ul, "CP_ME_RAM_WADDR" },
    { 0x3E060ul, "CP_CE_UCODE_ADDR" },
    { 0x3E068ul, "CP_MEC_ME1_UCODE_ADDR" },
    { 0x3E0F0ul, "RLC_GPM_UCODE_ADDR" },
    /* Direct3D Phase 0 (docs\plans\ati-cezanne-gfx9-3d.md, 2026-12-12):
     * gc_9_0_offset.h indices, GC segment 0 (2000h) or 1 (A000h), times
     * four. Banked registers read whichever SE/SH GRBM_GFX_INDEX selects. */
    { 0x08000ul, "GRBM_CNTL" },
    { 0x08018ul, "GRBM_STATUS_SE1" },
    { 0x08038ul, "GRBM_STATUS_SE2" },
    { 0x0803Cul, "GRBM_STATUS_SE3" },
    { 0x08210ul, "CP_CPC_STATUS" },
    { 0x0821Cul, "CP_CPF_STATUS" },
    { 0x08700ul, "CP_RB0_RPTR" },
    { 0x08900ul, "CC_GC_PRIM_CONFIG" },
    { 0x08904ul, "GC_USER_PRIM_CONFIG" },
    { 0x089C0ul, "GC_USER_SHADER_ARRAY_CONFIG" },
    { 0x08C00ul, "SQ_CONFIG" },
    { 0x08C64ul, "SQ_UTCL1_STATUS" },
    { 0x0935Cul, "SPI_PG_ENABLE_STATIC_CU_MASK" },
    { 0x09830ul, "DB_DEBUG" },
    { 0x098F4ul, "CC_RB_BACKEND_DISABLE" },
    { 0x09B7Cul, "GC_USER_RB_BACKEND_DISABLE" },
    { 0x0C150ul, "CP_RB0_WPTR" },
    { 0x28350ul, "PA_SC_RASTER_CONFIG" },
    { 0x28354ul, "PA_SC_RASTER_CONFIG_1" },
    { 0x30800ul, "GRBM_GFX_INDEX" },
    { 0x31100ul, "SPI_CONFIG_CNTL" },
    { 0x3B140ul, "RLC_LB_ALWAYS_ACTIVE_CU_MASK" },
    { 0x3B14Cul, "RLC_PG_ALWAYS_ON_CU_MASK" },
    { 0x58184ul, "MP0_C2PMSG_33" },
    { 0x5818Cul, "MP0_C2PMSG_35" },
    { 0x58190ul, "MP0_C2PMSG_36" },
    { 0x581E8ul, "MP0_C2PMSG_58" },
    { 0x581ECul, "MP0_C2PMSG_59" },
    { 0x58200ul, "MP0_C2PMSG_64" },
    { 0x58204ul, "MP0_C2PMSG_65" },
    { 0x58208ul, "MP0_C2PMSG_66" },
    { 0x5820Cul, "MP0_C2PMSG_67" },
    { 0x58214ul, "MP0_C2PMSG_69" },
    { 0x58218ul, "MP0_C2PMSG_70" },
    { 0x5821Cul, "MP0_C2PMSG_71" },
    { 0x58244ul, "MP0_C2PMSG_81" },
    { 0x58294ul, "MP0_C2PMSG_101" },
    { 0x58298ul, "MP0_C2PMSG_102" },
    { 0x5829Cul, "MP0_C2PMSG_103" },
    { 0x69A00ul, "MM_VM_L2_CNTL" },
    { 0x69B00ul, "MM_VM_CONTEXT0_CNTL" },
    { 0x6A05Cul, "MM_MC_VM_FB_OFFSET" },
    { 0x6A0B0ul, "MM_MC_VM_FB_LOCATION_BASE" },
    { 0x6A0B4ul, "MM_MC_VM_FB_LOCATION_TOP" },
    { 0x6A0B8ul, "MM_MC_VM_AGP_TOP" },
    { 0x6A0BCul, "MM_MC_VM_AGP_BOT" },
    { 0x6A0C0ul, "MM_MC_VM_AGP_BASE" },
    { 0x6A0C4ul, "MM_MC_VM_SYSTEM_APERTURE_LOW_ADDR" },
    { 0x6A0C8ul, "MM_MC_VM_SYSTEM_APERTURE_HIGH_ADDR" },
    { 0x6A0CCul, "MM_MC_VM_MX_L1_TLB_CNTL" },
    { 0x14E74ul, "DIO_MEM_PWR_STATUS" },
    { 0x14E78ul, "DIO_MEM_PWR_CTRL" },
    { 0x14E7Cul, "DIO_MEM_PWR_CTRL2" },
    { 0x14E80ul, "DIO_CLK_CNTL" },
    { 0x14E84ul, "DIO_MEM_PWR_CTRL3" },
    { 0x14EC0ul, "DIO_MEM_PWR_STATUS1" },
    { 0x14EC8ul, "DIO_CLK_CNTL2" },
    { 0x154A0ul, "DIG0_DIG_FE_CNTL" },
    { 0x154C4ul, "DIG0_HDMI_CONTROL" },
    { 0x154C8ul, "DIG0_HDMI_STATUS" },
    { 0x154CCul, "DIG0_HDMI_AUDIO_PACKET_CONTROL" },
    { 0x154D0ul, "DIG0_HDMI_ACR_PACKET_CONTROL" },
    { 0x154D8ul, "DIG0_HDMI_INFOFRAME_CONTROL0" },
    { 0x154F0ul, "DIG0_AFMT_AUDIO_PACKET_CONTROL2" },
    { 0x15578ul, "DIG0_AFMT_AUDIO_INFO0" },
    { 0x1557Cul, "DIG0_AFMT_AUDIO_INFO1" },
    { 0x15580ul, "DIG0_AFMT_60958_0" },
    { 0x15584ul, "DIG0_AFMT_60958_1" },
    { 0x1558Cul, "DIG0_AFMT_RAMP_CONTROL0" },
    { 0x1559Cul, "DIG0_AFMT_60958_2" },
    { 0x155A4ul, "DIG0_AFMT_STATUS" },
    { 0x155A8ul, "DIG0_AFMT_AUDIO_PACKET_CONTROL" },
    { 0x155ACul, "DIG0_AFMT_VBI_PACKET_CONTROL" },
    { 0x155B0ul, "DIG0_AFMT_INFOFRAME_CONTROL0" },
    { 0x155B4ul, "DIG0_AFMT_AUDIO_SRC_CONTROL" },
    { 0x155BCul, "DIG0_DIG_BE_CNTL" },
    { 0x155C0ul, "DIG0_DIG_BE_EN_CNTL" },
    { 0x15698ul, "DIG0_AFMT_CNTL" },
    { 0x15720ul, "DP0_DP_LINK_CNTL" },
    { 0x15724ul, "DP0_DP_PIXEL_FORMAT" },
    { 0x1572Cul, "DP0_DP_CONFIG" },
    { 0x15730ul, "DP0_DP_VID_STREAM_CNTL" },
    { 0x15744ul, "DP0_DP_VID_N" },
    { 0x15748ul, "DP0_DP_VID_M" },
    { 0x157ACul, "DP0_DP_SEC_CNTL" },
    { 0x157B0ul, "DP0_DP_SEC_CNTL1" },
    { 0x157C0ul, "DP0_DP_SEC_FRAMING4" },
    { 0x157C4ul, "DP0_DP_SEC_AUD_N" },
    { 0x157C8ul, "DP0_DP_SEC_AUD_N_READBACK" },
    { 0x157CCul, "DP0_DP_SEC_AUD_M" },
    { 0x157D0ul, "DP0_DP_SEC_AUD_M_READBACK" },
    { 0x157D4ul, "DP0_DP_SEC_TIMESTAMP" },
    { 0x157D8ul, "DP0_DP_SEC_PACKET_CNTL" },
    { 0x1584Cul, "DP0_DP_SEC_CNTL2" },
    { 0x15858ul, "DP0_DP_SEC_CNTL5" },
    { 0x158A0ul, "DIG1_DIG_FE_CNTL" },
    { 0x158C4ul, "DIG1_HDMI_CONTROL" },
    { 0x158C8ul, "DIG1_HDMI_STATUS" },
    { 0x158CCul, "DIG1_HDMI_AUDIO_PACKET_CONTROL" },
    { 0x158D0ul, "DIG1_HDMI_ACR_PACKET_CONTROL" },
    { 0x158D8ul, "DIG1_HDMI_INFOFRAME_CONTROL0" },
    { 0x158F0ul, "DIG1_AFMT_AUDIO_PACKET_CONTROL2" },
    { 0x15978ul, "DIG1_AFMT_AUDIO_INFO0" },
    { 0x1597Cul, "DIG1_AFMT_AUDIO_INFO1" },
    { 0x15980ul, "DIG1_AFMT_60958_0" },
    { 0x15984ul, "DIG1_AFMT_60958_1" },
    { 0x1598Cul, "DIG1_AFMT_RAMP_CONTROL0" },
    { 0x1599Cul, "DIG1_AFMT_60958_2" },
    { 0x159A4ul, "DIG1_AFMT_STATUS" },
    { 0x159A8ul, "DIG1_AFMT_AUDIO_PACKET_CONTROL" },
    { 0x159ACul, "DIG1_AFMT_VBI_PACKET_CONTROL" },
    { 0x159B0ul, "DIG1_AFMT_INFOFRAME_CONTROL0" },
    { 0x159B4ul, "DIG1_AFMT_AUDIO_SRC_CONTROL" },
    { 0x159BCul, "DIG1_DIG_BE_CNTL" },
    { 0x159C0ul, "DIG1_DIG_BE_EN_CNTL" },
    { 0x15A98ul, "DIG1_AFMT_CNTL" },
    { 0x15B20ul, "DP1_DP_LINK_CNTL" },
    { 0x15B24ul, "DP1_DP_PIXEL_FORMAT" },
    { 0x15B2Cul, "DP1_DP_CONFIG" },
    { 0x15B30ul, "DP1_DP_VID_STREAM_CNTL" },
    { 0x15B44ul, "DP1_DP_VID_N" },
    { 0x15B48ul, "DP1_DP_VID_M" },
    { 0x15BACul, "DP1_DP_SEC_CNTL" },
    { 0x15BB0ul, "DP1_DP_SEC_CNTL1" },
    { 0x15BC0ul, "DP1_DP_SEC_FRAMING4" },
    { 0x15BC4ul, "DP1_DP_SEC_AUD_N" },
    { 0x15BC8ul, "DP1_DP_SEC_AUD_N_READBACK" },
    { 0x15BCCul, "DP1_DP_SEC_AUD_M" },
    { 0x15BD0ul, "DP1_DP_SEC_AUD_M_READBACK" },
    { 0x15BD4ul, "DP1_DP_SEC_TIMESTAMP" },
    { 0x15BD8ul, "DP1_DP_SEC_PACKET_CNTL" },
    { 0x15C4Cul, "DP1_DP_SEC_CNTL2" },
    { 0x15C58ul, "DP1_DP_SEC_CNTL5" },
    { 0x15CA0ul, "DIG2_DIG_FE_CNTL" },
    { 0x15CC4ul, "DIG2_HDMI_CONTROL" },
    { 0x15CC8ul, "DIG2_HDMI_STATUS" },
    { 0x15CCCul, "DIG2_HDMI_AUDIO_PACKET_CONTROL" },
    { 0x15CD0ul, "DIG2_HDMI_ACR_PACKET_CONTROL" },
    { 0x15CD8ul, "DIG2_HDMI_INFOFRAME_CONTROL0" },
    { 0x15CF0ul, "DIG2_AFMT_AUDIO_PACKET_CONTROL2" },
    { 0x15D78ul, "DIG2_AFMT_AUDIO_INFO0" },
    { 0x15D7Cul, "DIG2_AFMT_AUDIO_INFO1" },
    { 0x15D80ul, "DIG2_AFMT_60958_0" },
    { 0x15D84ul, "DIG2_AFMT_60958_1" },
    { 0x15D8Cul, "DIG2_AFMT_RAMP_CONTROL0" },
    { 0x15D9Cul, "DIG2_AFMT_60958_2" },
    { 0x15DA4ul, "DIG2_AFMT_STATUS" },
    { 0x15DA8ul, "DIG2_AFMT_AUDIO_PACKET_CONTROL" },
    { 0x15DACul, "DIG2_AFMT_VBI_PACKET_CONTROL" },
    { 0x15DB0ul, "DIG2_AFMT_INFOFRAME_CONTROL0" },
    { 0x15DB4ul, "DIG2_AFMT_AUDIO_SRC_CONTROL" },
    { 0x15DBCul, "DIG2_DIG_BE_CNTL" },
    { 0x15DC0ul, "DIG2_DIG_BE_EN_CNTL" },
    { 0x15E98ul, "DIG2_AFMT_CNTL" },
    { 0x15F20ul, "DP2_DP_LINK_CNTL" },
    { 0x15F24ul, "DP2_DP_PIXEL_FORMAT" },
    { 0x15F2Cul, "DP2_DP_CONFIG" },
    { 0x15F30ul, "DP2_DP_VID_STREAM_CNTL" },
    { 0x15F44ul, "DP2_DP_VID_N" },
    { 0x15F48ul, "DP2_DP_VID_M" },
    { 0x15FACul, "DP2_DP_SEC_CNTL" },
    { 0x15FB0ul, "DP2_DP_SEC_CNTL1" },
    { 0x15FC0ul, "DP2_DP_SEC_FRAMING4" },
    { 0x15FC4ul, "DP2_DP_SEC_AUD_N" },
    { 0x15FC8ul, "DP2_DP_SEC_AUD_N_READBACK" },
    { 0x15FCCul, "DP2_DP_SEC_AUD_M" },
    { 0x15FD0ul, "DP2_DP_SEC_AUD_M_READBACK" },
    { 0x15FD4ul, "DP2_DP_SEC_TIMESTAMP" },
    { 0x15FD8ul, "DP2_DP_SEC_PACKET_CNTL" },
    { 0x1604Cul, "DP2_DP_SEC_CNTL2" },
    { 0x16058ul, "DP2_DP_SEC_CNTL5" },
    { 0x160A0ul, "DIG3_DIG_FE_CNTL" },
    { 0x160C4ul, "DIG3_HDMI_CONTROL" },
    { 0x160C8ul, "DIG3_HDMI_STATUS" },
    { 0x160CCul, "DIG3_HDMI_AUDIO_PACKET_CONTROL" },
    { 0x160D0ul, "DIG3_HDMI_ACR_PACKET_CONTROL" },
    { 0x160D8ul, "DIG3_HDMI_INFOFRAME_CONTROL0" },
    { 0x160F0ul, "DIG3_AFMT_AUDIO_PACKET_CONTROL2" },
    { 0x16178ul, "DIG3_AFMT_AUDIO_INFO0" },
    { 0x1617Cul, "DIG3_AFMT_AUDIO_INFO1" },
    { 0x16180ul, "DIG3_AFMT_60958_0" },
    { 0x16184ul, "DIG3_AFMT_60958_1" },
    { 0x1618Cul, "DIG3_AFMT_RAMP_CONTROL0" },
    { 0x1619Cul, "DIG3_AFMT_60958_2" },
    { 0x161A4ul, "DIG3_AFMT_STATUS" },
    { 0x161A8ul, "DIG3_AFMT_AUDIO_PACKET_CONTROL" },
    { 0x161ACul, "DIG3_AFMT_VBI_PACKET_CONTROL" },
    { 0x161B0ul, "DIG3_AFMT_INFOFRAME_CONTROL0" },
    { 0x161B4ul, "DIG3_AFMT_AUDIO_SRC_CONTROL" },
    { 0x161BCul, "DIG3_DIG_BE_CNTL" },
    { 0x161C0ul, "DIG3_DIG_BE_EN_CNTL" },
    { 0x16298ul, "DIG3_AFMT_CNTL" },
    { 0x16320ul, "DP3_DP_LINK_CNTL" },
    { 0x16324ul, "DP3_DP_PIXEL_FORMAT" },
    { 0x1632Cul, "DP3_DP_CONFIG" },
    { 0x16330ul, "DP3_DP_VID_STREAM_CNTL" },
    { 0x16344ul, "DP3_DP_VID_N" },
    { 0x16348ul, "DP3_DP_VID_M" },
    { 0x163ACul, "DP3_DP_SEC_CNTL" },
    { 0x163B0ul, "DP3_DP_SEC_CNTL1" },
    { 0x163C0ul, "DP3_DP_SEC_FRAMING4" },
    { 0x163C4ul, "DP3_DP_SEC_AUD_N" },
    { 0x163C8ul, "DP3_DP_SEC_AUD_N_READBACK" },
    { 0x163CCul, "DP3_DP_SEC_AUD_M" },
    { 0x163D0ul, "DP3_DP_SEC_AUD_M_READBACK" },
    { 0x163D4ul, "DP3_DP_SEC_TIMESTAMP" },
    { 0x163D8ul, "DP3_DP_SEC_PACKET_CNTL" },
    { 0x1644Cul, "DP3_DP_SEC_CNTL2" },
    { 0x16458ul, "DP3_DP_SEC_CNTL5" },
    { 0x164A0ul, "DIG4_DIG_FE_CNTL" },
    { 0x164C4ul, "DIG4_HDMI_CONTROL" },
    { 0x164C8ul, "DIG4_HDMI_STATUS" },
    { 0x164CCul, "DIG4_HDMI_AUDIO_PACKET_CONTROL" },
    { 0x164D0ul, "DIG4_HDMI_ACR_PACKET_CONTROL" },
    { 0x164D8ul, "DIG4_HDMI_INFOFRAME_CONTROL0" },
    { 0x164F0ul, "DIG4_AFMT_AUDIO_PACKET_CONTROL2" },
    { 0x16578ul, "DIG4_AFMT_AUDIO_INFO0" },
    { 0x1657Cul, "DIG4_AFMT_AUDIO_INFO1" },
    { 0x16580ul, "DIG4_AFMT_60958_0" },
    { 0x16584ul, "DIG4_AFMT_60958_1" },
    { 0x1658Cul, "DIG4_AFMT_RAMP_CONTROL0" },
    { 0x1659Cul, "DIG4_AFMT_60958_2" },
    { 0x165A4ul, "DIG4_AFMT_STATUS" },
    { 0x165A8ul, "DIG4_AFMT_AUDIO_PACKET_CONTROL" },
    { 0x165ACul, "DIG4_AFMT_VBI_PACKET_CONTROL" },
    { 0x165B0ul, "DIG4_AFMT_INFOFRAME_CONTROL0" },
    { 0x165B4ul, "DIG4_AFMT_AUDIO_SRC_CONTROL" },
    { 0x165BCul, "DIG4_DIG_BE_CNTL" },
    { 0x165C0ul, "DIG4_DIG_BE_EN_CNTL" },
    { 0x16698ul, "DIG4_AFMT_CNTL" },
    { 0x16720ul, "DP4_DP_LINK_CNTL" },
    { 0x16724ul, "DP4_DP_PIXEL_FORMAT" },
    { 0x1672Cul, "DP4_DP_CONFIG" },
    { 0x16730ul, "DP4_DP_VID_STREAM_CNTL" },
    { 0x16744ul, "DP4_DP_VID_N" },
    { 0x16748ul, "DP4_DP_VID_M" },
    { 0x167ACul, "DP4_DP_SEC_CNTL" },
    { 0x167B0ul, "DP4_DP_SEC_CNTL1" },
    { 0x167C0ul, "DP4_DP_SEC_FRAMING4" },
    { 0x167C4ul, "DP4_DP_SEC_AUD_N" },
    { 0x167C8ul, "DP4_DP_SEC_AUD_N_READBACK" },
    { 0x167CCul, "DP4_DP_SEC_AUD_M" },
    { 0x167D0ul, "DP4_DP_SEC_AUD_M_READBACK" },
    { 0x167D4ul, "DP4_DP_SEC_TIMESTAMP" },
    { 0x167D8ul, "DP4_DP_SEC_PACKET_CNTL" },
    { 0x1684Cul, "DP4_DP_SEC_CNTL2" },
    { 0x16858ul, "DP4_DP_SEC_CNTL5" }
};

/* The endpoints' indexed registers, ixAZF0ENDPOINT0_AZALIA_F0_* in the
 * same header, in the VxD's RAIndices order. */
static const struct v9x_rnau_register v9x_indices[] = {
    { 0x01ul, "CODEC_CONVERTER_PARAMETER_AUDIO_WIDGET_CAPABILITIES" },
    { 0x02ul, "CODEC_CONVERTER_CONTROL_CONVERTER_FORMAT" },
    { 0x03ul, "CODEC_CONVERTER_CONTROL_CHANNEL_STREAM_ID" },
    { 0x04ul, "CODEC_CONVERTER_CONTROL_DIGITAL_CONVERTER" },
    { 0x05ul, "CODEC_CONVERTER_PARAMETER_STREAM_FORMATS" },
    { 0x06ul, "CODEC_CONVERTER_PARAMETER_SUPPORTED_SIZE_RATES" },
    { 0x07ul, "CODEC_CONVERTER_STRIPE_CONTROL" },
    { 0x08ul, "CODEC_CONVERTER_CONTROL_RAMP_RATE" },
    { 0x09ul, "CODEC_CONVERTER_CONTROL_GTC_EMBEDDING" },
    { 0x0Cul, "CODEC_CONVERTER_GTC_COUNTER_DELTA" },
    { 0x0Dul, "CODEC_CONVERTER_GTC_COUNTER_DELTA_MIN" },
    { 0x0Eul, "CODEC_CONVERTER_GTC_COUNTER_DELTA_MAX" },
    { 0x20ul, "CODEC_PIN_PARAMETER_AUDIO_WIDGET_CAPABILITIES" },
    { 0x21ul, "CODEC_PIN_PARAMETER_CAPABILITIES" },
    { 0x22ul, "CODEC_PIN_CONTROL_UNSOLICITED_RESPONSE" },
    { 0x23ul, "CODEC_PIN_CONTROL_RESPONSE_PIN_SENSE" },
    { 0x24ul, "CODEC_PIN_CONTROL_WIDGET_CONTROL" },
    { 0x25ul, "CODEC_PIN_CONTROL_CHANNEL_SPEAKER" },
    { 0x28ul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR0" },
    { 0x29ul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR1" },
    { 0x2Aul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR2" },
    { 0x2Bul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR3" },
    { 0x2Cul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR4" },
    { 0x2Dul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR5" },
    { 0x2Eul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR6" },
    { 0x2Ful, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR7" },
    { 0x30ul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR8" },
    { 0x31ul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR9" },
    { 0x32ul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR10" },
    { 0x33ul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR11" },
    { 0x34ul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR12" },
    { 0x35ul, "CODEC_PIN_CONTROL_AUDIO_DESCRIPTOR13" },
    { 0x36ul, "CODEC_PIN_CONTROL_MULTICHANNEL_ENABLE" },
    { 0x37ul, "CODEC_PIN_CONTROL_RESPONSE_LIPSYNC" },
    { 0x38ul, "CODEC_PIN_CONTROL_RESPONSE_HBR" },
    { 0x3Aul, "CODEC_PIN_CONTROL_SINK_INFO0" },
    { 0x3Bul, "CODEC_PIN_CONTROL_SINK_INFO1" },
    { 0x3Cul, "CODEC_PIN_CONTROL_SINK_INFO2" },
    { 0x3Dul, "CODEC_PIN_CONTROL_SINK_INFO3" },
    { 0x3Eul, "CODEC_PIN_CONTROL_SINK_INFO4" },
    { 0x3Ful, "CODEC_PIN_CONTROL_SINK_INFO5" },
    { 0x40ul, "CODEC_PIN_CONTROL_SINK_INFO6" },
    { 0x41ul, "CODEC_PIN_CONTROL_SINK_INFO7" },
    { 0x42ul, "CODEC_PIN_CONTROL_SINK_INFO8" },
    { 0x54ul, "CODEC_PIN_CONTROL_HOT_PLUG_CONTROL" },
    { 0x56ul, "CODEC_PIN_CONTROL_RESPONSE_CONFIGURATION_DEFAULT" },
    { 0x57ul, "CODEC_PIN_CONTROL_MULTICHANNEL_ENABLE2" },
    { 0x58ul, "CODEC_PIN_CONTROL_MULTICHANNEL_MODE" },
    { 0x59ul, "PIN_CONTROL_CODEC_CS_OVERRIDE_0" },
    { 0x5Aul, "PIN_CONTROL_CODEC_CS_OVERRIDE_1" },
    { 0x5Bul, "PIN_CONTROL_CODEC_CS_OVERRIDE_2" },
    { 0x5Cul, "PIN_CONTROL_CODEC_CS_OVERRIDE_3" },
    { 0x5Dul, "PIN_CONTROL_CODEC_CS_OVERRIDE_4" },
    { 0x5Eul, "PIN_CONTROL_CODEC_CS_OVERRIDE_5" },
    { 0x5Ful, "PIN_CONTROL_CODEC_CS_OVERRIDE_6" },
    { 0x60ul, "PIN_CONTROL_CODEC_CS_OVERRIDE_7" },
    { 0x61ul, "PIN_CONTROL_CODEC_CS_OVERRIDE_8" },
    { 0x62ul, "CODEC_PIN_ASSOCIATION_INFO" },
    { 0x63ul, "CODEC_PIN_CONTROL_DIGITAL_OUTPUT_STATUS" },
    { 0x67ul, "CODEC_PIN_CONTROL_CODING_TYPE" },
    { 0x69ul, "CODEC_PIN_CONTROL_WIRELESS_DISPLAY_IDENTIFICATION" },
    { 0x6Aul, "CODEC_PIN_CONTROL_REMOTE_KEEPALIVE" },
    { 0x6Bul, "AUDIO_ENABLE_STATUS" }
};

#define V9X_REGISTER_COUNT (sizeof(v9x_registers) / sizeof(v9x_registers[0]))
#define V9X_INDEX_COUNT (sizeof(v9x_indices) / sizeof(v9x_indices[0]))

typedef char v9x_rnau_list_fits[
    V9X_REGISTER_COUNT <= V9X_RNAU_OFFSET_MAX ? 1 : -1];

struct v9x_rnau_request {
    DWORD config;
    DWORD count;
    DWORD offsets[V9X_RNAU_OFFSET_MAX];
};

struct v9x_rnau_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar5;
    DWORD accepted;
    DWORD codec_id;
    DWORD cf8;
    DWORD refused_offset;
    DWORD config;
    DWORD endpoints;
    DWORD indices;
    DWORD reserved[5];
    DWORD offsets[V9X_RNAU_OFFSET_MAX];
    DWORD first[V9X_RNAU_OFFSET_MAX];
    DWORD second[V9X_RNAU_OFFSET_MAX];
    DWORD index_before[8];
    DWORD values[V9X_RNAU_ENDPOINTS * V9X_INDEX_COUNT];
};

/* The header must be the VxD's RA_HEADER_DWORDS long. */
typedef char v9x_rnau_header_matches[
    offsetof(struct v9x_rnau_result, offsets) ==
    sizeof(DWORD) * V9X_RNAU_HEADER ? 1 : -1];

static struct v9x_rnau_request v9x_request;
static struct v9x_rnau_result v9x_result;

static DWORD v9x_config_read(DWORD device, DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(V9X_PCI_ADDRESS);
    v9x_outpd(V9X_PCI_ADDRESS, device | (offset & 0xfcul));
    value = v9x_inpd(V9X_PCI_DATA);
    v9x_outpd(V9X_PCI_ADDRESS, saved);
    return value;
}

static void v9x_hex(char *text, DWORD value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < digits; ++index) {
        text[index] = hex[(value >> ((digits - 1 - index) * 4)) & 15ul];
    }
    text[digits] = '\0';
}

static void v9x_decimal(char *text, DWORD value)
{
    char digits[11];
    int count;
    int at;

    count = 0;
    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    at = 0;
    while (count != 0) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_RNAU_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    v9x_text(section, key, text);
}

/* Offsets reach 1685Ch, so five hex digits. */
static void v9x_offset_key(char *key, const char *prefix, DWORD offset)
{
    lstrcpyA(key, prefix);
    v9x_hex(key + lstrlenA(prefix), offset, 5);
}

/*
 * /overlay: the registers the DCN 2.1 overlay's Phase 0 reads instead of
 * the audio list, as ranges (start, limit exclusive) the VxD's windows
 * match (docs\decisions\2026-12-20-cezanne-dcn21-overlay-sequence.md).
 * No DPP1 register: read with DPP1's clock off one can hang the chip.
 */
struct v9x_rnau_range {
    DWORD start;
    DWORD limit;
};

static const struct v9x_rnau_range v9x_overlay_ranges[] = {
    { 0x00564ul, 0x0056Cul },   /* DPPCLK0/1_DTO_PARAM */
    { 0x005D8ul, 0x005DCul },   /* DPPCLK_DTO_CTRL */
    { 0x0D500ul, 0x0D520ul },   /* DOMAIN0-3 PG_CONFIG, PG_STATUS */
    { 0x0D5C8ul, 0x0D5CCul },   /* DC_IP_REQUEST_CNTL */
    { 0x0EA94ul, 0x0EAE0ul },   /* HUBP0 */
    { 0x0EB1Cul, 0x0ECB4ul },   /* HUBPREQ0, HUBPRET0 control */
    { 0x0EE04ul, 0x0EE50ul },   /* HUBP1 */
    { 0x0EE8Cul, 0x0F024ul },   /* HUBPREQ1, HUBPRET1 control */
    { 0x10614ul, 0x10618ul },   /* DPP_TOP0_DPP_CONTROL */
    { 0x1063Cul, 0x10644ul },   /* CNVC_CFG0 */
    { 0x106B0ul, 0x10730ul },   /* DSCL0 */
    { 0x10768ul, 0x107A4ul },   /* CM0 control, ICSC, gamut */
    { 0x107DCul, 0x107E0ul },   /* CM0 DGAM control */
    { 0x10988ul, 0x1098Cul },   /* CM0 memory power */
    { 0x11CC4ul, 0x11D00ul },   /* MPCC0 */
    { 0x11D30ul, 0x11D6Cul },   /* MPCC1 */
    { 0x12114ul, 0x12118ul },   /* MPC_OUT0_MUX */
    { 0x121B8ul, 0x121BCul },   /* MPCC_OGAM0 mode */
    { 0x122BCul, 0x122C0ul },   /* MPCC_OGAM1 mode */
    { 0x1412Cul, 0x14130ul },   /* OTG0 master update lock */
    { 0x14140ul, 0x14144ul }    /* OTG0 global control 0 */
};

#define V9X_OVERLAY_RANGE_COUNT \
    (sizeof(v9x_overlay_ranges) / sizeof(v9x_overlay_ranges[0]))

static int v9x_overlay_mode(void)
{
    const char *line = GetCommandLineA();
    int i;

    for (i = 0; line[i] != '\0'; ++i) {
        if (line[i] == '/' && lstrcmpiA(line + i, "/overlay") == 0) {
            return 1;
        }
    }
    return 0;
}

static void v9x_request_build_overlay(void)
{
    DWORD range;
    DWORD offset;

    v9x_request.count = 0ul;
    v9x_text("Report", "Mode", "overlay");
    for (range = 0ul; range < V9X_OVERLAY_RANGE_COUNT; ++range) {
        for (offset = v9x_overlay_ranges[range].start;
             offset < v9x_overlay_ranges[range].limit &&
             v9x_request.count < V9X_RNAU_OFFSET_MAX;
             offset += 4ul) {
            v9x_request.offsets[v9x_request.count++] = offset;
        }
    }
}

static void v9x_request_build(void)
{
    char key[24];
    DWORD index;

    if (v9x_overlay_mode()) {
        v9x_request_build_overlay();
        return;
    }
    v9x_request.count = 0ul;
    for (index = 0ul; index < V9X_REGISTER_COUNT; ++index) {
        v9x_request.offsets[v9x_request.count++] = v9x_registers[index].offset;
        v9x_offset_key(key, "Name.", v9x_registers[index].offset);
        v9x_text("Mmio", key, v9x_registers[index].name);
    }
}

/* One DIOC capture of v9x_request. Returns nonzero on a snapshot. */
static int v9x_capture(void)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    device = CreateFileA(V9X_RNAU_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        return 0;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_RNAU_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_RNAU_MAGIC) {
        v9x_text("Report", "Result", "DIOC-FAILED");
        v9x_key("Report", "Returned", returned);
        return 0;
    }
    return (v9x_result.status & V9X_ST_SNAPSHOT_TAKEN) != 0ul;
}

static void v9x_publish_mmio(void)
{
    char key[24];
    char text[24];
    DWORD index;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        v9x_offset_key(key, "R", v9x_result.offsets[index]);
        v9x_hex(text, v9x_result.first[index], 8);
        if (v9x_result.second[index] != v9x_result.first[index]) {
            text[8] = ',';
            v9x_hex(text + 9, v9x_result.second[index], 8);
        }
        v9x_text("Mmio", key, text);
    }
}

static void v9x_publish_endpoints(void)
{
    char section[16];
    char key[80];
    DWORD endpoint;
    DWORD index;

    if ((v9x_result.status & V9X_ST_ENDPOINTS_READ) == 0ul) {
        v9x_text("Report", "Endpoints", "not-read");
        return;
    }
    for (endpoint = 0ul; endpoint < V9X_RNAU_ENDPOINTS; ++endpoint) {
        lstrcpyA(section, "Endpoint");
        v9x_decimal(section + 8, endpoint);
        v9x_key(section, "IndexBefore", v9x_result.index_before[endpoint]);
        for (index = 0ul; index < V9X_INDEX_COUNT; ++index) {
            lstrcpyA(key, "I");
            v9x_hex(key + 1, v9x_indices[index].offset, 2);
            lstrcatA(key, ".");
            lstrcatA(key, v9x_indices[index].name);
            v9x_key(section, key,
                    v9x_result.values[endpoint * V9X_INDEX_COUNT + index]);
        }
    }
}

/* The first 1002:1638 on buses 0-15 and any function; 0 if none. On
 * M-VEYK4N it is 04:00.0 behind the internal GPP bridge (the reporter's
 * lspci), so bus 0 alone is not enough. */
static DWORD v9x_find_cezanne(void)
{
    DWORD bus;
    DWORD slot;
    DWORD config;
    DWORD id;

    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (slot = 0ul; slot < V9X_PCI_DEVICES; ++slot) {
            config = V9X_PCI_ENABLE | (bus << 16) | (slot << 11);
            id = v9x_config_read(config, 0ul);
            if ((id & 0xfffful) == V9X_VENDOR_ATI &&
                (id >> 16) == V9X_DEVICE_CEZANNE) {
                return config;
            }
        }
    }
    return 0ul;
}

void __stdcall V9xRenoirAudioEntry(void)
{
    DWORD config;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_RNAU_PATH);
    v9x_text("Report", "Tool", "V9XRNAU");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "mmio-read-only, endpoint-index-restored");

    config = v9x_find_cezanne();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-CEZANNE");
        WritePrivateProfileStringA(0, 0, 0, V9X_RNAU_PATH);
        ExitProcess(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_key("Report", "Id", v9x_config_read(config, 0x00ul));
    v9x_key("Report", "CommandStatus", v9x_config_read(config, 0x04ul));
    v9x_key("Report", "ClassRevision", v9x_config_read(config, 0x08ul));
    v9x_key("Report", "Bar0", v9x_config_read(config, 0x10ul));
    v9x_key("Report", "Bar0High", v9x_config_read(config, 0x14ul));
    v9x_key("Report", "Bar2", v9x_config_read(config, 0x18ul));
    v9x_key("Report", "Bar2High", v9x_config_read(config, 0x1cul));
    v9x_key("Report", "Bar4", v9x_config_read(config, 0x20ul));
    v9x_key("Report", "Bar5", v9x_config_read(config, 0x24ul));
    v9x_key("Report", "Subsystem", v9x_config_read(config, 0x2cul));

    v9x_request.config = config;
    v9x_request_build();
    if (!v9x_capture()) {
        v9x_key("Report", "Status", v9x_result.status);
        v9x_key("Report", "CodecId", v9x_result.codec_id);
        v9x_key("Report", "RefusedOffset", v9x_result.refused_offset);
        WritePrivateProfileStringA(0, 0, 0, V9X_RNAU_PATH);
        ExitProcess(2u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "CodecId", v9x_result.codec_id);
    v9x_number("Report", "Accepted", v9x_result.accepted);
    v9x_number("Report", "IndicesPerEndpoint", v9x_result.indices);
    v9x_publish_mmio();
    v9x_publish_endpoints();
    v9x_text("Report", "Result", "COMPLETE");
    WritePrivateProfileStringA(0, 0, 0, V9X_RNAU_PATH);
    ExitProcess(0u);
}
