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
        /* A factor outside 0..1, which the runtime's software vertex
         * processing passes on as the program wrote it, is held to it
         * (V9XD9 SwvsRangeFogOver and FogUnder on the R7 250). */
        put(vertex + 40u, bits(3.0f));
        v9x_d3d_ps9_wide_vertex(&layout, set, vertex, out);
        CHECK(out[V9X_D3D_PS9_WIDE_FOG] == 1.0f);
        put(vertex + 40u, bits(-3.0f));
        v9x_d3d_ps9_wide_vertex(&layout, set, vertex, out);
        CHECK(out[V9X_D3D_PS9_WIDE_FOG] == 0.0f);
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

static V9X_D3D_PS9_SHADER table[4];
static V9X_SM_INST pool[V9X_D3D_PS9_PROGRAM_MAX + 8u];

static void table_tests(void)
{
    static const int owner_a = 1;
    static const int owner_b = 2;
    v9x_u32 serial = 0ul;
    v9x_u32 count = (v9x_u32)(sizeof(ps20) / sizeof(ps20[0]));
    const V9X_D3D_PS9_SHADER *found;
    v9x_u32 first;

    memset(table, 0, sizeof(table));
    CHECK(v9x_d3d_ps9_create(table, 2ul, pool, 64ul, &serial, &owner_a, 7ul,
                             ps20, count) == V9X_SM_OK);
    found = v9x_d3d_ps9_find(table, 2ul, &owner_a, 7ul);
    CHECK(found != 0);
    if (found == 0) {
        return;
    }
    first = found->serial;
    CHECK(first != 0ul && found->program.major == 2ul &&
          found->program.pixel == 1ul && found->program.count == 2ul);
    CHECK(found->program.inst >= pool && found->program.inst < pool + 64 &&
          found->program.room == 2ul &&
          found->program.inst[1].op == V9X_SM_OP_MOV);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_b, 7ul) == 0);

    /* The same handle again replaces it, with a new serial. */
    CHECK(v9x_d3d_ps9_create(table, 2ul, pool, 64ul, &serial, &owner_a, 7ul,
                             ps20, count) == V9X_SM_OK);
    found = v9x_d3d_ps9_find(table, 2ul, &owner_a, 7ul);
    CHECK(found != 0 && found->serial != first &&
          v9x_d3d_ps9_find(table, 2ul, &owner_b, 7ul) == 0);

    /* A malformed program creates nothing; a second owner's handle 7 is
     * its own; then the table is full. */
    CHECK(v9x_d3d_ps9_create(table, 2ul, pool, 64ul, &serial, &owner_b, 9ul,
                             broken, 4ul) != V9X_SM_OK);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_b, 9ul) == 0);
    CHECK(v9x_d3d_ps9_create(table, 2ul, pool, 64ul, &serial, &owner_b, 7ul,
                             ps20, count) == V9X_SM_OK);
    CHECK(v9x_d3d_ps9_create(table, 2ul, pool, 64ul, &serial, &owner_b, 8ul,
                             ps20, count) == V9X_D3D_PS9_FULL);

    /* Delete one; forget an owner's. */
    v9x_d3d_ps9_delete(table, 2ul, &owner_a, 7ul);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_a, 7ul) == 0);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_b, 7ul) != 0);
    v9x_d3d_ps9_forget(table, 2ul, &owner_b);
    CHECK(v9x_d3d_ps9_find(table, 2ul, &owner_b, 7ul) == 0);
}

/* A ps_3_0 of n entries: n - 1 times mov oC0, c0, after def c0. */
static v9x_u32 movs_tokens[4u + 6u + 3u * (V9X_D3D_PS9_PROGRAM_MAX + 2u)];

static v9x_u32 movs(v9x_u32 n)
{
    v9x_u32 at = 0ul;
    v9x_u32 i;

    movs_tokens[at++] = 0xffff0300ul;
    movs_tokens[at++] = 0x05000051ul;
    movs_tokens[at++] = 0xa00f0000ul;
    for (i = 0ul; i < 4ul; ++i) {
        movs_tokens[at++] = 0x3f000000ul;
    }
    for (i = 1ul; i < n; ++i) {
        movs_tokens[at++] = 0x02000001ul;
        movs_tokens[at++] = 0x800f0800ul;
        movs_tokens[at++] = 0xa0e40000ul;
    }
    movs_tokens[at++] = 0x0000fffful;
    return at;
}

/*
 * The instruction pool (the 512-slot step before the PS 3.0 claim): each
 * shader takes from one pool only the entries it parsed, a freed run is
 * taken again, a program finds the largest free run or none, and one
 * program takes at most V9X_D3D_PS9_PROGRAM_MAX, ps_3_0's 512 slots with
 * its dcls and defs.
 */
static void pool_tests(void)
{
    static const int owner = 3;
    v9x_u32 serial = 0ul;
    const V9X_D3D_PS9_SHADER *a;
    const V9X_D3D_PS9_SHADER *b;
    const V9X_D3D_PS9_SHADER *c;
    v9x_u32 n;

    /* Three of 10 in a pool of 30, packed; a fourth finds no room. */
    memset(table, 0, sizeof(table));
    for (n = 1ul; n <= 3ul; ++n) {
        CHECK(v9x_d3d_ps9_create(table, 4ul, pool, 30ul, &serial, &owner, n,
                                 movs_tokens, movs(10ul)) == V9X_SM_OK);
    }
    a = v9x_d3d_ps9_find(table, 4ul, &owner, 1ul);
    b = v9x_d3d_ps9_find(table, 4ul, &owner, 2ul);
    c = v9x_d3d_ps9_find(table, 4ul, &owner, 3ul);
    CHECK(a != 0 && b != 0 && c != 0);
    if (a == 0 || b == 0 || c == 0) {
        return;
    }
    CHECK(a->program.count == 10ul && a->program.room == 10ul);
    CHECK(b->program.inst == a->program.inst + 10 &&
          c->program.inst == b->program.inst + 10);
    CHECK(v9x_d3d_ps9_create(table, 4ul, pool, 30ul, &serial, &owner, 4ul,
                             movs_tokens, movs(1ul)) == V9X_D3D_PS9_FULL);

    /* The middle freed: 10 fit there, 11 do not; the others stay put. */
    v9x_d3d_ps9_delete(table, 4ul, &owner, 2ul);
    CHECK(v9x_d3d_ps9_create(table, 4ul, pool, 30ul, &serial, &owner, 5ul,
                             movs_tokens, movs(11ul)) == V9X_D3D_PS9_FULL);
    CHECK(v9x_d3d_ps9_create(table, 4ul, pool, 30ul, &serial, &owner, 5ul,
                             movs_tokens, movs(10ul)) == V9X_SM_OK);
    b = v9x_d3d_ps9_find(table, 4ul, &owner, 5ul);
    CHECK(b != 0 && b->program.inst == a->program.inst + 10 &&
          c->program.inst[9].op == V9X_SM_OP_MOV);

    /* Replacing a handle frees its run before it parses again: 30, the
     * whole pool, fit over the 10 it had. */
    v9x_d3d_ps9_forget(table, 4ul, &owner);
    CHECK(v9x_d3d_ps9_create(table, 4ul, pool, 30ul, &serial, &owner, 1ul,
                             movs_tokens, movs(10ul)) == V9X_SM_OK);
    CHECK(v9x_d3d_ps9_create(table, 4ul, pool, 30ul, &serial, &owner, 1ul,
                             movs_tokens, movs(30ul)) == V9X_SM_OK);

    /* PROGRAM_MAX entries fit a pool that has them; one more does not,
     * however large the pool. */
    memset(table, 0, sizeof(table));
    CHECK(v9x_d3d_ps9_create(table, 4ul, pool, V9X_D3D_PS9_PROGRAM_MAX + 8ul,
                             &serial, &owner, 1ul, movs_tokens,
                             movs(V9X_D3D_PS9_PROGRAM_MAX)) == V9X_SM_OK);
    memset(table, 0, sizeof(table));
    CHECK(v9x_d3d_ps9_create(table, 4ul, pool, V9X_D3D_PS9_PROGRAM_MAX + 8ul,
                             &serial, &owner, 1ul, movs_tokens,
                             movs(V9X_D3D_PS9_PROGRAM_MAX + 1ul)) !=
          V9X_SM_OK);
    memset(table, 0, sizeof(table));
}

/*
 * The core's own sizes against AquaMark 3, which creates 63 shaders on one
 * device (V9XPS.LOG on the t630, 2026-12-26) and lost every draw under the
 * last 31 to a 32-slot table: 63 of them live at once beside one of the
 * longest programs. Forty entries is more than its average. Then the slots
 * run out before the pool does with short programs.
 */
static void capacity_tests(void)
{
    static V9X_D3D_PS9_SHADER core_table[V9X_D3D_PS9_TABLE_SLOTS];
    static V9X_SM_INST core_pool[V9X_D3D_PS9_POOL];
    static const int owner = 4;
    v9x_u32 serial = 0ul;
    v9x_u32 refused = 0ul;
    v9x_u32 n;

    CHECK(v9x_d3d_ps9_create(core_table, V9X_D3D_PS9_TABLE_SLOTS, core_pool,
                             V9X_D3D_PS9_POOL, &serial, &owner, 100000ul,
                             movs_tokens, movs(V9X_D3D_PS9_PROGRAM_MAX)) ==
          V9X_SM_OK);
    for (n = 1ul; n <= 63ul; ++n) {
        if (v9x_d3d_ps9_create(core_table, V9X_D3D_PS9_TABLE_SLOTS,
                               core_pool, V9X_D3D_PS9_POOL, &serial, &owner,
                               n, movs_tokens, movs(40ul)) != V9X_SM_OK) {
            ++refused;
        }
    }
    CHECK(refused == 0ul);
    for (n = 1ul; n <= 63ul; ++n) {
        CHECK(v9x_d3d_ps9_find(core_table, V9X_D3D_PS9_TABLE_SLOTS, &owner,
                               n) != 0);
    }
    for (n = 64ul; n < V9X_D3D_PS9_TABLE_SLOTS; ++n) {
        CHECK(v9x_d3d_ps9_create(core_table, V9X_D3D_PS9_TABLE_SLOTS,
                                 core_pool, V9X_D3D_PS9_POOL, &serial,
                                 &owner, n, movs_tokens, movs(8ul)) ==
              V9X_SM_OK);
    }
    CHECK(v9x_d3d_ps9_create(core_table, V9X_D3D_PS9_TABLE_SLOTS, core_pool,
                             V9X_D3D_PS9_POOL, &serial, &owner, n,
                             movs_tokens, movs(8ul)) == V9X_D3D_PS9_FULL);
}

/*
 * The per-draw wide-vertex cache: a vertex met again in the same draw is
 * found, by its address; a neighbour, a vertex a cache's length away and
 * anything after a reset are not.
 */
static V9X_D3D_PS9_CACHE cache;

static void far_cry_tests(void)
{
    static V9X_D3D_PS9_SHADER core_table[V9X_D3D_PS9_TABLE_SLOTS];
    static V9X_SM_INST core_pool[V9X_D3D_PS9_POOL];
    static const int owner = 5;
    v9x_u32 serial = 0ul;
    v9x_u32 lost = 0ul;
    v9x_u32 n;

    /* The Far Cry demo names pixel shaders up to 345 (V9XD7.LOG's dx9-lost
     * on the HD 5450, 2026-12-30), and lost every draw under those from 265
     * on to a table of 256. All live at once, at forty entries each. */
    for (n = 1ul; n <= 345ul; ++n) {
        if (v9x_d3d_ps9_create(core_table, V9X_D3D_PS9_TABLE_SLOTS,
                               core_pool, V9X_D3D_PS9_POOL, &serial, &owner,
                               n, movs_tokens, movs(40ul)) != V9X_SM_OK) {
            ++lost;
        }
    }
    CHECK(lost == 0ul);
}

/* One level of Portal names pixel shaders past 843, 58 DWORDs on average
 * (V9XPS.LOG on the RTX 3080, 2026-12-30), and larger games of its engine
 * follow. 3,000 at once, each found, and none of a context that ended. */
static void portal_tests(void)
{
    static V9X_D3D_PS9_SHADER core_table[V9X_D3D_PS9_TABLE_SLOTS];
    static V9X_SM_INST core_pool[V9X_D3D_PS9_POOL];
    static const int owner = 6;
    static const int other = 7;
    v9x_u32 serial = 0ul;
    v9x_u32 lost = 0ul;
    v9x_u32 n;

    CHECK(v9x_d3d_ps9_create(core_table, V9X_D3D_PS9_TABLE_SLOTS, core_pool,
                             V9X_D3D_PS9_POOL, &serial, &other, 9ul,
                             movs_tokens, movs(20ul)) == V9X_SM_OK);
    for (n = 1ul; n <= 3000ul; ++n) {
        if (v9x_d3d_ps9_create(core_table, V9X_D3D_PS9_TABLE_SLOTS,
                               core_pool, V9X_D3D_PS9_POOL, &serial, &owner,
                               n, movs_tokens, movs(20ul)) != V9X_SM_OK) {
            ++lost;
        }
    }
    CHECK(lost == 0ul);
    for (n = 1ul; n <= 3000ul; ++n) {
        const V9X_D3D_PS9_SHADER *found = v9x_d3d_ps9_find(
            core_table, V9X_D3D_PS9_TABLE_SLOTS, &owner, n);

        if (found == 0 || found->handle != n || found->owner != &owner) {
            ++lost;
        }
    }
    CHECK(lost == 0ul);
    v9x_d3d_ps9_forget(core_table, V9X_D3D_PS9_TABLE_SLOTS, &owner);
    CHECK(v9x_d3d_ps9_find(core_table, V9X_D3D_PS9_TABLE_SLOTS, &owner,
                           9ul) == 0);
    CHECK(v9x_d3d_ps9_find(core_table, V9X_D3D_PS9_TABLE_SLOTS, &other,
                           9ul) != 0);
}

/* One render target is claimed, so what a shader writes to oC1-oC3 goes
 * nowhere, and no engine is to refuse it for that: 69 of Portal's do. */
static void outputs_tests(void)
{
    static V9X_D3D_PS9_SHADER one[2];
    static V9X_SM_INST pool[2u * V9X_D3D_PS9_PROGRAM_MAX];
    static const int owner = 8;
    static const v9x_u32 four[] = {
        0xffff0200ul,
        0x0200001ful, 0x80000000ul, 0xb00f0000ul,   /* dcl t0 */
        0x02000001ul, 0x800f0000ul, 0xb0e40000ul,   /* mov r0, t0 */
        0x02000001ul, 0x800f0801ul, 0x80e40000ul,   /* mov oC1, r0 */
        0x02000001ul, 0x800f0800ul, 0x80e40000ul,   /* mov oC0, r0 */
        0x02000001ul, 0x800f0802ul, 0x80e40000ul,
        0x02000001ul, 0x800f0803ul, 0x80e40000ul,
        0x0000fffful
    };
    const V9X_D3D_PS9_SHADER *found;
    v9x_u32 serial = 0ul;

    CHECK(v9x_d3d_ps9_create(one, 2ul, pool, 2ul * V9X_D3D_PS9_PROGRAM_MAX,
                             &serial, &owner, 1ul, four,
                             sizeof(four) / sizeof(four[0])) == V9X_SM_OK);
    found = v9x_d3d_ps9_find(one, 2ul, &owner, 1ul);
    CHECK(found != 0);
    if (found != 0) {
        CHECK(found->program.count == 3ul);
        CHECK(found->program.room == 3ul);
        CHECK(found->program.inst[1].dst.file == V9X_SM_FILE_TEMP);
        CHECK(found->program.inst[2].dst.file == V9X_SM_FILE_COLOROUT &&
              found->program.inst[2].dst.index == 0u);
    }
}

static void cache_tests(void)
{
    static v9x_u8 stream[(V9X_D3D_PS9_CACHE_SLOTS + 4u) * 32u];
    const v9x_u32 stride = 32ul;
    const v9x_u8 *a = stream + 3u * stride;
    const v9x_u8 *b = a + stride;
    const v9x_u8 *far_a = a + V9X_D3D_PS9_CACHE_SLOTS * stride;
    float *slot;
    float *again;
    int hit = 1;

    memset(&cache, 0, sizeof(cache));
    v9x_d3d_ps9_cache_reset(&cache, stride);
    slot = v9x_d3d_ps9_cache_find(&cache, a, &hit);
    CHECK(slot != 0 && hit == 0);
    slot[0] = 7.0f;
    again = v9x_d3d_ps9_cache_find(&cache, a, &hit);
    CHECK(again == slot && hit == 1 && again[0] == 7.0f);
    /* The next vertex: its own slot, a miss. */
    again = v9x_d3d_ps9_cache_find(&cache, b, &hit);
    CHECK(again != slot && hit == 0);
    /* One the cache's length away shares a's slot: a miss that takes it,
     * and then a itself misses. */
    again = v9x_d3d_ps9_cache_find(&cache, far_a, &hit);
    CHECK(again == slot && hit == 0);
    again = v9x_d3d_ps9_cache_find(&cache, a, &hit);
    CHECK(again == slot && hit == 0);
    /* A new draw forgets everything, without clearing the tags. */
    v9x_d3d_ps9_cache_reset(&cache, stride);
    (void)v9x_d3d_ps9_cache_find(&cache, a, &hit);
    CHECK(hit == 0);
    (void)v9x_d3d_ps9_cache_find(&cache, a, &hit);
    CHECK(hit == 1);
    /* A stride of zero caches nothing, and counts nothing. */
    CHECK(cache.hits == 2ul);
    v9x_d3d_ps9_cache_reset(&cache, 0ul);
    CHECK(v9x_d3d_ps9_cache_find(&cache, a, &hit) == 0 && hit == 0);
    CHECK(v9x_d3d_ps9_cache_find(&cache, a, &hit) == 0 && hit == 0);
    CHECK(cache.hits == 2ul);
}

unsigned int v9x_run_d3d_ps9_tests(void)
{
    failures = 0u;
    cache_tests();
    wide_vertex_tests();
    constant_tests();
    table_tests();
    pool_tests();
    capacity_tests();
    far_cry_tests();
    portal_tests();
    outputs_tests();
    return failures;
}
