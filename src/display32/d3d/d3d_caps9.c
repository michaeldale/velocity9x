/*
 * DDI 9's D3DCAPS9 tail (d3d_caps9.h).
 */
#include "d3d_caps9.h"

void v9x_d3d_caps9_tail(V9X_D3D_CAPS9_TAIL *tail, v9x_u32 adapter_ordinal)
{
    v9x_u8 *bytes = (v9x_u8 *)tail;
    v9x_u32 at;

    /* Zero first: no stream offset, no displacement maps, no
     * StretchRect from textures (DevCaps2), no N-patches, no declaration
     * types beyond the ones that need no bit, no StretchRect filters, no
     * VS 2.0, PS 2.0 or 3.0 caps and no vertex textures (spec section 3). */
    for (at = 0ul; at < (v9x_u32)sizeof(*tail); ++at) {
        bytes[at] = 0u;
    }

    /* One adapter, alone in its group. Whether the runtime takes these
     * from the driver or fills them itself is the spec's question 3. */
    tail->MasterAdapterOrdinal = adapter_ordinal;
    tail->AdapterOrdinalInGroup = 0ul;
    tail->NumberOfAdaptersInGroup = 1ul;

    /* One render target: every engine here writes one colour buffer. */
    tail->NumSimultaneousRTs = 1ul;
}
