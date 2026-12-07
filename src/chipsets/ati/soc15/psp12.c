/*
 * The Cezanne's PSP: ring frames, command buffers and the firmware
 * payloads it loads (psp12.h).
 *
 * Pure: no register or memory access beyond the caller's buffers. The
 * layouts are V9XRNPS's (tools\diag\renoir_psp_ring.asm, PS_Submit,
 * PS_Setup_Tmr, PS_Load_Gfx), which the PSP accepted on M-VEYK4N, and the
 * payload cuts are its Win32 side's (renoir_psp_ring_win32.c,
 * v9x_build_gfx); tests\host\test_psp12.c holds both to what loaded
 * (docs\decisions\2026-12-06-cezanne-psp-ring.md).
 */
#include "velocity9x/psp12.h"

/* common_firmware_header (amdgpu_ucode.h), byte offsets. */
#define V9X_FW_SIZE_BYTES       0x00ul
#define V9X_FW_HEADER_VERSION   0x08ul   /* major 15:0, minor 31:16 */
#define V9X_FW_UCODE_BYTES      0x14ul
#define V9X_FW_ARRAY_OFFSET     0x18ul
#define V9X_FW_COMMON_BYTES     0x20ul

/* gfx_firmware_header_v1_0: the MEC's jump table, in dwords from the
 * array's start. */
#define V9X_FW_JT_OFFSET        0x24ul
#define V9X_FW_JT_SIZE          0x28ul
#define V9X_FW_GFX_BYTES        0x2cul

/* rlc_firmware_header_v2_1's restore lists (v2_0 ends at 68h). */
#define V9X_FW_RLC_CNTL_SIZE    0x74ul
#define V9X_FW_RLC_CNTL_OFFSET  0x78ul
#define V9X_FW_RLC_GPM_SIZE     0x84ul
#define V9X_FW_RLC_GPM_OFFSET   0x88ul
#define V9X_FW_RLC_SRM_SIZE     0x94ul
#define V9X_FW_RLC_SRM_OFFSET   0x98ul
#define V9X_FW_RLC_V21_BYTES    0x9cul
#define V9X_FW_RLC_MAJOR        2ul
#define V9X_FW_RLC_MINOR_MIN    1ul

/* An FB_LOCATION_BASE / FB_OFFSET field is 24 bits of 16 MiB units. */
#define V9X_FB_FIELD_MASK       0x00fffffful
#define V9X_FB_UNIT_SHIFT       24
#define V9X_FB_HIGH_SHIFT       8

/* A header dword of IMAGE at byte OFFSET (inside the header, checked by
 * the caller). */
static v9x_u32 v9x_psp12_field(const struct v9x_psp12_image *image,
                               v9x_u32 offset)
{
    return image->dwords[offset / 4ul];
}

/* Nonzero when IMAGE is at least MIN_BYTES and its size_bytes is its
 * length: a truncated or mismatched array is refused before any field is
 * trusted. */
static int v9x_psp12_image_ok(const struct v9x_psp12_image *image,
                              v9x_u32 min_bytes)
{
    if (image->dwords == 0 || image->count > 0x3ffffffful) {
        return 0;
    }
    if (image->count * 4ul < min_bytes) {
        return 0;
    }
    return v9x_psp12_field(image, V9X_FW_SIZE_BYTES) == image->count * 4ul;
}

/* One entry: BYTES of IMAGE from byte OFFSET. Both whole dwords, nonzero,
 * and inside the image; the comparisons are arranged not to overflow. */
static int v9x_psp12_cut(const struct v9x_psp12_image *image, v9x_u32 type,
                         v9x_u32 offset, v9x_u32 bytes,
                         struct v9x_psp12_fw *entry)
{
    v9x_u32 total;

    total = image->count * 4ul;
    if (bytes == 0ul || (bytes & 3ul) != 0ul || (offset & 3ul) != 0ul ||
        offset > total || bytes > total - offset) {
        return 0;
    }

    entry->type = type;
    entry->payload = image->dwords + offset / 4ul;
    entry->bytes = bytes;
    return 1;
}

/* The common case, amdgpu_ucode_init_single_fw for PSP loading:
 * ucode_size_bytes from ucode_array_offset_bytes. */
static int v9x_psp12_cut_plain(const struct v9x_psp12_image *image,
                               v9x_u32 type, struct v9x_psp12_fw *entry)
{
    if (!v9x_psp12_image_ok(image, V9X_FW_COMMON_BYTES)) {
        return 0;
    }

    return v9x_psp12_cut(image, type,
                         v9x_psp12_field(image, V9X_FW_ARRAY_OFFSET),
                         v9x_psp12_field(image, V9X_FW_UCODE_BYTES), entry);
}

/* The MEC: the image without its jump table, then the table alone
 * (jt_size dwords from jt_offset dwords into the array). */
static int v9x_psp12_cut_mec(const struct v9x_psp12_image *image,
                             struct v9x_psp12_fw *entries)
{
    v9x_u32 array;
    v9x_u32 ucode;
    v9x_u32 jt_offset;
    v9x_u32 jt_size;

    if (!v9x_psp12_image_ok(image, V9X_FW_GFX_BYTES)) {
        return 0;
    }

    array = v9x_psp12_field(image, V9X_FW_ARRAY_OFFSET);
    ucode = v9x_psp12_field(image, V9X_FW_UCODE_BYTES);
    jt_offset = v9x_psp12_field(image, V9X_FW_JT_OFFSET);
    jt_size = v9x_psp12_field(image, V9X_FW_JT_SIZE);
    if (jt_size == 0ul || jt_size >= ucode / 4ul ||
        jt_offset > (ucode / 4ul) - jt_size) {
        return 0;
    }

    return v9x_psp12_cut(image, V9X_PSP12_FW_CP_MEC, array,
                         ucode - jt_size * 4ul, &entries[0]) &&
        v9x_psp12_cut(image, V9X_PSP12_FW_CP_MEC_ME1,
                      array + jt_offset * 4ul, jt_size * 4ul, &entries[1]);
}

/* The RLC: a v2.1 header carries the three restore lists, loaded before
 * RLC_G in AMDGPU_UCODE_ID order (CNTL, GPM, SRM). */
static int v9x_psp12_cut_rlc(const struct v9x_psp12_image *image,
                             struct v9x_psp12_fw *entries)
{
    v9x_u32 version;

    if (!v9x_psp12_image_ok(image, V9X_FW_RLC_V21_BYTES)) {
        return 0;
    }

    version = v9x_psp12_field(image, V9X_FW_HEADER_VERSION);
    if ((version & 0xfffful) != V9X_FW_RLC_MAJOR ||
        (version >> 16) < V9X_FW_RLC_MINOR_MIN) {
        return 0;
    }

    return v9x_psp12_cut(image, V9X_PSP12_FW_RLC_SRM_CNTL,
                         v9x_psp12_field(image, V9X_FW_RLC_CNTL_OFFSET),
                         v9x_psp12_field(image, V9X_FW_RLC_CNTL_SIZE),
                         &entries[0]) &&
        v9x_psp12_cut(image, V9X_PSP12_FW_RLC_GPM_MEM,
                      v9x_psp12_field(image, V9X_FW_RLC_GPM_OFFSET),
                      v9x_psp12_field(image, V9X_FW_RLC_GPM_SIZE),
                      &entries[1]) &&
        v9x_psp12_cut(image, V9X_PSP12_FW_RLC_SRM_MEM,
                      v9x_psp12_field(image, V9X_FW_RLC_SRM_OFFSET),
                      v9x_psp12_field(image, V9X_FW_RLC_SRM_SIZE),
                      &entries[2]) &&
        v9x_psp12_cut_plain(image, V9X_PSP12_FW_RLC_G, &entries[3]);
}

/* psp_load_non_psp_fw's order for GC 9.3 and SDMA 4.1, the order that
 * loaded at boots 63 and 64: SDMA0, CE, PFP, ME, MEC, its jump table, the
 * three restore lists, RLC_G. GC 9.3 has no MEC2. */
unsigned int v9x_psp12_load_list(const struct v9x_psp12_image *images,
                                 struct v9x_psp12_fw *entries)
{
    if (!v9x_psp12_cut_plain(&images[V9X_PSP12_IMAGE_SDMA],
                             V9X_PSP12_FW_SDMA0, &entries[0]) ||
        !v9x_psp12_cut_plain(&images[V9X_PSP12_IMAGE_CE],
                             V9X_PSP12_FW_CP_CE, &entries[1]) ||
        !v9x_psp12_cut_plain(&images[V9X_PSP12_IMAGE_PFP],
                             V9X_PSP12_FW_CP_PFP, &entries[2]) ||
        !v9x_psp12_cut_plain(&images[V9X_PSP12_IMAGE_ME],
                             V9X_PSP12_FW_CP_ME, &entries[3]) ||
        !v9x_psp12_cut_mec(&images[V9X_PSP12_IMAGE_MEC], &entries[4]) ||
        !v9x_psp12_cut_rlc(&images[V9X_PSP12_IMAGE_RLC], &entries[6])) {
        return 0u;
    }

    return V9X_PSP12_LOAD_COUNT;
}

int v9x_psp12_ctrl_ok(v9x_u32 value)
{
    return (value & V9X_PSP12_CTRL_RESPONSE_MASK) == V9X_PSP12_CTRL_RESPONSE;
}

v9x_u32 v9x_psp12_next_wptr(v9x_u32 wptr)
{
    return (wptr + V9X_PSP12_FRAME_DWORDS) & (V9X_PSP12_RING_DWORDS - 1ul);
}

/* psp_ring_cmd_submit: the command buffer's and the fence's addresses
 * and the fence value; cmd_buf_size and the rest stay 0, as the probe
 * left them. */
void v9x_psp12_frame(v9x_u32 *frame, const struct v9x_soc15_addr *cmd,
                     const struct v9x_soc15_addr *fence,
                     v9x_u32 fence_value)
{
    unsigned int index;

    for (index = 0u; index < V9X_PSP12_FRAME_DWORDS; ++index) {
        frame[index] = 0ul;
    }

    frame[V9X_PSP12_FRAME_CMD_LO] = cmd->lo;
    frame[V9X_PSP12_FRAME_CMD_HI] = cmd->hi;
    frame[V9X_PSP12_FRAME_FENCE_LO] = fence->lo;
    frame[V9X_PSP12_FRAME_FENCE_HI] = fence->hi;
    frame[V9X_PSP12_FRAME_FENCE_VALUE] = fence_value;
}

/* psp_cmd_submit_buf's memset, then cmd_id. */
static void v9x_psp12_cmd_begin(v9x_u32 *cmd, v9x_u32 id)
{
    unsigned int index;

    for (index = 0u; index < V9X_PSP12_CMD_DWORDS; ++index) {
        cmd[index] = 0ul;
    }

    cmd[V9X_PSP12_CMD_ID] = id;
}

/* psp_prep_tmr_cmd_buf: the TMR's GPU address and size, virt_phy_addr,
 * and its system physical address. */
void v9x_psp12_cmd_setup_tmr(v9x_u32 *cmd, const struct v9x_soc15_addr *tmr,
                             const struct v9x_soc15_addr *tmr_system)
{
    v9x_psp12_cmd_begin(cmd, V9X_PSP12_GFX_SETUP_TMR);
    cmd[V9X_PSP12_CMD_FIELDS + 0u] = tmr->lo;
    cmd[V9X_PSP12_CMD_FIELDS + 1u] = tmr->hi;
    cmd[V9X_PSP12_CMD_FIELDS + 2u] = V9X_PSP12_TMR_BYTES;
    cmd[V9X_PSP12_CMD_FIELDS + 3u] = V9X_PSP12_TMR_VIRT_PHY_ADDR;
    cmd[V9X_PSP12_CMD_FIELDS + 4u] = tmr_system->lo;
    cmd[V9X_PSP12_CMD_FIELDS + 5u] = tmr_system->hi;
}

/* psp_prep_load_ip_fw_cmd_buf: the payload's GPU address, size, type. */
void v9x_psp12_cmd_load_ip_fw(v9x_u32 *cmd, const struct v9x_soc15_addr *fw,
                              v9x_u32 bytes, v9x_u32 type)
{
    v9x_psp12_cmd_begin(cmd, V9X_PSP12_GFX_LOAD_IP_FW);
    cmd[V9X_PSP12_CMD_FIELDS + 0u] = fw->lo;
    cmd[V9X_PSP12_CMD_FIELDS + 1u] = fw->hi;
    cmd[V9X_PSP12_CMD_FIELDS + 2u] = bytes;
    cmd[V9X_PSP12_CMD_FIELDS + 3u] = type;
}

/* FIELD << 24 plus OFFSET, carried into the high half. */
static void v9x_soc15_units_plus(v9x_u32 field, v9x_u32 offset,
                                 struct v9x_soc15_addr *out)
{
    v9x_u32 base;

    field &= V9X_FB_FIELD_MASK;
    base = field << V9X_FB_UNIT_SHIFT;
    out->lo = base + offset;
    out->hi = (field >> V9X_FB_HIGH_SHIFT) + (out->lo < base ? 1ul : 0ul);
}

/* The carve-out's GPU address: the context-0-off system aperture maps it
 * at MC_VM_FB_LOCATION_BASE (F4_0000_0000 on M-VEYK4N, F400h). */
void v9x_soc15_vram_mc(v9x_u32 fb_location_base, v9x_u32 offset,
                       struct v9x_soc15_addr *out)
{
    v9x_soc15_units_plus(fb_location_base, offset, out);
}

/* amdgpu_gmc_vram_mc2pa: MC_VM_FB_OFFSET << 24 plus the offset
 * (7_F000_0000 on M-VEYK4N, FB_OFFSET 7F0h). */
void v9x_soc15_vram_pa(v9x_u32 fb_offset, v9x_u32 offset,
                       struct v9x_soc15_addr *out)
{
    v9x_soc15_units_plus(fb_offset, offset, out);
}
