/*
 * V9XRVMM.EXE: ATI Radeon X1300 (RV515, 1002:7146) register snapshot.
 *
 * Phase 2 of docs\plans\ati-rv515-x1300.md, built from V9XRSMM (the RS690
 * probe). Finds 1002:7146 by a PCI scan (configuration mechanism #1, CF8h
 * restored after each read), loads RVMM.VXD, and asks it for register
 * offsets through the 64 KiB register BAR, each read twice. Writes
 * C:\V9XDIAG\V9XRVMM.INI:
 *
 *   [Report]  build, the device found, its BARs, the VxD's status;
 *   [Mmio]    every offset read, as R<offset>=first[,second if it moved],
 *             with Name.<offset> from Linux radeon's headers;
 *   [Mc]      with /mc only: the memory controller's indexed registers,
 *             as M<index>=value;
 *   [Decode]  memory size and apertures, where the frame buffer sits in
 *             the GPU's address space (HDP_FB_LOCATION, and with /mc
 *             MC_FB_LOCATION), the memory channels (/mc), the 2D engine's
 *             default and current surfaces, the 3D engine's pipes and
 *             vertex mode, and the CP's mode;
 *   [D1] [D2] each display controller: VGA or AVIVO scanout, depth,
 *             pitch, viewport, surface address and its offset into the
 *             frame buffer.
 *
 * What the plan needs from it: the board's real VRAM against VBE's
 * 16 MiB, whether the 2D and 3D engines are idle and usable as the BIOS
 * left them, the pipe count, where the frame buffer sits in the GPU's
 * address space, and whether a VBE mode scans out through D1GRPH.
 *
 * /rom also writes C:\V9XDIAG\V9XROM.BIN, the shadowed video BIOS, and a
 * [HostBridge] section, bus 0 device 0's configuration space; both reads.
 *
 * /scan:<seconds> writes only [Report] and [Scan]: where in the frame D1's
 * flips are taken, sampled for that long (v9x_scan).
 *
 * Without /mc nothing on the device is written. With /mc the VxD writes
 * MC_IND_INDEX (read select only) and restores it; see rv515_mmio_probe.asm.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_RVMM_PATH        V9X_DIAG_PATH("V9XRVMM.INI")
#define V9X_RVMM_VXD         "\\\\.\\RVMM.VXD"
#define V9X_RVMM_MAGIC       0x4d4d5652ul
#define V9X_RVMM_CAPTURE     1u
#define V9X_RVMM_OFFSET_MAX  256u
#define V9X_RVMM_HEADER      16u
#define V9X_RVMM_MMIO_BYTES  0x00010000ul
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_PCI_ENABLE       0x80000000ul
#define V9X_PCI_BUSES        16ul
#define V9X_PCI_DEVICES      32ul
#define V9X_VENDOR_ATI       0x1002ul
#define V9X_DEVICE_RV515     0x7146ul
#define V9X_RVMM_MC_MAX      16u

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
#define V9X_ST_MC_REFUSED      0x00000400ul
#define V9X_ST_MC_TAKEN        0x00000800ul

/* Memory-controller indexed registers (rv515d.h "ix[MC] registers"):
 * MC_FB_LOCATION 15:0 start >> 16, 31:16 top >> 16; MC_CNTL 1:0 the
 * channel count less one, 0 = 64-bit, 1 = 128-bit (rv515.c
 * rv515_vram_get_type); MC_STATUS bit 4 idle. */
#define V9X_RV_MC_FB_LOCATION      0x01ul
#define V9X_RV_MC_CNTL             0x05ul
#define V9X_RV_MC_STATUS           0x08ul
#define V9X_RV_MC_CHANNELS_MASK    0x3ul
#define V9X_RV_MC_IDLE             0x00000010ul
#define V9X_RV_MC_FB_TOP_SHIFT     16u
/* Register offsets the decode reads back: radeon_reg.h, r300d.h,
 * r300_reg.h, r500_reg.h and rv515d.h in build\external\rs690\linux-radeon\. */
#define V9X_RV_CONFIG_MEMSIZE      0x00f8ul
#define V9X_RV_CONFIG_APER_0_BASE  0x0100ul
#define V9X_RV_CONFIG_APER_SIZE    0x0108ul
#define V9X_RV_HDP_FB_LOCATION     0x0134ul
#define V9X_RV_CP_CSQ_CNTL         0x0740ul
#define V9X_RV_RBBM_STATUS         0x0e40ul
#define V9X_RV_DST_PITCH_OFFSET    0x142cul
#define V9X_RV_SRC_PITCH_OFFSET    0x1428ul
#define V9X_RV_DEFAULT_OFFSET      0x16e0ul
#define V9X_RV_DEFAULT_PITCH       0x16e4ul
#define V9X_RV_VAP_CNTL_STATUS     0x2140ul
#define V9X_RV_GB_PIPE_SELECT      0x402cul
#define V9X_RV_D1VGA_CONTROL       0x0330ul
#define V9X_RV_D2VGA_CONTROL       0x0338ul
#define V9X_RV_CRTC_CONTROL        0x6080ul
#define V9X_RV_CRTC_STATUS         0x609cul
#define V9X_RV_GRPH_ENABLE         0x6100ul
#define V9X_RV_GRPH_CONTROL        0x6104ul
#define V9X_RV_GRPH_PRIMARY        0x6110ul
#define V9X_RV_GRPH_PITCH          0x6120ul
#define V9X_RV_GRPH_UPDATE         0x6144ul
#define V9X_RV_VIEWPORT_SIZE       0x6584ul

/* Field layouts, same sources. HDP_FB_LOCATION 15:0 the frame buffer's
 * GPU address >> 16 (rv515.c rv515_mc_program). RBBM_STATUS 6:0 free
 * command FIFO entries, bit 31 GUI_ACTIVE (r300d.h). CP_CSQ_CNTL 31:28
 * the CP's mode, 0 for primary and indirect queues disabled
 * (RADEON_CSQ_PRIDIS_INDDIS). A pitch-offset register holds the offset
 * >> 10 in 21:0 and the pitch / 64 in 29:22 (r100.c, Linux's
 * pitch_offset arithmetic). VAP_CNTL_STATUS bit 8 PVS_BYPASS (r300_reg.h).
 * R400_GB_PIPE_SELECT 13:12 the pipe count less one
 * (xf86-video-ati-6.14.6 radeon_accel.c:482). D1VGA_CONTROL bit 0 the
 * VGA scanout mode. CRTC_CONTROL and GRPH_ENABLE bit 0 enable.
 * GRPH_CONTROL 1:0 depth (8, 16, 32, 64 bpp), 10:8 format. GRPH_UPDATE
 * bit 2 surface update pending, bit 16 update lock. CRTC_STATUS bit 0 in
 * vertical blank. */
#define V9X_RV_FB_START_MASK       0x0000fffful
#define V9X_RV_FB_START_SHIFT      16u
#define V9X_RV_CMDFIFO_MASK        0x0000007ful
#define V9X_RV_GUI_ACTIVE          0x80000000ul
#define V9X_RV_CSQ_MODE_SHIFT      28u
#define V9X_RV_PO_OFFSET_MASK      0x003ffffful
#define V9X_RV_PO_OFFSET_SHIFT     10u
#define V9X_RV_PO_PITCH_SHIFT      22u
#define V9X_RV_PO_PITCH_MASK       0xfful
#define V9X_RV_PO_PITCH_UNIT       64ul
#define V9X_RV_PVS_BYPASS          0x00000100ul
#define V9X_RV_PIPES_SHIFT         12u
#define V9X_RV_PIPES_MASK          0x3ul
#define V9X_RV_ENABLE_BIT          0x00000001ul
#define V9X_RV_GRPH_DEPTH_MASK     0x3ul
#define V9X_RV_GRPH_FORMAT_SHIFT   8u
#define V9X_RV_GRPH_FORMAT_MASK    0x7ul
#define V9X_RV_GRPH_PITCH_MASK     0x3ffful
#define V9X_RV_UPDATE_PENDING      0x00000004ul
#define V9X_RV_UPDATE_LOCK         0x00010000ul
#define V9X_RV_IN_VBLANK           0x00000001ul
#define V9X_RV_VIEWPORT_MASK       0x3ffful

/*
 * /scan:<seconds>: where in the frame D1's flips are taken (GitHub issue
 * 43, docs\issues\2026-12-06-github-43-x1300-stale-band-at-top.md).
 * Reads D1CRTC_STATUS, D1CRTC_STATUS_POSITION and D1GRPH_UPDATE together,
 * one DIOC after another through one open handle, for that long, and
 * notes every sample where GRPH_UPDATE's pending bit went from set to
 * clear: the controller took a flip between the two samples. The scan
 * position is AVIVO_D1CRTC_STATUS_POSITION's 12:0 (radeon_reg.h; Linux
 * radeon_get_crtc_scanoutpos reads the vertical position from those
 * bits), and D1CRTC_V_BLANK_START_END and D1CRTC_V_TOTAL are read too so
 * the record says where the blank is; the layout is not checked against
 * an AMD register guide, so CRTC_STATUS's own vertical-blank bit is what
 * classifies each sample. Reads only, as every other mode.
 */
#define V9X_RV_CRTC_V_TOTAL        0x6020ul
#define V9X_RV_CRTC_V_BLANK        0x6024ul
#define V9X_RV_CRTC_POSITION       0x60a0ul
#define V9X_RV_POSITION_MASK       0x1ffful
#define V9X_SCAN_SECONDS_MAX       120ul
#define V9X_SCAN_BUCKET_LINES      16ul
#define V9X_SCAN_BUCKETS           64u
#define V9X_SCAN_EVENTS            48u

/* The two display controllers (rs600 display, radeon_asic.c), the second
 * 0800h above the first (r500_reg.h). */
#define V9X_RV_CRTC_COUNT 2u
static const DWORD v9x_crtc_offsets[V9X_RV_CRTC_COUNT] = {
    0x0000ul, 0x0800ul
};
static const DWORD v9x_vga_controls[V9X_RV_CRTC_COUNT] = {
    V9X_RV_D1VGA_CONTROL, V9X_RV_D2VGA_CONTROL
};

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_rvmm_register {
    DWORD offset;
    const char *name;
};

/* Bus, memory and engine state. The VGA block names other than the
 * render and D1/D2 controls are Evergreen's, carried over as labels, not
 * claims: r500_reg.h names only those three. */
static const struct v9x_rvmm_register v9x_global[] = {
    { 0x0030ul, "BUS_CNTL" },
    { 0x0040ul, "GEN_INT_CNTL" },
    { 0x0044ul, "GEN_INT_STATUS" },
    { 0x00e0ul, "CONFIG_CNTL" },
    { 0x00e4ul, "CONFIG_XSTRAP" },
    { 0x00f0ul, "RBBM_SOFT_RESET" },
    { 0x00f8ul, "CONFIG_MEMSIZE" },
    { 0x0100ul, "CONFIG_APER_0_BASE" },
    { 0x0104ul, "CONFIG_APER_1_BASE" },
    { 0x0108ul, "CONFIG_APER_SIZE" },
    { 0x0130ul, "HOST_PATH_CNTL" },
    { 0x0134ul, "HDP_FB_LOCATION" },
    { 0x0300ul, "VGA_RENDER_CONTROL" },
    { 0x0310ul, "VGA_MEMORY_BASE_ADDRESS" },
    { 0x0328ul, "VGA_HDP_CONTROL" },
    { 0x0330ul, "D1VGA_CONTROL" },
    { 0x0338ul, "D2VGA_CONTROL" },
    { 0x0700ul, "CP_RB_BASE" },
    { 0x0704ul, "CP_RB_CNTL" },
    { 0x070cul, "CP_RB_RPTR_ADDR" },
    { 0x0710ul, "CP_RB_RPTR" },
    { 0x0714ul, "CP_RB_WPTR" },
    { 0x0740ul, "CP_CSQ_CNTL" },
    { 0x0b00ul, "SURFACE_CNTL" },
    { 0x0e40ul, "RBBM_STATUS" },
    { 0x0f00ul, "PCI_COPY_ID" },
    { 0x0f04ul, "PCI_COPY_COMMAND_STATUS" },
    { 0x0f08ul, "PCI_COPY_CLASS_REVISION" },
    { 0x0f0cul, "PCI_COPY_HEADER" }
};

/* The 2D engine's state block, read with the engine idle under VBE: GDI
 * draws on the CPU there. */
static const struct v9x_rvmm_register v9x_2d[] = {
    { 0x1404ul, "DST_OFFSET" },
    { 0x1408ul, "DST_PITCH" },
    { 0x1428ul, "SRC_PITCH_OFFSET" },
    { 0x142cul, "DST_PITCH_OFFSET" },
    { 0x146cul, "DP_GUI_MASTER_CNTL" },
    { 0x1478ul, "DP_BRUSH_BKGD_CLR" },
    { 0x147cul, "DP_BRUSH_FRGD_CLR" },
    { 0x15acul, "SRC_OFFSET" },
    { 0x15b0ul, "SRC_PITCH" },
    { 0x15c0ul, "CLR_CMP_CNTL" },
    { 0x15d8ul, "DP_SRC_FRGD_CLR" },
    { 0x15dcul, "DP_SRC_BKGD_CLR" },
    { 0x16c0ul, "DP_CNTL" },
    { 0x16c4ul, "DP_DATATYPE" },
    { 0x16c8ul, "DP_MIX" },
    { 0x16ccul, "DP_WRITE_MASK" },
    { 0x16e0ul, "DEFAULT_OFFSET" },
    { 0x16e4ul, "DEFAULT_PITCH" },
    { 0x16e8ul, "DEFAULT_SC_BOTTOM_RIGHT" },
    { 0x16ecul, "SC_TOP_LEFT" },
    { 0x16f0ul, "SC_BOTTOM_RIGHT" },
    { 0x170cul, "DST_PIPE_CONFIG" },
    { 0x1710ul, "DSTCACHE_MODE" },
    { 0x1714ul, "DSTCACHE_CTLSTAT" }
};

/* The 3D engine's vertex and geometry blocks, and the display globals. */
static const struct v9x_rvmm_register v9x_3d[] = {
    { 0x2080ul, "VAP_CNTL" },
    { 0x2084ul, "VAP_VF_CNTL" },
    { 0x2140ul, "VAP_CNTL_STATUS" },
    { 0x342cul, "RB2D_DSTCACHE_CTLSTAT" },
    { 0x4008ul, "GB_ENABLE" },
    { 0x4018ul, "GB_TILE_CONFIG" },
    { 0x401cul, "GB_SELECT" },
    { 0x4020ul, "GB_AA_CONFIG" },
    { 0x4024ul, "GB_FIFO_SIZE" },
    { 0x402cul, "GB_PIPE_SELECT" },
    { 0x4e4cul, "RB3D_DSTCACHE_CTLSTAT" },
    { 0x60f8ul, "DC_CRTC_MASTER_EN" },
    { 0x6480ul, "DC_LUT_RW_SELECT" },
    { 0x6484ul, "DC_LUT_RW_MODE" },
    { 0x6488ul, "DC_LUT_RW_INDEX" },
    { 0x6498ul, "DC_LUT_READ_PIPE_SELECT" },
    { 0x649cul, "DC_LUT_WRITE_EN_MASK" },
    { 0x64c0ul, "DC_LUTA_CONTROL" },
    { 0x6cc0ul, "DC_LUTB_CONTROL" },
    { 0x6520ul, "DC_LB_MEMORY_SPLIT" },
    /* PLL1's dividers and the pixel clock's source, for route M's Phase 0
     * (docs\plans\display-native-modes-route-m-ati.md): what a VBE mode
     * set leaves in them, to set beside the BIOS's own timing table.
     * Offsets from Linux radeon's r500_reg.h AVIVO_EXT1_PPLL_* and
     * AVIVO_PCLK_CRTC1_CNTL. */
    { 0x0400ul, "EXT1_PPLL_REF_DIV_SRC" },
    { 0x0404ul, "EXT1_PPLL_REF_DIV" },
    { 0x0430ul, "EXT1_PPLL_FB_DIV" },
    { 0x0438ul, "EXT1_PPLL_POST_DIV_SRC" },
    { 0x043cul, "EXT1_PPLL_POST_DIV" },
    { 0x0448ul, "EXT1_PPLL_CNTL" },
    { 0x0480ul, "PCLK_CRTC1_CNTL" }
};

/* One display controller's block, at the first controller's offsets. */
static const struct v9x_rvmm_register v9x_crtc[] = {
    { 0x6000ul, "CRTC_H_TOTAL" },
    { 0x6004ul, "CRTC_H_BLANK_START_END" },
    { 0x6008ul, "CRTC_H_SYNC_A" },
    { 0x600cul, "CRTC_H_SYNC_A_CNTL" },
    { 0x6020ul, "CRTC_V_TOTAL" },
    { 0x6024ul, "CRTC_V_BLANK_START_END" },
    { 0x6028ul, "CRTC_V_SYNC_A" },
    { 0x602cul, "CRTC_V_SYNC_A_CNTL" },
    { 0x6080ul, "CRTC_CONTROL" },
    { 0x6084ul, "CRTC_BLANK_CONTROL" },
    { 0x609cul, "CRTC_STATUS" },
    { 0x60a0ul, "CRTC_STATUS_POSITION" },
    { 0x60a4ul, "CRTC_FRAME_COUNT" },
    { 0x60acul, "CRTC_STATUS_HV_COUNT" },
    { 0x60e0ul, "MODE_MASTER_UPDATE_LOCK" },
    { 0x60e4ul, "MODE_MASTER_UPDATE_MODE" },
    { 0x60e8ul, "CRTC_UPDATE_LOCK" },
    { 0x6100ul, "GRPH_ENABLE" },
    { 0x6104ul, "GRPH_CONTROL" },
    { 0x6108ul, "GRPH_LUT_SEL" },
    { 0x6110ul, "GRPH_PRIMARY_SURFACE_ADDRESS" },
    { 0x6118ul, "GRPH_SECONDARY_SURFACE_ADDRESS" },
    { 0x6120ul, "GRPH_PITCH" },
    { 0x6124ul, "GRPH_SURFACE_OFFSET_X" },
    { 0x6128ul, "GRPH_SURFACE_OFFSET_Y" },
    { 0x612cul, "GRPH_X_START" },
    { 0x6130ul, "GRPH_Y_START" },
    { 0x6134ul, "GRPH_X_END" },
    { 0x6138ul, "GRPH_Y_END" },
    { 0x6144ul, "GRPH_UPDATE" },
    { 0x6148ul, "GRPH_FLIP_CONTROL" },
    { 0x6400ul, "CUR_CONTROL" },
    { 0x6408ul, "CUR_SURFACE_ADDRESS" },
    { 0x6410ul, "CUR_SIZE" },
    { 0x6414ul, "CUR_POSITION" },
    { 0x6528ul, "MODE_DATA_FORMAT" },
    { 0x652cul, "MODE_DESKTOP_HEIGHT" },
    { 0x6534ul, "MODE_VBLANK_STATUS" },
    { 0x6580ul, "MODE_VIEWPORT_START" },
    { 0x6584ul, "MODE_VIEWPORT_SIZE" }
};

#define V9X_GLOBAL_COUNT (sizeof(v9x_global) / sizeof(v9x_global[0]))
#define V9X_2D_COUNT (sizeof(v9x_2d) / sizeof(v9x_2d[0]))
#define V9X_3D_COUNT (sizeof(v9x_3d) / sizeof(v9x_3d[0]))
#define V9X_CRTC_REG_COUNT (sizeof(v9x_crtc) / sizeof(v9x_crtc[0]))

/* Every offset fits one request: the VxD takes 256. */
typedef char v9x_rvmm_list_fits[
    V9X_GLOBAL_COUNT + V9X_2D_COUNT + V9X_3D_COUNT +
    V9X_CRTC_REG_COUNT * V9X_RV_CRTC_COUNT <=
    V9X_RVMM_OFFSET_MAX ? 1 : -1];

static const char * const v9x_grph_depths[4] = { "8", "16", "32", "64" };

/* The MC indices read with /mc: rv515d.h names 01h-05h, 08h and 09h. */
static const struct v9x_rvmm_register v9x_mc[] = {
    { 0x01ul, "MC_FB_LOCATION" },
    { 0x02ul, "MC_AGP_LOCATION" },
    { 0x03ul, "MC_AGP_BASE" },
    { 0x04ul, "MC_AGP_BASE_2" },
    { 0x05ul, "MC_CNTL" },
    { 0x08ul, "MC_STATUS" },
    { 0x09ul, "MC_MISC_LAT_TIMER" }
};

#define V9X_MC_COUNT (sizeof(v9x_mc) / sizeof(v9x_mc[0]))

typedef char v9x_rvmm_mc_fits[V9X_MC_COUNT <= V9X_RVMM_MC_MAX ? 1 : -1];

/* Must match the VxD's RV_IN_* layout. */
struct v9x_rvmm_request {
    DWORD config;
    DWORD count;
    DWORD mc_count;
    DWORD mc[V9X_RVMM_MC_MAX];
    DWORD offsets[V9X_RVMM_OFFSET_MAX];
};

struct v9x_rvmm_result {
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
    DWORD mc_read;
    DWORD mc_index_before;
    DWORD mc_index_after;
    DWORD reserved[3];
    DWORD offsets[V9X_RVMM_OFFSET_MAX];
    DWORD first[V9X_RVMM_OFFSET_MAX];
    DWORD second[V9X_RVMM_OFFSET_MAX];
    DWORD mc[V9X_RVMM_MC_MAX];
};

/* The request's offsets must start at the VxD's RV_IN_OFFSETS. */
typedef char v9x_rvmm_request_matches[
    offsetof(struct v9x_rvmm_request, offsets) ==
    sizeof(DWORD) * (3u + V9X_RVMM_MC_MAX) ? 1 : -1];

/* The header must be the VxD's RS_HEADER_DWORDS long. */
typedef char v9x_rvmm_header_matches[
    offsetof(struct v9x_rvmm_result, offsets) ==
    sizeof(DWORD) * V9X_RVMM_HEADER ? 1 : -1];

static struct v9x_rvmm_request v9x_request;
static struct v9x_rvmm_result v9x_result;
static DWORD v9x_values[V9X_RVMM_MMIO_BYTES / 4u];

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
    WritePrivateProfileStringA(section, key, text, V9X_RVMM_PATH);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    WritePrivateProfileStringA(section, key, text, V9X_RVMM_PATH);
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_RVMM_PATH);
}

static void v9x_yes_no(const char *section, const char *key, int value)
{
    v9x_text(section, key, value ? "yes" : "no");
}

/* Offsets stay below 10000h, so four hex digits. */
static void v9x_offset_key(char *key, const char *prefix, DWORD offset)
{
    lstrcpyA(key, prefix);
    v9x_hex(key + lstrlenA(prefix), offset, 4);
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

static void v9x_request_list(const struct v9x_rvmm_register *list,
                             DWORD count)
{
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        v9x_request_add(list[index].offset, "", list[index].name);
    }
}

static void v9x_request_build(void)
{
    static const char * const prefixes[V9X_RV_CRTC_COUNT] = {
        "D1.", "D2."
    };
    DWORD index;
    DWORD crtc;

    v9x_request.count = 0ul;
    v9x_request_list(v9x_global, V9X_GLOBAL_COUNT);
    v9x_request_list(v9x_2d, V9X_2D_COUNT);
    v9x_request_list(v9x_3d, V9X_3D_COUNT);
    for (crtc = 0ul; crtc < V9X_RV_CRTC_COUNT; ++crtc) {
        for (index = 0ul; index < V9X_CRTC_REG_COUNT; ++index) {
            v9x_request_add(v9x_crtc[index].offset + v9x_crtc_offsets[crtc],
                            prefixes[crtc], v9x_crtc[index].name);
        }
    }
}

/* One DIOC capture of v9x_request. Returns nonzero on a snapshot. */
static int v9x_capture(void)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    device = CreateFileA(V9X_RVMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        return 0;
    }
    returned = 0ul;
    ok = DeviceIoControl(device, V9X_RVMM_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_RVMM_MAGIC) {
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

/* The number after name on the command line ("/scan:30" gives 30); 0
 * when the switch is absent or has no digits. */
static DWORD v9x_switch_number(const char *name)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(name);
    DWORD value = 0ul;

    for (; line != 0 && *line != '\0'; ++line) {
        int index = 0;

        while (index < length && line[index] == name[index]) {
            ++index;
        }
        if (index != length) {
            continue;
        }
        line += length;
        while (*line >= '0' && *line <= '9' && value < 100000ul) {
            value = value * 10ul + (DWORD)(*line - '0');
            ++line;
        }
        return value;
    }
    return 0ul;
}

/* The scan's request slots, in the order v9x_scan asks for them. */
#define V9X_SCAN_STATUS   0u
#define V9X_SCAN_POSITION 1u
#define V9X_SCAN_UPDATE   2u
#define V9X_SCAN_PRIMARY  3u
#define V9X_SCAN_V_TOTAL  4u
#define V9X_SCAN_V_BLANK  5u
#define V9X_SCAN_FLIP_CONTROL 6u
#define V9X_SCAN_SECONDARY    7u
#define V9X_SCAN_SLOTS    8u
#define V9X_RV_GRPH_SECONDARY      0x6118ul
#define V9X_RV_GRPH_FLIP_CONTROL   0x6148ul

struct v9x_scan_counts {
    DWORD samples;
    DWORD sample_errors;
    DWORD rises;
    DWORD clears;
    DWORD clears_in_blank;
    DWORD clears_active;
    DWORD clears_active_same_frame;
    DWORD pending_through_blank;
    DWORD address_changes;
    DWORD silent_changes;
    DWORD silent_in_blank;
    DWORD silent_same_frame;
    DWORD max_gap_lines;
    DWORD active_line_min;
    DWORD active_line_max;
    DWORD histogram[V9X_SCAN_BUCKETS];
    DWORD silent_histogram[V9X_SCAN_BUCKETS];
    /* The first mid-frame address changes with no pending bit: the
     * sample's line and the one before it, the old and new address,
     * GRPH_UPDATE, GRPH_FLIP_CONTROL and GRPH_SECONDARY (the last two in
     * the event_previous_update and event_status slots). */
    DWORD events;
    DWORD event_line[V9X_SCAN_EVENTS];
    DWORD event_previous_line[V9X_SCAN_EVENTS];
    DWORD event_old[V9X_SCAN_EVENTS];
    DWORD event_new[V9X_SCAN_EVENTS];
    DWORD event_update[V9X_SCAN_EVENTS];
    DWORD event_previous_update[V9X_SCAN_EVENTS];
    DWORD event_status[V9X_SCAN_EVENTS];
};

static struct v9x_scan_counts v9x_scan_counts;

static void v9x_scan_publish(DWORD seconds, DWORD elapsed_ms)
{
    struct v9x_scan_counts *s = &v9x_scan_counts;
    char key[16];
    DWORD index;

    v9x_number("Scan", "Seconds", seconds);
    v9x_number("Scan", "ElapsedMs", elapsed_ms);
    v9x_number("Scan", "Samples", s->samples);
    v9x_number("Scan", "SampleErrors", s->sample_errors);
    v9x_number("Scan", "MaxGapLines", s->max_gap_lines);
    v9x_number("Scan", "ActiveLineMin", s->active_line_min);
    v9x_number("Scan", "ActiveLineMax", s->active_line_max);
    v9x_number("Scan", "PendingRises", s->rises);
    v9x_number("Scan", "PendingClears", s->clears);
    v9x_number("Scan", "ClearsSeenInBlank", s->clears_in_blank);
    v9x_number("Scan", "ClearsSeenActive", s->clears_active);
    v9x_number("Scan", "ClearsInsideActiveFrame",
               s->clears_active_same_frame);
    v9x_number("Scan", "PendingThroughBlank", s->pending_through_blank);
    v9x_number("Scan", "AddressChanges", s->address_changes);
    v9x_number("Scan", "AddressChangesNoPending", s->silent_changes);
    v9x_number("Scan", "NoPendingSeenInBlank", s->silent_in_blank);
    v9x_number("Scan", "NoPendingInsideActiveFrame", s->silent_same_frame);
    v9x_number("Scan", "BucketLines", V9X_SCAN_BUCKET_LINES);
    for (index = 0ul; index < V9X_SCAN_BUCKETS; ++index) {
        if (s->histogram[index] == 0ul) {
            continue;
        }
        lstrcpyA(key, "ClearLine");
        v9x_decimal(key + 9, index * V9X_SCAN_BUCKET_LINES);
        v9x_number("Scan", key, s->histogram[index]);
    }
    for (index = 0ul; index < V9X_SCAN_BUCKETS; ++index) {
        if (s->silent_histogram[index] == 0ul) {
            continue;
        }
        lstrcpyA(key, "NoPendingLine");
        v9x_decimal(key + 13, index * V9X_SCAN_BUCKET_LINES);
        v9x_number("Scan", key, s->silent_histogram[index]);
    }
    /* Event<n>=line,line before,old address,new address,GRPH_UPDATE,
     * GRPH_FLIP_CONTROL,GRPH_SECONDARY, in hex: the mid-frame address
     * changes with no pending bit only (NoPendingInsideActiveFrame). */
    for (index = 0ul; index < s->events; ++index) {
        char text[96];
        char *at = text;
        DWORD fields[7];
        DWORD field;

        /* C89: an aggregate initializer must be constant. */
        fields[0] = s->event_line[index];
        fields[1] = s->event_previous_line[index];
        fields[2] = s->event_old[index];
        fields[3] = s->event_new[index];
        fields[4] = s->event_update[index];
        fields[5] = s->event_previous_update[index];
        fields[6] = s->event_status[index];
        for (field = 0ul; field < 7ul; ++field) {
            if (field != 0ul) {
                *at++ = ',';
            }
            v9x_hex(at, fields[field], 8);
            at += 8;
        }
        *at = '\0';
        lstrcpyA(key, "Event");
        v9x_decimal(key + 5, index);
        v9x_text("Scan", key, text);
    }
}

/*
 * The sampling loop. A clear is the pending bit seen set in one sample and
 * clear in the next; its line is the second sample's, and the first
 * sample's line bounds it from below. Classed by the second sample's
 * vertical-blank bit, and as "inside an active frame" when both samples
 * are outside the blank and the line only went forward between them, so
 * the controller took the address while it was scanning visible lines.
 * A pending bit seen set before a blank and still set after it is a flip
 * the blank did not take.
 */
static int v9x_scan(DWORD seconds)
{
    struct v9x_scan_counts *s = &v9x_scan_counts;
    HANDLE device;
    DWORD returned;
    DWORD start;
    DWORD now;
    DWORD line;
    DWORD previous_line = 0ul;
    DWORD previous_update = 0ul;
    DWORD previous_primary = 0ul;
    DWORD gap;
    int previous_blank = 0;
    int pending_seen_in_blank = 0;
    int have_previous = 0;
    int blank;
    int pending;
    int previous_pending;
    int short_gap = 0;
    LARGE_INTEGER frequency;
    LARGE_INTEGER sample_time;
    LARGE_INTEGER previous_time;

    /* A gap between samples shorter than half a 60 Hz frame cannot hold a
     * whole frame, so a line that went forward crossed no blank. */
    if (!QueryPerformanceFrequency(&frequency) ||
        frequency.LowPart == 0ul) {
        frequency.LowPart = 0ul;
    }
    previous_time.LowPart = 0ul;
    previous_time.HighPart = 0l;
    if (seconds > V9X_SCAN_SECONDS_MAX) {
        seconds = V9X_SCAN_SECONDS_MAX;
    }
    v9x_request.count = V9X_SCAN_SLOTS;
    v9x_request.mc_count = 0ul;
    v9x_request.offsets[V9X_SCAN_STATUS] = V9X_RV_CRTC_STATUS;
    v9x_request.offsets[V9X_SCAN_POSITION] = V9X_RV_CRTC_POSITION;
    v9x_request.offsets[V9X_SCAN_UPDATE] = V9X_RV_GRPH_UPDATE;
    v9x_request.offsets[V9X_SCAN_PRIMARY] = V9X_RV_GRPH_PRIMARY;
    v9x_request.offsets[V9X_SCAN_V_TOTAL] = V9X_RV_CRTC_V_TOTAL;
    v9x_request.offsets[V9X_SCAN_V_BLANK] = V9X_RV_CRTC_V_BLANK;
    v9x_request.offsets[V9X_SCAN_FLIP_CONTROL] = V9X_RV_GRPH_FLIP_CONTROL;
    v9x_request.offsets[V9X_SCAN_SECONDARY] = V9X_RV_GRPH_SECONDARY;
    s->active_line_min = 0xfffffffful;

    device = CreateFileA(V9X_RVMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text("Report", "Result", "VXD-LOAD-FAILED");
        v9x_key("Report", "LoadError", GetLastError());
        return 0;
    }
    start = GetTickCount();
    for (;;) {
        now = GetTickCount();
        if (now - start >= seconds * 1000ul) {
            break;
        }
        returned = 0ul;
        if (!DeviceIoControl(device, V9X_RVMM_CAPTURE, &v9x_request,
                             sizeof(v9x_request), &v9x_result,
                             sizeof(v9x_result), &returned, 0) ||
            returned != sizeof(v9x_result) ||
            v9x_result.magic != V9X_RVMM_MAGIC ||
            (v9x_result.status & V9X_ST_SNAPSHOT_TAKEN) == 0ul ||
            v9x_result.accepted != V9X_SCAN_SLOTS) {
            ++s->sample_errors;
            if (s->sample_errors > 16ul && s->samples == 0ul) {
                break;
            }
            continue;
        }
        ++s->samples;
        short_gap = 0;
        if (frequency.LowPart != 0ul &&
            QueryPerformanceCounter(&sample_time)) {
            /* Low halves only: a wrap between two samples makes one gap
             * look huge, which only drops that sample. */
            short_gap = have_previous &&
                        sample_time.LowPart - previous_time.LowPart <
                            frequency.LowPart / 120ul;
            previous_time = sample_time;
        }
        blank = (v9x_result.first[V9X_SCAN_STATUS] &
                 V9X_RV_IN_VBLANK) != 0ul;
        line = v9x_result.first[V9X_SCAN_POSITION] & V9X_RV_POSITION_MASK;
        pending = (v9x_result.first[V9X_SCAN_UPDATE] &
                   V9X_RV_UPDATE_PENDING) != 0ul;
        if (!blank) {
            if (line < s->active_line_min) {
                s->active_line_min = line;
            }
            if (line > s->active_line_max) {
                s->active_line_max = line;
            }
        }
        if (!have_previous) {
            v9x_key("Scan", "FirstStatus", v9x_result.first[V9X_SCAN_STATUS]);
            v9x_key("Scan", "FirstPosition",
                    v9x_result.first[V9X_SCAN_POSITION]);
            v9x_key("Scan", "VTotal", v9x_result.first[V9X_SCAN_V_TOTAL]);
            v9x_key("Scan", "VBlankStartEnd",
                    v9x_result.first[V9X_SCAN_V_BLANK]);
            have_previous = 1;
        } else {
            previous_pending = (previous_update & V9X_RV_UPDATE_PENDING) !=
                               0ul;
            gap = line >= previous_line ? line - previous_line : line;
            if (gap > s->max_gap_lines) {
                s->max_gap_lines = gap;
            }
            if (!previous_pending && pending) {
                ++s->rises;
                pending_seen_in_blank = 0;
            }
            if (previous_pending && !pending) {
                ++s->clears;
                if (blank) {
                    ++s->clears_in_blank;
                } else {
                    ++s->clears_active;
                    if (!previous_blank && line >= previous_line &&
                        short_gap) {
                        ++s->clears_active_same_frame;
                    }
                }
                if (line / V9X_SCAN_BUCKET_LINES < V9X_SCAN_BUCKETS) {
                    ++s->histogram[line / V9X_SCAN_BUCKET_LINES];
                }
            }
            if (pending && blank) {
                pending_seen_in_blank = 1;
            }
            if (pending && !blank && previous_blank &&
                pending_seen_in_blank) {
                ++s->pending_through_blank;
                pending_seen_in_blank = 0;
            }
            /* A new address with the pending bit clear in this sample and
             * the one before. NOT evidence of a mid-frame take: with the
             * driver changed to write only inside the blank (FlipWindow-
             * Closed 22.8 million) these still read 528 "inside an active
             * frame" on M-5CAPM3 (2026-12-10), so the count follows the
             * sampling, not the controller. The pending clears are the
             * trustworthy measure. */
            if (v9x_result.first[V9X_SCAN_PRIMARY] != previous_primary) {
                ++s->address_changes;
                if (!pending && !previous_pending) {
                    ++s->silent_changes;
                    if (blank) {
                        ++s->silent_in_blank;
                    }
                    /* No blank between the two samples: both outside it
                     * and the line only went forward. A pending flip
                     * could not have been taken in that gap, so this
                     * address went to the screen without waiting. Only
                     * these go in the event log. */
                    if (!blank && !previous_blank && line >= previous_line &&
                        short_gap) {
                        ++s->silent_same_frame;
                        if (s->events < V9X_SCAN_EVENTS) {
                            s->event_line[s->events] = line;
                            s->event_previous_line[s->events] =
                                previous_line;
                            s->event_old[s->events] = previous_primary;
                            s->event_new[s->events] =
                                v9x_result.first[V9X_SCAN_PRIMARY];
                            s->event_update[s->events] =
                                v9x_result.first[V9X_SCAN_UPDATE];
                            s->event_previous_update[s->events] =
                                v9x_result.first[V9X_SCAN_FLIP_CONTROL];
                            s->event_status[s->events] =
                                v9x_result.first[V9X_SCAN_SECONDARY];
                            ++s->events;
                        }
                    }
                    if (line / V9X_SCAN_BUCKET_LINES < V9X_SCAN_BUCKETS) {
                        ++s->silent_histogram[line /
                                              V9X_SCAN_BUCKET_LINES];
                    }
                }
            }
        }
        previous_line = line;
        previous_update = v9x_result.first[V9X_SCAN_UPDATE];
        previous_primary = v9x_result.first[V9X_SCAN_PRIMARY];
        previous_blank = blank;
    }
    CloseHandle(device);
    v9x_scan_publish(seconds, GetTickCount() - start);
    return s->samples != 0ul;
}

/* Asks for the MC list. Only with /mc: it is the one access that writes
 * the device (MC_IND_INDEX, restored). */
static void v9x_request_mc(void)
{
    DWORD index;

    for (index = 0ul; index < V9X_MC_COUNT; ++index) {
        v9x_request.mc[index] = v9x_mc[index].offset;
    }
    v9x_request.mc_count = V9X_MC_COUNT;
}

/* The value read for one MC index; 0 if it was not in the list. */
static DWORD v9x_mc_value(DWORD mc_index)
{
    DWORD index;

    for (index = 0ul; index < v9x_result.mc_read; ++index) {
        if (v9x_mc[index].offset == mc_index) {
            return v9x_result.mc[index];
        }
    }
    return 0ul;
}

/* The MC registers, and what they say: the frame buffer's place in the
 * GPU's address space, the memory bus width, and whether the MC is idle.
 * MC_IND_INDEX before and after shows the restore. */
static void v9x_publish_mc(void)
{
    char key[24];
    DWORD index;
    DWORD value;

    v9x_key("Mc", "IndexBefore", v9x_result.mc_index_before);
    v9x_key("Mc", "IndexAfter", v9x_result.mc_index_after);
    for (index = 0ul; index < v9x_result.mc_read; ++index) {
        lstrcpyA(key, "Name.");
        v9x_hex(key + 5, v9x_mc[index].offset, 2);
        v9x_text("Mc", key, v9x_mc[index].name);
        key[0] = 'M';
        v9x_hex(key + 1, v9x_mc[index].offset, 2);
        v9x_key("Mc", key, v9x_result.mc[index]);
    }
    if (v9x_result.mc_read != V9X_MC_COUNT) {
        return;
    }

    value = v9x_mc_value(V9X_RV_MC_FB_LOCATION);
    v9x_key("Decode", "McFbStart",
            (value & V9X_RV_FB_START_MASK) << V9X_RV_FB_START_SHIFT);
    v9x_key("Decode", "McFbTop",
            ((value >> V9X_RV_MC_FB_TOP_SHIFT) & V9X_RV_FB_START_MASK) <<
            V9X_RV_FB_START_SHIFT);
    value = v9x_mc_value(V9X_RV_MC_CNTL);
    v9x_number("Decode", "McBusBits",
               (value & V9X_RV_MC_CHANNELS_MASK) == 0ul ? 64ul : 128ul);
    v9x_yes_no("Decode", "McIdle",
               (v9x_mc_value(V9X_RV_MC_STATUS) & V9X_RV_MC_IDLE) != 0ul);
}

/* The first 1002:7146 on buses 0-15, function 0; 0 if none. A PCIe card
 * sits behind a root port, so not on bus 0. Function 1 (7166h, the
 * second head) is never chosen. */
static DWORD v9x_find_device(void)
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
                (id >> 16) == V9X_DEVICE_RV515) {
                return config;
            }
        }
    }
    return 0ul;
}

static DWORD v9x_fb_start(void)
{
    return (v9x_value(V9X_RV_HDP_FB_LOCATION) & V9X_RV_FB_START_MASK) <<
           V9X_RV_FB_START_SHIFT;
}

/* A pitch-offset register as its byte offset and byte pitch. */
static void v9x_decode_pitch_offset(const char *name, DWORD value)
{
    char key[40];

    lstrcpyA(key, name);
    lstrcatA(key, "Offset");
    v9x_key("Decode", key,
            (value & V9X_RV_PO_OFFSET_MASK) << V9X_RV_PO_OFFSET_SHIFT);
    lstrcpyA(key, name);
    lstrcatA(key, "PitchBytes");
    v9x_number("Decode", key,
               ((value >> V9X_RV_PO_PITCH_SHIFT) & V9X_RV_PO_PITCH_MASK) *
               V9X_RV_PO_PITCH_UNIT);
}

/* Memory, the engines and the CP. */
static void v9x_decode_global(void)
{
    DWORD value;

    value = v9x_value(V9X_RV_CONFIG_MEMSIZE);
    v9x_key("Decode", "MemoryBytes", value);
    v9x_number("Decode", "MemoryMiB", value >> 20);
    v9x_key("Decode", "Aperture0Base", v9x_value(V9X_RV_CONFIG_APER_0_BASE));
    v9x_key("Decode", "ApertureSize", v9x_value(V9X_RV_CONFIG_APER_SIZE));
    v9x_key("Decode", "FbStart", v9x_fb_start());

    value = v9x_value(V9X_RV_RBBM_STATUS);
    v9x_yes_no("Decode", "GuiActive", (value & V9X_RV_GUI_ACTIVE) != 0ul);
    v9x_number("Decode", "CmdFifoFree", value & V9X_RV_CMDFIFO_MASK);
    v9x_number("Decode", "CpCsqMode",
               v9x_value(V9X_RV_CP_CSQ_CNTL) >> V9X_RV_CSQ_MODE_SHIFT);

    v9x_decode_pitch_offset("Dst", v9x_value(V9X_RV_DST_PITCH_OFFSET));
    v9x_decode_pitch_offset("Src", v9x_value(V9X_RV_SRC_PITCH_OFFSET));
    v9x_key("Decode", "DefaultOffset", v9x_value(V9X_RV_DEFAULT_OFFSET));
    v9x_key("Decode", "DefaultPitch", v9x_value(V9X_RV_DEFAULT_PITCH));

    v9x_number("Decode", "GbPipes",
               ((v9x_value(V9X_RV_GB_PIPE_SELECT) >> V9X_RV_PIPES_SHIFT) &
                V9X_RV_PIPES_MASK) + 1ul);
    v9x_yes_no("Decode", "VapPvsBypass",
               (v9x_value(V9X_RV_VAP_CNTL_STATUS) & V9X_RV_PVS_BYPASS) != 0ul);
}

/* Each display controller's scanout. FbOffset is the primary surface
 * address less the frame buffer's start, which the plan expects to equal
 * the VBE frame buffer's offset into BAR0 for the controller VBE drives. */
static void v9x_decode_crtc(DWORD crtc)
{
    static const char * const sections[V9X_RV_CRTC_COUNT] = { "D1", "D2" };
    const char *section;
    DWORD base;
    DWORD value;

    section = sections[crtc];
    base = v9x_crtc_offsets[crtc];

    v9x_yes_no(section, "VgaMode",
               (v9x_value(v9x_vga_controls[crtc]) & V9X_RV_ENABLE_BIT) != 0ul);
    v9x_yes_no(section, "CrtcEnabled",
               (v9x_value(V9X_RV_CRTC_CONTROL + base) &
                V9X_RV_ENABLE_BIT) != 0ul);
    v9x_yes_no(section, "GrphEnabled",
               (v9x_value(V9X_RV_GRPH_ENABLE + base) &
                V9X_RV_ENABLE_BIT) != 0ul);

    value = v9x_value(V9X_RV_GRPH_CONTROL + base);
    v9x_text(section, "BitsPerPixel",
             v9x_grph_depths[value & V9X_RV_GRPH_DEPTH_MASK]);
    v9x_number(section, "Format",
               (value >> V9X_RV_GRPH_FORMAT_SHIFT) & V9X_RV_GRPH_FORMAT_MASK);
    v9x_number(section, "PitchPixels",
               v9x_value(V9X_RV_GRPH_PITCH + base) & V9X_RV_GRPH_PITCH_MASK);

    value = v9x_value(V9X_RV_VIEWPORT_SIZE + base);
    v9x_number(section, "ViewportWidth",
               (value >> 16) & V9X_RV_VIEWPORT_MASK);
    v9x_number(section, "ViewportHeight", value & V9X_RV_VIEWPORT_MASK);

    v9x_key(section, "Surface", v9x_value(V9X_RV_GRPH_PRIMARY + base));
    v9x_key(section, "FbOffset",
            v9x_value(V9X_RV_GRPH_PRIMARY + base) - v9x_fb_start());

    value = v9x_value(V9X_RV_GRPH_UPDATE + base);
    v9x_yes_no(section, "UpdatePending",
               (value & V9X_RV_UPDATE_PENDING) != 0ul);
    v9x_yes_no(section, "UpdateLocked", (value & V9X_RV_UPDATE_LOCK) != 0ul);
    v9x_yes_no(section, "InVblank",
               (v9x_value(V9X_RV_CRTC_STATUS + base) &
                V9X_RV_IN_VBLANK) != 0ul);
}

/*
 * /rom: the video BIOS image the system BIOS shadowed at C0000h, copied to
 * V9XROM.BIN, as V9XEGMM's /rom does (evergreen_mmio_probe_win32.c). Win98
 * maps the system VM's first megabyte at linear 0 in every Win32 process,
 * so this reads memory and touches nothing on the card. The length is the
 * option ROM header's (55h AAh, then the size in 512-byte blocks).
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

/*
 * The host bridge (bus 0, device 0, function 0): its whole configuration
 * space, read only, for route M's Phase 0. Its id says which chipset
 * decides whether the shadowed video BIOS at C0000h can be written, and
 * where its shadow controls live (Intel's PAM registers at 59h-5Fh or
 * 90h-96h, depending on the generation).
 */
#define V9X_HOST_BRIDGE_CONFIG 0x80000000ul
#define V9X_CONFIG_BYTES       0x100ul

static void v9x_dump_host_bridge(void)
{
    char key[8];
    DWORD offset;

    for (offset = 0ul; offset < V9X_CONFIG_BYTES; offset += 4ul) {
        key[0] = 'C';
        v9x_hex(key + 1, offset, 2);
        key[3] = '\0';
        v9x_key("HostBridge", key,
                v9x_config_read(V9X_HOST_BRIDGE_CONFIG, offset));
    }
}

void __stdcall V9xRv515MmioEntry(void)
{
    DWORD config;
    DWORD crtc;
    DWORD scan_seconds;
    int with_mc;

    with_mc = v9x_switch("/mc");
    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_RVMM_PATH);
    v9x_text("Report", "Tool", "V9XRVMM");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access",
             with_mc ? "mmio-read-plus-mc-index" : "mmio-read-only");
    if (v9x_switch("/rom")) {
        v9x_dump_rom();
        v9x_dump_host_bridge();
    }

    config = v9x_find_device();
    if (config == 0ul) {
        v9x_text("Report", "Result", "NO-RV515");
        WritePrivateProfileStringA(0, 0, 0, V9X_RVMM_PATH);
        ExitProcess(1u);
    }
    v9x_key("Report", "Config", config);
    v9x_key("Report", "Id", v9x_config_read(config, 0x00ul));
    v9x_key("Report", "CommandStatus", v9x_config_read(config, 0x04ul));
    v9x_key("Report", "ClassRevision", v9x_config_read(config, 0x08ul));
    v9x_key("Report", "Bar0", v9x_config_read(config, 0x10ul));
    v9x_key("Report", "Bar1", v9x_config_read(config, 0x14ul));
    v9x_key("Report", "Bar2", v9x_config_read(config, 0x18ul));
    v9x_key("Report", "Bar3", v9x_config_read(config, 0x1cul));
    v9x_key("Report", "Bar4", v9x_config_read(config, 0x20ul));
    v9x_key("Report", "Bar5", v9x_config_read(config, 0x24ul));
    v9x_key("Report", "Subsystem", v9x_config_read(config, 0x2cul));
    v9x_key("Report", "RomBase", v9x_config_read(config, 0x30ul));

    v9x_request.config = config;
    scan_seconds = v9x_switch_number("/scan:");
    if (scan_seconds != 0ul) {
        v9x_text("Report", "Mode", "scan");
        if (!v9x_scan(scan_seconds)) {
            if (v9x_scan_counts.samples == 0ul) {
                v9x_key("Report", "Status", v9x_result.status);
                v9x_text("Report", "Result", "SCAN-NO-SAMPLES");
            }
            WritePrivateProfileStringA(0, 0, 0, V9X_RVMM_PATH);
            ExitProcess(3u);
        }
        v9x_text("Report", "Result", "SCAN-COMPLETE");
        WritePrivateProfileStringA(0, 0, 0, V9X_RVMM_PATH);
        ExitProcess(0u);
    }
    v9x_request_build();
    if (with_mc) {
        v9x_request_mc();
    }
    if (!v9x_capture()) {
        v9x_key("Report", "Status", v9x_result.status);
        v9x_key("Report", "MemSize", v9x_result.memsize);
        v9x_key("Report", "RefusedOffset", v9x_result.refused_offset);
        WritePrivateProfileStringA(0, 0, 0, V9X_RVMM_PATH);
        ExitProcess(2u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "MemSize", v9x_result.memsize);
    v9x_key("Report", "Bar2High", v9x_result.bar2_high);
    v9x_number("Report", "Accepted", v9x_result.accepted);
    v9x_publish_mmio();
    v9x_decode_global();
    if ((v9x_result.status & V9X_ST_MC_TAKEN) != 0ul) {
        v9x_publish_mc();
    }
    for (crtc = 0ul; crtc < V9X_RV_CRTC_COUNT; ++crtc) {
        v9x_decode_crtc(crtc);
    }
    v9x_text("Report", "Result", "COMPLETE");
    WritePrivateProfileStringA(0, 0, 0, V9X_RVMM_PATH);
    ExitProcess(0u);
}
