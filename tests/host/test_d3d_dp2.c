#include <stdio.h>
#include <string.h>
#include "../../src/display32/d3d/d3d_dp2.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define STRIDE 32ul
#define POOL 16ul

/* A stand-in vertex pool: what the walker hands back is a pointer, and the
 * test turns it back into an index. */
static v9x_u8 pool[POOL * STRIDE];

/* The command buffer, DWORD aligned so the _IMM padding is predictable. */
static v9x_u32 command_words[128];
#define COMMANDS ((v9x_u8 *)command_words)
static v9x_u32 used;

typedef struct capture {
    v9x_u32 states[8][2];
    v9x_u32 state_count;
    v9x_u32 stages[4][3];
    v9x_u32 stage_count;
    /* Triangles as vertex numbers; a negative-free encoding: an _IMM vertex
     * is 100 + its position in the inline run. */
    v9x_u32 tris[16][3];
    v9x_u32 tri_count;
    const v9x_u8 *imm_base;
} CAPTURE;

static v9x_u32 number(CAPTURE *c, const v9x_u8 *v)
{
    if (v >= pool && v < pool + sizeof(pool)) {
        return (v9x_u32)((v - pool) / STRIDE);
    }
    if (c->imm_base != 0 && v >= c->imm_base) {
        return 100ul + (v9x_u32)((v - c->imm_base) / STRIDE);
    }
    return 999ul;
}

static void on_state(void *user, v9x_u32 state, v9x_u32 value)
{
    CAPTURE *c = (CAPTURE *)user;

    if (c->state_count < 8ul) {
        c->states[c->state_count][0] = state;
        c->states[c->state_count][1] = value;
    }
    ++c->state_count;
}

static void on_stage(void *user, v9x_u32 stage, v9x_u32 state, v9x_u32 value)
{
    CAPTURE *c = (CAPTURE *)user;

    if (c->stage_count < 4ul) {
        c->stages[c->stage_count][0] = stage;
        c->stages[c->stage_count][1] = state;
        c->stages[c->stage_count][2] = value;
    }
    ++c->stage_count;
}

static void add_tri(CAPTURE *c, v9x_u32 a, v9x_u32 b, v9x_u32 d)
{
    if (c->tri_count < 16ul) {
        c->tris[c->tri_count][0] = a;
        c->tris[c->tri_count][1] = b;
        c->tris[c->tri_count][2] = d;
    }
    ++c->tri_count;
}

static void on_triangle(void *user, const v9x_u8 *a, const v9x_u8 *b,
                        const v9x_u8 *d)
{
    CAPTURE *c = (CAPTURE *)user;

    add_tri(c, number(c, a), number(c, b), number(c, d));
}

static void on_list(void *user, const v9x_u8 *first, v9x_u32 triangles)
{
    CAPTURE *c = (CAPTURE *)user;
    v9x_u32 i;

    for (i = 0ul; i < triangles; ++i) {
        add_tri(c, number(c, first + (i * 3ul) * STRIDE),
                number(c, first + (i * 3ul + 1ul) * STRIDE),
                number(c, first + (i * 3ul + 2ul) * STRIDE));
    }
}

static void on_fan(void *user, const v9x_u8 *first, v9x_u32 vertices)
{
    CAPTURE *c = (CAPTURE *)user;
    v9x_u32 i;

    for (i = 1ul; i + 1ul < vertices; ++i) {
        add_tri(c, number(c, first), number(c, first + i * STRIDE),
                number(c, first + (i + 1ul) * STRIDE));
    }
}

static v9x_u32 records_seen;
static v9x_u32 record_bytes;
static v9x_u32 last_record_op;

static void on_record(void *user, v9x_u32 op, v9x_u32 count,
                      const v9x_u8 *payload, v9x_u32 bytes)
{
    (void)user; (void)count; (void)payload;
    ++records_seen;
    record_bytes += bytes;
    last_record_op = op;
}

static v9x_u32 lines_seen[8][2];
static v9x_u32 line_count;
static v9x_u32 points_seen[8];
static v9x_u32 point_count;

static void on_line(void *user, const v9x_u8 *a, const v9x_u8 *b)
{
    (void)user;
    if (line_count < 8ul) {
        lines_seen[line_count][0] = (v9x_u32)((a - pool) / STRIDE);
        lines_seen[line_count][1] = (v9x_u32)((b - pool) / STRIDE);
    }
    ++line_count;
}

static void on_point(void *user, const v9x_u8 *v)
{
    (void)user;
    if (point_count < 8ul) {
        points_seen[point_count] = (v9x_u32)((v - pool) / STRIDE);
    }
    ++point_count;
}

static float float_at(const v9x_u8 *p)
{
    float f;

    memcpy(&f, p, sizeof(f));
    return f;
}

static void set_xy(v9x_u8 *v, float x, float y)
{
    memcpy(v, &x, sizeof(x));
    memcpy(v + 4, &y, sizeof(y));
}

static void put8(v9x_u32 value) { COMMANDS[used++] = (v9x_u8)value; }
static void put16(v9x_u32 value) { put8(value & 0xfful); put8(value >> 8); }
static void put32(v9x_u32 value) { put16(value & 0xfffful); put16(value >> 16); }
static void command(v9x_u32 op, v9x_u32 count)
{
    put8(op); put8(0ul); put16(count);
}

/* The DirectX 7 sink: each record's opcode and length, taken. */
static v9x_u32 dx7_calls;
static v9x_u32 dx7_bytes;
static v9x_u32 dx7_ops[4];
static v9x_u32 dx7_lengths[4];

static int on_dx7(void *user, v9x_u32 op, v9x_u32 count,
                  const v9x_u8 *payload, v9x_u32 bytes)
{
    (void)user; (void)count; (void)payload;
    if (dx7_calls < 4ul) {
        dx7_ops[dx7_calls] = op;
        dx7_lengths[dx7_calls] = bytes;
    }
    ++dx7_calls;
    dx7_bytes += bytes;
    return 1;
}

/* The indexed-list sink: -1 leaves it unset, 0 declines, 1 takes. */
static int indexed_take = -1;
static v9x_u32 indexed_calls;
static v9x_u32 indexed_base;
static v9x_u32 indexed_triangles;
static const v9x_u8 *indexed_first;
static v9x_u16 indexed_words[6];

static int on_indexed(void *user, const v9x_u8 *first, v9x_u32 base,
                      const v9x_u8 *indices, v9x_u32 triangles)
{
    v9x_u32 i;

    (void)user;
    ++indexed_calls;
    indexed_base = base;
    indexed_first = first;
    indexed_triangles = triangles;
    for (i = 0ul; i < 6ul && i < triangles * 3ul; ++i) {
        indexed_words[i] = (v9x_u16)(indices[i * 2ul] |
                                     (indices[i * 2ul + 1ul] << 8));
    }
    return indexed_take;
}

/* The hold sink (a state block being recorded): -1 leaves it unset, 0
 * declines, 1 keeps every record offered. */
static int hold_take = -1;
static v9x_u32 hold_calls;
static v9x_u32 hold_ops[4];
static v9x_u32 hold_lengths[4];

static int on_hold(void *user, v9x_u32 op, const v9x_u8 *record,
                   v9x_u32 bytes)
{
    (void)user;
    if (hold_calls < 4ul) {
        hold_ops[hold_calls] = op;
        hold_lengths[hold_calls] = bytes;
    }
    ++hold_calls;
    return record[0] == (v9x_u8)op ? hold_take : 0;
}

static void walk(CAPTURE *c, V9X_DP2_RESULT *r)
{
    V9X_DP2_STREAM s;
    V9X_DP2_SINK k;

    s.commands = COMMANDS;
    s.command_bytes = used;
    s.vertices = pool;
    s.vertex_count = POOL;
    s.vertex_stride = STRIDE;
    k.user = c;
    k.render_state = on_state;
    k.stage_state = on_stage;
    k.list = on_list;
    k.fan = on_fan;
    k.triangle = on_triangle;
    k.record = 0;
    k.point = 0;
    k.line = 0;
    k.indexed_list = indexed_take >= 0 ? on_indexed : 0;
    k.dx7 = 0;
    k.dx8 = 0;
    k.dx9 = 0;
    k.hold = hold_take >= 0 ? on_hold : 0;
    v9x_dp2_walk(&s, &k, r);
}

static int tri_is(const CAPTURE *c, v9x_u32 n, v9x_u32 a, v9x_u32 b,
                  v9x_u32 d)
{
    return c->tris[n][0] == a && c->tris[n][1] == b && c->tris[n][2] == d;
}

unsigned int v9x_run_d3d_dp2_tests(void)
{
    CAPTURE c;
    V9X_DP2_RESULT r;
    v9x_u32 i;

    failures = 0u;

    /* States and a non-indexed list: the list is a window on the pool. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_RENDERSTATE, 2ul);
    put32(1ul); put32(0x1234ul);
    put32(22ul); put32(1ul);
    command(V9X_DP2OP_TRIANGLELIST, 2ul); put16(3ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK);
    CHECK(r.records == 2ul && r.stop_offset == used);
    CHECK(c.state_count == 2ul && c.states[0][0] == 1ul &&
          c.states[0][1] == 0x1234ul && c.states[1][0] == 22ul);
    CHECK(c.tri_count == 2ul && tri_is(&c, 0, 3, 4, 5) &&
          tri_is(&c, 1, 6, 7, 8));
    CHECK(r.triangles == 2ul && r.states == 2ul);
    CHECK((r.ops_seen[0] & (1ul << 8)) != 0ul &&
          (r.ops_seen[0] & (1ul << 18)) != 0ul);

    /* A state block being recorded: the walker offers each state record
     * whole, header included, and one kept is not applied; a draw is
     * never offered. Declined, the states apply as usual. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_RENDERSTATE, 2ul);
    put32(1ul); put32(0x1234ul);
    put32(22ul); put32(1ul);
    command(V9X_DP2OP_TEXTURESTAGESTATE, 1ul);
    put16(0ul); put16(1ul); put32(4ul);
    command(V9X_DP2OP_TRIANGLELIST, 1ul); put16(3ul);
    hold_take = 1; hold_calls = 0ul;
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && r.records == 3ul);
    CHECK(hold_calls == 2ul);
    CHECK(hold_ops[0] == V9X_DP2OP_RENDERSTATE && hold_lengths[0] == 20ul);
    CHECK(hold_ops[1] == V9X_DP2OP_TEXTURESTAGESTATE &&
          hold_lengths[1] == 12ul);
    CHECK(c.state_count == 0ul && c.stage_count == 0ul);
    CHECK(c.tri_count == 1ul);
    memset(&c, 0, sizeof(c));
    hold_take = 0; hold_calls = 0ul;
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && hold_calls == 2ul);
    CHECK(c.state_count == 2ul && c.stage_count == 1ul);
    hold_take = -1;

    /* A strip swaps every odd triangle's last two vertices: one winding,
     * and triangle i still starts at vertex i, whose colour flat shading
     * takes. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_TRIANGLESTRIP, 3ul); put16(0ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && c.tri_count == 3ul);
    CHECK(tri_is(&c, 0, 0, 1, 2) && tri_is(&c, 1, 1, 3, 2) &&
          tri_is(&c, 2, 2, 3, 4));

    /* An indexed strip is its start vertex (the DDK's D3DHAL_DP2STARTVERTEX,
     * d3ddx6.c), then count + 2 WORDs relative to it; read without the
     * start vertex every DX5 indexed strip at DDI 6 was malformed (V9XD32
     * T11, A8U4I5, 2026-10-24). Two triangles make seven WORDs, so the next
     * record starts two bytes off a DWORD boundary and must still parse. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_INDEXEDTRIANGLESTRIP, 2ul);
    put16(4ul); put16(1ul); put16(2ul); put16(3ul); put16(4ul);
    command(V9X_DP2OP_INDEXEDTRIANGLESTRIP, 1ul);
    put16(0ul); put16(1ul); put16(2ul); put16(3ul);
    command(V9X_DP2OP_RENDERSTATE, 1ul); put32(9ul); put32(2ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && r.records == 3ul);
    CHECK(c.tri_count == 3ul && tri_is(&c, 0, 5, 6, 7) &&
          tri_is(&c, 1, 6, 8, 7) && tri_is(&c, 2, 1, 2, 3));
    CHECK(c.state_count == 1ul && c.states[0][0] == 9ul &&
          c.states[0][1] == 2ul);

    /* Fans, indexed and not, keep the first vertex as every hub, named
     * last: flat shading gives a fan's triangle i vertex i + 1's colour.
     * An indexed fan's indices are relative to its start vertex. (The
     * plain fan is the sink's own, on_fan here.) */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_INDEXEDTRIANGLEFAN, 2ul);
    put16(1ul); put16(8ul); put16(0ul); put16(1ul); put16(2ul);
    command(V9X_DP2OP_TRIANGLEFAN, 1ul); put16(10ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && c.tri_count == 3ul);
    CHECK(tri_is(&c, 0, 1, 2, 9) && tri_is(&c, 1, 2, 3, 9) &&
          tri_is(&c, 2, 10, 11, 12));

    /* The two indexed-list forms: edge flags ignored, and indices relative
     * to the start vertex. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_INDEXEDTRIANGLELIST, 1ul);
    put16(4ul); put16(0ul); put16(15ul); put16(0x0007ul);
    command(V9X_DP2OP_INDEXEDTRIANGLELIST2, 1ul);
    put16(10ul); put16(0ul); put16(1ul); put16(2ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && c.tri_count == 2ul);
    CHECK(tri_is(&c, 0, 4, 0, 15) && tri_is(&c, 1, 10, 11, 12));

    /* An INDEXEDTRIANGLELIST2 the sink takes whole is not expanded: it is
     * handed the start vertex, its pool address and the index words. One
     * the sink declines is expanded triangle by triangle as before. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_INDEXEDTRIANGLELIST2, 2ul);
    put16(10ul); put16(0ul); put16(1ul); put16(2ul);
    put16(2ul); put16(1ul); put16(3ul);
    indexed_take = 1;
    indexed_calls = 0ul;
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && r.triangles == 2ul);
    CHECK(c.tri_count == 0ul && indexed_calls == 1ul);
    CHECK(indexed_base == 10ul && indexed_triangles == 2ul);
    CHECK(indexed_first == pool + 10ul * STRIDE);
    CHECK(indexed_words[0] == 0u && indexed_words[3] == 2u &&
          indexed_words[5] == 3u);
    memset(&c, 0, sizeof(c));
    indexed_take = 0;
    walk(&c, &r);
    CHECK(indexed_calls == 2ul && c.tri_count == 2ul);
    CHECK(tri_is(&c, 0, 10, 11, 12) && tri_is(&c, 1, 12, 11, 13));
    indexed_take = -1;

    /* A fan's inline vertices start at the next DWORD boundary. The record
     * here begins at offset 6, its edge flags end at 14, so two bytes of
     * padding put the vertices at 16 - and the record after them parses. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_TRIANGLESTRIP, 1ul);
    put16(1ul);
    CHECK(used == 6ul);
    command(V9X_DP2OP_TRIANGLEFAN_IMM, 1ul); put32(0ul);
    put16(0ul);
    c.imm_base = COMMANDS + used;
    CHECK(used == 16ul);
    for (i = 0ul; i < 3ul * STRIDE; ++i) {
        put8(0ul);
    }
    command(V9X_DP2OP_RENDERSTATE, 1ul); put32(7ul); put32(1ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && r.records == 3ul);
    CHECK(c.tri_count == 2ul && tri_is(&c, 1, 100, 101, 102));
    CHECK(c.state_count == 1ul && c.states[0][0] == 7ul);

    /* Stage states arrive as WORD stage, WORD state, DWORD value. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_TEXTURESTAGESTATE, 2ul);
    put16(0ul); put16(16ul); put32(2ul);
    put16(1ul); put16(1ul); put32(1ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && c.stage_count == 2ul);
    CHECK(c.stages[0][0] == 0ul && c.stages[0][1] == 16ul &&
          c.stages[0][2] == 2ul && c.stages[1][0] == 1ul);

    /* Points, lines and palettes are consumed, not drawn, and the walk goes
     * on past them. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_POINTS, 1ul); put16(2ul); put16(4ul);
    command(V9X_DP2OP_LINELIST, 2ul); put16(0ul);
    command(V9X_DP2OP_INDEXEDLINESTRIP, 2ul);
    put16(0ul); put16(1ul); put16(2ul); put16(3ul);
    command(V9X_DP2OP_UPDATEPALETTE, 1ul);
    put32(5ul); put16(0ul); put16(2ul); put32(0ul); put32(0ul);
    command(V9X_DP2OP_VIEWPORTINFO, 1ul);
    put32(0ul); put32(0ul); put32(640ul); put32(480ul);
    command(V9X_DP2OP_TRIANGLELIST, 1ul); put16(0ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && r.records == 6ul);
    CHECK(r.undrawn == 4ul && c.tri_count == 1ul);

    /* An opcode the walker does not parse is handed back at its own offset,
     * with what came before it already consumed. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_RENDERSTATE, 1ul); put32(9ul); put32(1ul);
    command(9ul, 1ul); put32(0ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_UNPARSED);
    CHECK(r.stop_offset == 12ul && r.stop_op == 9ul && r.records == 1ul);
    CHECK(c.state_count == 1ul);

    /* An index past the pool stops the walk at that record, and a strip
     * with one bad index draws none of its triangles. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_TRIANGLELIST, 1ul); put16(0ul);
    command(V9X_DP2OP_INDEXEDTRIANGLESTRIP, 2ul);
    put16(0ul); put16(1ul); put16(2ul); put16(3ul); put16(POOL);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_MALFORMED && r.stop_offset == 6ul);
    CHECK(c.tri_count == 1ul);

    /* A list running off the end of the pool. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_TRIANGLELIST, 2ul); put16(POOL - 3ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_MALFORMED && c.tri_count == 0ul);

    /* A count claiming more than the buffer holds. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_RENDERSTATE, 2ul); put32(9ul); put32(1ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_MALFORMED && c.state_count == 0ul);

    /* A trailing fragment too short to be a record. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    command(V9X_DP2OP_TRIANGLELIST, 0ul); put16(0ul);
    put16(0ul);
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_MALFORMED && r.stop_offset == 6ul);

    /* An empty buffer is a successful walk of nothing. */
    memset(&c, 0, sizeof(c)); used = 0ul;
    walk(&c, &r);
    CHECK(r.status == V9X_DP2_OK && r.records == 0ul && r.stop_offset == 0ul);

    /* Flexible vertex formats. */
    {
        V9X_DP2_FVF f;
        v9x_u32 in[12];
        v9x_u32 out[8];

        /* D3DFVF_TLVERTEX is the engines' own layout. */
        CHECK(v9x_dp2_fvf_layout(0x1c4ul, &f) && f.stride == 32ul &&
              v9x_dp2_fvf_is_tlvertex(&f));
        /* XYZRHW|DIFFUSE|TEX1: no specular, 28 bytes. */
        CHECK(v9x_dp2_fvf_layout(0x144ul, &f) && f.stride == 28ul &&
              f.diffuse == 16ul && f.specular == V9X_DP2_FVF_ABSENT &&
              f.tex0 == 20ul && !v9x_dp2_fvf_is_tlvertex(&f));
        /* XYZRHW|TEX2 with set 0 one float and set 1 three floats. */
        CHECK(v9x_dp2_fvf_layout(0x204ul | (3ul << 16) | (1ul << 18), &f) &&
              f.tex0 == 16ul && f.tex0_floats == 1ul && f.stride == 32ul);
        /* RESERVED1 pads a DWORD before diffuse: DirectX 8's D3DFVF_PSIZE,
         * the point size, placed there (slice 5f6). */
        CHECK(v9x_dp2_fvf_layout(0x064ul, &f) && f.diffuse == 20ul &&
              f.stride == 24ul && f.psize == 16ul);
        CHECK(v9x_dp2_fvf_layout(0x144ul, &f) &&
              f.psize == V9X_DP2_FVF_ABSENT);
        /* Untransformed positions and normals are refused. */
        CHECK(!v9x_dp2_fvf_layout(0x152ul, &f));
        CHECK(!v9x_dp2_fvf_layout(0x014ul, &f));
        /* The driver-only D3DFVF_FOG (2000h, um\d3dhal.h 2318): a separate
         * fog float after specular, before the coordinates. Measured on
         * the Cezanne (GTA San Andreas, boot 255, V9XFOG.LOG): FVF 21C4h,
         * stride 36, this vertex, its fog 0.9844 tracking 1/rhw. The
         * fixed-function vertex carries it as specular alpha. */
        {
            static const v9x_u32 gta[9] = {
                0x4368727Dul, 0x44034BDAul, 0x3F7F4DD6ul, 0x3CE2BF74ul,
                0xFF191919ul, 0x00000000ul, 0x3F7C0171ul, 0x3A02F000ul,
                0x3F7FDF44ul
            };
            float fog = 0.0f;

            CHECK(v9x_dp2_fvf_layout(0x21c4ul, &f) && f.stride == 36ul &&
                  f.specular == 20ul && f.fog == 24ul && f.tex0 == 28ul &&
                  !v9x_dp2_fvf_is_tlvertex(&f));
            CHECK(v9x_dp2_fvf_fog(&f, (const v9x_u8 *)gta, &fog) &&
                  fog > 0.984f && fog < 0.985f);
            v9x_dp2_fvf_convert(&f, (const v9x_u8 *)gta, (v9x_u8 *)out);
            /* 0.9844 x 255 = 251.0: FB000000h over a black specular. */
            CHECK(out[4] == 0xFF191919ul && out[5] == 0xFB000000ul &&
                  out[6] == 0x3A02F000ul && out[7] == 0x3F7FDF44ul);
            /* No fog field: none, and specular alpha as sent. */
            CHECK(v9x_dp2_fvf_layout(0x1c4ul, &f) &&
                  f.fog == V9X_DP2_FVF_ABSENT &&
                  !v9x_dp2_fvf_fog(&f, (const v9x_u8 *)gta, &fog));
        }

        /* XYZRHW|SPECULAR|TEX1: diffuse defaults to white. */
        CHECK(v9x_dp2_fvf_layout(0x184ul, &f) && f.stride == 28ul);
        in[0] = 1ul; in[1] = 2ul; in[2] = 3ul; in[3] = 4ul;
        in[4] = 0x11223344ul; in[5] = 5ul; in[6] = 6ul;
        v9x_dp2_fvf_convert(&f, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[0] == 1ul && out[3] == 4ul && out[4] == 0xfffffffful &&
              out[5] == 0x11223344ul && out[6] == 5ul && out[7] == 6ul);

        /* XYZRHW alone: specular is black with no fog, coordinates 0. */
        CHECK(v9x_dp2_fvf_layout(0x004ul, &f) && f.stride == 16ul);
        v9x_dp2_fvf_convert(&f, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[4] == 0xfffffffful && out[5] == 0xff000000ul &&
              out[6] == 0ul && out[7] == 0ul);

        /*
         * XYZRHW|DIFFUSE|TEX2, two 2D sets: the stage's TEXCOORDINDEX picks
         * which one the engine samples with. 3DMark 2001 SE's lightmapped
         * Lobby draws its passes from such vertices, and taking set 0
         * whatever the index sampled the base textures with the lightmap
         * coordinates (2026-10-20, the 4570).
         */
        CHECK(v9x_dp2_fvf_layout(0x244ul, &f) && f.stride == 36ul &&
              f.tex_sets == 2ul && f.tex[0] == 20ul && f.tex[1] == 28ul);
        in[0] = 1ul; in[1] = 2ul; in[2] = 3ul; in[3] = 4ul;
        in[4] = 0x11223344ul;
        in[5] = 0x10ul; in[6] = 0x11ul;   /* set 0 */
        in[7] = 0x20ul; in[8] = 0x21ul;   /* set 1 */
        v9x_dp2_fvf_convert_set(&f, 1ul, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[0] == 1ul && out[3] == 4ul && out[4] == 0x11223344ul &&
              out[6] == 0x20ul && out[7] == 0x21ul);
        v9x_dp2_fvf_convert_set(&f, 0ul, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[6] == 0x10ul && out[7] == 0x11ul);
        /* The same vertex one byte off a dword boundary converts the same:
         * the dword copy is for aligned vertices only. */
        {
            v9x_u8 shifted[64];
            v9x_u32 aligned_out[8];

            memcpy(shifted + 1, in, 36u);
            memset(out, 0, 32u);
            v9x_dp2_fvf_convert_set(&f, 1ul, shifted + 1,
                                    (v9x_u8 *)aligned_out);
            CHECK(aligned_out[0] == 1ul && aligned_out[3] == 4ul &&
                  aligned_out[4] == 0x11223344ul &&
                  aligned_out[5] == 0xff000000ul &&
                  aligned_out[6] == 0x20ul && aligned_out[7] == 0x21ul);
        }
        /* An index past the vertex's sets reads set 0, not past the
         * vertex. */
        v9x_dp2_fvf_convert_set(&f, 5ul, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[6] == 0x10ul && out[7] == 0x11ul);
        /* A one-float set 1 gives v = 0. */
        CHECK(v9x_dp2_fvf_layout(0x244ul | (3ul << 18), &f) &&
              f.tex_floats[1] == 1ul && f.stride == 32ul);
        v9x_dp2_fvf_convert_set(&f, 1ul, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[6] == 0x20ul && out[7] == 0ul);

        /* A second stage's pair, on its own, by the same rule: the set
         * named, set 0 past the vertex's sets, v = 0 for a one-float set,
         * zeros with no set at all. */
        CHECK(v9x_dp2_fvf_layout(0x244ul, &f));
        out[0] = out[1] = 0xfffffffful;
        v9x_dp2_fvf_texcoords(&f, 1ul, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[0] == 0x20ul && out[1] == 0x21ul);
        v9x_dp2_fvf_texcoords(&f, 4ul, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[0] == 0x10ul && out[1] == 0x11ul);
        CHECK(v9x_dp2_fvf_layout(0x244ul | (3ul << 18), &f));
        v9x_dp2_fvf_texcoords(&f, 1ul, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[0] == 0x20ul && out[1] == 0ul);
        CHECK(v9x_dp2_fvf_layout(0x044ul, &f));
        v9x_dp2_fvf_texcoords(&f, 1ul, (const v9x_u8 *)in, (v9x_u8 *)out);
        CHECK(out[0] == 0ul && out[1] == 0ul);

        /*
         * A projected stage (D3DTTFF_PROJECTED with a count): u and v
         * divided by the set's last element of that count, per vertex.
         * 3DMark 2001 SE's Dragothic draws the dragon's horns with a
         * camera-space reflection vector through a COUNT3|PROJECTED
         * transform (0x103), and taken undivided they sampled the map's
         * smallest level, flat white (d3d8 proxy, netbook boot 321).
         */
        {
            float fin[10];
            float uv[2];

            /* XYZRHW|DIFFUSE|TEX1, set 0 three floats (TEXCOORDSIZE3 is
             * 1 at bits 16-17). */
            CHECK(v9x_dp2_fvf_layout(0x144ul | (1ul << 16), &f) &&
                  f.tex_floats[0] == 3ul && f.tex[0] == 20ul);
            memset(fin, 0, sizeof(fin));
            fin[5] = 2.0f; fin[6] = 4.0f; fin[7] = 2.0f;
            uv[0] = 2.0f; uv[1] = 4.0f;
            v9x_dp2_fvf_project(&f, 0ul, 0x103ul, (const v9x_u8 *)fin, uv);
            CHECK(uv[0] == 1.0f && uv[1] == 2.0f);
            /* Not projected, or a count of one: as given. */
            uv[0] = 2.0f; uv[1] = 4.0f;
            v9x_dp2_fvf_project(&f, 0ul, 0x003ul, (const v9x_u8 *)fin, uv);
            CHECK(uv[0] == 2.0f && uv[1] == 4.0f);
            v9x_dp2_fvf_project(&f, 0ul, 0x101ul, (const v9x_u8 *)fin, uv);
            CHECK(uv[0] == 2.0f && uv[1] == 4.0f);
            /* A count the set does not carry: as given. */
            v9x_dp2_fvf_project(&f, 0ul, 0x104ul, (const v9x_u8 *)fin, uv);
            CHECK(uv[0] == 2.0f && uv[1] == 4.0f);
            /* A divisor of zero: as given, not infinite. */
            fin[7] = 0.0f;
            v9x_dp2_fvf_project(&f, 0ul, 0x103ul, (const v9x_u8 *)fin, uv);
            CHECK(uv[0] == 2.0f && uv[1] == 4.0f);
            /* COUNT2: both over the second, so v becomes 1. */
            fin[7] = 2.0f;
            v9x_dp2_fvf_project(&f, 0ul, 0x102ul, (const v9x_u8 *)fin, uv);
            CHECK(uv[0] == 0.5f && uv[1] == 1.0f);
            /* COUNT4 over a four-float set (TEXCOORDSIZE4 is 2). */
            CHECK(v9x_dp2_fvf_layout(0x144ul | (2ul << 16), &f) &&
                  f.tex_floats[0] == 4ul);
            fin[5] = 8.0f; fin[6] = 6.0f; fin[7] = 5.0f; fin[8] = 4.0f;
            uv[0] = 8.0f; uv[1] = 6.0f;
            v9x_dp2_fvf_project(&f, 0ul, 0x104ul, (const v9x_u8 *)fin, uv);
            CHECK(uv[0] == 2.0f && uv[1] == 1.5f);
            /* A set past the vertex's reads set 0, as the readers do. */
            uv[0] = 8.0f; uv[1] = 6.0f;
            v9x_dp2_fvf_project(&f, 3ul, 0x104ul, (const v9x_u8 *)fin, uv);
            CHECK(uv[0] == 2.0f && uv[1] == 1.5f);
        }

        /* The optional record callback sees every record consumed. */
        memset(&c, 0, sizeof(c)); used = 0ul;
        command(V9X_DP2OP_RENDERSTATE, 1ul); put32(9ul); put32(2ul);
        command(V9X_DP2OP_TRIANGLELIST, 1ul); put16(0ul);
        {
            V9X_DP2_STREAM s;
            V9X_DP2_SINK k;

            s.commands = COMMANDS; s.command_bytes = used;
            s.vertices = pool; s.vertex_count = POOL; s.vertex_stride = STRIDE;
            k.user = &c; k.render_state = on_state; k.stage_state = on_stage;
            k.list = on_list; k.fan = on_fan; k.triangle = on_triangle;
            k.record = on_record;
            k.point = 0; k.line = 0; k.indexed_list = 0;
            k.dx7 = 0; k.dx8 = 0; k.dx9 = 0; k.hold = 0;
            records_seen = 0ul; record_bytes = 0ul;
            v9x_dp2_walk(&s, &k, &r);
            CHECK(r.status == V9X_DP2_OK && records_seen == 2ul &&
                  record_bytes == 10ul && last_record_op ==
                  V9X_DP2OP_TRIANGLELIST);
        }

        /* The walker steps a pool by the format's stride. */
        memset(&c, 0, sizeof(c)); used = 0ul;
        command(V9X_DP2OP_TRIANGLELIST, 1ul); put16(1ul);
        {
            V9X_DP2_STREAM s;
            V9X_DP2_SINK k;

            s.commands = COMMANDS; s.command_bytes = used;
            s.vertices = pool; s.vertex_count = 4ul; s.vertex_stride = 16ul;
            k.user = &c; k.render_state = on_state; k.stage_state = on_stage;
            k.list = on_list; k.fan = on_fan; k.triangle = on_triangle;
            k.record = 0;
            k.point = 0; k.line = 0; k.indexed_list = 0;
            k.dx7 = 0; k.dx8 = 0; k.dx9 = 0; k.hold = 0;
            v9x_dp2_walk(&s, &k, &r);
            CHECK(r.status == V9X_DP2_OK && r.triangles == 1ul);
            /* Vertices 1 to 3 need a pool of four. */
            s.vertex_count = 3ul;
            v9x_dp2_walk(&s, &k, &r);
            CHECK(r.status == V9X_DP2_MALFORMED);
        }
    }

    /* Points and lines, when the sink takes them. */
    {
        V9X_DP2_STREAM s;
        V9X_DP2_SINK k;
        v9x_u8 quad[6 * 32];
        v9x_u8 va[32], vb[32];

        memset(&c, 0, sizeof(c)); used = 0ul;
        command(V9X_DP2OP_LINESTRIP, 2ul); put16(3ul);
        command(V9X_DP2OP_INDEXEDLINELIST2, 1ul); put16(4ul);
        put16(1ul); put16(5ul);
        command(V9X_DP2OP_POINTS, 1ul); put16(2ul); put16(7ul);
        s.commands = COMMANDS; s.command_bytes = used;
        s.vertices = pool; s.vertex_count = POOL; s.vertex_stride = STRIDE;
        k.user = &c; k.render_state = on_state; k.stage_state = on_stage;
        k.list = on_list; k.fan = on_fan; k.triangle = on_triangle;
        k.record = 0; k.point = on_point; k.line = on_line;
        k.indexed_list = 0;
        k.dx7 = 0; k.dx8 = 0; k.dx9 = 0; k.hold = 0;
        line_count = 0ul; point_count = 0ul;
        v9x_dp2_walk(&s, &k, &r);
        CHECK(r.status == V9X_DP2_OK && r.lines == 3ul && r.points == 2ul &&
              r.undrawn == 0ul);
        CHECK(line_count == 3ul && lines_seen[0][0] == 3ul &&
              lines_seen[0][1] == 4ul && lines_seen[1][0] == 4ul &&
              lines_seen[1][1] == 5ul && lines_seen[2][0] == 5ul &&
              lines_seen[2][1] == 9ul);
        CHECK(point_count == 2ul && points_seen[0] == 7ul &&
              points_seen[1] == 8ul);

        /* Without the callbacks the same stream draws nothing. */
        walk(&c, &r);
        CHECK(r.status == V9X_DP2_OK && r.undrawn == 3ul && r.lines == 0ul);

        /* An x-major line widens in y, both triangles start on a. */
        memset(va, 0, sizeof(va)); memset(vb, 0, sizeof(vb));
        set_xy(va, 10.0f, 20.0f); set_xy(vb, 30.0f, 25.0f);
        va[16] = 0x11u; vb[16] = 0x22u;
        CHECK(v9x_dp2_line_quad(va, vb, quad) == 2ul);
        CHECK(float_at(quad) == 10.0f && float_at(quad + 4) == 21.0f);
        CHECK(float_at(quad + 32 + 4) == 20.0f);
        CHECK(float_at(quad + 64) == 30.0f && float_at(quad + 68) == 26.0f);
        CHECK(quad[16] == 0x11u && quad[96 + 16] == 0x11u &&
              quad[128 + 16] == 0x22u);
        /* A y-major line widens in x. */
        set_xy(vb, 12.0f, 40.0f);
        CHECK(v9x_dp2_line_quad(va, vb, quad) == 2ul);
        CHECK(float_at(quad) == 11.0f && float_at(quad + 4) == 20.0f);
        /* No length, no triangles. */
        CHECK(v9x_dp2_line_quad(va, va, quad) == 0ul);
        /* A point is the unit square from its position. */
        CHECK(v9x_dp2_point_quad(va, quad) == 2ul);
        CHECK(float_at(quad) == 10.0f && float_at(quad + 4) == 20.0f &&
              float_at(quad + 64) == 11.0f && float_at(quad + 68) == 21.0f);

        /* Slice 5f6: a point of side 8 is the square centred on it,
         * corners in the unit quad's order; as a sprite its tu tv run 0
         * to 1 across it. Side 1 and no sprite is the unit quad. */
        va[24] = 0x77u;
        CHECK(v9x_dp2_sized_point_quad(va, 8.0f, 0, quad) == 2ul);
        CHECK(float_at(quad) == 6.0f && float_at(quad + 4) == 16.0f &&
              float_at(quad + 32) == 14.0f && float_at(quad + 36) == 16.0f &&
              float_at(quad + 64) == 14.0f && float_at(quad + 68) == 24.0f &&
              float_at(quad + 96) == 6.0f && float_at(quad + 100) == 16.0f &&
              float_at(quad + 128) == 14.0f && float_at(quad + 132) == 24.0f &&
              float_at(quad + 160) == 6.0f && float_at(quad + 164) == 24.0f);
        CHECK(quad[16] == 0x11u && quad[160 + 16] == 0x11u &&
              quad[24] == 0x77u);
        CHECK(v9x_dp2_sized_point_quad(va, 8.0f, 1, quad) == 2ul);
        CHECK(float_at(quad + 24) == 0.0f && float_at(quad + 28) == 0.0f &&
              float_at(quad + 32 + 24) == 1.0f &&
              float_at(quad + 32 + 28) == 0.0f &&
              float_at(quad + 64 + 24) == 1.0f &&
              float_at(quad + 64 + 28) == 1.0f &&
              float_at(quad + 160 + 24) == 0.0f &&
              float_at(quad + 160 + 28) == 1.0f);
        CHECK(v9x_dp2_sized_point_quad(va, 1.0f, 0, quad) == 2ul);
        CHECK(float_at(quad) == 10.0f && float_at(quad + 64) == 11.0f &&
              float_at(quad + 68) == 21.0f);
        {
            float u;
            float v;

            v9x_dp2_point_corner(2ul, &u, &v);
            CHECK(u == 1.0f && v == 1.0f);
            v9x_dp2_point_corner(5ul, &u, &v);
            CHECK(u == 0.0f && v == 1.0f);
        }
    }

    /*
     * Slice 5f6: a point's side. The vertex's PSIZE where its layout has
     * one, else the state's, clamped to POINTSIZE_MIN and _MAX and to
     * the claimed MaxPointSize; not finite or not above 0 gives 1.
     */
    {
        V9X_DP2_FVF f;
        v9x_u8 v[24];
        float size;

        memset(v, 0, sizeof(v));
        CHECK(v9x_dp2_fvf_layout(0x064ul, &f));
        size = 6.0f;
        memcpy(v + 16, &size, 4);
        CHECK(v9x_dp2_point_size(&f, v, 3.0f, 1.0f, 64.0f, 64.0f) == 6.0f);
        CHECK(v9x_dp2_point_size(&f, v, 3.0f, 1.0f, 4.0f, 64.0f) == 4.0f);
        CHECK(v9x_dp2_point_size(&f, v, 3.0f, 8.0f, 64.0f, 64.0f) == 8.0f);
        CHECK(v9x_dp2_point_size(&f, v, 3.0f, 1.0f, 64.0f, 5.0f) == 5.0f);
        CHECK(v9x_dp2_fvf_layout(0x044ul, &f));
        CHECK(v9x_dp2_point_size(&f, v, 3.0f, 1.0f, 64.0f, 64.0f) == 3.0f);
        CHECK(v9x_dp2_point_size(&f, v, 0.0f, 0.0f, 64.0f, 64.0f) == 1.0f);
        CHECK(v9x_dp2_point_size(&f, v, -2.0f, 0.0f, 64.0f, 64.0f) == 1.0f);
        {
            union {
                v9x_u32 bits;
                float value;
            } nan;

            nan.bits = 0x7fc00000ul;
            CHECK(v9x_dp2_point_size(&f, v, nan.value, 1.0f, 64.0f,
                                     64.0f) == 1.0f);
        }
    }

    /*
     * The DirectX 7 records: with a dx7 sink each reaches it whole - a
     * SETTRANSFORM, a SETLIGHT of a data entry (8 + 104 bytes) and an
     * enable (8), a CLEAR of two rectangles (16 + 32) - and the list after
     * them is walked. Without one the walk stops at the first, as before;
     * a SETLIGHT data entry cut short is malformed.
     */
    {
        V9X_DP2_STREAM s;
        V9X_DP2_SINK k;
        v9x_u32 transform_at;

        memset(&c, 0, sizeof(c)); used = 0ul;
        transform_at = used;
        command(V9X_DP2OP_SETTRANSFORM, 1ul);
        put32(1ul);
        for (i = 0ul; i < 16ul; ++i) {
            put32(0ul);
        }
        command(V9X_DP2OP_SETLIGHT, 2ul);
        put32(0ul); put32(V9X_DP2_SETLIGHT_DATA);
        for (i = 0ul; i < V9X_DP2_LIGHT7_BYTES / 4ul; ++i) {
            put32(0ul);
        }
        put32(0ul); put32(0ul);
        command(V9X_DP2OP_CLEAR, 2ul);
        for (i = 0ul; i < 4ul + 8ul; ++i) {
            put32(i);
        }
        command(V9X_DP2OP_TRIANGLELIST, 1ul); put16(0ul);
        s.commands = COMMANDS; s.command_bytes = used;
        s.vertices = pool; s.vertex_count = POOL; s.vertex_stride = STRIDE;
        k.user = &c; k.render_state = on_state; k.stage_state = on_stage;
        k.list = on_list; k.fan = on_fan; k.triangle = on_triangle;
        k.record = 0; k.point = 0; k.line = 0; k.indexed_list = 0;
        k.dx7 = on_dx7; k.dx8 = 0; k.dx9 = 0; k.hold = 0;
        dx7_calls = 0ul; dx7_bytes = 0ul;
        v9x_dp2_walk(&s, &k, &r);
        CHECK(r.status == V9X_DP2_OK && r.records == 4ul &&
              c.tri_count == 1ul);
        CHECK(dx7_calls == 3ul && dx7_ops[0] == V9X_DP2OP_SETTRANSFORM &&
              dx7_ops[1] == V9X_DP2OP_SETLIGHT &&
              dx7_ops[2] == V9X_DP2OP_CLEAR);
        CHECK(dx7_lengths[0] == 68ul && dx7_lengths[1] == 120ul &&
              dx7_lengths[2] == 48ul);

        k.dx7 = 0;
        v9x_dp2_walk(&s, &k, &r);
        CHECK(r.status == V9X_DP2_UNPARSED &&
              r.stop_offset == transform_at &&
              r.stop_op == V9X_DP2OP_SETTRANSFORM);

        /* Hardware T&L step 6: VIEWPORTINFO and ZRANGE reach a dx7 sink
         * too, and are consumed whatever it answers; without one they are
         * consumed unseen, as before. */
        used = 0ul;
        command(V9X_DP2OP_VIEWPORTINFO, 1ul);
        put32(1ul); put32(2ul); put32(300ul); put32(200ul);
        command(V9X_DP2OP_ZRANGE, 1ul);
        put32(0ul); put32(0x3f800000ul);
        s.command_bytes = used;
        dx7_calls = 0ul;
        k.dx7 = on_dx7;
        v9x_dp2_walk(&s, &k, &r);
        CHECK(r.status == V9X_DP2_OK && r.records == 2ul &&
              dx7_calls == 2ul && dx7_ops[0] == V9X_DP2OP_VIEWPORTINFO &&
              dx7_ops[1] == V9X_DP2OP_ZRANGE && dx7_lengths[0] == 16ul &&
              dx7_lengths[1] == 8ul);
        k.dx7 = 0;
        v9x_dp2_walk(&s, &k, &r);
        CHECK(r.status == V9X_DP2_OK && r.records == 2ul);
        k.dx7 = on_dx7;

        /* The light's data cut to 50 bytes. */
        used = 0ul;
        command(V9X_DP2OP_SETLIGHT, 1ul);
        put32(0ul); put32(V9X_DP2_SETLIGHT_DATA);
        for (i = 0ul; i < 50ul; ++i) {
            put8(0ul);
        }
        s.command_bytes = used;
        k.dx7 = on_dx7;
        v9x_dp2_walk(&s, &k, &r);
        CHECK(r.status == V9X_DP2_MALFORMED);
    }

    return failures;
}
