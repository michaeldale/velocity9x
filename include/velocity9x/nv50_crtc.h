/*
 * The GT218's display start, as the VGA CRTC emulation takes it in the
 * modes the VBE sets. Pure arithmetic, shared by the HAL (eng_nv50.c) and
 * the host tests.
 *
 * The VBE's mode leaves the head scanning out through the VGA emulation,
 * not an EVO channel: MEASURED on W9QI0DAD (V9XN5MM /startmove and
 * /starthigh, 2026-11-16, picture captured by OBS) - CR0C/CR0D = 2000h
 * moved the desktop 16 rows at a 2048-byte pitch (the unit is a dword),
 * and CR35 = 01h moved it 128 rows (256 KiB). The register layout is the
 * card's own VBIOS's (VBE 4F07, BL=02h, at C000:6ACE; writer C000:5326):
 * dword bits 15:0 in CR0C (high byte) and CR0D (low byte), 23:16 in CR35,
 * 29:24 in CR34 bits 5:0, with the extended registers unlocked by CR3F =
 * 57h and the old CR3F written back after. RIVA's CR19 and lock CR1F do
 * nothing on this chip (read 0, the picture did not move).
 */
#ifndef VELOCITY9X_NV50_CRTC_H
#define VELOCITY9X_NV50_CRTC_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"

#define V9X_NV50_CR_START_HIGH   0x0cu
#define V9X_NV50_CR_START_LOW    0x0du
#define V9X_NV50_CR_START_TOP    0x34u
#define V9X_NV50_CR_START_MID    0x35u
#define V9X_NV50_CR_LOCK         0x3fu
#define V9X_NV50_CR_UNLOCK       0x57u
/* CR34's start bits; the VBIOS keeps bits 7:6 clear. */
#define V9X_NV50_CR34_START_MASK 0x3fu
/* 30 bits of dwords. */
#define V9X_NV50_CRTC_START_LIMIT 0x40000000ul

struct v9x_nv50_crtc_start {
    v9x_u8 cr0c;
    v9x_u8 cr0d;
    v9x_u8 cr35;
    v9x_u8 cr34;
};

/*
 * The four registers for a scanout at byte_offset into video memory.
 * Refused: a null start, an offset not on a dword (the attribute
 * controller's pan register, index 33h in the VBIOS, is not used), or
 * one at or past vram_bytes.
 */
v9x_status v9x_nv50_build_crtc_start(v9x_u32 byte_offset, v9x_u32 vram_bytes,
                                     struct v9x_nv50_crtc_start *start);

/*
 * The frame a head really draws, for the end of a flip. The VGA status
 * port's retrace bit is no measure of it: MEASURED on M-AM8SGR's 9500 GT
 * at 1280x1024 (2026-12-30), the bit is set from line 1023 to 1026 of the
 * head's own counter in every frame, while that counter's visible lines
 * run from 40 to 1063. The emulation compares the VGA's line number with
 * a counter that starts at the sync, so its retrace is over with some 40
 * lines still to draw, and a page given back then is cleared on screen
 * (GitHub 100: a black strip at the bottom).
 *
 * The counter is nouveau's nv50_head_rgpos; the timing words are the ones
 * nv50_head_state reads, the vertical part in the high half. A visible
 * line is past blank_end and not past blank_start.
 */
#define V9X_NV50_HEAD_COUNT           2ul
#define V9X_NV50_HEAD_LINE(head)      (0x616340ul + (head) * 0x800ul)
#define V9X_NV50_HEAD_LINE_MASK       0xfffful
#define V9X_NV50_HEAD_BLANK_END(head)   (0x610ae8ul + (head) * 0x540ul)
#define V9X_NV50_HEAD_BLANK_START(head) (0x610af0ul + (head) * 0x540ul)
#define V9X_NV50_HEAD_TOTAL(head)       (0x610af8ul + (head) * 0x540ul)

#define V9X_NV50_LINE_VISIBLE 0ul
#define V9X_NV50_LINE_BLANK   1ul
/* The words do not describe a running head: ask the VGA port instead. */
#define V9X_NV50_LINE_UNKNOWN 2ul

/* Which of the three a head is at, from its words as read. */
v9x_u32 v9x_nv50_head_line_state(v9x_u32 blank_end, v9x_u32 blank_start,
                                 v9x_u32 total, v9x_u32 line);

#endif
