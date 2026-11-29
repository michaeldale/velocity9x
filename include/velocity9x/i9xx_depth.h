/*
 * Direct3D depth comparison functions, as the Gen3 S6 field encodes them.
 *
 * The engine emitted COMPAREFUNC_LESS and nothing else, and skipped the
 * depth test outright for any other function. intel98 measured what that
 * costs: 3DMark99 asks for D3DCMP_LESSEQUAL, so 192,069 of 224,838 draws -
 * eighty-five per cent of the run - went to the ring with no depth test at
 * all, and the photograph of the netbook shows one correctly textured
 * object against an otherwise empty scene. Without a depth test geometry
 * paints in submission order and whatever is drawn late covers what came
 * before.
 *
 * The hardware was never the limit. S6 bits 18:16 hold a three-bit function
 * and the part implements all eight; the driver simply named one.
 *
 * The table is transcribed from Mesa 20.3.5,
 * src/gallium/drivers/i915/i915_reg.h and i915_state_inlines.h, which is
 * the same source intel_gen3_3d.h already cites for COMPAREFUNC_LESS being
 * 2. It lives here rather than in the engine because it is a pure mapping
 * over eight values, and the project's rule is that such things are tested
 * on the host rather than reasoned about - an off-by-one in a depth
 * comparison does not crash, it renders the wrong picture on a machine that
 * has to be walked to.
 */
#ifndef VELOCITY9X_I9XX_DEPTH_H
#define VELOCITY9X_I9XX_DEPTH_H

#include "velocity9x/types.h"

/*
 * COMPAREFUNC_*, from i915_reg.h. ALWAYS is zero, which is why a caller
 * cannot use zero to mean "no answer" and why the function below reports
 * failure separately.
 */
#define V9X_I9XX_COMPAREFUNC_ALWAYS_V    ((v9x_u32)0ul)
#define V9X_I9XX_COMPAREFUNC_NEVER_V     ((v9x_u32)1ul)
#define V9X_I9XX_COMPAREFUNC_LESS_V      ((v9x_u32)2ul)
#define V9X_I9XX_COMPAREFUNC_EQUAL_V     ((v9x_u32)3ul)
#define V9X_I9XX_COMPAREFUNC_LEQUAL_V    ((v9x_u32)4ul)
#define V9X_I9XX_COMPAREFUNC_GREATER_V   ((v9x_u32)5ul)
#define V9X_I9XX_COMPAREFUNC_NOTEQUAL_V  ((v9x_u32)6ul)
#define V9X_I9XX_COMPAREFUNC_GEQUAL_V    ((v9x_u32)7ul)

/*
 * The S6 function for a D3DCMP_* value.
 *
 * Returns V9X_TRUE and writes the encoding, or V9X_FALSE for a value
 * outside D3DCMP's range and leaves the output alone. A function this does
 * not know must NOT fall back to ALWAYS: that draws every fragment and is a
 * worse picture than declining the depth test, which at least leaves the
 * caller free to decide. Mesa's own default arm returns ALWAYS because its
 * input is a validated enumeration; a HAL's input is whatever an
 * application put in a render state.
 */
v9x_u16 v9x_i9xx_depth_func(v9x_u32 d3d_compare, v9x_u32 *encoded_out);

/*
 * The S6 alpha-test field for Direct3D's ALPHATESTENABLE, ALPHAFUNC and
 * ALPHAREF: the same comparison table, at bits 30:28 instead of 18:16, with
 * the enable and an eight-bit reference.
 *
 * Zero when the test is off or its function is ALWAYS. V9X_FALSE for a
 * function outside D3DCMP's range, output untouched, for the reason above:
 * the caller draws without the test and counts it, rather than this module
 * choosing a function nobody asked for.
 *
 * Until 2026-09-25 the Gen3 runtime path read none of the three, and every
 * alpha-tested texel drew - Half-Life's see-through fences as solid black.
 */
v9x_u16 v9x_i9xx_alpha_test_bits(v9x_u32 enable, v9x_u32 d3d_compare,
                                 v9x_u32 d3d_ref, v9x_u32 *bits_out);

/*
 * STENCILOP_*, Mesa 20.3.5 intel_context.h, matching gallium's i915_reg.h.
 * Gallium's i915_translate_stencil_op maps the saturating API ops to
 * INCRSAT and DECRSAT and the wrapping ones to INCR and DECR, as below.
 */
#define V9X_I9XX_STENCILOP_KEEP     ((v9x_u32)0ul)
#define V9X_I9XX_STENCILOP_ZERO     ((v9x_u32)1ul)
#define V9X_I9XX_STENCILOP_REPLACE  ((v9x_u32)2ul)
#define V9X_I9XX_STENCILOP_INCRSAT  ((v9x_u32)3ul)
#define V9X_I9XX_STENCILOP_DECRSAT  ((v9x_u32)4ul)
#define V9X_I9XX_STENCILOP_INCR     ((v9x_u32)5ul)
#define V9X_I9XX_STENCILOP_DECR     ((v9x_u32)6ul)
#define V9X_I9XX_STENCILOP_INVERT   ((v9x_u32)7ul)

/*
 * The S5 stencil operation for a D3DSTENCILOP_* value (1 KEEP to 8 DECR).
 *
 * V9X_TRUE and the encoding, or V9X_FALSE for a value outside the range
 * with the output untouched - for the depth function's reason: KEEP is
 * not a safe default, it silently drops what the application asked for.
 * The step 1 of docs\plans\stencil-buffers.md.
 */
v9x_u16 v9x_i9xx_stencil_op(v9x_u32 d3d_op, v9x_u32 *encoded_out);

/*
 * The whole stencil state for one draw: S5's stencil fields to OR into the
 * S2..S6 load, and the _3DSTATE_MODES_4 dword carrying the test and write
 * masks (intel_gen3_3d.h). From Direct3D's render states 52-59: the
 * enable, STENCILFUNC (D3DCMP), STENCILREF, STENCILFAIL, STENCILZFAIL,
 * STENCILPASS (D3DSTENCILOP), STENCILMASK and STENCILWRITEMASK; the masks
 * and reference are DWORDs of which an 8-bit buffer uses the low byte.
 *
 * Off: both outputs zero (no MODES_4 is emitted). On: TEST_ENABLE and
 * WRITE_ENABLE both, as Mesa sets them; the write mask governs. Any
 * value that does not map refuses the whole state with both outputs
 * untouched; the caller then refuses the draw. Step 2 of
 * docs\plans\stencil-buffers.md.
 */
v9x_u16 v9x_i9xx_stencil_bits(v9x_u32 enable, v9x_u32 d3d_func,
                              v9x_u32 ref, v9x_u32 d3d_fail,
                              v9x_u32 d3d_zfail, v9x_u32 d3d_pass,
                              v9x_u32 test_mask, v9x_u32 write_mask,
                              v9x_u32 *s5_out, v9x_u32 *modes4_out);

#endif /* VELOCITY9X_I9XX_DEPTH_H */
