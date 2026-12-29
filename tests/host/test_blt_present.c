#include <stdio.h>

#include "velocity9x/blt_present.h"

/* Which copies the Blt callback takes (src\common\blt_present.c). */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

unsigned int v9x_run_blt_present_tests(void)
{
    /* ddraw.h's ROP, WAIT, DONOTWAIT, ASYNC, KEYSRC, KEYSRCOVERRIDE,
     * PRESENTATION and LAST_PRESENTATION. */
    static const v9x_u32 known[] = {
        0x00020000ul, 0x01000000ul, 0x08000000ul, 0x00000200ul,
        0x00008000ul, 0x00010000ul, 0x10000000ul, 0x20000000ul
    };
    v9x_u32 all = 0ul;
    v9x_u32 bit;
    unsigned int index;

    failures = 0u;
    /* Each flag a copy may carry, and no other bit there is. */
    for (index = 0u; index < sizeof(known) / sizeof(known[0]); ++index) {
        CHECK(v9x_blt_copy_accepted(known[index], 0ul, 0ul));
        all |= known[index];
    }
    CHECK(all == V9X_BLT_COPY_FLAGS);
    CHECK(v9x_blt_copy_accepted(all, 0ul, 0ul));
    for (bit = 1ul; bit != 0ul; bit <<= 1) {
        CHECK(v9x_blt_copy_accepted(bit, 0ul, 0ul) == ((all & bit) != 0ul));
    }

    /* Hitman 2's copies in a window: DirectX 7's, then DirectX 8's, each
     * clipped to one rectangle. */
    CHECK(v9x_blt_copy_accepted(0x01020000ul, 1ul, 1ul));
    CHECK(!v9x_blt_copy_ends_frame(0x01020000ul));
    CHECK(v9x_blt_copy_accepted(0x31020000ul, 1ul, 1ul));
    CHECK(v9x_blt_copy_ends_frame(0x31020000ul));

    /* A frame in pieces: only the last ends it. One copy listing several
     * pieces is not taken; without the marks it is taken as before. */
    CHECK(v9x_blt_copy_accepted(0x11020000ul, 1ul, 1ul));
    CHECK(!v9x_blt_copy_ends_frame(0x11020000ul));
    CHECK(!v9x_blt_copy_accepted(0x31020000ul, 1ul, 2ul));
    CHECK(!v9x_blt_copy_accepted(0x11020000ul, 1ul, 5ul));
    CHECK(v9x_blt_copy_accepted(0x31020000ul, 0ul, 7ul));
    CHECK(v9x_blt_copy_accepted(0x01020000ul, 1ul, 3ul));
    return failures;
}
