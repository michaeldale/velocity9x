/*
 * The Gen3 depth comparison table, pinned.
 *
 * Seven of the eight D3DCMP values happen to map to their own number and
 * the eighth does not, which is exactly the shape of table that gets
 * "simplified" into arithmetic by someone who checks three entries. All
 * eight are asserted here, along with the refusal, because an off-by-one in
 * a depth comparison does not crash - it renders the wrong picture, on a
 * machine reached by carrying a USB stick to it.
 */
#include <stdio.h>

#include "velocity9x/i9xx_depth.h"

static unsigned int depth_failures = 0u;

#define DEPTHCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++depth_failures; \
    } \
} while (0)

/* Every arm, against Mesa 20.3.5's i915_reg.h and i915_state_inlines.h. */
static void test_every_function(void)
{
    v9x_u32 encoded = 0xfffffffful;

    DEPTHCHECK(v9x_i9xx_depth_func(1ul, &encoded) == V9X_TRUE);   /* NEVER */
    DEPTHCHECK(encoded == 1ul);
    DEPTHCHECK(v9x_i9xx_depth_func(2ul, &encoded) == V9X_TRUE);   /* LESS */
    DEPTHCHECK(encoded == 2ul);
    DEPTHCHECK(v9x_i9xx_depth_func(3ul, &encoded) == V9X_TRUE);   /* EQUAL */
    DEPTHCHECK(encoded == 3ul);
    DEPTHCHECK(v9x_i9xx_depth_func(4ul, &encoded) == V9X_TRUE);   /* LEQUAL */
    DEPTHCHECK(encoded == 4ul);
    DEPTHCHECK(v9x_i9xx_depth_func(5ul, &encoded) == V9X_TRUE);   /* GREATER */
    DEPTHCHECK(encoded == 5ul);
    DEPTHCHECK(v9x_i9xx_depth_func(6ul, &encoded) == V9X_TRUE);   /* NOTEQUAL */
    DEPTHCHECK(encoded == 6ul);
    DEPTHCHECK(v9x_i9xx_depth_func(7ul, &encoded) == V9X_TRUE);   /* GEQUAL */
    DEPTHCHECK(encoded == 7ul);
}

/*
 * The one that is not its own number. D3DCMP_ALWAYS is 8 and the S6 field's
 * ALWAYS is 0, so a table written as "subtract nothing" would emit 8 into a
 * three-bit field and set an unrelated bit.
 */
static void test_always_is_zero_not_eight(void)
{
    v9x_u32 encoded = 0xfffffffful;

    DEPTHCHECK(v9x_i9xx_depth_func(8ul, &encoded) == V9X_TRUE);
    DEPTHCHECK(encoded == 0ul);
    /* And it fits the field it is written into. */
    DEPTHCHECK(encoded <= 7ul);
}

/*
 * A value outside the enumeration is refused and the output left alone.
 * Falling back to ALWAYS would draw every fragment, which is a worse
 * picture than declining the depth test and is what Mesa's own default arm
 * does - it can, because its input is a validated enumeration and a HAL's
 * is whatever an application put in a render state.
 */
static void test_an_unknown_function_is_refused(void)
{
    v9x_u32 encoded = 0x5a5a5a5aul;

    DEPTHCHECK(v9x_i9xx_depth_func(0ul, &encoded) == V9X_FALSE);
    DEPTHCHECK(encoded == 0x5a5a5a5aul);
    DEPTHCHECK(v9x_i9xx_depth_func(9ul, &encoded) == V9X_FALSE);
    DEPTHCHECK(encoded == 0x5a5a5a5aul);
    DEPTHCHECK(v9x_i9xx_depth_func(0xfffffffful, &encoded) == V9X_FALSE);
    DEPTHCHECK(encoded == 0x5a5a5a5aul);
    DEPTHCHECK(v9x_i9xx_depth_func(4ul, 0) == V9X_FALSE);
}

/*
 * The function intel98 measured 3DMark99 asking for, and the one the engine
 * used to refuse: 192,069 of 224,838 draws lost their depth test to it.
 */
static void test_the_function_3dmark99_asks_for(void)
{
    v9x_u32 encoded = 0ul;

    DEPTHCHECK(v9x_i9xx_depth_func(4ul, &encoded) == V9X_TRUE);
    DEPTHCHECK(encoded == V9X_I9XX_COMPAREFUNC_LEQUAL_V);
    /* And it is NOT the value the engine emitted for everything. */
    DEPTHCHECK(encoded != V9X_I9XX_COMPAREFUNC_LESS_V);
}

/*
 * The alpha test's field: enable at 31, function at 30:28, reference at
 * 27:20 (intel_gen3_3d.h, and the Phase 6 scene intel47 measured).
 */
static void test_alpha_test_bits(void)
{
    v9x_u32 bits = 0x5a5a5a5aul;

    /* Off, whatever the other two say. */
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(0ul, 5ul, 0x80ul, &bits) == V9X_TRUE);
    DEPTHCHECK(bits == 0ul);

    /* What Half-Life asks for: GREATER and NOTEQUAL against zero. */
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 5ul, 0ul, &bits) == V9X_TRUE);
    DEPTHCHECK(bits == 0xd0000000ul);
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 6ul, 0ul, &bits) == V9X_TRUE);
    DEPTHCHECK(bits == 0xe0000000ul);

    /* The Phase 6 scene's own test, GREATER against 0x80, rebuilt from
     * Direct3D terms: the same dword the scene measured. */
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 5ul, 0x80ul, &bits) == V9X_TRUE);
    DEPTHCHECK(bits == 0xd8000000ul);

    /* ALWAYS is no test, and emitted as none. */
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 8ul, 0x80ul, &bits) == V9X_TRUE);
    DEPTHCHECK(bits == 0ul);

    /* NEVER is a test, and honoured. */
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 1ul, 0ul, &bits) == V9X_TRUE);
    DEPTHCHECK(bits == 0x90000000ul);

    /* The reference: a byte as a byte, the top of the byte range, and
     * DirectX 5's 16.16 above it - one half, one, and past one. */
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 7ul, 0xfful, &bits) == V9X_TRUE);
    DEPTHCHECK(bits == 0xfff00000ul);
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 7ul, 0x8000ul, &bits) ==
               V9X_TRUE);
    DEPTHCHECK(bits == (0xf0000000ul | (0x80ul << 20)));
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 7ul, 0x10000ul, &bits) ==
               V9X_TRUE);
    DEPTHCHECK(bits == 0xfff00000ul);
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 7ul, 0xfffffffful, &bits) ==
               V9X_TRUE);
    DEPTHCHECK(bits == 0xfff00000ul);

    /* An unknown function is refused and the output left alone. */
    bits = 0x5a5a5a5aul;
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 0ul, 0ul, &bits) == V9X_FALSE);
    DEPTHCHECK(bits == 0x5a5a5a5aul);
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 9ul, 0ul, &bits) == V9X_FALSE);
    DEPTHCHECK(bits == 0x5a5a5a5aul);
    DEPTHCHECK(v9x_i9xx_alpha_test_bits(1ul, 5ul, 0ul, 0) == V9X_FALSE);
}

/*
 * D3DSTENCILOP 1-8 onto Gen3's STENCILOP (Mesa intel_context.h). The two
 * tables are in different orders: Direct3D puts INVERT sixth and the
 * wrapping INCR and DECR last; Gen3 puts the wrapping pair before INVERT.
 */
static void test_stencil_ops(void)
{
    v9x_u32 op = 0x5a5a5a5aul;

    DEPTHCHECK(v9x_i9xx_stencil_op(1ul, &op) == V9X_TRUE); /* KEEP */
    DEPTHCHECK(op == 0ul);
    DEPTHCHECK(v9x_i9xx_stencil_op(2ul, &op) == V9X_TRUE); /* ZERO */
    DEPTHCHECK(op == 1ul);
    DEPTHCHECK(v9x_i9xx_stencil_op(3ul, &op) == V9X_TRUE); /* REPLACE */
    DEPTHCHECK(op == 2ul);
    DEPTHCHECK(v9x_i9xx_stencil_op(4ul, &op) == V9X_TRUE); /* INCRSAT */
    DEPTHCHECK(op == 3ul);
    DEPTHCHECK(v9x_i9xx_stencil_op(5ul, &op) == V9X_TRUE); /* DECRSAT */
    DEPTHCHECK(op == 4ul);
    DEPTHCHECK(v9x_i9xx_stencil_op(6ul, &op) == V9X_TRUE); /* INVERT */
    DEPTHCHECK(op == 7ul);
    DEPTHCHECK(v9x_i9xx_stencil_op(7ul, &op) == V9X_TRUE); /* INCR, wraps */
    DEPTHCHECK(op == 5ul);
    DEPTHCHECK(v9x_i9xx_stencil_op(8ul, &op) == V9X_TRUE); /* DECR, wraps */
    DEPTHCHECK(op == 6ul);

    /* Outside the range: refused, the output left alone - not KEEP, which
     * would quietly ignore what the application asked for. */
    op = 0x5a5a5a5aul;
    DEPTHCHECK(v9x_i9xx_stencil_op(0ul, &op) == V9X_FALSE);
    DEPTHCHECK(op == 0x5a5a5a5aul);
    DEPTHCHECK(v9x_i9xx_stencil_op(9ul, &op) == V9X_FALSE);
    DEPTHCHECK(op == 0x5a5a5a5aul);
    DEPTHCHECK(v9x_i9xx_stencil_op(1ul, 0) == V9X_FALSE);
}

/*
 * The whole stencil state as Gen3 takes it: S5's fields (Mesa intel_reg.h,
 * REF 23:16, FUNC 15:13, FAIL 12:10, PASS_Z_FAIL 9:7, PASS_Z_PASS 6:4,
 * WRITE_ENABLE bit 3, TEST_ENABLE bit 2) and _3DSTATE_MODES_4's masks
 * (i915_reg.h: CMD_3D | 0x0d << 24, test mask 15:8 enabled by bit 17,
 * write mask 7:0 enabled by bit 16).
 */
static void test_stencil_bits(void)
{
    v9x_u32 s5 = 0x5a5a5a5aul;
    v9x_u32 modes4 = 0x5a5a5a5aul;

    /* Off: nothing in S5 and no MODES_4 at all. */
    DEPTHCHECK(v9x_i9xx_stencil_bits(0ul, 3ul, 1ul, 1ul, 1ul, 3ul,
                                     0xfffffffful, 0xfffffffful,
                                     &s5, &modes4) == V9X_TRUE);
    DEPTHCHECK(s5 == 0ul);
    DEPTHCHECK(modes4 == 0ul);

    /* A shadow-volume mask pass: ALWAYS, REPLACE on pass with ref 1,
     * masks FFh (Direct3D's DWORD masks, high bits ignored). */
    DEPTHCHECK(v9x_i9xx_stencil_bits(1ul, 8ul, 1ul, 1ul, 1ul, 3ul,
                                     0xfffffffful, 0xfffffffful,
                                     &s5, &modes4) == V9X_TRUE);
    DEPTHCHECK(s5 == ((1ul << 16) | (0ul << 13) | (0ul << 10) |
                      (0ul << 7) | (2ul << 4) | 0x8ul | 0x4ul));
    DEPTHCHECK(modes4 == (0x6d000000ul | 0x00020000ul | 0x0000ff00ul |
                          0x00010000ul | 0x000000fful));

    /* An EQUAL test against 1 that writes nothing: the write enable still
     * set, as Mesa sets it, and the write mask carried as zero. */
    DEPTHCHECK(v9x_i9xx_stencil_bits(1ul, 3ul, 1ul, 1ul, 1ul, 1ul,
                                     0x0ful, 0ul, &s5, &modes4) ==
               V9X_TRUE);
    DEPTHCHECK(s5 == ((1ul << 16) | (3ul << 13) | 0x8ul | 0x4ul));
    DEPTHCHECK(modes4 == (0x6d000000ul | 0x00020000ul | 0x00000f00ul |
                          0x00010000ul));

    /* INCR on Z fail, DECR on fail, INVERT on pass, reference 0x80
     * (only the low byte of a larger one). */
    DEPTHCHECK(v9x_i9xx_stencil_bits(1ul, 2ul, 0x180ul, 8ul, 7ul, 6ul,
                                     0xfful, 0xfful, &s5, &modes4) ==
               V9X_TRUE);
    DEPTHCHECK(s5 == ((0x80ul << 16) | (2ul << 13) | (6ul << 10) |
                      (5ul << 7) | (7ul << 4) | 0x8ul | 0x4ul));

    /* Anything unmappable refuses the whole state, outputs untouched. */
    s5 = 0x5a5a5a5aul;
    modes4 = 0x5a5a5a5aul;
    DEPTHCHECK(v9x_i9xx_stencil_bits(1ul, 9ul, 0ul, 1ul, 1ul, 1ul,
                                     0xfful, 0xfful, &s5, &modes4) ==
               V9X_FALSE);
    DEPTHCHECK(v9x_i9xx_stencil_bits(1ul, 8ul, 0ul, 0ul, 1ul, 1ul,
                                     0xfful, 0xfful, &s5, &modes4) ==
               V9X_FALSE);
    DEPTHCHECK(v9x_i9xx_stencil_bits(1ul, 8ul, 0ul, 1ul, 9ul, 1ul,
                                     0xfful, 0xfful, &s5, &modes4) ==
               V9X_FALSE);
    DEPTHCHECK(v9x_i9xx_stencil_bits(1ul, 8ul, 0ul, 1ul, 1ul, 0ul,
                                     0xfful, 0xfful, &s5, &modes4) ==
               V9X_FALSE);
    DEPTHCHECK(s5 == 0x5a5a5a5aul && modes4 == 0x5a5a5a5aul);
    DEPTHCHECK(v9x_i9xx_stencil_bits(1ul, 8ul, 0ul, 1ul, 1ul, 1ul,
                                     0xfful, 0xfful, 0, &modes4) ==
               V9X_FALSE);
}

unsigned int v9x_run_i9xx_depth_tests(void)
{
    depth_failures = 0u;
    test_every_function();
    test_always_is_zero_not_eight();
    test_an_unknown_function_is_refused();
    test_the_function_3dmark99_asks_for();
    test_alpha_test_bits();
    test_stencil_ops();
    test_stencil_bits();

    return depth_failures;
}
