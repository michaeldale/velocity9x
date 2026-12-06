/*
 * The Direct3D core's pixel shader 2.0 state (src\display32\d3d\
 * d3d_ps9.h): the wide vertex with eight coordinate sets, the 32
 * constants, and the shader table. Step 4a of
 * docs\plans\directx9c-shader-model-3.md.
 */
#include <stdio.h>
#include <string.h>
#include "../../src/display32/d3d/d3d_ps9.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* D3DFVF bits (d3d9types.h). */
#define FVF_XYZRHW   0x004ul
#define FVF_DIFFUSE  0x040ul
#define FVF_SPECULAR 0x080ul
#define FVF_TEX(n)   ((v9x_u32)(n) << 8)
/* D3DFVF_TEXCOORDSIZEn(set): 3 floats 1, 4 floats 2, 1 float 3. */
#define FVF_SIZE4(set) (2ul << (16 + 2 * (set)))
#define FVF_SIZE1(set) (3ul << (16 + 2 * (set)))

static v9x_u32 bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = value;
    return convert.bits;
}

static void put(v9x_u8 *at, v9x_u32 word)
{
    at[0] = (v9x_u8)(word & 0xfful);
    at[1] = (v9x_u8)((word >> 8) & 0xfful);
    at[2] = (v9x_u8)((word >> 16) & 0xfful);
    at[3] = (v9x_u8)((word >> 24) & 0xfful);
}

static int four(const float *t, float x, float y, float z, float w)
{
    return t[0] == x && t[1] == y && t[2] == z && t[3] == w;
}

static void wide_vertex_tests(void)
{
    V9X_DP2_FVF layout;
    v9x_u8 vertex[96];
    float out[V9X_D3D_PS9_WIDE_FLOATS];
    v9x_u32 set[V9X_D3D_PS9_TEXCOORDS];
    v9x_u32 at = 0ul;
    v9x_u32 i;

    /* XYZRHW, diffuse, specular, then set 0 two floats, set 1 four, set
     * 2 one: 16 + 4 + 4 + 8 + 16 + 4 = 52 bytes. */
    CHECK(v9x_dp2_fvf_layout(FVF_XYZRHW | FVF_DIFFUSE | FVF_SPECULAR |
                             FVF_TEX(3) | FVF_SIZE4(1) | FVF_SIZE1(2),
                             &layout));
    CHECK(layout.stride == 52ul);
    for (i = 0ul; i < 4ul; ++i) {
        put(vertex + at, bits(10.0f + (float)i));
        at += 4ul;
    }
    put(vertex + at, 0x80ff4000ul);     /* diffuse a 80h r FFh g 40h b 0 */
    at += 4ul;
    put(vertex + at, 0x33000080ul);     /* specular a 33h, b 80h */
    at += 4ul;
    for (i = 0ul; i < 7ul; ++i) {
        put(vertex + at, bits(0.5f * (float)(i + 1ul)));
        at += 4ul;
    }

    /* t0 reads set 2, t1 set 0, t2 set 1, t3 a set the vertex lacks, the
     * rest set 0 again. */
    for (i = 0ul; i < V9X_D3D_PS9_TEXCOORDS; ++i) {
        set[i] = 0ul;
    }
    set[0] = 2ul;
    set[2] = 1ul;
    set[3] = 5ul;
    v9x_d3d_ps9_wide_vertex(&layout, set, vertex, out);
    CHECK(four(out, 10.0f, 11.0f, 12.0f, 13.0f));
    CHECK(four(out + V9X_D3D_PS9_WIDE_V0, 1.0f, 64.0f / 255.0f, 0.0f,
               128.0f / 255.0f));
    CHECK(four(out + V9X_D3D_PS9_WIDE_V1, 0.0f, 0.0f, 128.0f / 255.0f,
               51.0f / 255.0f));
    CHECK(four(out + V9X_D3D_PS9_WIDE_T, 3.5f, 0.0f, 0.0f, 1.0f));
    CHECK(four(out + V9X_D3D_PS9_WIDE_T + 4u, 0.5f, 1.0f, 0.0f, 1.0f));
    CHECK(four(out + V9X_D3D_PS9_WIDE_T + 8u, 1.5f, 2.0f, 2.5f, 3.0f));
    CHECK(four(out + V9X_D3D_PS9_WIDE_T + 12u, 0.0f, 0.0f, 0.0f, 1.0f));
    CHECK(four(out + V9X_D3D_PS9_WIDE_T + 28u, 0.5f, 1.0f, 0.0f, 1.0f));
    CHECK(out[V9X_D3D_PS9_WIDE_FOG] == 51.0f / 255.0f);
    CHECK(out[45] == 0.0f && out[46] == 0.0f && out[47] == 0.0f);

    /* No colours and no sets: white, black with alpha 1, no fog, and
     * every t (0, 0, 0, 1). */
    CHECK(v9x_dp2_fvf_layout(FVF_XYZRHW, &layout));
    v9x_d3d_ps9_wide_vertex(&layout, set, vertex, out);
    CHECK(four(out + V9X_D3D_PS9_WIDE_V0, 1.0f, 1.0f, 1.0f, 1.0f));
    CHECK(four(out + V9X_D3D_PS9_WIDE_V1, 0.0f, 0.0f, 0.0f, 1.0f));
    CHECK(out[V9X_D3D_PS9_WIDE_FOG] == 1.0f);
    for (i = 0ul; i < V9X_D3D_PS9_TEXCOORDS; ++i) {
        CHECK(four(out + V9X_D3D_PS9_WIDE_T + 4ul * i, 0.0f, 0.0f, 0.0f,
                   1.0f));
    }

    /*
     * A declaration no FVF describes (v9x_dp2_decl_layout): POSITIONT
     * FLOAT4, COLOR0 FLOAT4 at 16, TEXCOORD3 FLOAT2 at 32, FOG FLOAT1 at
     * 40. The colour goes through as floats, past [0, 1] included; sets
     * 0-2 are absent and read (0, 0, 0, 1); fog is the element's.
     */
    {
        static const v9x_u8 elements[4 * 8] = {
            0, 0,  0, 0, 3, 0,  9, 0,
            0, 0, 16, 0, 3, 0, 10, 0,
            0, 0, 32, 0, 1, 0,  5, 3,
            0, 0, 40, 0, 0, 0, 11, 0
        };
        static const float values[11] = {
            1.0f, 2.0f, 3.0f, 4.0f, 2.0f, 0.5f, -1.0f, 0.25f,
            0.75f, 0.125f, 0.4f
        };

        CHECK(v9x_dp2_decl_layout(elements, 4ul, &layout) &&
              layout.stride == 44ul);
        for (i = 0ul; i < 11ul; ++i) {
            put(vertex + 4ul * i, bits(values[i]));
        }
        for (i = 0ul; i < V9X_D3D_PS9_TEXCOORDS; ++i) {
            set[i] = i;
        }
        v9x_d3d_ps9_wide_vertex(&layout, set, vertex, out);
        CHECK(four(out, 1.0f, 2.0f, 3.0f, 4.0f));
        CHECK(four(out + V9X_D3D_PS9_WIDE_V0, 2.0f, 0.5f, -1.0f, 0.25f));
        CHECK(four(out + V9X_D3D_PS9_WIDE_V1, 0.0f, 0.0f, 0.0f, 1.0f));
        for (i = 0ul; i < 3ul; ++i) {
            CHECK(four(out + V9X_D3D_PS9_WIDE_T + 4ul * i, 0.0f, 0.0f, 0.0f,
                       1.0f));
        }
        CHECK(four(out + V9X_D3D_PS9_WIDE_T + 12u, 0.75f, 0.125f, 0.0f,
                   1.0f));
        CHECK(out[V9X_D3D_PS9_WIDE_FOG] == 0.4f);
    }
}

static void constant_tests(void)
{
    float c[V9X_D3D_PS9_CONSTANTS][4];
    v9x_u32 values[16];
    v9x_u32 i;

    memset(c, 0, sizeof(c));
    for (i = 0ul; i < 16ul; ++i) {
        values[i] = bits((float)i + 0.25f);
    }
    /* c222 to c225: only c222 and c223 exist (3.0's 224, slice 5e); c32
     * is kept, which 2.0's 32 dropped. */
    CHECK(v9x_d3d_ps9_set_constants(c, 222ul, 4ul, values) == 2ul);
    CHECK(four(c[222], 0.25f, 1.25f, 2.25f, 3.25f));
    CHECK(four(c[223], 4.25f, 5.25f, 6.25f, 7.25f));
    CHECK(c[221][0] == 0.0f);
    CHECK(v9x_d3d_ps9_set_constants(c, 224ul, 1ul, values) == 0ul);
    CHECK(v9x_d3d_ps9_set_constants(c, 32ul, 1ul, values) == 1ul);
    CHECK(four(c[32], 0.25f, 1.25f, 2.25f, 3.25f));
    CHECK(v9x_d3d_ps9_set_constants(c, 0ul, 1ul, values + 12) == 1ul);
    CHECK(four(c[0], 12.25f, 13.25f, 14.25f, 15.25f));
}

/* ps_2_0: def c0, 1 0.5 0.25 0; mov oC0, c0. */
static const v9x_u32 ps20[] = {
    0xffff0200ul,
    0x05000051ul, 0xa00f0000ul, 0x3f800000ul, 0x3f000000ul, 0x3e800000ul,
    0x00000000ul,
    0x02000001ul, 0x800f0800ul, 0xa0e40000ul,
    0x0000fffful
};

/* The same with no end token: malformed. */
static const v9x_u32 broken[] = {
    0xffff0200ul,
    0x02000001ul, 0x800f0800ul, 0xa0e40000ul
};

static V9X_D3D_PS9_SHADER table[2];

static void table_tests(void)
{
    static const int owner_a = 1;
    static const int owner_b = 2;
    v9x_u32 serial = 0ul;
    v9x_u32 count = (v9x_u32)(sizeof(ps20) / sizeof(ps20[0]));
    const V9X_D3D_PS9_SHADER *found;
    v9x_u32 first;

    memset(table, 0, sizeof(table));
    CHECK(v9x_d3d_ps9_create(table, 2ul, &serial, &owner_a, 7ul, ps20,
                             count) == V9X_SM_OK);
    found = v9x_d3d_ps9_find(table, 2ul, &owner_a, 7ul);
    CHECK(found != 0);
    if (found == 0) {
        return;
    }
    first = found->serial;
    CHECK(first != 0ul && found->program.major == 2ul &&
          found->program.pixel == 1ul && found->program.count == 2ul);
    CHECK(found->program.inst == found->inst &&
          found->inst[1].op == V9X_SM_OP_MOV);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_b, 7ul) == 0);

    /* The same handle again replaces it, with a new serial. */
    CHECK(v9x_d3d_ps9_create(table, 2ul, &serial, &owner_a, 7ul, ps20,
                             count) == V9X_SM_OK);
    found = v9x_d3d_ps9_find(table, 2ul, &owner_a, 7ul);
    CHECK(found != 0 && found->serial != first &&
          v9x_d3d_ps9_find(table, 2ul, &owner_b, 7ul) == 0);

    /* A malformed program creates nothing; a second owner's handle 7 is
     * its own; then the table is full. */
    CHECK(v9x_d3d_ps9_create(table, 2ul, &serial, &owner_b, 9ul, broken,
                             4ul) != V9X_SM_OK);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_b, 9ul) == 0);
    CHECK(v9x_d3d_ps9_create(table, 2ul, &serial, &owner_b, 7ul, ps20,
                             count) == V9X_SM_OK);
    CHECK(v9x_d3d_ps9_create(table, 2ul, &serial, &owner_b, 8ul, ps20,
                             count) == V9X_D3D_PS9_FULL);

    /* Delete one; forget an owner's. */
    v9x_d3d_ps9_delete(table, 2ul, &owner_a, 7ul);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_a, 7ul) == 0);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_b, 7ul) != 0);
    v9x_d3d_ps9_forget(table, 2ul, &owner_b);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_b, 7ul) == 0);
}

unsigned int v9x_run_d3d_ps9_tests(void)
{
    failures = 0u;
    wide_vertex_tests();
    constant_tests();
    table_tests();
    return failures;
}
