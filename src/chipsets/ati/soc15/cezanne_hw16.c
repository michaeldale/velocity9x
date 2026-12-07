/*
 * AMD Cezanne, PCI 1002:1638: the two near thunks the family's _TEXT
 * must hold. The row, the hook's body and the diagnostics are in
 * cezanne_engine16.c (LEAFCODE), which describes the chip; the ati
 * family's _TEXT has no room for them (cezanne_engine16.c says how much).
 *
 * The row's hook is a near pointer, which enable16.c and dd16.c, in
 * _TEXT, call near; the publisher is called near by ati_hw16.c. So both
 * stay here and call into LEAFCODE far.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"

/* cezanne_engine16.c, in LEAFCODE. */
extern void V9X_LEAF_FAR v9x_cezanne_fill_engine_leaf(
    unsigned long *control_linear_base,
    unsigned long *mapped_aperture_bytes,
    unsigned long *engine_type,
    unsigned long *engine_caps,
    unsigned long *gtt_linear_base,
    unsigned long *ring_linear_base,
    unsigned long *ring_bytes);
extern const char * V9X_LEAF_FAR v9x_cezanne_diagnostic(unsigned short index,
                                                        const char **key);

/*
 * External, a family-internal symbol: the row in cezanne_engine16.c
 * (LEAFCODE) points at it. It stays a near function in _TEXT.
 */
void v9x_cezanne_fill_engine(unsigned long framebuffer_linear_base,
                             unsigned long *control_linear_base,
                             unsigned long *mapped_aperture_bytes,
                             unsigned long *engine_type,
                             unsigned long *engine_caps,
                             unsigned long *gtt_linear_base,
                             unsigned long *ring_linear_base,
                             unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    v9x_cezanne_fill_engine_leaf(control_linear_base, mapped_aperture_bytes,
                                 engine_type, engine_caps, gtt_linear_base,
                                 ring_linear_base, ring_bytes);
}

/*
 * The engine hook's outcome, for the family's V9XHW.INI publisher, which
 * runs after the hook. External because ati_hw16.c calls it for this chip;
 * a family-internal symbol, not an export, as Oland's is.
 */
void v9x_cezanne_publish_diagnostics(v9x_hw16_write_fn write)
{
    const char *key;
    const char *value;
    unsigned short index;

    for (index = 0u; (value = v9x_cezanne_diagnostic(index, &key)) != 0;
         ++index) {
        write(key, value);
    }
}
