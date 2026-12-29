/* Which plain copies the Blt callback takes; see velocity9x\blt_present.h. */
#include "velocity9x/blt_present.h"

/* ddraw.h's DDBLT_PRESENTATION and DDBLT_LAST_PRESENTATION. */
#define V9X_BLT_COPY_PRESENTATION      0x10000000ul
#define V9X_BLT_COPY_LAST_PRESENTATION 0x20000000ul

int v9x_blt_copy_accepted(v9x_u32 flags, v9x_u32 clipped, v9x_u32 rects)
{
    const v9x_u32 presentation = V9X_BLT_COPY_PRESENTATION |
                                 V9X_BLT_COPY_LAST_PRESENTATION;

    if ((flags & ~V9X_BLT_COPY_FLAGS) != 0ul) {
        return 0;
    }
    return (flags & presentation) == 0ul || clipped == 0ul || rects <= 1ul;
}

int v9x_blt_copy_ends_frame(v9x_u32 flags)
{
    return (flags & V9X_BLT_COPY_LAST_PRESENTATION) != 0ul;
}
