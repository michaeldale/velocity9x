/*
 * D3DCAPS9's DirectX 9 tail (src\display32\d3d\d3d_caps9.h): the layout,
 * from d3d9caps.h 317-406, and step 1's values, from
 * docs\specifications\ddi9-on-win9x.md section 3.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "../../src/display32/d3d/d3d_caps9.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* A field's offset in D3DCAPS9: the tail's own plus D3DCAPS8's 212. */
#define AT(field) \
    (V9X_D3D_CAPS9_TAIL_OFFSET + offsetof(V9X_D3D_CAPS9_TAIL, field))

/* The layout, checked by the compiler: every field four bytes, the tail
 * 92, so 304 bytes in all. */
typedef char layout_00[(V9X_D3D_CAPS9_TAIL_OFFSET +
                        sizeof(V9X_D3D_CAPS9_TAIL) ==
                        V9X_D3D_CAPS9_BYTES) ? 1 : -1];
typedef char layout_01[(V9X_D3D_CAPS9_BYTES == 304u) ? 1 : -1];
typedef char layout_02[(AT(DevCaps2) == 0xd4u) ? 1 : -1];
typedef char layout_03[(AT(MaxNpatchTessellationLevel) == 0xd8u) ? 1 : -1];
typedef char layout_04[(AT(MasterAdapterOrdinal) == 0xe0u) ? 1 : -1];
typedef char layout_05[(AT(NumberOfAdaptersInGroup) == 0xe8u) ? 1 : -1];
typedef char layout_06[(AT(DeclTypes) == 0xecu) ? 1 : -1];
typedef char layout_07[(AT(NumSimultaneousRTs) == 0xf0u) ? 1 : -1];
typedef char layout_08[(AT(StretchRectFilterCaps) == 0xf4u) ? 1 : -1];
typedef char layout_09[(AT(VS20Caps) == 0xf8u) ? 1 : -1];
typedef char layout_10[(AT(PS20Caps) == 0x108u) ? 1 : -1];
typedef char layout_11[(AT(PS20NumInstructionSlots) == 0x118u) ? 1 : -1];
typedef char layout_12[(AT(VertexTextureFilterCaps) == 0x11cu) ? 1 : -1];
typedef char layout_13[
    (AT(MaxVShaderInstructionsExecuted) == 0x120u) ? 1 : -1];
typedef char layout_14[
    (AT(MaxPixelShader30InstructionSlots) == 0x12cu) ? 1 : -1];

static void value_tests(void)
{
    V9X_D3D_CAPS9_TAIL tail;
    const unsigned char *bytes = (const unsigned char *)&tail;
    size_t i;
    int zero = 1;

    /* Every byte set first, so a field the builder leaves shows. */
    memset(&tail, 0xee, sizeof(tail));
    v9x_d3d_caps9_tail(&tail, 2ul);

    /* Step 1: one adapter in its group, one target, nothing else. */
    CHECK(tail.MasterAdapterOrdinal == 2ul);
    CHECK(tail.AdapterOrdinalInGroup == 0ul);
    CHECK(tail.NumberOfAdaptersInGroup == 1ul);
    CHECK(tail.NumSimultaneousRTs == 1ul);
    CHECK(tail.DevCaps2 == 0ul);
    CHECK(tail.MaxNpatchTessellationLevel == 0.0f);
    CHECK(tail.Reserved5 == 0ul);
    CHECK(tail.DeclTypes == 0ul);
    CHECK(tail.StretchRectFilterCaps == 0ul);
    for (i = offsetof(V9X_D3D_CAPS9_TAIL, VS20Caps); i < sizeof(tail);
         ++i) {
        if (bytes[i] != 0u) {
            zero = 0;
        }
    }
    CHECK(zero);
}

unsigned int v9x_run_d3d_caps9_tests(void)
{
    failures = 0u;
    value_tests();
    return failures;
}
