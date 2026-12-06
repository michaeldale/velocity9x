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

unsigned int v9x_run_d3d_dp2_dx9_tests(void)
{
    failures = 0u;
    decl_tests();
    fixed_tests();
    variable_tests();
    bound_tests();
    handed_back_tests();
    return failures;
}
