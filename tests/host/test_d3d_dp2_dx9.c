/*
 * The DirectX 9 records of the DrawPrimitives2 walker (d3d_dp2.h): their
 * lengths, from the Windows SDK's um\d3dhal.h 1460-1622 as tabled in
 * docs\specifications\ddi9-on-win9x.md section 5, and what comes back to
 * the runtime.
 */
#include <stdio.h>
#include <string.h>
#include "../../src/display32/d3d/d3d_dp2.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

static v9x_u32 command_words[256];
#define COMMANDS ((v9x_u8 *)command_words)
static v9x_u32 used;

static void put8(v9x_u32 value) { COMMANDS[used++] = (v9x_u8)value; }
static void put16(v9x_u32 value) { put8(value & 0xfful); put8(value >> 8); }
static void put32(v9x_u32 value)
{
    put16(value & 0xfffful);
    put16(value >> 16);
}
static void command(v9x_u32 op, v9x_u32 count)
{
    put8(op); put8(0ul); put16(count);
}
static void zeros(v9x_u32 bytes)
{
    v9x_u32 i;

    for (i = 0ul; i < bytes; ++i) {
        put8(0ul);
    }
}

/* What the dx9 sink was handed. */
static v9x_u32 dx9_ops[16];
static v9x_u32 dx9_counts[16];
static v9x_u32 dx9_lengths[16];
static v9x_u32 dx9_calls;
static int dx9_answer = 1;

static int on_dx9(void *user, v9x_u32 op, v9x_u32 count,
                  const v9x_u8 *payload, v9x_u32 bytes)
{
    (void)user; (void)payload;
    if (dx9_calls < 16ul) {
        dx9_ops[dx9_calls] = op;
        dx9_counts[dx9_calls] = count;
        dx9_lengths[dx9_calls] = bytes;
    }
    ++dx9_calls;
    return dx9_answer;
}

static void on_state(void *user, v9x_u32 state, v9x_u32 value)
{
    (void)user; (void)state; (void)value;
}

static void on_stage(void *user, v9x_u32 stage, v9x_u32 state,
                     v9x_u32 value)
{
    (void)user; (void)stage; (void)state; (void)value;
}

static void on_list(void *user, const v9x_u8 *first, v9x_u32 triangles)
{
    (void)user; (void)first; (void)triangles;
}

static void on_fan(void *user, const v9x_u8 *first, v9x_u32 vertices)
{
    (void)user; (void)first; (void)vertices;
}

static void on_triangle(void *user, const v9x_u8 *a, const v9x_u8 *b,
                        const v9x_u8 *c)
{
    (void)user; (void)a; (void)b; (void)c;
}

static void reset(void)
{
    used = 0ul;
    dx9_calls = 0ul;
    dx9_answer = 1;
    memset(command_words, 0, sizeof(command_words));
}

static void walk(int with_dx9, V9X_DP2_RESULT *result)
{
    V9X_DP2_SINK sink;
    V9X_DP2_STREAM stream;

    memset(&sink, 0, sizeof(sink));
    sink.render_state = on_state;
    sink.stage_state = on_stage;
    sink.list = on_list;
    sink.fan = on_fan;
    sink.triangle = on_triangle;
    sink.dx9 = with_dx9 ? on_dx9 : 0;
    stream.commands = COMMANDS;
    stream.command_bytes = used;
    stream.vertices = 0;
    stream.vertex_count = 0ul;
    stream.vertex_stride = 0ul;
    v9x_dp2_walk(&stream, &sink, result);
}

/* Two entries of a fixed-size record, then a one-entry SETDEPTHSTENCIL:
 * the walk consumes both whole, which only a right length allows. */
static void fixed_length(v9x_u32 op, v9x_u32 entry)
{
    V9X_DP2_RESULT result;

    reset();
    command(op, 2ul);
    zeros(2ul * entry);
    command(V9X_DP2OP_SETDEPTHSTENCIL, 1ul);
    put32(7ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_OK);
    CHECK(result.records == 2ul);
    CHECK(dx9_calls == 2ul);
    CHECK(dx9_ops[0] == op && dx9_counts[0] == 2ul);
    CHECK(dx9_lengths[0] == 2ul * entry);
    CHECK(dx9_ops[1] == V9X_DP2OP_SETDEPTHSTENCIL && dx9_lengths[1] == 4ul);
    if (result.status != V9X_DP2_OK || dx9_lengths[0] != 2ul * entry) {
        printf("  (op %lu)\n", (unsigned long)op);
    }
}

static void fixed_tests(void)
{
    fixed_length(V9X_DP2OP_DELETEVERTEXSHADERDECL, 4ul);
    fixed_length(V9X_DP2OP_SETVERTEXSHADERDECL, 4ul);
    fixed_length(V9X_DP2OP_DELETEVERTEXSHADERFUNC, 4ul);
    fixed_length(V9X_DP2OP_SETVERTEXSHADERFUNC, 4ul);
    fixed_length(V9X_DP2OP_SETSCISSORRECT, 16ul);       /* RECT */
    fixed_length(V9X_DP2OP_SETSTREAMSOURCE2, 16ul);
    /* Source, RECTL, level, destination, RECTL, level, flags. */
    fixed_length(V9X_DP2OP_BLT, 52ul);
    fixed_length(V9X_DP2OP_COLORFILL, 24ul);
    fixed_length(V9X_DP2OP_CREATEQUERY, 8ul);
    fixed_length(V9X_DP2OP_SETRENDERTARGET2, 8ul);
    fixed_length(V9X_DP2OP_SETDEPTHSTENCIL, 4ul);
    fixed_length(V9X_DP2OP_GENERATEMIPSUBLEVELS, 8ul);
    fixed_length(V9X_DP2OP_DELETEQUERY, 4ul);
    fixed_length(V9X_DP2OP_ISSUEQUERY, 8ul);
    fixed_length(V9X_DP2OP_SETSTREAMSOURCEFREQ, 8ul);
    fixed_length(V9X_DP2OP_SURFACEBLT, 52ul);
}

static void variable_tests(void)
{
    V9X_DP2_RESULT result;

    /* A declaration: handle, three elements of eight bytes. */
    reset();
    command(V9X_DP2OP_CREATEVERTEXSHADERDECL, 1ul);
    put32(3ul); put32(3ul);
    zeros(24ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_OK && dx9_lengths[0] == 32ul);

    /* A function: handle, 12 bytes of tokens. */
    reset();
    command(V9X_DP2OP_CREATEVERTEXSHADERFUNC, 1ul);
    put32(5ul); put32(12ul);
    zeros(12ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_OK && dx9_lengths[0] == 20ul);

    /* Integer constants are four INT32s a register; BOOLs one DWORD. */
    reset();
    command(V9X_DP2OP_SETPIXELSHADERCONSTI, 1ul);
    put32(0ul); put32(2ul);
    zeros(32ul);
    command(V9X_DP2OP_SETVERTEXSHADERCONSTB, 1ul);
    put32(0ul); put32(3ul);
    zeros(12ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_OK && result.records == 2ul);
    CHECK(dx9_lengths[0] == 40ul && dx9_lengths[1] == 20ul);

    /* Two entries, each with its own count. */
    reset();
    command(V9X_DP2OP_SETPIXELSHADERCONSTB, 2ul);
    put32(0ul); put32(1ul); put32(1ul);
    put32(4ul); put32(2ul); put32(1ul); put32(0ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_OK && dx9_lengths[0] == 28ul);
}

static void bound_tests(void)
{
    V9X_DP2_RESULT result;

    /* A declaration longer than the buffer. */
    reset();
    command(V9X_DP2OP_CREATEVERTEXSHADERDECL, 1ul);
    put32(3ul); put32(4ul);
    zeros(24ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_MALFORMED && dx9_calls == 0ul);

    /* A count whose byte length would wrap 32 bits. */
    reset();
    command(V9X_DP2OP_SETVERTEXSHADERCONSTI, 1ul);
    put32(0ul); put32(0x10000001ul);
    zeros(16ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_MALFORMED && dx9_calls == 0ul);

    reset();
    command(V9X_DP2OP_SETPIXELSHADERCONSTB, 1ul);
    put32(0ul); put32(0x40000001ul);
    zeros(4ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_MALFORMED && dx9_calls == 0ul);

    /* A fixed record one byte short. */
    reset();
    command(V9X_DP2OP_SETSTREAMSOURCE2, 1ul);
    zeros(15ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_MALFORMED);
}

static void handed_back_tests(void)
{
    V9X_DP2_RESULT result;

    /* No dx9 sink: back to the runtime, at the record. */
    reset();
    command(V9X_DP2OP_SETDEPTHSTENCIL, 1ul);
    put32(7ul);
    walk(0, &result);
    CHECK(result.status == V9X_DP2_UNPARSED);
    CHECK(result.stop_offset == 0ul);
    CHECK(result.stop_op == V9X_DP2OP_SETDEPTHSTENCIL);

    /* The sink declining is the same. */
    reset();
    command(V9X_DP2OP_SETDEPTHSTENCIL, 1ul);
    put32(7ul);
    dx9_answer = 0;
    walk(1, &result);
    CHECK(result.status == V9X_DP2_UNPARSED && dx9_calls == 1ul);

    /* The responses come only from a driver ("Can come only from
     * driver", um\d3dhal.h 967-968), and 78 and 92 are no record. */
    reset();
    command(V9X_DP2OP_RESPONSEQUERY, 1ul);
    put32(1ul); put32(0ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_UNPARSED && dx9_calls == 0ul);

    reset();
    command(78ul, 1ul);
    put32(0ul);
    walk(1, &result);
    CHECK(result.status == V9X_DP2_UNPARSED && dx9_calls == 0ul);
}

/* One D3DVERTEXELEMENT9, little-endian, at e. */
static void element(v9x_u8 *e, v9x_u32 stream, v9x_u32 offset,
                    v9x_u32 type, v9x_u32 usage, v9x_u32 index)
{
    e[0] = (v9x_u8)stream;
    e[1] = (v9x_u8)(stream >> 8);
    e[2] = (v9x_u8)offset;
    e[3] = (v9x_u8)(offset >> 8);
    e[4] = (v9x_u8)type;
    e[5] = 0u;                  /* D3DDECLMETHOD_DEFAULT */
    e[6] = (v9x_u8)usage;
    e[7] = (v9x_u8)index;
}

/* d3d9types.h: types FLOAT1 0, FLOAT2 1, FLOAT3 2, FLOAT4 3, D3DCOLOR 4,
 * UBYTE4 5, UNUSED 17; usages POSITION 0, NORMAL 3, PSIZE 4, TEXCOORD 5,
 * POSITIONT 9, COLOR 10. */
static void decl_tests(void)
{
    v9x_u8 e[8 * 8];
    v9x_u32 fvf;

    /* What the runtime made of V9XD9's SetFVF(XYZRHW | DIFFUSE). */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 4, 10, 0);
    fvf = 0xdeadul;
    CHECK(v9x_dp2_decl_fvf(e, 2ul, &fvf) && fvf == 0x044ul);

    /* XYZ, NORMAL, DIFFUSE, SPECULAR, TEX0 FLOAT2, TEX1 FLOAT3:
     * 0x002 | 0x010 | 0x040 | 0x080 | 2 sets (0x200) | set 1 as
     * TEXCOORDSIZE3 (1 << 18), with an end marker after. */
    element(e, 0, 0, 2, 0, 0);
    element(e + 8, 0, 12, 2, 3, 0);
    element(e + 16, 0, 24, 4, 10, 0);
    element(e + 24, 0, 28, 4, 10, 1);
    element(e + 32, 0, 32, 1, 5, 0);
    element(e + 40, 0, 40, 2, 5, 1);
    element(e + 48, 0xff, 0, 17, 0, 0);
    CHECK(v9x_dp2_decl_fvf(e, 7ul, &fvf) &&
          fvf == (0x002ul | 0x010ul | 0x040ul | 0x080ul | 0x200ul |
                  (1ul << 18)));

    /* A gap an FVF would not leave. */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 20, 4, 10, 0);
    CHECK(!v9x_dp2_decl_fvf(e, 2ul, &fvf));
    /* A second stream. */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 1, 0, 4, 10, 0);
    CHECK(!v9x_dp2_decl_fvf(e, 2ul, &fvf));
    /* Specular alone is an FVF (XYZRHW | SPECULAR); specular then
     * diffuse is out of FVF order. */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 4, 10, 1);
    CHECK(v9x_dp2_decl_fvf(e, 2ul, &fvf) && fvf == 0x084ul);
    element(e + 16, 0, 20, 4, 10, 0);
    CHECK(!v9x_dp2_decl_fvf(e, 3ul, &fvf));
    /* A type no FVF field has (UBYTE4 colour). */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 5, 10, 0);
    CHECK(!v9x_dp2_decl_fvf(e, 2ul, &fvf));
    /* No position. */
    element(e, 0, 0, 4, 10, 0);
    CHECK(!v9x_dp2_decl_fvf(e, 1ul, &fvf));
}

static float as_float32(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

static v9x_u32 as_bits32(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/*
 * Declarations no FVF describes, as a layout (the PS 3.0 step;
 * docs\decisions\2026-12-06-sm3-swvp-measurement.md). FOG is usage 11.
 */
static void decl_layout_tests(void)
{
    v9x_u8 e[12 * 8];
    V9X_DP2_FVF f;
    v9x_u32 in[12];
    v9x_u32 out[8];
    float rgba[4];
    v9x_u32 i;

    /* The runtime's for sm3_vs_outputs.fx's vs_3_0 (measured): POSITIONT
     * FLOAT4, TEXCOORD0-7 FLOAT4, COLOR0-1 FLOAT4, 176 bytes. */
    element(e, 0, 0, 3, 9, 0);
    for (i = 0ul; i < 8ul; ++i) {
        element(e + 8ul * (i + 1ul), 0, 16 + 16 * (unsigned int)i, 3, 5,
                (unsigned int)i);
    }
    element(e + 72, 0, 144, 3, 10, 0);
    element(e + 80, 0, 160, 3, 10, 1);
    CHECK(!v9x_dp2_decl_fvf(e, 11ul, &in[0]));
    CHECK(v9x_dp2_decl_layout(e, 11ul, &f));
    CHECK(f.stride == 176ul && f.diffuse == 144ul && f.diffuse_floats == 4ul &&
          f.specular == 160ul && f.specular_floats == 4ul &&
          f.fog == V9X_DP2_FVF_ABSENT && f.tex_sets == 8ul &&
          f.tex0 == 16ul && f.tex0_floats == 4ul);
    for (i = 0ul; i < 8ul; ++i) {
        CHECK(f.tex[i] == 16ul + 16ul * i && f.tex_floats[i] == 4ul);
    }

    /* A set left out: TEXCOORD3 alone, after a FLOAT4 colour. Sets 0-2
     * are absent, set 3 is at 32. With an end marker. */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 3, 10, 0);
    element(e + 16, 0, 32, 1, 5, 3);
    element(e + 24, 0xff, 0, 17, 0, 0);
    CHECK(v9x_dp2_decl_layout(e, 4ul, &f));
    CHECK(f.stride == 40ul && f.diffuse == 16ul && f.diffuse_floats == 4ul &&
          f.specular == V9X_DP2_FVF_ABSENT && f.tex_sets == 4ul &&
          f.tex[0] == V9X_DP2_FVF_ABSENT && f.tex[2] == V9X_DP2_FVF_ABSENT &&
          f.tex0 == V9X_DP2_FVF_ABSENT && f.tex[3] == 32ul &&
          f.tex_floats[3] == 2ul);

    /* A fog element (FOG FLOAT1), and a point size, which is read by
     * nothing. A D3DCOLOR colour keeps its packed form. */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 0, 4, 0);
    element(e + 16, 0, 20, 4, 10, 1);
    element(e + 24, 0, 24, 0, 11, 0);
    CHECK(v9x_dp2_decl_layout(e, 4ul, &f));
    CHECK(f.stride == 28ul && f.fog == 24ul && f.specular == 20ul &&
          f.specular_floats == 0ul && f.diffuse == V9X_DP2_FVF_ABSENT &&
          f.tex_sets == 0ul);
    /* Slice 5f6: the point size is placed (PSIZE FLOAT1 at 16), and a
     * declaration without one has none. */
    CHECK(f.psize == 16ul);
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 4, 10, 0);
    CHECK(v9x_dp2_decl_layout(e, 2ul, &f) && f.psize == V9X_DP2_FVF_ABSENT);
    /* PSIZE as anything but FLOAT1, or twice, is refused. */
    element(e + 8, 0, 16, 1, 4, 0);
    CHECK(!v9x_dp2_decl_layout(e, 2ul, &f));
    element(e + 8, 0, 16, 0, 4, 0);
    element(e + 16, 0, 20, 0, 4, 0);
    CHECK(!v9x_dp2_decl_layout(e, 3ul, &f));

    /* An FVF's layout has packed colours and no fog. */
    CHECK(v9x_dp2_fvf_layout(0x1c4ul, &f) && f.diffuse_floats == 0ul &&
          f.specular_floats == 0ul && f.fog == V9X_DP2_FVF_ABSENT);

    /* Refused: what a transformed vertex should not carry, or the core
     * cannot place. */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 2, 3, 0);             /* NORMAL */
    CHECK(!v9x_dp2_decl_layout(e, 2ul, &f));
    element(e + 8, 1, 0, 3, 10, 0);             /* a second stream */
    CHECK(!v9x_dp2_decl_layout(e, 2ul, &f));
    element(e + 8, 0, 16, 6, 10, 0);            /* SHORT2 colour */
    CHECK(!v9x_dp2_decl_layout(e, 2ul, &f));
    element(e + 8, 0, 18, 1, 5, 0);             /* not on a DWORD */
    CHECK(!v9x_dp2_decl_layout(e, 2ul, &f));
    element(e + 8, 0, 16, 1, 5, 0);             /* TEXCOORD0 twice */
    element(e + 16, 0, 24, 1, 5, 0);
    CHECK(!v9x_dp2_decl_layout(e, 3ul, &f));
    element(e + 8, 0, 16, 1, 5, 8);             /* TEXCOORD8 */
    CHECK(!v9x_dp2_decl_layout(e, 2ul, &f));
    element(e + 8, 0, 16, 3, 10, 2);            /* COLOR2 */
    CHECK(!v9x_dp2_decl_layout(e, 2ul, &f));
    element(e, 0, 0, 2, 0, 0);                  /* untransformed */
    CHECK(!v9x_dp2_decl_layout(e, 1ul, &f));
    element(e, 0, 16, 3, 9, 0);                 /* position not first */
    element(e + 8, 0, 0, 3, 10, 0);
    CHECK(!v9x_dp2_decl_layout(e, 2ul, &f));

    /* Colours as floats: a packed one by its bytes, a float one as read,
     * FLOAT2 filled out as (x, y, 0, 1). */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 4, 10, 0);
    element(e + 16, 0, 20, 1, 10, 1);
    CHECK(v9x_dp2_decl_layout(e, 3ul, &f) && f.stride == 28ul);
    in[4] = 0x80ff4000ul;
    in[5] = as_bits32(0.5f);
    in[6] = as_bits32(2.0f);
    CHECK(v9x_dp2_fvf_color(&f, 0ul, (const v9x_u8 *)in, rgba) &&
          rgba[0] == 1.0f && rgba[1] == 64.0f / 255.0f && rgba[2] == 0.0f &&
          rgba[3] == 128.0f / 255.0f);
    CHECK(v9x_dp2_fvf_color(&f, 1ul, (const v9x_u8 *)in, rgba) &&
          rgba[0] == 0.5f && rgba[1] == 2.0f && rgba[2] == 0.0f &&
          rgba[3] == 1.0f);

    /* The fixed-function vertex packs a float colour, saturated and
     * rounded: (2, 0.5, -1, 0.25) is A 40h R FFh G 80h B 00h. A set left
     * out reads as no coordinates. */
    element(e, 0, 0, 3, 9, 0);
    element(e + 8, 0, 16, 3, 10, 0);
    element(e + 16, 0, 32, 1, 5, 1);
    CHECK(v9x_dp2_decl_layout(e, 3ul, &f));
    in[0] = 1ul; in[1] = 2ul; in[2] = 3ul; in[3] = 4ul;
    in[4] = as_bits32(2.0f);
    in[5] = as_bits32(0.5f);
    in[6] = as_bits32(-1.0f);
    in[7] = as_bits32(0.25f);
    in[8] = as_bits32(0.75f);
    in[9] = as_bits32(0.125f);
    v9x_dp2_fvf_convert_set(&f, 0ul, (const v9x_u8 *)in, (v9x_u8 *)out);
    CHECK(out[0] == 1ul && out[3] == 4ul && out[4] == 0x40ff8000ul &&
          out[5] == 0xff000000ul && out[6] == 0ul && out[7] == 0ul);
    v9x_dp2_fvf_convert_set(&f, 1ul, (const v9x_u8 *)in, (v9x_u8 *)out);
    CHECK(as_float32(out[6]) == 0.75f && as_float32(out[7]) == 0.125f);
}

unsigned int v9x_run_d3d_dp2_dx9_tests(void)
{
    failures = 0u;
    decl_tests();
    decl_layout_tests();
    fixed_tests();
    variable_tests();
    bound_tests();
    handed_back_tests();
    return failures;
}
