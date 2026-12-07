/*
 * The Cezanne row's engine hook and diagnostics, in LEAFCODE (leaf16.h),
 * as the Oland's are (oland_engine16.c): the ati family's _TEXT went 753
 * bytes past its 57,344-byte budget with them in cezanne_hw16.c
 * (2026-12-07). cezanne_hw16.c keeps the device row's two near thunks;
 * the hook's results come back through its far data pointers and the
 * diagnostics as key and value strings. This module calls only
 * runtime.asm's FAR entries.
 *
 * Phase 2 of docs\plans\ati-cezanne-engine-integration.md: the mini-VDD
 * maps the 512 KiB register window and the 4 MiB window at BAR0 + 240 MiB
 * (V9XMINI_FN_SOC15_MAP), and the outcome is recorded, but no engine is
 * claimed: the HAL has no SoC15 backend until Phase 3, and eng_vi.c would
 * load Carrizo's microcode. So the chip stays tier 0 whatever the map
 * does. Not yet run on M-VEYK4N.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/leaf16.h"

/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadViBars(
    unsigned long __far *bar0, unsigned long __far *bar5);
extern unsigned short __far __pascal V9xMiniSoc15Map(
    unsigned long bar5, unsigned long bar0, unsigned long __far *mmio,
    unsigned long __far *ring, unsigned long __far *ring_bytes);

#define V9X_CEZANNE_DIAGNOSTIC_COUNT 6u
#define V9X_CEZANNE_HEX_DIGITS       8u

/* How far the hook got, then BAR0, BAR5 and the mini-VDD's three answers:
 * on success the register and window addresses and the window's size, on
 * a refusal 0, the value refused and the reason. The hook runs several
 * times a session; the mini-VDD maps once and answers the same. */
static const char *v9x_cezanne_engine_state = "not-run";
static unsigned long v9x_cezanne_values[V9X_CEZANNE_DIAGNOSTIC_COUNT - 1u];
static char v9x_cezanne_text[V9X_CEZANNE_HEX_DIGITS + 1u];

void V9X_LEAF_FAR v9x_cezanne_fill_engine_leaf(
    unsigned long *control_linear_base,
    unsigned long *mapped_aperture_bytes,
    unsigned long *engine_type,
    unsigned long *engine_caps,
    unsigned long *gtt_linear_base,
    unsigned long *ring_linear_base,
    unsigned long *ring_bytes)
{
    unsigned long bar0 = 0ul;
    unsigned long bar5 = 0ul;
    unsigned long mmio = 0ul;
    unsigned long ring = 0ul;
    unsigned long bytes = 0ul;

    /* No engine, whatever the map does (header comment). */
    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;

    if (V9xPciReadViBars(&bar0, &bar5) == 0u) {
        v9x_cezanne_engine_state = "bars-refused";
        return;
    }
    v9x_cezanne_values[0] = bar0;
    v9x_cezanne_values[1] = bar5;

    if (V9xMiniSoc15Map(bar5, bar0, &mmio, &ring, &bytes) == 0u ||
        mmio == 0ul || ring == 0ul || bytes == 0ul) {
        v9x_cezanne_engine_state = "map-refused";
    } else {
        v9x_cezanne_engine_state = "mapped-no-engine";
    }
    v9x_cezanne_values[2] = mmio;
    v9x_cezanne_values[3] = ring;
    v9x_cezanne_values[4] = bytes;
}

/*
 * Diagnostic index's key and value, or 0 past the last. A hex value is
 * formatted into one static buffer, which the caller writes before it asks
 * for the next.
 */
const char * V9X_LEAF_FAR v9x_cezanne_diagnostic(unsigned short index,
                                                 const char **key)
{
    static const char * const keys[V9X_CEZANNE_DIAGNOSTIC_COUNT] = {
        "CezanneEngine", "CezanneBar0", "CezanneBar5", "CezanneMmio",
        "CezanneWindow", "CezanneWindowBytes"
    };
    static const char digits[] = "0123456789ABCDEF";
    unsigned long value;
    unsigned short digit;

    if (index >= V9X_CEZANNE_DIAGNOSTIC_COUNT) {
        return 0;
    }
    *key = keys[index];
    if (index == 0u) {
        return v9x_cezanne_engine_state;
    }

    value = v9x_cezanne_values[index - 1u];
    for (digit = 0u; digit < V9X_CEZANNE_HEX_DIGITS; ++digit) {
        v9x_cezanne_text[digit] =
            digits[(unsigned short)((value >> ((7u - digit) * 4u)) & 0xful)];
    }
    v9x_cezanne_text[V9X_CEZANNE_HEX_DIGITS] = '\0';
    return v9x_cezanne_text;
}
