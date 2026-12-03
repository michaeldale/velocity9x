/*
 * The ati family's write-combining fallback, in LEAFCODE (leaf16.h).
 *
 * When the MTRR plan over a row's mapping refuses for a reason the BIOS's
 * ranges caused, write-combine the mapping through PAT entry 4
 * (include\velocity9x\pat.h), as the vbe family, the HD 4600 and the Tesla
 * rows do. Field report V9X-5E7GFS (HD 5770 Juniper, 1.2.0): the BIOS
 * covers the 256 MiB BAR0 at D0000000 with an explicit UC pair, so the
 * plan refused with V9X_MTRR_ALREADY_COVERED (11) and the frame buffer
 * stayed uncached, every screen-shadow copy a single uncached store. By
 * the SDM's effective-type table (vol. 3, table 11-7) a PAT WC page is WC
 * inside an MTRR UC range, which is why this route works where the MTRR
 * one cannot.
 *
 * The whole mapping enable16.c hands in is typed: every ati row that
 * opts in to write-combining has checked its mapping lies inside its BAR
 * (V9X_HW16_WC_MAPPING, V9X_HW16_WC_BAR256), unlike the vbe family, which
 * cannot know its BAR and clamps to the video memory 4F00h reports. The
 * CP's ring window at BAR0 + 240 MiB is a separate mapping, which the
 * engine hooks hand to v9x_ati_write_combine_window_leaf below; under the
 * MTRR route V9X_HW16_WC_BAR256 covers it.
 *
 * ati_hw16.c's near stub is the hook: the device table's pointers are near
 * and cannot point across a segment, and the boot-record writer it is
 * handed is near too, so this body formats the record and the stub writes
 * it. Calls only runtime.asm's FAR entries (V9X_PAT_ROUTE_LEAF puts the
 * two PAT verbs in LEAFCODE for this family) and pat.c, which the family
 * compiles in LEAFCODE beside it.
 */
#include "velocity9x/leaf16.h"
#include "velocity9x/pat.h"

/* runtime.asm, the mini-VDD's PAT verbs. PASCAL, so the first argument is
 * the farthest on the stack. */
extern unsigned short __far __pascal V9xMiniPatInfo(
    unsigned long __far *low, unsigned long __far *high,
    unsigned short __far *flags);
extern unsigned short __far __pascal V9xMiniPatCover(
    unsigned long linear, unsigned long bytes, unsigned long old_high,
    unsigned long new_high, unsigned long __far *pages,
    unsigned long __far *back, unsigned short __far *why);

/* "ok pages=" or "why=" or "plan=", eight digits, " hi=", eight digits. */
static char v9x_ati_wc_text[32];

/* The MTRR reason the mapping's PAT cover was planned with, and whether
 * that cover took: the CP window follows the mapping's route. */
static unsigned short v9x_ati_wc_mtrr_reason;
static unsigned short v9x_ati_wc_mapping_on;
/* The CP window already covered, so the engine hook's repeated calls
 * (every DirectDraw open asks for the descriptor) cover it once. */
static unsigned long v9x_ati_wc_window_linear;

/* Eight uppercase hex digits at text + at; returns the new end. */
static unsigned short v9x_ati_wc_hex32(unsigned short at, unsigned long value)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned short shift;

    for (shift = 32u; shift != 0u; shift -= 4u) {
        v9x_ati_wc_text[at++] = digits[(unsigned short)(value >> (shift - 4u)) &
                                       0x0fu];
    }
    return at;
}

/* head, eight hex digits, " hi=", eight hex digits: vbe_hw16.c's PatWrite=
 * spelling, so the field reports read alike. */
static const char *v9x_ati_wc_record(const char *head, unsigned long first,
                                     unsigned long high)
{
    unsigned short at = 0u;

    while (*head != '\0') {
        v9x_ati_wc_text[at++] = *head++;
    }
    at = v9x_ati_wc_hex32(at, first);
    v9x_ati_wc_text[at++] = ' ';
    v9x_ati_wc_text[at++] = 'h';
    v9x_ati_wc_text[at++] = 'i';
    v9x_ati_wc_text[at++] = '=';
    at = v9x_ati_wc_hex32(at, high);
    v9x_ati_wc_text[at] = '\0';
    return v9x_ati_wc_text;
}

/*
 * Plan, then cover; returns the PatWrite= value. A refused plan records
 * its V9X_PAT_* reason (V9X_PAT_MTRR_ROUTE for an MTRR reason the BIOS's
 * ranges did not cause), a refused cover the mini-VDD's.
 */
const char * V9X_LEAF_FAR v9x_ati_write_combine_leaf(unsigned long linear,
                                                     unsigned long bytes,
                                                     unsigned short mtrr_reason)
{
    struct v9x_pat_plan plan;
    unsigned long low = 0ul;
    unsigned long high = 0ul;
    unsigned long pages = 0ul;
    unsigned long back = 0ul;
    unsigned short flags = 0u;
    unsigned short why = 0u;

    bytes &= ~(V9X_PAT_PAGE_BYTES - 1ul);
    (void)V9xMiniPatInfo(&low, &high, &flags);
    if (v9x_pat_plan_wc(mtrr_reason, flags, high, linear, bytes,
                        &plan) == V9X_FALSE) {
        return v9x_ati_wc_record("plan=", (unsigned long)plan.reason, high);
    }
    if (V9xMiniPatCover(linear, bytes, plan.old_high, plan.new_high,
                        &pages, &back, &why) == 0u) {
        return v9x_ati_wc_record("why=", (unsigned long)why, back);
    }
    v9x_ati_wc_mtrr_reason = mtrr_reason;
    v9x_ati_wc_mapping_on = 1u;
    return v9x_ati_wc_record("ok pages=", pages, back);
}

/*
 * The CP's window at BAR0 + 240 MiB (ring, vertex arena, shader copies),
 * which the mini-VDD maps apart from the frame buffer. Under the MTRR
 * route V9X_HW16_WC_BAR256 covers it; under this PAT route it stayed
 * uncached, every vertex and packet an uncached store. The 2026-11-18
 * GCN batch-cost record measured that window uncached against
 * write-combined on the Oland; the i5-4570's BIOS covers its 512 MiB at
 * E0000000 with a UC range, so its R7 250 took this route
 * (docs\decisions\2026-12-04-r7-250-cp-window-uncached.md).
 *
 * Only after the mapping's own cover took, with the same MTRR reason:
 * the route is the mapping's, not a second decision. Returns the pages
 * covered, 0 when the mapping is not on PAT or this window is already
 * covered, or the plan's (40000000h |) or the
 * mini-VDD's (80000000h |) reason.
 */
unsigned long V9X_LEAF_FAR v9x_ati_write_combine_window_leaf(
    unsigned long linear, unsigned long bytes)
{
    struct v9x_pat_plan plan;
    unsigned long low = 0ul;
    unsigned long high = 0ul;
    unsigned long pages = 0ul;
    unsigned long back = 0ul;
    unsigned short flags = 0u;
    unsigned short why = 0u;

    if (v9x_ati_wc_mapping_on == 0u || linear == 0ul ||
        linear == v9x_ati_wc_window_linear) {
        return 0ul;
    }
    bytes &= ~(V9X_PAT_PAGE_BYTES - 1ul);
    (void)V9xMiniPatInfo(&low, &high, &flags);
    if (v9x_pat_plan_wc(v9x_ati_wc_mtrr_reason, flags, high, linear, bytes,
                        &plan) == V9X_FALSE) {
        return 0x40000000ul | (unsigned long)plan.reason;
    }
    if (V9xMiniPatCover(linear, bytes, plan.old_high, plan.new_high,
                        &pages, &back, &why) == 0u) {
        return 0x80000000ul | (unsigned long)why;
    }
    v9x_ati_wc_window_linear = linear;
    return pages;
}
