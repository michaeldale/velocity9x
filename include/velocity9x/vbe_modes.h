/*
 * Building the driver's runtime mode table from the family baseline and the
 * modes the video BIOS actually reports.
 *
 * Split out from both the ring-0 scan and the driver for the same reason
 * vbe_parse.c is: the BIOS call is mechanism and belongs where the mechanism
 * lives, but *which* of the modes it lists the driver should offer is judgement,
 * and judgement is worth testing on the host. The mini-VDD applies only the
 * cheapest admission rules it can at ring 0 - is the mode supported, is the
 * depth one of four - and hands everything else through its API for this file to
 * decide on.
 *
 * Nothing here calls the BIOS, allocates, or touches the OS.
 */
#ifndef VELOCITY9X_VBE_MODES_H
#define VELOCITY9X_VBE_MODES_H

#include "velocity9x/types.h"
#include "velocity9x/vbe_parse.h"
/* V9X_HW16_MODE. Plain C types and no <windows.h>, so it costs the host suite
 * nothing - and sharing the row type avoids a third representation of a mode
 * alongside the family tables and the DirectDraw block. */
#include "velocity9x/hw16.h"
/* V9X_D3D_STATE_*: the automatic 16 bpp layout is decided against what
 * Direct3D resolved to. Plain constants, no OS dependency. */
#include "velocity9x/d3dmode.h"

/*
 * Rows the runtime table can hold. 64 is well past what any BIOS this project
 * has met reports as drivable, and bounds the driver's DGROUP cost: 64 rows is
 * 896 bytes of V9X_HW16_MODE plus 768 bytes of masks.
 */
#define V9X_MODE_TABLE_MAX ((v9x_u16)64u)

/* Widest geometry a table row may describe. The pitch field is 16-bit, and a
 * width beyond this cannot produce a usable one at 32 bpp. */
#define V9X_MODE_MAX_DIMENSION ((v9x_u16)4095u)

/* The channel layout for one row, as the 32-bit masks DirectDraw wants. All
 * three zero means palettized. */
struct v9x_mode_masks {
    v9x_u32 red;
    v9x_u32 green;
    v9x_u32 blue;
};

/*
 * What a 16 bpp desktop means: 5:6:5, or 5:5:5 with the top bit unused.
 *
 * The values are the numbers a user writes, and they are S3's numbers - their
 * ViRGE driver reads a `HighColor` key from SYSTEM.INI and treats 16 as
 * 5:6:5 and anything else non-zero as 5:5:5. Matching them means a machine
 * that already carries the setting for its old driver behaves the same way
 * under this one.
 *
 * 5:5:5 exists because the S3D triangle engine has no RGB565 destination
 * format and writes ZRGB1555 into any 16-bit target, so hardware Direct3D on
 * that silicon only puts its colours in the right channels when the desktop
 * is 5:5:5. Nothing else in this driver wants it - the software rasterizer
 * writes whatever the target declares, and 5:6:5 has the extra green.
 */
#define V9X_HIGHCOLOR_565 ((v9x_u16)16u)
#define V9X_HIGHCOLOR_555 ((v9x_u16)15u)
/* The key absent, or written as 0: let the driver decide, below. */
#define V9X_HIGHCOLOR_AUTO ((v9x_u16)0u)

/*
 * What the 16 bpp desktop should be, given the setting and what Direct3D
 * resolved to this boot.
 *
 * An explicit 15 or 16 is obeyed. Anything else - the key absent, zero, a
 * typo - is automatic, and automatic is 5:5:5 exactly when the resolved
 * Direct3D state is V9X_D3D_STATE_HARDWARE, because that state exists only on
 * S3D silicon and S3D silicon writes ZRGB1555 into every 16-bit target it
 * draws. Every other state - software, none, disabled, unimplemented - gets
 * 5:6:5, which has the extra green and is what the machine had before this.
 *
 * The chip's authority is already folded into the state by
 * v9x_d3d_mode_resolve, so this function does not consult the chip again: a
 * Trio64 with Direct3D=0 resolves to NONE and lands on 5:6:5 without this
 * file knowing what a Trio64 is.
 */
v9x_u16 V9X_LEAF_FAR v9x_highcolor_resolve(v9x_u16 setting, v9x_u16 d3d_state,
                              v9x_u16 engine_wants_555);

/*
 * The 5:5:5 VESA mode number paired with a 5:6:5 one, or zero when there is
 * no such pair.
 *
 * One function rather than two, because the mode number and the channel masks
 * are the same decision and must not be able to disagree: a row published as
 * 5:5:5 whose mode set programmed 5:6:5 would put every colour on screen
 * shifted by one bit with every HRESULT reporting success. A caller uses a
 * non-zero answer for both or neither.
 *
 * VESA defines these pairs and only these; a mode outside the table - 640x400
 * at 16 bpp, or anything a BIOS numbers itself above 0x11B - has no 15 bpp
 * sibling to offer and returns zero.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_mode_555(v9x_u16 vbe_mode);

/* One entry of the mini-VDD's scanned-mode cache: the BIOS mode number, and
 * what 4F01h said about it. */
struct v9x_vbe_scan_entry {
    v9x_u16 mode_number;
    struct v9x_vbe_mode_summary summary;
};

/*
 * The 15 bpp mode to program for a 5:6:5 one, or zero when there is none.
 *
 * The VESA pair when v9x_vbe_mode_555 knows one. Otherwise the scan decides:
 * a BIOS that numbers its own modes - the Rage XL's 0x0224 is 512x384x16 and
 * 0x0223 its 5:5:5 twin - lists the sibling, and it is taken when the scan
 * also lists vbe_mode as 5:6:5 and the twin matches it in width, height and
 * stride, is 5:5:5 in two bytes a pixel, and has a linear framebuffer. The
 * same both-or-neither rule as v9x_vbe_mode_555 applies to its answer.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_sibling_555(v9x_u16 vbe_mode,
                            const struct v9x_vbe_scan_entry *entries,
                            v9x_u16 count);

/* The 5:5:5 masks, for a row whose mode number has a sibling. */
void V9X_LEAF_FAR v9x_mode_masks_555(struct v9x_mode_masks *out);

/*
 * Why a scanned record was refused admission - or that it was not.
 *
 * The values exist so the guest inventory can say *why* a BIOS record is
 * absent rather than leaving it to be rediscovered with a debugger. The first
 * block mirrors v9x_vbe_scan_accept's rules in the order it applies them; the
 * last three are outcomes only v9x_vbe_build_mode_table_ex can produce, since
 * a record is a duplicate or squeezed out only relative to a table.
 */
#define V9X_VBE_ADMIT_OK           ((v9x_u16)0u)
#define V9X_VBE_ADMIT_UNSUPPORTED  ((v9x_u16)1u)  /* absent, attr bit 0 clear,
                                                     or degenerate geometry */
#define V9X_VBE_ADMIT_NON_LINEAR   ((v9x_u16)2u)  /* no linear framebuffer */
#define V9X_VBE_ADMIT_MEMORY_MODEL ((v9x_u16)3u)  /* not packed/direct-colour */
#define V9X_VBE_ADMIT_PHYS_BASE    ((v9x_u16)4u)  /* aperture below 1 MiB */
#define V9X_VBE_ADMIT_DEPTH        ((v9x_u16)5u)  /* storage depth not 8/16/32 */
#define V9X_VBE_ADMIT_LAYOUT       ((v9x_u16)6u)  /* colour layout inexpressible */
#define V9X_VBE_ADMIT_STRIDE       ((v9x_u16)7u)  /* zero or short stride */
#define V9X_VBE_ADMIT_GEOMETRY     ((v9x_u16)8u)  /* beyond MAX_DIMENSION */
#define V9X_VBE_ADMIT_VRAM         ((v9x_u16)9u)  /* surface exceeds the card */
#define V9X_VBE_ADMIT_DUPLICATE    ((v9x_u16)10u) /* merged into an existing row */
#define V9X_VBE_ADMIT_TABLE_FULL   ((v9x_u16)11u) /* accepted, no room */
#define V9X_VBE_ADMIT_KNOWN_DEFECT ((v9x_u16)12u) /* family distrust refusal */
#define V9X_VBE_ADMIT_REASON_COUNT ((v9x_u16)13u)

/*
 * Admission flags: what the caller's family can vouch for that the BIOS
 * record cannot.
 *
 * APERTURE_KNOWN: the family finds its framebuffer itself (a read_aperture
 * hook) and enables linear addressing itself, so the record's linear
 * attribute and PhysBasePtr answer a question it never asks. The two rules
 * that exist to find the aperture are waived; every rule about the mode
 * itself - supported, memory model, depth, stride, geometry, VRAM, layout -
 * still applies. Motivated by the S3 BIOSes, which describe drivable modes
 * with neither (docs\decisions\2026-08-20-vbe-mode-inventory.md, "The filter
 * is right for tier-0 and wrong for a family with an aperture hook").
 */
#define V9X_VBE_ADMIT_FLAG_APERTURE_KNOWN ((v9x_u16)0x0001u)

/* VBE 1.2 is the first version whose ModeInfoBlock must be valid in every
 * field (VBE 1.2, 6.3: "Version 1.2 of the VBE requires that all fields of
 * the ModeInfoBlock contain valid data"); 2.0 adds the linear framebuffer. */
#define V9X_VBE_VERSION_1_2 ((v9x_u16)0x0102u)
#define V9X_VBE_VERSION_2_0 ((v9x_u16)0x0200u)

/*
 * Whether a controller of this VBE version may feed the runtime mode scan.
 *
 * 2.0 and later always. 1.2 only for a family with APERTURE_KNOWN: a 1.2
 * BIOS has no linear framebuffer, so its records can only tell such a family
 * which modes the card has, and that is exactly what it needs - every
 * Trio64 and Trio64V+ BIOS measured is VBE 1.2, and without its scan a
 * baseline row the BIOS lacks is offered and then refused at 4F02h
 * (docs\decisions\2026-11-01-trio64-vbe12-mode-query.md). A tier-0 family
 * keeps refusing 1.x, as it always has. Below 1.2 the record is not
 * required to be complete, so it is refused for everyone.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_controller_scan_usable(v9x_u16 version, v9x_u16 admit_flags);

/*
 * Whether rows a controller of this version lists, and the family table
 * does not, may be added to it.
 *
 * 2.0 and later, as before. A 1.x scan may only correct and hide the family's
 * own rows: on 86Box's Trio64 ROM (VBE 1.2, 4 MiB) it would otherwise add
 * 1600x1200x8 (0x120), which that BIOS sets interlaced. Which added modes a
 * chip can drive non-interlaced is not yet measured
 * (docs\decisions\2026-11-01-trio64-vbe12-mode-query.md).
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_scan_may_append(v9x_u16 version);

/*
 * A family's distrust predicate: V9X_TRUE refuses a record the generic rules
 * accepted, with the known-defect reason. It may only refuse - a predicate
 * cannot admit what the generic rules rejected, so a family cannot use it to
 * widen policy. It exists for BIOS defect classes a family knows about (the
 * S3 360-wide FIFO fetch defect is the motivating case); it is not a place
 * for geometry rules in general. Null means no predicate.
 *
 * A 16-bit family that compiles vbe_modes.c into LEAFCODE (the ati family
 * since 2026-12-08) must pass null: a predicate in _TEXT is a near pointer,
 * and calling it from LEAFCODE jumps into the wrong segment (leaf16.h).
 * modes16.c, the only 16-bit caller, passes null.
 */
typedef v9x_u16 (*v9x_vbe_distrust_fn)(const struct v9x_vbe_scan_entry *entry);

/* Per-row publication byte. A row with the PUBLISHED bit clear stays in
 * storage but is offered to nothing: ValidateMode fails it, mode selection
 * skips it, DirectDraw never lists it, and the inventory reports it as hidden
 * with the reason bits below. Scan-contradicted is the only hide reason this
 * project defines. */
#define V9X_MODE_PUB_PUBLISHED ((v9x_u8)0x01u)
#define V9X_MODE_PUB_HIDE_SCAN ((v9x_u8)0x02u)

/*
 * The English (logical-inch) GDIINFO dimensions for a width.
 *
 * low = ceil(width * 254 / 640), high = low / 2. This is the formula the
 * hand-written family tables were already following: it reproduces 254 at 640,
 * 318 at 800 and 407 at 1024, and gives 508 at 1280. The rounding is upward
 * rather than to nearest, which is the only thing that produces 407 rather
 * than 406 at 1024.
 */
void V9X_LEAF_FAR v9x_mode_english(v9x_u16 width, short *low, short *high);

/*
 * The scan-out stride for a mode whose packed pitch is a power of two: that
 * pitch plus 64 bytes, and any other pitch unchanged.
 *
 * Measured on the GMA 950 (2026-09-25): at 1024x576x16 the colour and depth
 * surfaces' shared 2048-byte pitch made each pixel several times dearer to
 * draw than at 640x480's 1280, and padding the depth pitch alone to 2112 cut
 * the cost by a third. A family opts in through V9X_HW16_OPS; nothing here
 * decides which chip wants it. 16 bpp only and 1024 bytes up, because that is
 * the one depth and range measured; 64 is Mesa's linear-surface granule and
 * the multiple Gen3's plane stride register holds.
 */
v9x_u16 V9X_LEAF_FAR v9x_mode_pitch_unaliased(v9x_u16 bits_per_pixel, v9x_u16 pitch);

/*
 * The scan-out stride rounded up to a multiple of 256 bytes, for a display
 * engine that fetches a linear surface in 256-byte rows.
 *
 * Measured on the Cezanne's DCN 2.1 under ReBIOS (M-VEYK4N, 2026-12-18,
 * docs\decisions\2026-12-18-cezanne-scanout-pitch-256.md): the two modes
 * whose BIOS pitch is not a multiple of 256 (800x600x16 at 1664, 1600x1200x16
 * at 3200) sheared on the monitor while the frame buffer held the right
 * picture at the pitch HUBP0 was programmed with; 800x600x32 at 3328 did not.
 * A chip opts in through its device row.
 *
 * 8, 16 and 32 bpp only, so the result stays a whole number of pixels for
 * 4F06h; any other depth, and a pitch the rounding would carry past 16
 * bits, is returned unchanged.
 */
v9x_u16 V9X_LEAF_FAR v9x_mode_pitch_round_256(v9x_u16 bits_per_pixel, v9x_u16 pitch);

/*
 * The scan-out stride a mode row gets, from the chip's rule (its device
 * row's packed_pitch) and the family's unalias_pitch flag:
 * V9X_HW16_PITCH_ROUND_256 rounds to 256 bytes in any family; any other
 * non-zero rule keeps the BIOS's pitch; rule 0 takes the family's
 * unaliased stride when the family sets the flag, else keeps the pitch.
 */
v9x_u16 V9X_LEAF_FAR v9x_mode_pitch_by_rule(v9x_u16 rule, v9x_u16 family_unalias,
                                            v9x_u16 bits_per_pixel, v9x_u16 pitch);

/* v9x_mode_pitch_by_rule over count rows in place; in LEAFCODE so the
 * 16-bit driver's _TEXT carries one call. */
void V9X_LEAF_FAR v9x_mode_rows_pitch_by_rule(V9X_HW16_MODE *rows, v9x_u16 count,
                                              v9x_u16 rule, v9x_u16 family_unalias);

/*
 * The smallest framebuffer mapping that every row of a mode table fits in:
 * the largest pitch * height, rounded up to the 64 KiB DPMI page granule.
 * 0 for an empty table.
 *
 * Every row, not the active one: the screen selector outlives a mode switch
 * (enable16.c keeps and reuses it), so a mapping sized for 640x480x8 would be
 * reused unchanged for 1024x768x32 and fault.
 */
v9x_u32 V9X_LEAF_FAR v9x_vbe_map_floor_bytes(const V9X_HW16_MODE *table, v9x_u16 count);

/*
 * The next, smaller framebuffer mapping to ask the DPMI host for after it
 * refused tried_bytes: half of it, or floor_bytes once half would no longer
 * cover the floor, or 0 when nothing smaller than tried_bytes covers it.
 *
 * Halving rather than going straight to the floor keeps as much off-screen
 * heap as the host will allow; the floor keeps every mode reachable. Issue 13
 * (HD 3000 laptop, 2026-10-22): the host refused the tier-0 family's 16 MiB
 * mapping, and no mode on that machine needs more than about 4 MiB.
 */
v9x_u32 V9X_LEAF_FAR v9x_vbe_map_retry_bytes(v9x_u32 tried_bytes, v9x_u32 floor_bytes);

/*
 * Is this scanned mode one the driver can put in its table?
 *
 * Stricter than v9x_vbe_mode_summary_is_drivable, which asks only whether a
 * mode could be driven at all. On top of that:
 *
 *   - the storage depth must be 8, 16 or 32. A BIOS listing 15-bpp modes is
 *     ordinary and none of them can be laid out; 24 bpp divides into whole
 *     bytes and is refused anyway, because nothing in display16 has ever drawn
 *     one and offering a mode the blitters cannot draw is worse than not
 *     offering it.
 *   - the effective stride - the VBE 3.0 linear one where reported, otherwise
 *     BytesPerScanLine - must be non-zero and fit the 16-bit pitch field.
 *   - the whole visible surface must fit the card's memory. vram_bytes of 0
 *     means unknown and skips that test; a real figure is what keeps
 *     1024x768x24 off a 2 MiB card's list rather than on it and failing later.
 *   - geometry within V9X_MODE_MAX_DIMENSION.
 *   - the channel layout must be expressible (v9x_vbe_masks_to_bits).
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_scan_accept(const struct v9x_vbe_scan_entry *entry,
                            v9x_u32 vram_bytes);

/*
 * The same judgement as v9x_vbe_scan_accept, answered as a reason code:
 * V9X_VBE_ADMIT_OK, or the first rule the record failed. The two functions
 * apply one rule set - accept is admit == OK by definition - and the host
 * suite pins that equivalence.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_scan_admit(const struct v9x_vbe_scan_entry *entry,
                           v9x_u32 vram_bytes);

/*
 * v9x_vbe_scan_admit under the caller's V9X_VBE_ADMIT_FLAG_* set. Zero flags
 * is v9x_vbe_scan_admit exactly; the flags can only waive rules, never add
 * one, so a flagged answer is OK wherever the unflagged one is.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_scan_admit_flags(const struct v9x_vbe_scan_entry *entry,
                                 v9x_u32 vram_bytes, v9x_u16 admit_flags);

/*
 * Merge the family's baseline rows with the scanned ones into table/masks.
 * Returns the number of rows written; *dropped, when non-null, receives the
 * count of accepted scanned modes there was no room for.
 *
 * The baseline rows come first and in their original order, unchanged except
 * where the BIOS has something better to say about one. That order is load
 * bearing: table[0] is the mode Enable falls back to, and the 640x400 row's
 * position is what makes Doom95 work.
 *
 * A scanned mode whose (width, height, depth) matches a baseline row updates
 * that row in place - taking the BIOS's mode number, stride and masks - rather
 * than being appended as a duplicate. That is also what makes a stride
 * disagreement impossible by construction: the row now states the stride the
 * BIOS reports, so the check in v9x_vbe_mode_matches cannot fail on it.
 *
 * The rest are appended, ordered among themselves by depth, then width, then
 * height. Passing scanned_count = 0 is the non-scanning family case and yields
 * the baseline table exactly.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_build_mode_table(
    const V9X_HW16_MODE *baseline, v9x_u16 baseline_count,
    const struct v9x_vbe_scan_entry *scanned, v9x_u16 scanned_count,
    v9x_u32 vram_bytes,
    V9X_HW16_MODE *table, struct v9x_mode_masks *masks,
    v9x_u16 capacity, v9x_u16 *dropped);

/*
 * v9x_vbe_build_mode_table with the two additions Stage 2 needs and nothing
 * else changed: an optional family distrust predicate, applied after the
 * generic admission rules and before a record can touch the table, and an
 * optional per-reason rejection tally for the inventory -
 * reason_counts[V9X_VBE_ADMIT_REASON_COUNT], zeroed here, one increment per
 * scanned record (OK counts the admitted ones). admit_flags is passed to
 * v9x_vbe_scan_admit_flags for every record. The base function is exactly
 * this one with all three extras absent.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_build_mode_table_ex(
    const V9X_HW16_MODE *baseline, v9x_u16 baseline_count,
    const struct v9x_vbe_scan_entry *scanned, v9x_u16 scanned_count,
    v9x_u32 vram_bytes, v9x_u16 admit_flags, v9x_vbe_distrust_fn distrust,
    V9X_HW16_MODE *table, struct v9x_mode_masks *masks,
    v9x_u16 capacity, v9x_u16 *dropped, v9x_u16 *reason_counts);

/*
 * Publication flags for a built table: which rows may be offered.
 *
 * Fills publication[0..count) and returns the published count;
 * *first_published, when non-null, receives the index of the first published
 * row - the fallback row wherever the design says "baseline row zero".
 *
 * Every appended (dynamic) row is published: it exists because an admitted
 * scan record produced it. A baseline row - index below baseline_rows - is
 * hidden with V9X_MODE_PUB_HIDE_SCAN only when the caller vouches for the
 * scan (scan_trustworthy, meaning the full mode-list validity gate passed and
 * the cache is neither truncated nor overflowed), the scan is non-empty, and
 * no admitted scan record matches the row's (width, height, storage depth).
 * An untrustworthy, absent or empty scan publishes every row exactly as
 * today: an empty cache contradicts nothing.
 *
 * If hiding would leave nothing published - a defect, since a trustworthy
 * scan that admits nothing is contradictory - every row is published instead
 * and the caller's table stands whole.
 *
 * "Admitted" is judged under admit_flags, which must be the set the table
 * was built with: a record the build admitted cannot then fail to vouch for
 * the row it merged into.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_publish_rows(
    const V9X_HW16_MODE *table, v9x_u16 count, v9x_u16 baseline_rows,
    const struct v9x_vbe_scan_entry *scanned, v9x_u16 scanned_count,
    v9x_u32 vram_bytes, v9x_u16 admit_flags, v9x_u16 scan_trustworthy,
    v9x_u8 *publication, v9x_u16 *first_published);

/*
 * A row of 8 bpp whose vbe_mode has this bit is carried: its mode number is
 * the 16 bpp mode of the same size, set first, and the family then turns the
 * plane to 8 bpp indexed over the same pixels. The bit is above every VBE
 * mode number and is taken off before 4F02h. Such a row's pitch is half the
 * carrier's.
 */
#define V9X_MODE_CARRIED_8BPP ((v9x_u16)0x1000u)

/*
 * With it: a carried row smaller than its carrier, which is the 640x480
 * mode of 16 bpp and 1280 bytes a line. The family shows the row's pixels
 * over the whole of that mode's picture by the display engine's scaler.
 * Without the bit above: a 16 bpp row, smaller than the same carrier and on
 * its line, so that only the part shown changes.
 */
#define V9X_MODE_CARRIED_SMALL ((v9x_u16)0x2000u)

/*
 * 256-colour rows for a card whose BIOS has none (the t630's and other
 * recent Radeons', docs\issues\2026-12-31-no-256-colours-on-newer-
 * radeons.md): for each published 16 bpp row one of 8 bpp, carried, appended.
 * None at all when the table publishes an 8 bpp row of the BIOS's own.
 * Stops at capacity. Returns the new count.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_carried_rows(V9X_HW16_MODE *table,
                                          struct v9x_mode_masks *masks,
                                          v9x_u8 *publication, v9x_u16 count,
                                          v9x_u16 capacity);

/*
 * After them, 640x400, 320x240 and 320x200 at 8 bpp for a family whose
 * scaler can enlarge them (V9X_MODE_CARRIED_SMALL), packed. Only beside a
 * published carried 640x480 row of 640 bytes a line, and never a size the
 * table publishes already. Stops at capacity. Returns the new count.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_small_rows(V9X_HW16_MODE *table,
                                        struct v9x_mode_masks *masks,
                                        v9x_u8 *publication, v9x_u16 count,
                                        v9x_u16 capacity);

/*
 * The same sizes at 16 bpp, and 512x384 and 400x300, which games ask for
 * too: Assault Rigs' menus are 400x300 and it ends without it. Beside a
 * published 640x480 row of 16 bpp, never a size the table publishes at 16 bpp
 * already, each on the carrier's line. After the 8 bpp rows are made, which
 * would carry these otherwise. Stops at capacity. Returns the new count.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_small16_rows(V9X_HW16_MODE *table,
                                          struct v9x_mode_masks *masks,
                                          v9x_u8 *publication, v9x_u16 count,
                                          v9x_u16 capacity);

/* v9x_vbe_small_height for one of those. */
v9x_u16 V9X_LEAF_FAR v9x_vbe_small16_height(v9x_u16 width, v9x_u16 pitch,
                                            v9x_u32 visible_bytes);

/*
 * The geometry of the mode the BIOS sets for a row: the row's own, or its
 * carrier's, whose line is twice the row's in bytes, so the same in pixels,
 * and never shorter than 640 of them.
 */
void V9X_LEAF_FAR v9x_vbe_carrier_geometry(const V9X_HW16_MODE *row,
                                           v9x_u16 *width,
                                           v9x_u16 *height, v9x_u16 *bpp,
                                           v9x_u16 *pitch);

/* The height of the small row being shown, 0 for any other: WIDTH, PITCH and
 * the bytes the picture takes, as a 16-bit driver keeps them. */
v9x_u16 V9X_LEAF_FAR v9x_vbe_small_height(v9x_u16 width, v9x_u16 pitch,
                                          v9x_u32 visible_bytes);

/*
 * Rows at a built-in panel's own size, for a chip whose VBE has no mode
 * for it but which can scan a wider surface 1:1 over the timing the BIOS
 * already drives the panel with (the Mobility HD 4200: a 1366x768 panel,
 * a VBE that stops at 4:3, its scaler stretching 1024x768;
 * docs\decisions\2026-12-09-rs880-panel-native.md).
 *
 * For each published row at the panel's height and a smaller width - the
 * widest one, per depth - appends a published row of panel_width x
 * panel_height at that depth, carrying that row's VBE mode (the carrier
 * the family sets before it widens the scanout) and masks, with the pitch
 * rounded up to pitch_align bytes (a power of two) and the English sizes
 * recomputed. A depth that already has a row of the panel's size, or no
 * carrier, gets none. Stops at capacity. Returns the new count.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_panel_rows(V9X_HW16_MODE *table,
                                        struct v9x_mode_masks *masks,
                                        v9x_u8 *publication, v9x_u16 count,
                                        v9x_u16 capacity,
                                        v9x_u16 panel_width,
                                        v9x_u16 panel_height,
                                        v9x_u16 pitch_align);

/*
 * The display's own size, where it came from, and what the driver did
 * about it: V9XMODES.INI and V9XHW.INI Display= (step 2 of
 * docs\plans\display-native-modes.md). A report, never an action.
 */
#define V9X_DISPLAY_SOURCE_NONE   0u
#define V9X_DISPLAY_SOURCE_EDID   1u
#define V9X_DISPLAY_SOURCE_PANEL  2u

/* No size known. */
#define V9X_DISPLAY_UNKNOWN       0u
/* A VBE row has the size. */
#define V9X_DISPLAY_LISTED        1u
/* A panel row (v9x_vbe_panel_rows) has it: route P. */
#define V9X_DISPLAY_ROUTE_P       2u
/* A built-in panel whose size nothing publishes: route P is owed. */
#define V9X_DISPLAY_NEEDS_ROUTE_P 3u
/* Nothing publishes it and no panel is known: a monitor (route M) or a
 * panel the family cannot see, which the EDID alone cannot tell apart. */
#define V9X_DISPLAY_UNPUBLISHED   4u

/*
 * The size to report: the EDID's preferred size, else the panel's own
 * table (AtomBIOS LCD_Info, Intel's VBT). A size with either half zero
 * counts as none. Returns the source and writes the size, 0x0 for none.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_display_pick(v9x_u16 edid_width,
                                          v9x_u16 edid_height,
                                          v9x_u16 panel_width,
                                          v9x_u16 panel_height,
                                          v9x_u16 *width, v9x_u16 *height);

/*
 * What became of the picked size: panel_known when the family read a
 * panel table, listed_vbe when a published VBE row has the size,
 * listed_panel when a published panel row has it.
 */
v9x_u16 V9X_LEAF_FAR v9x_vbe_display_outcome(v9x_u16 source,
                                             v9x_u16 panel_known,
                                             v9x_u16 listed_vbe,
                                             v9x_u16 listed_panel);

#endif /* VELOCITY9X_VBE_MODES_H */
