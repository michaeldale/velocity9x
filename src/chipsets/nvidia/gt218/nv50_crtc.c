#include "velocity9x/nv50_crtc.h"

/*
 * The VBIOS's own split (C000:5326): the dword address's low word to
 * CR0C (high byte) and CR0D (low byte), bits 23:16 to CR35, bits 29:24
 * to CR34 masked to 3Fh. A byte offset off a dword would need the
 * attribute controller's pan register as well; nothing DirectDraw flips
 * to is placed off a dword, so it is refused rather than rounded.
 */
v9x_status v9x_nv50_build_crtc_start(v9x_u32 byte_offset, v9x_u32 vram_bytes,
                                     struct v9x_nv50_crtc_start *start)
{
    v9x_u32 dwords = byte_offset >> 2;

    if (start == 0 || (byte_offset & 3ul) != 0ul ||
        byte_offset >= vram_bytes || dwords >= V9X_NV50_CRTC_START_LIMIT) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    start->cr0d = (v9x_u8)(dwords & 0xfful);
    start->cr0c = (v9x_u8)((dwords >> 8) & 0xfful);
    start->cr35 = (v9x_u8)((dwords >> 16) & 0xfful);
    start->cr34 = (v9x_u8)((dwords >> 24) & V9X_NV50_CR34_START_MASK);
    return V9X_STATUS_OK;
}

v9x_u32 v9x_nv50_head_line_state(v9x_u32 blank_end, v9x_u32 blank_start,
                                 v9x_u32 total, v9x_u32 line)
{
    /* No mode the VBE sets has fewer lines than 320x200's. The second head
     * of a card with one monitor holds a frame of five. */
    static const v9x_u32 lines_min = 200ul;
    v9x_u32 last_blank = blank_end >> 16;
    v9x_u32 last_visible = blank_start >> 16;
    v9x_u32 lines = total >> 16;

    line &= V9X_NV50_HEAD_LINE_MASK;
    if (last_visible <= last_blank || last_visible >= lines ||
        last_visible - last_blank < lines_min || line >= lines) {
        return V9X_NV50_LINE_UNKNOWN;
    }
    return line > last_blank && line <= last_visible ? V9X_NV50_LINE_VISIBLE
                                                     : V9X_NV50_LINE_BLANK;
}
