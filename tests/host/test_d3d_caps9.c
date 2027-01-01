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

    /* Step 1: one adapter in its group, one target, stream offsets, and
     * nothing else. Without D3DDEVCAPS2_STREAMOFFSET (d3d9caps.h 37) the
     * DirectX 9.0c debug runtime disables the driver: "DX9 Driver did not
     * set D3DDEVCAPS2_STREAMOFFSET!" (the 4570, boot 347). */
    CHECK(tail.MasterAdapterOrdinal == 2ul);
    CHECK(tail.AdapterOrdinalInGroup == 0ul);
    CHECK(tail.NumberOfAdaptersInGroup == 1ul);
    CHECK(tail.NumSimultaneousRTs == 1ul);
    CHECK(tail.DevCaps2 == 0x1ul);
    CHECK(tail.MaxNpatchTessellationLevel == 0.0f);
    CHECK(tail.Reserved5 == 0ul);
    CHECK(tail.DeclTypes == 0ul);
    /* D3DPTFILTERCAPS_MINFPOINT, MINFLINEAR, MAGFPOINT and MAGFLINEAR:
     * the runtime refuses a StretchRect by a filter not claimed. */
    CHECK(tail.StretchRectFilterCaps == 0x03000300ul);
    for (i = offsetof(V9X_D3D_CAPS9_TAIL, VS20Caps); i < sizeof(tail);
         ++i) {
        if (bytes[i] != 0u) {
            zero = 0;
        }
    }
    CHECK(zero);

    /* Caps2 gains D3DCAPS2_DYNAMICTEXTURES (d3d9caps.h 265) and keeps
     * the rest: without it the debug runtime disables the HAL, "DX9
     * Device must support dynamic textures" (the 4570, boot 348). */
    CHECK(v9x_d3d_caps9_caps2(0x00080000ul) == 0x20080000ul);
    CHECK(v9x_d3d_caps9_caps2(0ul) == 0x20000000ul);

    /* RasterCaps gains D3DPRASTERCAPS_SCISSORTEST (d3d9caps.h 139): "DX9
     * Device has to support Scissor test" (the 4570, boot 349). */
    CHECK(v9x_d3d_caps9_raster(0x00000011ul) == 0x01000011ul);
    /* Table fog brings the eye-depth claim, WFOG, with it. */
    CHECK(v9x_d3d_caps9_raster(0x00000190ul) == 0x01100190ul);

    /* PS 2.0 (step 4d): D3DPSHADERCAPS2_0 at ps_2_0's own limits, no
     * extended caps, no flow control (d3d9caps.h 299-312; ps_2_0's
     * register and slot limits, um\d3dhal.h). Everything else as above. */
    memset(&tail, 0xee, sizeof(tail));
    v9x_d3d_caps9_tail(&tail, 0ul);
    v9x_d3d_caps9_ps20(&tail);
    CHECK(tail.PS20Caps == 0ul);
    CHECK(tail.PS20DynamicFlowControlDepth == 0ul);
    CHECK(tail.PS20NumTemps == 12ul);
    CHECK(tail.PS20StaticFlowControlDepth == 0ul);
    CHECK(tail.PS20NumInstructionSlots == 96ul);
    CHECK(tail.MaxPShaderInstructionsExecuted == 96ul);
    CHECK(tail.VS20Caps == 0ul && tail.VS20NumTemps == 0ul);
    CHECK(tail.MaxPixelShader30InstructionSlots == 0ul);
    CHECK(tail.DevCaps2 == 0x1ul && tail.NumSimultaneousRTs == 1ul);

    /* VS 2.0 (2026-12-21): D3DVSHADERCAPS2_0 at vs_2_0's own limits - 12
     * temporaries, static flow control one deep, nothing extended - and
     * the pixel side untouched. */
    memset(&tail, 0xee, sizeof(tail));
    v9x_d3d_caps9_tail(&tail, 0ul);
    v9x_d3d_caps9_vs20(&tail);
    CHECK(tail.VS20Caps == 0ul && tail.VS20DynamicFlowControlDepth == 0ul);
    CHECK(tail.VS20NumTemps == 12ul && tail.VS20StaticFlowControlDepth == 1ul);
    CHECK(tail.MaxVShaderInstructionsExecuted == 65535ul);
    CHECK(tail.MaxVertexShader30InstructionSlots == 0ul);
    CHECK(tail.PS20NumTemps == 0ul && tail.PS20NumInstructionSlots == 0ul);

    /* VS 3.0 (2026-12-22): the list the 9.0c runtime checks before it
     * offers the HAL (its debug build's "Device supports VS3_0"
     * messages): predication, 24 and 4 deep, 32 temporaries, 512 slots,
     * point filtering for vertex textures, elements sharing an offset
     * (40h) beside the stream offset, and the six declaration types. */
    memset(&tail, 0xee, sizeof(tail));
    v9x_d3d_caps9_tail(&tail, 0ul);
    v9x_d3d_caps9_vs30(&tail);
    CHECK(tail.VS20Caps == 1ul && tail.VS20DynamicFlowControlDepth == 24ul);
    CHECK(tail.VS20NumTemps == 32ul && tail.VS20StaticFlowControlDepth == 4ul);
    CHECK(tail.MaxVShaderInstructionsExecuted == 65535ul);
    CHECK(tail.MaxVertexShader30InstructionSlots == 512ul);
    CHECK(tail.VertexTextureFilterCaps == 0x01000100ul);
    CHECK(tail.DevCaps2 == 0x41ul);
    /* The list's six and USHORT2N and 4N; not UDEC3 and DEC3N (C0h). */
    CHECK(tail.DeclTypes == 0x33ful);
    CHECK(tail.PS20NumTemps == 0ul && tail.PS20NumInstructionSlots == 0ul);

    /* PS 3.0 (slice 5f7): ps_3_0's own limits, the PS 3.0 list's
     * (d3d9caps.h 299-312; Microsoft's "Reporting Capabilities for
     * Shader 3 Support"): every D3DPS20CAPS bit (1Fh), dynamic flow
     * control 24 deep, static 4, 32 temporaries, 512 slots, 65535
     * instructions executed, and 512 3.0 slots. The vertex side stays
     * zero. */
    memset(&tail, 0xee, sizeof(tail));
    v9x_d3d_caps9_tail(&tail, 0ul);
    v9x_d3d_caps9_ps30(&tail);
    CHECK(tail.PS20Caps == 0x1ful);
    CHECK(tail.PS20DynamicFlowControlDepth == 24ul);
    CHECK(tail.PS20NumTemps == 32ul);
    CHECK(tail.PS20StaticFlowControlDepth == 4ul);
    CHECK(tail.PS20NumInstructionSlots == 512ul);
    CHECK(tail.MaxPShaderInstructionsExecuted == 65535ul);
    CHECK(tail.MaxPixelShader30InstructionSlots == 512ul);
    CHECK(tail.VS20Caps == 0ul && tail.VS20NumTemps == 0ul &&
          tail.MaxVShaderInstructionsExecuted == 0ul &&
          tail.MaxVertexShader30InstructionSlots == 0ul &&
          tail.VertexTextureFilterCaps == 0ul);
    CHECK(tail.DevCaps2 == 0x1ul && tail.NumSimultaneousRTs == 1ul);

    /* PrimitiveMiscCaps gains the driver-only D3DPMISCCAPS_FOGINFVF
     * (2000h, um\d3dhal.h 2315): "Device that support at least shader
     * 2.0 has to support separate fog in FVF" (the 4570, boot 354). */
    CHECK(v9x_d3d_caps9_misc_ps20(0x00000032ul) == 0x00002032ul);
}

unsigned int v9x_run_d3d_caps9_tests(void)
{
    failures = 0u;
    value_tests();
    return failures;
}
