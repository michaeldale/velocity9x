/*
 * V9XEGMM.EXE: AMD Evergreen (Radeon HD 5450 Cedar, HD 7470 Caicos, HD 5770
 * Juniper) and Trinity (HD 7660D) read-only register snapshot.
 *
 * Phase 2 of docs\plans\ati-evergreen-cedar.md, Phase 1 of
 * docs\plans\ati-evergreen-juniper-caicos.md and of
 * docs\plans\ati-trinity-hd7660d.md. Finds 1002:68F9, 6778, 68B8 or 9901
 * by a PCI scan (configuration mechanism #1, CF8h restored after each
 * read), loads EGMM.VXD, and asks it for register offsets through the 128 KiB register
 * BAR, each read twice. Writes C:\V9XDIAG\V9XEGMM.INI:
 *
 *   [Report]  build, the device found, its BARs (both halves of the 64-bit
 *             ones), the VxD's status;
 *   [Mmio]    every offset read, as R<offset>=first[,second if it moved],
 *             with Name.<offset> from Linux radeon's headers;
 *   [Decode]  memory size and width, the memory controller's view of VRAM
 *             and system memory, the GART, the CP and DMA engines' state,
 *             and each of the four display controllers' scanout.
 *
 * What the plan needs from it: whether the DMA engine is usable as the BIOS
 * left it, where VRAM sits in the GPU's address space, and whether the VBE
 * scanout address is that base plus the LFB offset. Nothing on the device
 * is written, except with /smu on Trinity: then the SMU's sclk DPM table is
 * read through the SMC index pair, whose index register EGMM.VXD sets and
 * puts back ([Smc] and [Smu] sections; v9x_request_build_smu); and with
 * /sclk:XX on Trinity, which sets the engine clock's divider ID as the
 * VBIOS's SetEngineClock does ([Sclk]; 46h is 200 MHz, 32h 304 MHz).
 *
 * /audio reads the display side of HDMI/DP audio instead of the engines
 * and scanout: the audio DTOs, the azalia pin, and each DIG encoder's
 * mode and HDMI/AFMT/DP packet state ([Audio], [Dig0]-[Dig5]); still
 * read-only (docs\plans\display-audio-hdmi-dp.md Phase 0).
 *
 * /fit reads what decides how a mode fills the monitor instead: each display
 * controller's surface, scaler, border and timing registers, raw, under
 * [Mmio]; still read-only (docs\plans\ati-image-size.md step 1).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_EGMM_PATH        V9X_DIAG_PATH("V9XEGMM.INI")
#define V9X_EGMM_VXD         "\\\\.\\EGMM.VXD"
#define V9X_EGMM_MAGIC       0x4d4d4745ul
#define V9X_EGMM_CAPTURE     1u
#define V9X_EGMM_OFFSET_MAX  256u
#define V9X_EGMM_HEADER      16u
#define V9X_EGMM_MMIO_BYTES  0x00020000ul
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_CEDAR     0x68f9ul
#define V9X_DEVICE_CAICOS    0x6778ul
#define V9X_DEVICE_JUNIPER   0x68b8ul
#define V9X_DEVICE_TRINITY   0x9901ul
#define V9X_DEVICE_TURKS     0x675dul

#define V9X_ST_ATI             0x00000001ul
#define V9X_ST_BASE_INVALID    0x00000002ul
#define V9X_ST_MMIO_MAPPED     0x00000004ul
#define V9X_ST_IDENTITY_MATCH  0x00000008ul
#define V9X_ST_OFFSETS_REFUSED 0x00000010ul
#define V9X_ST_SNAPSHOT_TAKEN  0x00000020ul
#define V9X_ST_BAR_64          0x00000040ul
#define V9X_ST_NOT_ACCEPTED    0x00000080ul
#define V9X_ST_ADDRESS_INVALID 0x00000100ul
#define V9X_ST_BAR_ABOVE_4G    0x00000200ul

/* Register offsets the decode reads back: evergreend.h, evergreen_reg.h
 * and r600d.h in build\external\evergreen\linux-radeon\. */
#define V9X_EG_SRBM_SOFT_RESET     0x0e60ul
#define V9X_EG_VM_L2_CNTL          0x1400ul
#define V9X_EG_VM_CONTEXT0_CNTL    0x1410ul
#define V9X_EG_MC_SHARED_CHMAP     0x2004ul
#define V9X_EG_MC_VM_FB_LOCATION   0x2024ul
#define V9X_EG_MC_ARB_RAMCFG       0x2760ul
#define V9X_EG_CONFIG_MEMSIZE      0x5428ul
#define V9X_EG_GRBM_STATUS         0x8010ul
#define V9X_EG_CP_ME_CNTL          0x86d8ul
#define V9X_EG_DMA_RB_CNTL         0xd000ul
#define V9X_EG_DMA_STATUS_REG      0xd034ul
#define V9X_EG_GRPH_ENABLE         0x6800ul
#define V9X_EG_GRPH_CONTROL        0x6804ul
#define V9X_EG_GRPH_PRIMARY        0x6810ul
#define V9X_EG_GRPH_PITCH          0x6818ul
#define V9X_EG_GRPH_PRIMARY_HIGH   0x681cul
#define V9X_EG_GRPH_UPDATE         0x6844ul
#define V9X_EG_VIEWPORT_SIZE       0x6d74ul
#define V9X_EG_CRTC_CONTROL        0x6e70ul
#define V9X_EG_CRTC_STATUS         0x6e8cul
/* nid.h (Linux ni.c's header, fetched 2026-10-31) and evergreend.h. */
#define V9X_EG_MC_SEQ_SUP_CNTL     0x28c8ul
#define V9X_EG_MC_SEQ_MISC0        0x2a00ul
#define V9X_EG_CC_GC_SHADER_PIPE   0x8950ul
#define V9X_EG_CC_RB_BACKEND       0x98f4ul
#define V9X_EG_RLC_CNTL            0x3f00ul
#define V9X_CM_DMA1_RB_CNTL        0xd800ul
#define V9X_CM_DMA1_STATUS_REG     0xd834ul

/* Field layouts, same sources. SRBM_SOFT_RESET bit 20 SOFT_RESET_DMA.
 * VM_L2_CNTL and VM_CONTEXT0_CNTL bit 0 enable. MC_SHARED_CHMAP 13:12 the
 * channel count (1, 2, 4, 8). MC_ARB_RAMCFG bit 8 64-bit channels, bit 11
 * the 16-bit override. MC_VM_FB_LOCATION 15:0 start and 31:16 end, both
 * in 16 MiB units of the 40-bit GPU address. GRBM_STATUS bit 31
 * GUI_ACTIVE. CP_ME_CNTL bit 28 ME halted, bit 26 PFP halted. DMA_RB_CNTL
 * bit 0 enable, 5:1 log2 of the ring dwords. DMA_STATUS_REG bit 0 idle.
 * GRPH_CONTROL 1:0 depth (8, 16, 32, 64 bpp), 10:8 format. GRPH_UPDATE
 * bit 2 surface update pending. CRTC_CONTROL bit 0 master enable.
 * CRTC_STATUS bit 0 in vertical blank. */
#define V9X_EG_SOFT_RESET_DMA      0x00100000ul
#define V9X_EG_ENABLE_BIT          0x00000001ul
#define V9X_EG_NOOFCHAN_SHIFT      12u
#define V9X_EG_NOOFCHAN_MASK       0x3ul
#define V9X_EG_CHANSIZE_64         0x00000100ul
#define V9X_EG_CHANSIZE_OVERRIDE   0x00000800ul
#define V9X_EG_FB_FIELD_MASK       0xfffful
#define V9X_EG_FB_UNIT_SHIFT       24u
#define V9X_EG_GUI_ACTIVE          0x80000000ul
#define V9X_EG_CP_ME_HALT          0x10000000ul
#define V9X_EG_CP_PFP_HALT         0x04000000ul
#define V9X_EG_DMA_RB_SIZE_SHIFT   1u
#define V9X_EG_DMA_RB_SIZE_MASK    0x1ful
#define V9X_EG_DMA_IDLE            0x00000001ul
#define V9X_EG_GRPH_DEPTH_MASK     0x3ul
#define V9X_EG_GRPH_FORMAT_SHIFT   8u
#define V9X_EG_GRPH_FORMAT_MASK    0x7ul
#define V9X_EG_UPDATE_PENDING      0x00000004ul
#define V9X_EG_IN_VBLANK           0x00000001ul
#define V9X_EG_VIEWPORT_MASK       0x3ffful

/* ni_mc_load_microcode loads the MC sequencer's microcode on BTC (Caicos)
 * only when MC_SEQ_MISC0 31:28 reads 5 (GDDR5) and MC_SEQ_SUP_CNTL bit 0
 * (RUN) is clear, so the two say whether Caicos would need CAICOS_mc.bin.
 * CC_RB_BACKEND_DISABLE 23:16 is the backend-disable mask Linux reads
 * directly on BTC (evergreen_gpu_init; Cedar to Hemlock read the RCU fuses
 * through an index register instead, which this probe does not write), and
 * CC_GC_SHADER_PIPE_CONFIG 31:16 the SIMD-disable mask. */
#define V9X_EG_SEQ_RUN             0x00000001ul
#define V9X_EG_MEM_TYPE_SHIFT      28u
#define V9X_EG_MEM_TYPE_GDDR5      5ul
#define V9X_EG_RB_DISABLE_SHIFT    16u
#define V9X_EG_RB_DISABLE_MASK     0xfful
#define V9X_EG_SIMD_DISABLE_SHIFT  16u
#define V9X_EG_SIMD_DISABLE_MASK   0xfffful

/* Cedar's four display controllers (radeon_asic.c: num_crtc = 4), at
 * these offsets from the first (evergreen_reg.h). */
#define V9X_EG_CRTC_COUNT 4u
static const DWORD v9x_crtc_offsets[V9X_EG_CRTC_COUNT] = {
    0x00000ul, 0x00c00ul, 0x09800ul, 0x0a400ul
};

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_egmm_register {
    DWORD offset;
    const char *name;
};

/* Engine, memory controller and bus state. The VGA block names other than
 * the memory base are Linux avivod.h's, which was not among the sources
 * collected; they are labels, not claims. */
static const struct v9x_egmm_register v9x_global[] = {
    { 0x0300ul, "VGA_RENDER_CONTROL" },
    { 0x0310ul, "VGA_MEMORY_BASE_ADDRESS" },
    { 0x0324ul, "VGA_MEMORY_BASE_ADDRESS_HIGH" },
    { 0x0328ul, "VGA_HDP_CONTROL" },
    { 0x0330ul, "D1VGA_CONTROL" },
    { 0x0338ul, "D2VGA_CONTROL" },
    { 0x0e50ul, "SRBM_STATUS" },
    { 0x0e60ul, "SRBM_SOFT_RESET" },
    { 0x0ec4ul, "SRBM_STATUS2" },
    { 0x1400ul, "VM_L2_CNTL" },
    { 0x1410ul, "VM_CONTEXT0_CNTL" },
    { 0x2004ul, "MC_SHARED_CHMAP" },
    { 0x2024ul, "MC_VM_FB_LOCATION" },
    { 0x2028ul, "MC_VM_AGP_TOP" },
    { 0x202cul, "MC_VM_AGP_BOT" },
    { 0x2030ul, "MC_VM_AGP_BASE" },
    { 0x2034ul, "MC_VM_SYSTEM_APERTURE_LOW_ADDR" },
    { 0x2038ul, "MC_VM_SYSTEM_APERTURE_HIGH_ADDR" },
    { 0x203cul, "MC_VM_SYSTEM_APERTURE_DEFAULT_ADDR" },
    { 0x2760ul, "MC_ARB_RAMCFG" },
    { 0x2c04ul, "HDP_NONSURFACE_BASE" },
    { 0x2c08ul, "HDP_NONSURFACE_INFO" },
    { 0x2c0cul, "HDP_NONSURFACE_SIZE" },
    { 0x2f48ul, "HDP_ADDR_CONFIG" },
    { 0x3f00ul, "RLC_CNTL" },
    { 0x3f88ul, "CC_SYS_RB_BACKEND_DISABLE" },
    { 0x3fc4ul, "RLC_GFX_INDEX" },
    { 0x5420ul, "BUS_CNTL" },
    { 0x5424ul, "CONFIG_CNTL" },
    { 0x5428ul, "CONFIG_MEMSIZE" },
    { 0x5490ul, "BIF_FB_EN" },
    { 0x8010ul, "GRBM_STATUS" },
    { 0x8014ul, "GRBM_STATUS_SE0" },
    { 0x8020ul, "GRBM_SOFT_RESET" },
    { 0x802cul, "GRBM_GFX_INDEX" },
    { 0x8680ul, "CP_STAT" },
    { 0x86d8ul, "CP_ME_CNTL" },
    { 0x8950ul, "CC_GC_SHADER_PIPE_CONFIG" },
    { 0x8954ul, "GC_USER_SHADER_PIPE_CONFIG" },
    { 0x98f4ul, "CC_RB_BACKEND_DISABLE" },
    { 0x98f8ul, "GB_ADDR_CONFIG" },
    { 0x9b7cul, "GC_USER_RB_BACKEND_DISABLE" },
    { 0xc100ul, "CP_RB_BASE" },
    { 0xc104ul, "CP_RB_CNTL" },
    { 0xc114ul, "CP_RB_WPTR" },
    { 0xd000ul, "DMA_RB_CNTL" },
    { 0xd004ul, "DMA_RB_BASE" },
    { 0xd008ul, "DMA_RB_RPTR" },
    { 0xd00cul, "DMA_RB_WPTR" },
    { 0xd01cul, "DMA_RB_RPTR_ADDR_HI" },
    { 0xd020ul, "DMA_RB_RPTR_ADDR_LO" },
    { 0xd024ul, "DMA_IB_CNTL" },
    { 0xd028ul, "DMA_IB_RPTR" },
    { 0xd02cul, "DMA_CNTL" },
    { 0xd034ul, "DMA_STATUS_REG" },
    { 0xd044ul, "DMA_SEM_INCOMPLETE_TIMER_CNTL" },
    { 0xd048ul, "DMA_SEM_WAIT_FAIL_TIMER_CNTL" },
    { 0xd0b8ul, "DMA_TILING_CONFIG" },
    { 0xd0bcul, "DMA_MODE" }
};

/* The memory sequencer a discrete card's own DRAM has. Trinity's memory is
 * the system's, behind the CPU's controller (Linux skips the MC microcode
 * on RADEON_IS_IGP), so these are not read there. */
static const struct v9x_egmm_register v9x_discrete[] = {
    { 0x28c8ul, "MC_SEQ_SUP_CNTL" },
    { 0x29d0ul, "MC_IO_PAD_CNTL_D0" },
    { 0x2a00ul, "MC_SEQ_MISC0" }
};

/* Cayman-generation blocks Trinity adds (Linux ni.c, nid.h, evergreend.h):
 * the CP's second and third rings, the second DMA engine, and the RLC
 * load-balancing registers evergreen_rlc_resume programs on CHIP_ARUBA. */
static const struct v9x_egmm_register v9x_trinity[] = {
    { 0x0600ul, "TN_SCLK_DID (VBIOS SetEngineClock)" },
    { 0x0604ul, "TN_SCLK_READY (VBIOS SetEngineClock)" },
    { 0x0670ul, "GENERAL_PWRMGT" },
    { 0x0684ul, "TARGET_AND_CURRENT_PROFILE_INDEX" },
    { 0x3f10ul, "TN_RLC_SAVE_AND_RESTORE_BASE" },
    { 0x3f14ul, "TN_RLC_LB_CNTR_MAX" },
    { 0x3f18ul, "TN_RLC_LB_CNTR_INIT" },
    { 0x3f20ul, "TN_RLC_CLEAR_STATE_RESTORE_BASE" },
    { 0x3fe4ul, "TN_RLC_LB_INIT_SIMD_MASK" },
    { 0x3fe8ul, "TN_RLC_LB_ALWAYS_ACTIVE_SIMD_MASK" },
    { 0x3fecul, "TN_RLC_LB_PARAMS" },
    { 0x86f8ul, "CP_RB2_RPTR" },
    { 0x86fcul, "CP_RB1_RPTR" },
    { 0x8700ul, "CP_RB0_RPTR" },
    { 0xc180ul, "CP_RB1_BASE" },
    { 0xc184ul, "CP_RB1_CNTL" },
    { 0xc190ul, "CP_RB1_WPTR" },
    { 0xc194ul, "CP_RB2_BASE" },
    { 0xc198ul, "CP_RB2_CNTL" },
    { 0xc1a4ul, "CP_RB2_WPTR" },
    { 0xd800ul, "DMA1_RB_CNTL" },
    { 0xd804ul, "DMA1_RB_BASE" },
    { 0xd808ul, "DMA1_RB_RPTR" },
    { 0xd80cul, "DMA1_RB_WPTR" },
    { 0xd834ul, "DMA1_STATUS_REG" }
};

/* One display controller's block, at the first controller's offsets. */
static const struct v9x_egmm_register v9x_crtc[] = {
    { 0x6800ul, "GRPH_ENABLE" },
    { 0x6804ul, "GRPH_CONTROL" },
    { 0x680cul, "GRPH_SWAP_CONTROL" },
    { 0x6810ul, "GRPH_PRIMARY_SURFACE_ADDRESS" },
    { 0x6814ul, "GRPH_SECONDARY_SURFACE_ADDRESS" },
    { 0x6818ul, "GRPH_PITCH" },
    { 0x681cul, "GRPH_PRIMARY_SURFACE_ADDRESS_HIGH" },
    { 0x6820ul, "GRPH_SECONDARY_SURFACE_ADDRESS_HIGH" },
    { 0x6824ul, "GRPH_SURFACE_OFFSET_X" },
    { 0x6828ul, "GRPH_SURFACE_OFFSET_Y" },
    { 0x682cul, "GRPH_X_START" },
    { 0x6830ul, "GRPH_Y_START" },
    { 0x6834ul, "GRPH_X_END" },
    { 0x6838ul, "GRPH_Y_END" },
    { 0x6844ul, "GRPH_UPDATE" },
    { 0x6848ul, "GRPH_FLIP_CONTROL" },
    { 0x6998ul, "CUR_CONTROL" },
    { 0x699cul, "CUR_SURFACE_ADDRESS" },
    { 0x69a0ul, "CUR_SIZE" },
    { 0x69a4ul, "CUR_SURFACE_ADDRESS_HIGH" },
    { 0x69a8ul, "CUR_POSITION" },
    { 0x69acul, "CUR_HOT_SPOT" },
    { 0x69b0ul, "CUR_COLOR1" },
    { 0x69b4ul, "CUR_COLOR2" },
    { 0x69b8ul, "CUR_UPDATE" },
    { 0x69e0ul, "DC_LUT_RW_MODE" },
    { 0x69e4ul, "DC_LUT_RW_INDEX" },
    { 0x69f4ul, "DC_LUT_VGA_ACCESS_ENABLE" },
    { 0x69f8ul, "DC_LUT_WRITE_EN_MASK" },
    { 0x69fcul, "DC_LUT_AUTOFILL" },
    { 0x6a00ul, "DC_LUT_CONTROL" },
    { 0x6d70ul, "VIEWPORT_START" },
    { 0x6d74ul, "VIEWPORT_SIZE" },
    { 0x6e34ul, "CRTC_V_BLANK_START_END" },
    { 0x6e70ul, "CRTC_CONTROL" },
    { 0x6e74ul, "CRTC_BLANK_CONTROL" },
    { 0x6e8cul, "CRTC_STATUS" },
    { 0x6e90ul, "CRTC_STATUS_POSITION" },
    { 0x6ea0ul, "CRTC_STATUS_HV_COUNT" },
    { 0x6ed4ul, "CRTC_UPDATE_LOCK" },
    { 0x6ef4ul, "MASTER_UPDATE_LOCK" },
    { 0x6ef8ul, "MASTER_UPDATE_MODE" }
};

#define V9X_GLOBAL_COUNT (sizeof(v9x_global) / sizeof(v9x_global[0]))
#define V9X_DISCRETE_COUNT (sizeof(v9x_discrete) / sizeof(v9x_discrete[0]))
#define V9X_TRINITY_COUNT (sizeof(v9x_trinity) / sizeof(v9x_trinity[0]))
#define V9X_CRTC_REG_COUNT (sizeof(v9x_crtc) / sizeof(v9x_crtc[0]))

/* Every offset fits one request: the VxD takes 256. Trinity's list is the
 * longer of the two chip-specific ones. */
typedef char v9x_egmm_list_fits[
    V9X_GLOBAL_COUNT + V9X_TRINITY_COUNT +
    V9X_CRTC_REG_COUNT * V9X_EG_CRTC_COUNT <=
    V9X_EGMM_OFFSET_MAX ? 1 : -1];
typedef char v9x_egmm_trinity_longer[
    V9X_TRINITY_COUNT >= V9X_DISCRETE_COUNT ? 1 : -1];

static const char * const v9x_grph_depths[4] = { "8", "16", "32", "64" };

struct v9x_egmm_request {
    DWORD config;
    DWORD count;
    DWORD offsets[V9X_EGMM_OFFSET_MAX];
};

struct v9x_egmm_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar2;
    DWORD accepted;
    DWORD memsize;
    DWORD cf8;
    DWORD refused_offset;
    DWORD config;
    DWORD bar2_high;
    DWORD reserved[6];
    DWORD offsets[V9X_EGMM_OFFSET_MAX];
    DWORD first[V9X_EGMM_OFFSET_MAX];
    DWORD second[V9X_EGMM_OFFSET_MAX];
};

/* The header must be the VxD's EG_HEADER_DWORDS long. */
typedef char v9x_egmm_header_matches[
    offsetof(struct v9x_egmm_result, offsets) ==
    sizeof(DWORD) * V9X_EGMM_HEADER ? 1 : -1];

static struct v9x_egmm_request v9x_request;
static struct v9x_egmm_result v9x_result;
static DWORD v9x_values[V9X_EGMM_MMIO_BYTES / 4u];

/*
 * /smu, Trinity only: the SMU's sclk DPM block through the SMC index pair
 * (EGMM.VXD's one write: TN_SMC_IND_INDEX_0 set and put back). Linux
 * trinityd.h: eight states SMU_SCLK_DPM_STATE_n_CNTL_0 at 1F000h + 20h n
 * (bits 7:0 STATE_VALID, 15:8 CLK_DIVIDER, 23:16 VID, 31:24 LVRT), their
 * CNTL_1, CNTL_3, AT and PG_CNTL at +4, +0Ch, +10h, +14h; SMU_SCLK_DPM_CNTL
 * 1F100h (bits 7:0 SCLK_DPM_EN). GENERAL_PWRMGT (670h) bit 0
 * GLOBAL_PWRMGT_EN and TARGET_AND_CURRENT_PROFILE_INDEX (684h) bits 7:4
 * CURRENT_STATE are plain MMIO. The divider converts to a clock as
 * trinity_convert_did_to_freq does, from the dentist VCO the VBIOS's
 * IntegratedSystemInfo v1.7 gives: 3800 MHz on M-D7TFW4
 * (docs\decisions\2026-11-19-trinity-engine-clock-200mhz.md).
 */
#define V9X_EGMM_SMC_FLAG        0x80000000ul
#define V9X_TN_SMU_STATE0        0x1f000ul
#define V9X_TN_SMU_STATE_STRIDE  0x20ul
#define V9X_TN_SMU_STATES        8ul
#define V9X_TN_SMU_DPM_CNTL      0x1f100ul
#define V9X_TN_SMU_LIMIT         0x1f120ul
#define V9X_TN_GENERAL_PWRMGT    0x0670ul
#define V9X_TN_PROFILE_INDEX     0x0684ul
#define V9X_TN_DENTIST_VCO_10KHZ 380000ul
#define V9X_TN_GNB_TEMP          0x1f390ul
#define V9X_TN_SCLK_DID_REG      0x0600ul
#define V9X_TN_SCLK_READY_REG    0x0604ul
#define V9X_EGMM_SCLK            2u
#define V9X_ST_SCLK_REFUSED      0x00000800ul
#define V9X_ST_SCLK_WRITTEN      0x00001000ul
#define V9X_ST_SCLK_READY_AFTER  0x00002000ul
static DWORD v9x_smc[(V9X_TN_SMU_LIMIT - V9X_TN_SMU_STATE0) / 4u];
static DWORD v9x_gnb_temp;

/* Nonzero when the command line holds name (si_mmio_probe_win32.c's). */
static int v9x_switch(const char *name)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(name);

    for (; line != 0 && *line != '\0'; ++line) {
        int index = 0;

        while (index < length && line[index] == name[index]) {
            ++index;
        }
        if (index == length) {
            return 1;
        }
    }
    return 0;
}

/* /sclk:XX, two hex digits: the divider ID to ask for, or 0 if absent or
 * malformed. The VxD takes only 46h (200 MHz) and 32h (304 MHz). */
static DWORD v9x_sclk_switch(void)
{
    const char *line = GetCommandLineA();
    DWORD value = 0ul;
    int digits;
    char c;

    for (; line != 0 && *line != '\0'; ++line) {
        if (line[0] != '/' || line[1] != 's' || line[2] != 'c' ||
            line[3] != 'l' || line[4] != 'k' || line[5] != ':') {
            continue;
        }
        line += 6;
        for (digits = 0; digits < 2; ++digits) {
            c = line[digits];
            if (c >= '0' && c <= '9') {
                value = value * 16ul + (DWORD)(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                value = value * 16ul + (DWORD)(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                value = value * 16ul + (DWORD)(c - 'A' + 10);
            } else {
                return 0ul;
            }
        }
        return value;
    }
    return 0ul;
}

/* trinity_convert_did_to_freq: the dentist divider for a DID, in hundredths;
 * 0 for a DID outside its table. */
static DWORD v9x_tn_did_divider(DWORD did)
{
    if (did >= 8ul && did <= 0x3ful) {
        return did * 25ul;
    }
    if (did > 0x3ful && did <= 0x5ful) {
        return (did - 64ul) * 50ul + 1600ul;
    }
    if (did > 0x5ful && did <= 0x7eul) {
        return (did - 96ul) * 100ul + 3200ul;
    }
    if (did == 0x7ful) {
        return 128ul * 100ul;
    }
    return 0ul;
}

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

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    WritePrivateProfileStringA(section, key, text, V9X_EGMM_PATH);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    WritePrivateProfileStringA(section, key, text, V9X_EGMM_PATH);
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_EGMM_PATH);
}

static void v9x_yes_no(const char *section, const char *key, int value)
{
    v9x_text(section, key, value ? "yes" : "no");
}

/* Offsets reach 112FCh, so five hex digits. */
static void v9x_offset_key(char *key, const char *prefix, DWORD offset)
{
    lstrcpyA(key, prefix);
    v9x_hex(key + lstrlenA(prefix), offset, 5);
}

/* Appends one offset and its name to the request; the name is written
 * with a display controller's prefix where it has one. */
static void v9x_request_add(DWORD offset, const char *prefix,
                            const char *name)
{
    char key[24];
    char label[64];

    v9x_request.offsets[v9x_request.count++] = offset;
    v9x_offset_key(key, "Name.", offset);
    lstrcpyA(label, prefix);
    lstrcatA(label, name);
    v9x_text("Mmio", key, label);
}

/* The SMU block's registers /smu reads: each state's five, then the four
 * after the table (trinityd.h). */
static const DWORD v9x_tn_state_regs[5] = {
    0x00ul, 0x04ul, 0x0cul, 0x10ul, 0x14ul
};
static const struct v9x_egmm_register v9x_tn_smu_tail[] = {
    { 0x1f100ul, "SMU_SCLK_DPM_CNTL" },
    { 0x1f108ul, "SMU_SCLK_DPM_TT_CNTL" },
    { 0x1f10cul, "SMU_SCLK_DPM_TTT" },
    { 0x1f118ul, "SMU_S_PG_CNTL" }
};
#define V9X_TN_SMU_TAIL_COUNT \
    (sizeof(v9x_tn_smu_tail) / sizeof(v9x_tn_smu_tail[0]))
typedef char v9x_egmm_smu_fits[
    V9X_GLOBAL_COUNT + V9X_TRINITY_COUNT +
    V9X_TN_SMU_STATES * 5u + V9X_TN_SMU_TAIL_COUNT + 1u <=
    V9X_EGMM_OFFSET_MAX ? 1 : -1];

/* An SMC address into the request, flagged for the VxD. */
static void v9x_request_smc(DWORD address, const char *name)
{
    char key[24];

    v9x_request.offsets[v9x_request.count++] = address | V9X_EGMM_SMC_FLAG;
    v9x_offset_key(key, "Name.S", address);
    v9x_text("Smc", key, name);
}

static void v9x_request_build_smu(void)
{
    static const char * const names[5] = {
        "CNTL_0", "CNTL_1", "CNTL_3", "AT", "PG_CNTL"
    };
    char name[48];
    DWORD state;
    DWORD reg;

    for (state = 0ul; state < V9X_TN_SMU_STATES; ++state) {
        for (reg = 0ul; reg < 5ul; ++reg) {
            /* "SMU_SCLK_DPM_STATE_" is 19 characters; the state's digit
             * replaces the placeholder after it. */
            lstrcpyA(name, "SMU_SCLK_DPM_STATE_n_");
            name[19] = (char)('0' + (int)state);
            lstrcatA(name, names[reg]);
            v9x_request_smc(V9X_TN_SMU_STATE0 +
                            state * V9X_TN_SMU_STATE_STRIDE +
                            v9x_tn_state_regs[reg], name);
        }
    }
    for (reg = 0ul; reg < V9X_TN_SMU_TAIL_COUNT; ++reg) {
        v9x_request_smc(v9x_tn_smu_tail[reg].offset, v9x_tn_smu_tail[reg].name);
    }
    /* A control: the GNB temperature is never 0 on a running APU, so a
     * table of zeros beside it is the SMU's, not a pair that decodes
     * nothing (M-D7TFW4's first /smu run read 44 zeros). */
    v9x_request_smc(V9X_TN_GNB_TEMP, "TN_CURRENT_GNB_TEMP");
}

/* crtcs zero leaves the display controllers out (/smu's run, which needs
 * the room: the offsets fit 256 one way or the other). */
static void v9x_request_build(int trinity, int crtcs)
{
    static const char * const prefixes[V9X_EG_CRTC_COUNT] = {
        "D1.", "D2.", "D3.", "D4."
    };
    DWORD index;
    DWORD crtc;

    v9x_request.count = 0ul;
    for (index = 0ul; index < V9X_GLOBAL_COUNT; ++index) {
        v9x_request_add(v9x_global[index].offset, "", v9x_global[index].name);
    }
    if (trinity) {
        for (index = 0ul; index < V9X_TRINITY_COUNT; ++index) {
            v9x_request_add(v9x_trinity[index].offset, "",
                            v9x_trinity[index].name);
        }
    } else {
        for (index = 0ul; index < V9X_DISCRETE_COUNT; ++index) {
            v9x_request_add(v9x_discrete[index].offset, "",
                            v9x_discrete[index].name);
        }
    }
    if (!crtcs) {
        return;
    }
    for (crtc = 0ul; crtc < V9X_EG_CRTC_COUNT; ++crtc) {
        for (index = 0ul; index < V9X_CRTC_REG_COUNT; ++index) {
            v9x_request_add(v9x_crtc[index].offset + v9x_crtc_offsets[crtc],
                            prefixes[crtc], v9x_crtc[index].name);
        }
    }
}

/* /fit: each controller's surface registers a mode sets, its scaler block and
 * its timing block, as the VxD's windows have them. 52 to a controller. */
static void v9x_request_build_fit(void)
{
    static const DWORD ranges[][2] = {
        { 0x6800ul, 0x6804ul }, { 0x6810ul, 0x6814ul },
        { 0x6818ul, 0x681cul }, { 0x6834ul, 0x683cul },
        { 0x6d00ul, 0x6d90ul }, { 0x6e00ul, 0x6e24ul },
        { 0x6e34ul, 0x6e38ul }, { 0x6e70ul, 0x6e74ul }
    };
    DWORD crtc;
    DWORD range;
    DWORD offset;

    v9x_request.count = 0ul;
    for (crtc = 0ul; crtc < V9X_EG_CRTC_COUNT; ++crtc) {
        for (range = 0ul; range < sizeof(ranges) / sizeof(ranges[0]);
             ++range) {
            for (offset = ranges[range][0]; offset < ranges[range][1];
                 offset += 4ul) {
                v9x_request_add(offset + v9x_crtc_offsets[crtc], "", "FIT");
            }
        }
    }
}

/* One DIOC capture of v9x_request. Returns nonzero on a snapshot. */
static int v9x_capture(void)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    device = CreateFileA(V9X_EGMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        return 0;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_EGMM_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_EGMM_MAGIC) {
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
    DWORD offset;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        offset = v9x_result.offsets[index];
        if ((offset & V9X_EGMM_SMC_FLAG) != 0ul) {
            offset &= ~V9X_EGMM_SMC_FLAG;
            v9x_offset_key(key, "S", offset);
            v9x_hex(text, v9x_result.first[index], 8);
            if (v9x_result.second[index] != v9x_result.first[index]) {
                text[8] = ',';
                v9x_hex(text + 9, v9x_result.second[index], 8);
            }
            v9x_text("Smc", key, text);
            if (offset == V9X_TN_GNB_TEMP) {
                v9x_gnb_temp = v9x_result.first[index];
            } else {
                v9x_smc[(offset - V9X_TN_SMU_STATE0) >> 2] =
                    v9x_result.first[index];
            }
            continue;
        }
        v9x_offset_key(key, "R", offset);
        v9x_hex(text, v9x_result.first[index], 8);
        if (v9x_result.second[index] != v9x_result.first[index]) {
            text[8] = ',';
            v9x_hex(text + 9, v9x_result.second[index], 8);
        }
        v9x_text("Mmio", key, text);
        v9x_values[offset >> 2] = v9x_result.first[index];
    }
}

static DWORD v9x_value(DWORD offset)
{
    return v9x_values[offset >> 2];
}

/* The first 1002:68F9, 6778, 68B8 or 9901 on buses 0-15, function 0; 0 if
 * none. A PCIe card sits behind a root port, so the bus is rarely 0
 * (M-BXMFA8's Enum key reads 000800); the A10's own graphics, 1002:9901, is
 * at 00:01.0. On a machine with both, the APU's is found first. */
static DWORD v9x_find_device(void)
{
    DWORD bus;
    DWORD slot;
    DWORD config;
    DWORD id;
    DWORD device;

    for (bus = 0ul; bus < V9X_PCI_BUSES; ++bus) {
        for (slot = 0ul; slot < V9X_PCI_DEVICES; ++slot) {
            config = V9X_PCI_ENABLE | (bus << 16) | (slot << 11);
            id = v9x_config_read(config, 0ul);
            if ((id & 0xfffful) != V9X_VENDOR_ATI) {
                continue;
            }
            device = id >> 16;
            if (device == V9X_DEVICE_CEDAR || device == V9X_DEVICE_CAICOS ||
                device == V9X_DEVICE_JUNIPER || device == V9X_DEVICE_TRINITY ||
                device == V9X_DEVICE_TURKS) {
                return config;
            }
        }
    }
    return 0ul;
}

/* The memory controller, the GART and the engines. FB_LOCATION's fields
 * are 16 MiB units of a 40-bit address, so the low 32 bits of the start
 * are the field's low byte shifted up and bits 39:32 are its high byte. */
static void v9x_decode_global(int trinity)
{
    DWORD value;
    DWORD channels;
    DWORD width;

    v9x_number("Decode", "MemoryMiB", v9x_value(V9X_EG_CONFIG_MEMSIZE));

    channels = 1ul << ((v9x_value(V9X_EG_MC_SHARED_CHMAP) >>
                        V9X_EG_NOOFCHAN_SHIFT) & V9X_EG_NOOFCHAN_MASK);
    value = v9x_value(V9X_EG_MC_ARB_RAMCFG);
    if ((value & V9X_EG_CHANSIZE_OVERRIDE) != 0ul) {
        width = 16ul;
    } else if ((value & V9X_EG_CHANSIZE_64) != 0ul) {
        width = 64ul;
    } else {
        width = 32ul;
    }
    v9x_number("Decode", "MemoryChannels", channels);
    v9x_number("Decode", "MemoryWidthBits", channels * width);

    value = v9x_value(V9X_EG_MC_VM_FB_LOCATION);
    v9x_key("Decode", "FbStartHigh",
            (value & V9X_EG_FB_FIELD_MASK) >> 8);
    v9x_key("Decode", "FbStartLow",
            (value & 0xfful) << V9X_EG_FB_UNIT_SHIFT);
    v9x_key("Decode", "FbEndHigh",
            ((value >> 16) & V9X_EG_FB_FIELD_MASK) >> 8);
    v9x_key("Decode", "FbEndLow",
            (((value >> 16) & 0xfful) << V9X_EG_FB_UNIT_SHIFT) | 0x00fffffful);

    v9x_yes_no("Decode", "GartL2Enabled",
               (v9x_value(V9X_EG_VM_L2_CNTL) & V9X_EG_ENABLE_BIT) != 0ul);
    v9x_yes_no("Decode", "GartContext0Enabled",
               (v9x_value(V9X_EG_VM_CONTEXT0_CNTL) & V9X_EG_ENABLE_BIT) != 0ul);
    v9x_yes_no("Decode", "GuiActive",
               (v9x_value(V9X_EG_GRBM_STATUS) & V9X_EG_GUI_ACTIVE) != 0ul);

    value = v9x_value(V9X_EG_CP_ME_CNTL);
    v9x_yes_no("Decode", "CpMeHalted", (value & V9X_EG_CP_ME_HALT) != 0ul);
    v9x_yes_no("Decode", "CpPfpHalted", (value & V9X_EG_CP_PFP_HALT) != 0ul);

    v9x_yes_no("Decode", "DmaHeldInReset",
               (v9x_value(V9X_EG_SRBM_SOFT_RESET) &
                V9X_EG_SOFT_RESET_DMA) != 0ul);
    value = v9x_value(V9X_EG_DMA_RB_CNTL);
    v9x_yes_no("Decode", "DmaRingEnabled",
               (value & V9X_EG_ENABLE_BIT) != 0ul);
    v9x_number("Decode", "DmaRingLog2Dwords",
               (value >> V9X_EG_DMA_RB_SIZE_SHIFT) & V9X_EG_DMA_RB_SIZE_MASK);
    v9x_yes_no("Decode", "DmaIdle",
               (v9x_value(V9X_EG_DMA_STATUS_REG) & V9X_EG_DMA_IDLE) != 0ul);

    /* RLC_CNTL bit 0 RLC_ENABLE; DMA1 has DMA0's field layout. */
    if (trinity) {
        v9x_yes_no("Decode", "RlcEnabled",
                   (v9x_value(V9X_EG_RLC_CNTL) & V9X_EG_ENABLE_BIT) != 0ul);
        value = v9x_value(V9X_CM_DMA1_RB_CNTL);
        v9x_yes_no("Decode", "Dma1RingEnabled",
                   (value & V9X_EG_ENABLE_BIT) != 0ul);
        v9x_number("Decode", "Dma1RingLog2Dwords",
                   (value >> V9X_EG_DMA_RB_SIZE_SHIFT) &
                   V9X_EG_DMA_RB_SIZE_MASK);
        v9x_yes_no("Decode", "Dma1Idle",
                   (v9x_value(V9X_CM_DMA1_STATUS_REG) &
                    V9X_EG_DMA_IDLE) != 0ul);
    } else {
        v9x_yes_no("Decode", "McSeqRunning",
                   (v9x_value(V9X_EG_MC_SEQ_SUP_CNTL) &
                    V9X_EG_SEQ_RUN) != 0ul);
        v9x_yes_no("Decode", "MemoryGddr5",
                   (v9x_value(V9X_EG_MC_SEQ_MISC0) >>
                    V9X_EG_MEM_TYPE_SHIFT) == V9X_EG_MEM_TYPE_GDDR5);
    }
    v9x_key("Decode", "RbDisableMask",
            (v9x_value(V9X_EG_CC_RB_BACKEND) >> V9X_EG_RB_DISABLE_SHIFT) &
            V9X_EG_RB_DISABLE_MASK);
    v9x_key("Decode", "SimdDisableMask",
            (v9x_value(V9X_EG_CC_GC_SHADER_PIPE) >> V9X_EG_SIMD_DISABLE_SHIFT) &
            V9X_EG_SIMD_DISABLE_MASK);
}

/* /sclk's request (EGMM.VXD DIOC 2): no offsets, the ID in the first
 * offset's place. Published under [Sclk] before the read that follows. */
static void v9x_set_sclk(DWORD config, DWORD did)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    v9x_text("Report", "Access", "mmio, sclk-divider-write");
    v9x_request.config = config;
    v9x_request.count = 0ul;
    v9x_request.offsets[0] = did;
    device = CreateFileA(V9X_EGMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Sclk", "Result", "VXD-LOAD-FAILED");
        return;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_EGMM_SCLK, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_EGMM_MAGIC) {
        v9x_text("Sclk", "Result", "DIOC-FAILED");
        return;
    }
    v9x_key("Sclk", "Status", v9x_result.status);
    v9x_key("Sclk", "DidAsked", v9x_result.reserved[0]);
    v9x_key("Sclk", "DidRegBefore", v9x_result.reserved[1]);
    v9x_key("Sclk", "DidRegAfter", v9x_result.reserved[2]);
    v9x_key("Sclk", "ReadyRegBefore", v9x_result.reserved[3]);
    v9x_number("Sclk", "PollsBefore", v9x_result.reserved[4]);
    v9x_number("Sclk", "PollsAfter", v9x_result.reserved[5]);
    if ((v9x_result.status & V9X_ST_SCLK_REFUSED) != 0ul) {
        v9x_text("Sclk", "Result", "REFUSED");
    } else if ((v9x_result.status & V9X_ST_SCLK_READY_AFTER) != 0ul) {
        v9x_text("Sclk", "Result", "WRITTEN-READY");
    } else if ((v9x_result.status & V9X_ST_SCLK_WRITTEN) != 0ul) {
        v9x_text("Sclk", "Result", "WRITTEN-NOT-READY");
    } else {
        v9x_text("Sclk", "Result", "NOT-WRITTEN");
    }
}

/* /smu's decode: whether power management and SMU sclk DPM run, the
 * current and target state, and each valid state's divider, VID and
 * clock. */
static void v9x_decode_smu(void)
{
    char section[8];
    DWORD state;
    DWORD value;
    DWORD did;
    DWORD divider;

    /* 600h's low byte is the dentist divider ID the VBIOS's SetEngineClock
     * writes and GetEngineClock reads back. */
    value = v9x_value(V9X_TN_SCLK_DID_REG);
    v9x_key("Smu", "SclkDidReg", value);
    v9x_key("Smu", "SclkReadyReg", v9x_value(V9X_TN_SCLK_READY_REG));
    divider = v9x_tn_did_divider(value & 0xfful);
    if (divider != 0ul) {
        v9x_number("Smu", "Sclk10kHzFromDid",
                   (V9X_TN_DENTIST_VCO_10KHZ * 100ul + divider - 1ul) /
                   divider);
    }
    value = v9x_value(V9X_TN_GENERAL_PWRMGT);
    v9x_yes_no("Smu", "GlobalPwrmgtEnabled", (value & 1ul) != 0ul);
    value = v9x_value(V9X_TN_PROFILE_INDEX);
    v9x_number("Smu", "CurrentState", (value >> 4) & 0xful);
    v9x_number("Smu", "TargetState", value & 0xful);
    value = v9x_smc[(V9X_TN_SMU_DPM_CNTL - V9X_TN_SMU_STATE0) >> 2];
    v9x_key("Smu", "SclkDpmEnMask", value & 0xfful);
    v9x_number("Smu", "DentistVco10kHz", V9X_TN_DENTIST_VCO_10KHZ);
    v9x_key("Smu", "GnbTempRaw", v9x_gnb_temp);

    lstrcpyA(section, "State0");
    for (state = 0ul; state < V9X_TN_SMU_STATES; ++state) {
        section[5] = (char)('0' + (int)state);
        value = v9x_smc[(state * V9X_TN_SMU_STATE_STRIDE) >> 2];
        v9x_key(section, "Valid", value & 0xfful);
        did = (value >> 8) & 0xfful;
        v9x_key(section, "Did", did);
        v9x_key(section, "Vid", (value >> 16) & 0xfful);
        divider = v9x_tn_did_divider(did);
        if (divider != 0ul) {
            /* trinity_convert_did_to_freq: (vco x 100 + divider - 1) /
             * divider, in 10 kHz. */
            v9x_number(section, "Sclk10kHz",
                       (V9X_TN_DENTIST_VCO_10KHZ * 100ul + divider - 1ul) /
                       divider);
        }
    }
}

/* Each display controller's scanout. LfbOffset is the primary surface
 * address less the FB start, which the plan expects to equal the VBE
 * framebuffer's offset into BAR0 for the controller VBE drives. */
static void v9x_decode_crtc(DWORD crtc)
{
    static const char * const sections[V9X_EG_CRTC_COUNT] = {
        "D1", "D2", "D3", "D4"
    };
    const char *section;
    DWORD base;
    DWORD value;
    DWORD fb_low;

    section = sections[crtc];
    base = v9x_crtc_offsets[crtc];

    v9x_yes_no(section, "CrtcEnabled",
               (v9x_value(V9X_EG_CRTC_CONTROL + base) &
                V9X_EG_ENABLE_BIT) != 0ul);
    v9x_yes_no(section, "GrphEnabled",
               (v9x_value(V9X_EG_GRPH_ENABLE + base) &
                V9X_EG_ENABLE_BIT) != 0ul);

    value = v9x_value(V9X_EG_GRPH_CONTROL + base);
    v9x_text(section, "BitsPerPixel",
             v9x_grph_depths[value & V9X_EG_GRPH_DEPTH_MASK]);
    v9x_number(section, "Format",
               (value >> V9X_EG_GRPH_FORMAT_SHIFT) & V9X_EG_GRPH_FORMAT_MASK);
    v9x_number(section, "PitchPixels", v9x_value(V9X_EG_GRPH_PITCH + base));

    value = v9x_value(V9X_EG_VIEWPORT_SIZE + base);
    v9x_number(section, "ViewportWidth",
               (value >> 16) & V9X_EG_VIEWPORT_MASK);
    v9x_number(section, "ViewportHeight", value & V9X_EG_VIEWPORT_MASK);

    v9x_key(section, "SurfaceHigh",
            v9x_value(V9X_EG_GRPH_PRIMARY_HIGH + base));
    v9x_key(section, "SurfaceLow", v9x_value(V9X_EG_GRPH_PRIMARY + base));
    fb_low = (v9x_value(V9X_EG_MC_VM_FB_LOCATION) & 0xfful) <<
             V9X_EG_FB_UNIT_SHIFT;
    v9x_key(section, "LfbOffset",
            v9x_value(V9X_EG_GRPH_PRIMARY + base) - fb_low);

    v9x_yes_no(section, "UpdatePending",
               (v9x_value(V9X_EG_GRPH_UPDATE + base) &
                V9X_EG_UPDATE_PENDING) != 0ul);
    v9x_yes_no(section, "InVblank",
               (v9x_value(V9X_EG_CRTC_STATUS + base) &
                V9X_EG_IN_VBLANK) != 0ul);
}

/*
 * /audio: what the VBIOS mode set left in the display side of HDMI/DP
 * audio (docs\plans\display-audio-hdmi-dp.md Phase 0, GitHub 38). Linux
 * radeon evergreend.h and evergreen_reg.h; the enable sequence that sets
 * these is evergreen_hdmi.c's (dce4_hdmi_audio_set_dto, dce4_set_audio_packet,
 * evergreen_hdmi_enable). The VxD's EGWindows carry the same list.
 */
static const struct v9x_egmm_register v9x_audio_global[] = {
    { 0x05acul, "DCCG_AUDIO_DTO_SOURCE" },
    { 0x05b0ul, "DCCG_AUDIO_DTO0_PHASE" },
    { 0x05b4ul, "DCCG_AUDIO_DTO0_MODULE" },
    { 0x05bcul, "DCCG_AUDIO_DTO0_CNTL" },
    { 0x05c0ul, "DCCG_AUDIO_DTO1_PHASE" },
    { 0x05c4ul, "DCCG_AUDIO_DTO1_MODULE" },
    { 0x05ccul, "DCCG_AUDIO_DTO1_CNTL" },
    { 0x5e78ul, "AZ_HOT_PLUG_CONTROL" },
    { 0x5f78ul, "AZ_F0_CODEC_PIN0_CONTROL_CHANNEL_SPEAKER" },
    { 0x5f84ul, "AZ_PIN0_AUDIO_DESCRIPTOR0 (LPCM)" },
    { 0x5f88ul, "AZ_PIN0_AUDIO_DESCRIPTOR1" },
    { 0x5f8cul, "AZ_PIN0_AUDIO_DESCRIPTOR2" },
    { 0x5f90ul, "AZ_PIN0_AUDIO_DESCRIPTOR3" },
    { 0x5f94ul, "AZ_PIN0_AUDIO_DESCRIPTOR4" },
    { 0x5f98ul, "AZ_PIN0_AUDIO_DESCRIPTOR5" },
    { 0x5f9cul, "AZ_PIN0_AUDIO_DESCRIPTOR6" },
    { 0x5fa0ul, "AZ_PIN0_AUDIO_DESCRIPTOR7" },
    { 0x5fa4ul, "AZ_PIN0_AUDIO_DESCRIPTOR8" },
    { 0x5fa8ul, "AZ_PIN0_AUDIO_DESCRIPTOR9" },
    { 0x5facul, "AZ_PIN0_AUDIO_DESCRIPTOR10" },
    { 0x5fb0ul, "AZ_PIN0_AUDIO_DESCRIPTOR11" },
    { 0x5fb4ul, "AZ_PIN0_AUDIO_DESCRIPTOR12" },
    { 0x5fb8ul, "AZ_PIN0_AUDIO_DESCRIPTOR13" },
    { 0x5fe4ul, "AZ_CHANNEL_COUNT_CONTROL" },
    { 0x5fe8ul, "AZ_PIN0_RESPONSE_LIPSYNC" },
    { 0x5fecul, "AZ_PIN0_RESPONSE_HBR" },
    { 0x5ff4ul, "AZ_PIN0_RESPONSE_AV_ASSOCIATION0" },
    { 0x5ff8ul, "AZ_PIN0_RESPONSE_AV_ASSOCIATION1" },
    { 0x5ffcul, "AZ_PIN0_RESPONSE_AV_NUMBER" }
};

/* One DIG encoder's block, at DIG0's offsets. */
static const struct v9x_egmm_register v9x_audio_dig[] = {
    { 0x7000ul, "DIG_FE_CNTL" },
    { 0x7030ul, "HDMI_CONTROL" },
    { 0x7034ul, "HDMI_STATUS" },
    { 0x7038ul, "HDMI_AUDIO_PACKET_CONTROL" },
    { 0x703cul, "HDMI_ACR_PACKET_CONTROL" },
    { 0x7040ul, "HDMI_VBI_PACKET_CONTROL" },
    { 0x7044ul, "HDMI_INFOFRAME_CONTROL0" },
    { 0x7048ul, "HDMI_INFOFRAME_CONTROL1" },
    { 0x704cul, "HDMI_GENERIC_PACKET_CONTROL" },
    { 0x7058ul, "HDMI_GC" },
    { 0x705cul, "AFMT_AUDIO_PACKET_CONTROL2" },
    { 0x70dcul, "HDMI_ACR_32_0" },
    { 0x70e0ul, "HDMI_ACR_32_1" },
    { 0x70e4ul, "HDMI_ACR_44_0" },
    { 0x70e8ul, "HDMI_ACR_44_1" },
    { 0x70ecul, "HDMI_ACR_48_0" },
    { 0x70f0ul, "HDMI_ACR_48_1" },
    { 0x70f4ul, "HDMI_ACR_STATUS_0" },
    { 0x70f8ul, "HDMI_ACR_STATUS_1" },
    { 0x70fcul, "AFMT_AUDIO_INFO0" },
    { 0x7100ul, "AFMT_AUDIO_INFO1" },
    { 0x7104ul, "AFMT_60958_0" },
    { 0x7108ul, "AFMT_60958_1" },
    { 0x7120ul, "AFMT_60958_2" },
    { 0x7128ul, "AFMT_STATUS" },
    { 0x712cul, "AFMT_AUDIO_PACKET_CONTROL" },
    { 0x7130ul, "AFMT_VBI_PACKET_CONTROL" },
    { 0x7134ul, "AFMT_INFOFRAME_CONTROL0" },
    { 0x7140ul, "DIG_BE_CNTL" },
    { 0x7144ul, "DIG_BE_EN_CNTL" },
    { 0x7280ul, "DP_SEC_CNTL" },
    { 0x7294ul, "DP_SEC_AUD_N" },
    { 0x72a4ul, "DP_SEC_TIMESTAMP" },
    { 0x730cul, "DP_VID_STREAM_CNTL" }
};

#define V9X_AUDIO_GLOBAL_COUNT \
    (sizeof(v9x_audio_global) / sizeof(v9x_audio_global[0]))
#define V9X_AUDIO_DIG_REG_COUNT \
    (sizeof(v9x_audio_dig) / sizeof(v9x_audio_dig[0]))

/* Six DIG encoders on DCE4 (Linux radeon_afmt_init), at NI_DIG0-5's
 * offsets; the DP blocks sit at the same offsets (EVERGREEN_DP0-5). */
#define V9X_EG_DIG_COUNT 6u
static const DWORD v9x_dig_offsets[V9X_EG_DIG_COUNT] = {
    0x00000ul, 0x00c00ul, 0x09800ul, 0x0a400ul, 0x0b000ul, 0x0bc00ul
};

typedef char v9x_egmm_audio_fits[
    V9X_AUDIO_GLOBAL_COUNT + V9X_AUDIO_DIG_REG_COUNT * V9X_EG_DIG_COUNT +
    V9X_EG_CRTC_COUNT <= V9X_EGMM_OFFSET_MAX ? 1 : -1];

/* Field layouts the decode reads (evergreend.h, evergreen_reg.h).
 * DIG_BE_CNTL 18:16 is the encoder mode AtomBIOS programs (atombios.h
 * ATOM_ENCODER_MODE_DP 0, _LVDS 1, _DVI 2, _HDMI 3); 13:8 the front ends
 * it takes. DIG_FE_CNTL 1:0 the CRTC it scans. */
#define V9X_EG_DIG_FE_CNTL          0x7000ul
#define V9X_EG_HDMI_CONTROL         0x7030ul
#define V9X_EG_HDMI_STATUS          0x7034ul
#define V9X_EG_HDMI_ACR_PACKET      0x703cul
#define V9X_EG_HDMI_INFOFRAME0      0x7044ul
#define V9X_EG_HDMI_GC              0x7058ul
#define V9X_EG_AFMT_STATUS          0x7128ul
#define V9X_EG_AFMT_AUDIO_PACKET    0x712cul
#define V9X_EG_DIG_BE_CNTL          0x7140ul
#define V9X_EG_DIG_BE_EN_CNTL       0x7144ul
#define V9X_EG_DP_SEC_CNTL          0x7280ul
#define V9X_EG_DCCG_DTO_SOURCE      0x05acul
#define V9X_EG_DCCG_DTO0_PHASE      0x05b0ul
#define V9X_EG_DCCG_DTO0_MODULE     0x05b4ul
#define V9X_EG_DCCG_DTO1_PHASE      0x05c0ul
#define V9X_EG_DCCG_DTO1_MODULE     0x05c4ul
#define V9X_EG_AZ_HOT_PLUG          0x5e78ul
#define V9X_EG_AZ_CHANNEL_SPEAKER   0x5f78ul
#define V9X_EG_AZ_DESCRIPTOR0       0x5f84ul
#define V9X_EG_DTO_SEL              0x00000010ul
#define V9X_EG_HDMI_CONNECTION      0x00010000ul
#define V9X_EG_DP_CONNECTION        0x00020000ul
#define V9X_EG_AFMT_AUDIO_ENABLE    0x00000010ul
#define V9X_EG_AUDIO_SAMPLE_SEND    0x00000001ul
#define V9X_EG_AUDIO_INFO_SEND      0x00000010ul
#define V9X_EG_AUDIO_INFO_CONT      0x00000020ul
#define V9X_EG_ACR_SEND             0x00000001ul
#define V9X_EG_ACR_CONT             0x00000002ul
#define V9X_EG_GC_AVMUTE            0x00000001ul
#define V9X_EG_HDMI_ACTIVE_AVMUTE   0x00000001ul
#define V9X_EG_HDMI_AUDIO_ERROR     0x00010000ul
#define V9X_EG_DP_SEC_STREAM_ENABLE 0x00000001ul
#define V9X_EG_DP_SEC_ASP_ENABLE    0x00000010ul
#define V9X_EG_SYMCLK_FE_ON         0x01000000ul

static const char * const v9x_encoder_modes[8] = {
    "DP", "LVDS", "DVI", "HDMI", "4", "5", "6", "7"
};

static void v9x_request_build_audio(void)
{
    static const char * const prefixes[V9X_EG_DIG_COUNT] = {
        "DIG0.", "DIG1.", "DIG2.", "DIG3.", "DIG4.", "DIG5."
    };
    static const char * const crtc_prefixes[V9X_EG_CRTC_COUNT] = {
        "D1.", "D2.", "D3.", "D4."
    };
    DWORD index;
    DWORD dig;

    v9x_request.count = 0ul;
    for (index = 0ul; index < V9X_AUDIO_GLOBAL_COUNT; ++index) {
        v9x_request_add(v9x_audio_global[index].offset, "",
                        v9x_audio_global[index].name);
    }
    for (dig = 0ul; dig < V9X_EG_DIG_COUNT; ++dig) {
        for (index = 0ul; index < V9X_AUDIO_DIG_REG_COUNT; ++index) {
            v9x_request_add(v9x_audio_dig[index].offset +
                            v9x_dig_offsets[dig], prefixes[dig],
                            v9x_audio_dig[index].name);
        }
    }
    for (index = 0ul; index < V9X_EG_CRTC_COUNT; ++index) {
        v9x_request_add(V9X_EG_CRTC_CONTROL + v9x_crtc_offsets[index],
                        crtc_prefixes[index], "CRTC_CONTROL");
    }
}

/* The audio clock and the codec pin as the display side presents them. */
static void v9x_decode_audio_global(void)
{
    DWORD value;
    DWORD crtc;
    char key[24];

    value = v9x_value(V9X_EG_DCCG_DTO_SOURCE);
    v9x_number("Audio", "DtoSelected", (value & V9X_EG_DTO_SEL) != 0ul);
    v9x_number("Audio", "DtoSourceCrtc", value & 0x7ul);
    v9x_number("Audio", "Dto0Phase", v9x_value(V9X_EG_DCCG_DTO0_PHASE));
    v9x_number("Audio", "Dto0Module", v9x_value(V9X_EG_DCCG_DTO0_MODULE));
    v9x_number("Audio", "Dto1Phase", v9x_value(V9X_EG_DCCG_DTO1_PHASE));
    v9x_number("Audio", "Dto1Module", v9x_value(V9X_EG_DCCG_DTO1_MODULE));
    v9x_key("Audio", "HotPlugControl", v9x_value(V9X_EG_AZ_HOT_PLUG));
    value = v9x_value(V9X_EG_AZ_CHANNEL_SPEAKER);
    v9x_key("Audio", "SpeakerAllocation", value & 0x7ful);
    v9x_yes_no("Audio", "PinHdmiConnection",
               (value & V9X_EG_HDMI_CONNECTION) != 0ul);
    v9x_yes_no("Audio", "PinDpConnection",
               (value & V9X_EG_DP_CONNECTION) != 0ul);
    v9x_key("Audio", "LpcmDescriptor", v9x_value(V9X_EG_AZ_DESCRIPTOR0));
    for (crtc = 0ul; crtc < V9X_EG_CRTC_COUNT; ++crtc) {
        lstrcpyA(key, "Crtc0Enabled");
        key[4] = (char)('0' + (int)crtc);
        v9x_yes_no("Audio", key,
                   (v9x_value(V9X_EG_CRTC_CONTROL + v9x_crtc_offsets[crtc]) &
                    V9X_EG_ENABLE_BIT) != 0ul);
    }
}

/* One encoder: whether it runs, in which mode, from which CRTC, and the
 * packet switches an HDMI or DP audio stream needs. */
static void v9x_decode_audio_dig(DWORD dig)
{
    char section[8];
    DWORD base;
    DWORD value;

    lstrcpyA(section, "Dig0");
    section[3] = (char)('0' + (int)dig);
    base = v9x_dig_offsets[dig];

    value = v9x_value(V9X_EG_DIG_BE_EN_CNTL + base);
    v9x_yes_no(section, "BackendEnabled",
               (value & V9X_EG_ENABLE_BIT) != 0ul);
    value = v9x_value(V9X_EG_DIG_BE_CNTL + base);
    v9x_text(section, "EncoderMode", v9x_encoder_modes[(value >> 16) & 7ul]);
    v9x_key(section, "BackendFrontEnds", (value >> 8) & 0x3ful);
    value = v9x_value(V9X_EG_DIG_FE_CNTL + base);
    v9x_number(section, "FrontEndCrtc", value & 0x3ul);
    v9x_yes_no(section, "FrontEndSymclkOn",
               (value & V9X_EG_SYMCLK_FE_ON) != 0ul);

    v9x_key(section, "HdmiControl", v9x_value(V9X_EG_HDMI_CONTROL + base));
    value = v9x_value(V9X_EG_HDMI_STATUS + base);
    v9x_yes_no(section, "HdmiActiveAvmute",
               (value & V9X_EG_HDMI_ACTIVE_AVMUTE) != 0ul);
    v9x_yes_no(section, "HdmiAudioPacketError",
               (value & V9X_EG_HDMI_AUDIO_ERROR) != 0ul);
    value = v9x_value(V9X_EG_HDMI_ACR_PACKET + base);
    v9x_yes_no(section, "AcrSend", (value & V9X_EG_ACR_SEND) != 0ul);
    v9x_yes_no(section, "AcrContinuous", (value & V9X_EG_ACR_CONT) != 0ul);
    value = v9x_value(V9X_EG_HDMI_INFOFRAME0 + base);
    v9x_yes_no(section, "AudioInfoframeSend",
               (value & V9X_EG_AUDIO_INFO_SEND) != 0ul);
    v9x_yes_no(section, "AudioInfoframeContinuous",
               (value & V9X_EG_AUDIO_INFO_CONT) != 0ul);
    v9x_yes_no(section, "GcAvmute",
               (v9x_value(V9X_EG_HDMI_GC + base) & V9X_EG_GC_AVMUTE) != 0ul);
    v9x_yes_no(section, "AfmtAudioEnable",
               (v9x_value(V9X_EG_AFMT_STATUS + base) &
                V9X_EG_AFMT_AUDIO_ENABLE) != 0ul);
    v9x_yes_no(section, "AudioSampleSend",
               (v9x_value(V9X_EG_AFMT_AUDIO_PACKET + base) &
                V9X_EG_AUDIO_SAMPLE_SEND) != 0ul);
    value = v9x_value(V9X_EG_DP_SEC_CNTL + base);
    v9x_yes_no(section, "DpSecStream",
               (value & V9X_EG_DP_SEC_STREAM_ENABLE) != 0ul);
    v9x_yes_no(section, "DpSecAudioPackets",
               (value & V9X_EG_DP_SEC_ASP_ENABLE) != 0ul);
}

/*
 * /rom: the video BIOS image the system BIOS shadowed at C0000h, copied to
 * V9XROM.BIN for its AtomBIOS tables (V9XSIMM's /rom, si_mmio_probe_win32.c;
 * docs\plans\ati-evergreen-clocks-from-the-vbios.md step 2). Win98 maps the
 * system VM's first megabyte at linear 0 in every Win32 process, so this
 * reads memory and touches nothing on the card; it is the card's only when
 * the card is the primary adapter. The length is the option ROM header's
 * (55h AAh, then the size in 512-byte blocks).
 */
#define V9X_ROM_SHADOW   0x000c0000ul
#define V9X_ROM_BLOCK    512ul
#define V9X_ROM_PATH     V9X_DIAG_PATH("V9XROM.BIN")

static void v9x_dump_rom(void)
{
    const BYTE *rom = (const BYTE *)V9X_ROM_SHADOW;
    DWORD bytes;
    DWORD written = 0ul;
    HANDLE file;

    if (rom[0] != 0x55u || rom[1] != 0xaau) {
        v9x_text("Rom", "Result", "NO-SIGNATURE");
        return;
    }
    bytes = (DWORD)rom[2] * V9X_ROM_BLOCK;
    v9x_number("Rom", "Bytes", bytes);
    file = CreateFileA(V9X_ROM_PATH, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        v9x_text("Rom", "Result", "CREATE-FAILED");
        return;
    }
    WriteFile(file, rom, bytes, &written, 0);
    CloseHandle(file);
    v9x_number("Rom", "Written", written);
    v9x_text("Rom", "Result", written == bytes ? "WRITTEN" : "SHORT");
}

void __stdcall V9xEvergreenMmioEntry(void)
{
    DWORD config;
    DWORD crtc;
    int trinity;
    int smu;
    int audio;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_EGMM_PATH);
    v9x_text("Report", "Tool", "V9XEGMM");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "mmio-read-only");
    if (v9x_switch("/rom")) {
        v9x_dump_rom();
    }

    config = v9x_find_device();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-EVERGREEN");
        WritePrivateProfileStringA(0, 0, 0, V9X_EGMM_PATH);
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
    v9x_key("Report", "Subsystem", v9x_config_read(config, 0x2cul));
    v9x_key("Report", "RomBase", v9x_config_read(config, 0x30ul));

    trinity = (v9x_config_read(config, 0x00ul) >> 16) == V9X_DEVICE_TRINITY;
    if (trinity && v9x_sclk_switch() != 0ul) {
        v9x_set_sclk(config, v9x_sclk_switch());
    }
    smu = trinity && v9x_switch("/smu");
    audio = !smu && v9x_switch("/audio");
    if (smu) {
        v9x_text("Report", "Access", "mmio-read-only, smc-index-read");
    }
    v9x_request.config = config;
    if (audio) {
        v9x_text("Report", "Mode", "audio");
        v9x_request_build_audio();
    } else if (!smu && v9x_switch("/fit")) {
        v9x_text("Report", "Mode", "fit");
        v9x_request_build_fit();
    } else {
        v9x_request_build(trinity, !smu);
    }
    if (smu) {
        v9x_request_build_smu();
    }
    if (!v9x_capture()) {
        v9x_key("Report", "Status", v9x_result.status);
        v9x_key("Report", "MemSize", v9x_result.memsize);
        v9x_key("Report", "RefusedOffset", v9x_result.refused_offset);
        WritePrivateProfileStringA(0, 0, 0, V9X_EGMM_PATH);
        ExitProcess(2u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "MemSize", v9x_result.memsize);
    v9x_number("Report", "Accepted", v9x_result.accepted);
    v9x_publish_mmio();
    if (!smu && !audio && v9x_switch("/fit")) {
        v9x_text("Report", "Result", "COMPLETE");
        WritePrivateProfileStringA(0, 0, 0, V9X_EGMM_PATH);
        ExitProcess(0u);
    }
    if (audio) {
        v9x_decode_audio_global();
        for (crtc = 0ul; crtc < V9X_EG_DIG_COUNT; ++crtc) {
            v9x_decode_audio_dig(crtc);
        }
        v9x_text("Report", "Result", "COMPLETE");
        WritePrivateProfileStringA(0, 0, 0, V9X_EGMM_PATH);
        ExitProcess(0u);
    }
    v9x_decode_global(trinity);
    if (smu) {
        v9x_decode_smu();
    }
    for (crtc = 0ul; !smu && crtc < V9X_EG_CRTC_COUNT; ++crtc) {
        v9x_decode_crtc(crtc);
    }
    v9x_text("Report", "Result", "COMPLETE");
    WritePrivateProfileStringA(0, 0, 0, V9X_EGMM_PATH);
    ExitProcess(0u);
}
