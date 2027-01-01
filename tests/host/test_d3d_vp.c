/*
 * Tests for hardware vertex processing's chip-neutral front end
 * (src\display32\d3d\d3d_vp.c): declarations as CREATEVERTEXSHADERDECL
 * sends them, and the bytes of each stream a draw reads, which the engine
 * copies once per draw (docs\plans\ati-gcn-hardware-vertex-processing.md,
 * steps 1 and 2). The first payload is the one Phase 0 logged on the t630
 * (docs\decisions\2026-12-21-gcn-hwvp-phase0-runtime.md).
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_vp.h"

static unsigned int vp_failures;

#define VCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++vp_failures; \
    } \
} while (0)

static v9x_u8 rec[1024];
static v9x_u32 rec_used;

static void put32(v9x_u32 value)
{
    rec[rec_used] = (v9x_u8)value;
    rec[rec_used + 1u] = (v9x_u8)(value >> 8);
    rec[rec_used + 2u] = (v9x_u8)(value >> 16);
    rec[rec_used + 3u] = (v9x_u8)(value >> 24);
    rec_used += 4u;
}

/* One D3DVERTEXELEMENT9: WORD stream, WORD offset, BYTE type, method,
 * usage, usage index. */
static void put_element(v9x_u32 stream, v9x_u32 offset, v9x_u32 type,
                        v9x_u32 method, v9x_u32 usage, v9x_u32 index)
{
    put32(stream | (offset << 16));
    put32(type | (method << 8) | (usage << 16) | (index << 24));
}

static void test_type_bytes(void)
{
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_FLOAT1) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_FLOAT2) == 8u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_FLOAT3) == 12u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_FLOAT4) == 16u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_D3DCOLOR) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_UBYTE4) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_SHORT2) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_SHORT4) == 8u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_UBYTE4N) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_SHORT2N) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_SHORT4N) == 8u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_USHORT2N) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_USHORT4N) == 8u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_UDEC3) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_DEC3N) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_FLOAT16_2) == 4u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_FLOAT16_4) == 8u);
    VCHECK(v9x_vp_type_bytes(V9X_VP_TYPE_UNUSED) == 0u);
    VCHECK(v9x_vp_type_bytes(200u) == 0u);
}

static void test_decl_phase0(void)
{
    V9X_VP_DECL decl;

    /* Phase 0's fixed-function declaration, as logged: count 2, POSITION
     * FLOAT3 at 0, COLOR D3DCOLOR at 0Ch, both stream 0. */
    rec_used = 0u;
    put32(2u);
    put32(0x00000000ul);
    put32(0x00000002ul);
    put32(0x000C0000ul);
    put32(0x000A0004ul);
    VCHECK(v9x_vp_decl_parse(rec, rec_used, &decl) == V9X_VP_OK);
    VCHECK(decl.count == 2u);
    VCHECK(decl.elements[0].type == V9X_VP_TYPE_FLOAT3);
    VCHECK(decl.elements[0].usage == 0u);
    VCHECK(decl.elements[1].offset == 12u);
    VCHECK(decl.elements[1].type == V9X_VP_TYPE_D3DCOLOR);
    VCHECK(decl.elements[1].usage == 10u);
    VCHECK(decl.streams_used == 1ul);
    VCHECK(decl.extent[0] == 16u);
}

static void test_decl_two_streams(void)
{
    V9X_VP_DECL decl;

    /* Phase 0's second declaration: positions in stream 0, a colour in
     * stream 1. */
    rec_used = 0u;
    put32(2u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 0u, 0u, 0u);
    put_element(1u, 0u, V9X_VP_TYPE_D3DCOLOR, 0u, 10u, 0u);
    VCHECK(v9x_vp_decl_parse(rec, rec_used, &decl) == V9X_VP_OK);
    VCHECK(decl.streams_used == 3ul);
    VCHECK(decl.extent[0] == 12u);
    VCHECK(decl.extent[1] == 4u);

    /* The extent is the furthest byte, not the last element's. */
    rec_used = 0u;
    put32(2u);
    put_element(0u, 16u, V9X_VP_TYPE_FLOAT4, 0u, 5u, 0u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 0u, 0u, 0u);
    VCHECK(v9x_vp_decl_parse(rec, rec_used, &decl) == V9X_VP_OK);
    VCHECK(decl.extent[0] == 32u);

    /* A D3DDECL_END inside the count ends the declaration there. */
    rec_used = 0u;
    put32(2u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT2, 0u, 0u, 0u);
    put_element(0xFFu, 0u, V9X_VP_TYPE_UNUSED, 0u, 0u, 0u);
    VCHECK(v9x_vp_decl_parse(rec, rec_used, &decl) == V9X_VP_OK);
    VCHECK(decl.count == 1u);
    VCHECK(decl.extent[0] == 8u);
}

static void test_decl_refused(void)
{
    V9X_VP_DECL decl;

    /* Too short for the count. */
    VCHECK(v9x_vp_decl_parse(rec, 3u, &decl) == V9X_VP_INVALID);

    /* Too short for the elements it counts. */
    rec_used = 0u;
    put32(2u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 0u, 0u, 0u);
    VCHECK(v9x_vp_decl_parse(rec, rec_used, &decl) == V9X_VP_INVALID);

    /* More elements than a declaration holds. */
    rec_used = 0u;
    put32(V9X_VP_ELEMENTS + 1u);
    VCHECK(v9x_vp_decl_parse(rec, sizeof(rec), &decl) == V9X_VP_INVALID);

    /* A stream past the sixteen claimed. */
    rec_used = 0u;
    put32(1u);
    put_element(16u, 0u, V9X_VP_TYPE_FLOAT3, 0u, 0u, 0u);
    VCHECK(v9x_vp_decl_parse(rec, rec_used, &decl) == V9X_VP_INVALID);

    /* An unknown type. */
    rec_used = 0u;
    put32(1u);
    put_element(0u, 0u, 40u, 0u, 0u, 0u);
    VCHECK(v9x_vp_decl_parse(rec, rec_used, &decl) == V9X_VP_INVALID);

    /* A tessellator method: well formed, not claimed. */
    rec_used = 0u;
    put32(1u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 1u, 0u, 0u);
    VCHECK(v9x_vp_decl_parse(rec, rec_used, &decl) == V9X_VP_UNSUPPORTED);

    /* No payload at all. */
    VCHECK(v9x_vp_decl_parse(0, 0u, &decl) == V9X_VP_INVALID);
}

static void test_prim_vertices(void)
{
    VCHECK(v9x_vp_prim_vertices(V9X_VP_PRIM_POINTLIST, 5u) == 5u);
    VCHECK(v9x_vp_prim_vertices(V9X_VP_PRIM_LINELIST, 5u) == 10u);
    VCHECK(v9x_vp_prim_vertices(V9X_VP_PRIM_LINESTRIP, 5u) == 6u);
    VCHECK(v9x_vp_prim_vertices(V9X_VP_PRIM_TRIANGLELIST, 5u) == 15u);
    VCHECK(v9x_vp_prim_vertices(V9X_VP_PRIM_TRIANGLESTRIP, 5u) == 7u);
    VCHECK(v9x_vp_prim_vertices(V9X_VP_PRIM_TRIANGLEFAN, 5u) == 7u);
    VCHECK(v9x_vp_prim_vertices(V9X_VP_PRIM_TRIANGLESTRIP, 0u) == 0u);
    VCHECK(v9x_vp_prim_vertices(0u, 5u) == 0u);
    VCHECK(v9x_vp_prim_vertices(7u, 5u) == 0u);
}

/* A declaration reading stream 0 with `extent` bytes a vertex. */
static void one_stream_decl(V9X_VP_DECL *decl, v9x_u32 extent)
{
    memset(decl, 0, sizeof(*decl));
    decl->count = 1u;
    decl->streams_used = 1ul;
    decl->extent[0] = extent;
}

static void test_draw_ranges(void)
{
    V9X_VP_DECL decl;
    V9X_VP_STREAM streams[V9X_VP_STREAMS];
    V9X_VP_RANGE ranges[V9X_VP_STREAMS];

    memset(streams, 0, sizeof(streams));

    /* Phase 0's vertex buffer draw: three 16-byte vertices from 0. */
    one_stream_decl(&decl, 16u);
    streams[0].bound = 1u;
    streams[0].buffer_bytes = 48u;
    streams[0].stride = 16u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 0l, 3u, ranges) == V9X_VP_OK);
    VCHECK(ranges[0].used == 1u);
    VCHECK(ranges[0].from == 0u);
    VCHECK(ranges[0].bytes == 48u);
    VCHECK(ranges[0].bias_vertices == 0u);
    VCHECK(ranges[0].vertices == 3u);
    VCHECK(ranges[1].used == 0u);

    /* The stream's offset and the first vertex both move the start. */
    streams[0].buffer_bytes = 1000u;
    streams[0].offset = 100u;
    streams[0].stride = 20u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 2l, 4u, ranges) == V9X_VP_OK);
    VCHECK(ranges[0].from == 140u);
    VCHECK(ranges[0].bytes == 3u * 20u + 16u);
    VCHECK(ranges[0].bias_vertices == 2u);
    VCHECK(ranges[0].vertices == 4u);

    /* An element past the stride widens the last vertex only. */
    one_stream_decl(&decl, 28u);
    streams[0].offset = 0u;
    streams[0].stride = 16u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 0l, 3u, ranges) == V9X_VP_OK);
    VCHECK(ranges[0].bytes == 2u * 16u + 28u);

    /* Past the buffer's end: cut to it. */
    one_stream_decl(&decl, 16u);
    streams[0].buffer_bytes = 40u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 0l, 3u, ranges) == V9X_VP_OK);
    VCHECK(ranges[0].bytes == 40u);

    /* Starting at or past the end: nothing to read. */
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 3l, 1u, ranges) ==
           V9X_VP_OUTSIDE);

    /* Before the buffer's start. */
    streams[0].buffer_bytes = 1000u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, -1l, 3u, ranges) ==
           V9X_VP_OUTSIDE);

    /* A start that overflows 32 bits. */
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 0x10000000l, 3u, ranges) ==
           V9X_VP_OUTSIDE);

    /* Stride 0: every vertex reads the same bytes. */
    streams[0].stride = 0u;
    streams[0].offset = 8u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 5l, 3u, ranges) == V9X_VP_OK);
    VCHECK(ranges[0].from == 8u);
    VCHECK(ranges[0].bytes == 16u);
    VCHECK(ranges[0].bias_vertices == 0u);
    VCHECK(ranges[0].vertices == 1u);

    /* Nothing to draw. */
    streams[0].stride = 16u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 0l, 0u, ranges) ==
           V9X_VP_EMPTY);

    /* An element reading a stream that is not bound. */
    decl.streams_used = 3ul;
    decl.extent[1] = 4u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 0l, 3u, ranges) ==
           V9X_VP_UNBOUND);

    /* Bound, it gets its own range. */
    streams[1].bound = 1u;
    streams[1].buffer_bytes = 12u;
    streams[1].stride = 4u;
    VCHECK(v9x_vp_draw_ranges(&decl, streams, 0l, 3u, ranges) == V9X_VP_OK);
    VCHECK(ranges[1].used == 1u);
    VCHECK(ranges[1].from == 0u);
    VCHECK(ranges[1].bytes == 12u);
}

static void test_index_range(void)
{
    v9x_u32 from = 0u;
    v9x_u32 bytes = 0u;

    VCHECK(v9x_vp_index_range(100u, 2u, 3u, 6u, &from, &bytes) == V9X_VP_OK);
    VCHECK(from == 6u);
    VCHECK(bytes == 12u);
    VCHECK(v9x_vp_index_range(100u, 4u, 1u, 3u, &from, &bytes) == V9X_VP_OK);
    VCHECK(from == 4u);
    VCHECK(bytes == 12u);

    /* Cut at the buffer's end, past it refused. */
    VCHECK(v9x_vp_index_range(10u, 2u, 3u, 6u, &from, &bytes) == V9X_VP_OK);
    VCHECK(bytes == 4u);
    VCHECK(v9x_vp_index_range(10u, 2u, 5u, 6u, &from, &bytes) ==
           V9X_VP_OUTSIDE);
    VCHECK(v9x_vp_index_range(100u, 2u, 0x80000000ul, 6u, &from, &bytes) ==
           V9X_VP_OUTSIDE);

    VCHECK(v9x_vp_index_range(100u, 3u, 0u, 6u, &from, &bytes) ==
           V9X_VP_INVALID);
    VCHECK(v9x_vp_index_range(100u, 2u, 0u, 0u, &from, &bytes) ==
           V9X_VP_EMPTY);
}

/*
 * DirectX 8 declarations. The first three are as 3DMark 2001 SE sent them
 * on the t630 (V9XPS.LOG vs-decl, 2026-12-21, docs\decisions\2026-12-21-
 * gcn-hwvp-dx8-declarations.md). The SKIP, CONST, EXT and tessellator
 * tokens no title sent there; their encodings are d3d8types.h's macros as
 * recalled.
 */
static V9X_VP_STATE vp_state;

static v9x_u32 put_tokens(const v9x_u32 *tokens, unsigned int count)
{
    unsigned int i;

    rec_used = 0u;
    for (i = 0u; i < count; ++i) {
        put32(tokens[i]);
    }
    return rec_used;
}

static void test_decl_dx8_measured(void)
{
    /* The most common: FLOAT3 to v0, FLOAT2 to v1. */
    static const v9x_u32 simple[] = {
        0x20000000ul, 0x40020000ul, 0x40010001ul, 0xFFFFFFFFul
    };
    /* FLOAT3, D3DCOLOR, FLOAT2, FLOAT4. */
    static const v9x_u32 colour[] = {
        0x20000000ul, 0x40020000ul, 0x40040001ul, 0x40010002ul,
        0x40030003ul, 0xFFFFFFFFul
    };
    /* v0-v15, the longest sent: FLOAT3 but v2 and v3 FLOAT2. */
    static const v9x_u32 sixteen[] = {
        0x20000000ul, 0x40020000ul, 0x40020001ul, 0x40010002ul,
        0x40010003ul, 0x40020004ul, 0x40020005ul, 0x40020006ul,
        0x40020007ul, 0x40020008ul, 0x40020009ul, 0x4002000Aul,
        0x4002000Bul, 0x4002000Cul, 0x4002000Dul, 0x4002000Eul,
        0x4002000Ful, 0xFFFFFFFFul
    };
    V9X_VP_DECL decl;
    v9x_u32 constants = 99u;
    v9x_u32 bytes;

    bytes = put_tokens(simple, 4u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_OK);
    VCHECK(constants == 0u);
    VCHECK(decl.count == 2u);
    VCHECK(decl.elements[0].stream == 0u);
    VCHECK(decl.elements[0].offset == 0u);
    VCHECK(decl.elements[0].type == V9X_VP_TYPE_FLOAT3);
    VCHECK(decl.elements[0].usage == V9X_VP_USAGE_REGISTER);
    VCHECK(decl.elements[0].usage_index == 0u);
    VCHECK(decl.elements[1].offset == 12u);
    VCHECK(decl.elements[1].type == V9X_VP_TYPE_FLOAT2);
    VCHECK(decl.elements[1].usage_index == 1u);
    VCHECK(decl.streams_used == 1ul);
    VCHECK(decl.extent[0] == 20u);

    bytes = put_tokens(colour, 6u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_OK);
    VCHECK(decl.count == 4u);
    VCHECK(decl.elements[1].type == V9X_VP_TYPE_D3DCOLOR);
    VCHECK(decl.elements[1].offset == 12u);
    VCHECK(decl.elements[2].offset == 16u);
    VCHECK(decl.elements[3].offset == 24u);
    VCHECK(decl.extent[0] == 40u);

    bytes = put_tokens(sixteen, 18u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_OK);
    VCHECK(decl.count == 16u);
    VCHECK(decl.elements[15].usage_index == 15u);
    VCHECK(decl.extent[0] == 14u * 12u + 2u * 8u);

    /* The declaration's own byte count may run past END (the log's
     * padding); what follows END is not read. */
    bytes = put_tokens(simple, 4u);
    put32(0x12345678ul);
    VCHECK(v9x_vp_decl_parse_dx8(rec, rec_used, &decl, &constants) ==
           V9X_VP_OK);
    VCHECK(decl.count == 2u);
}

static void test_decl_dx8_recalled(void)
{
    /* Two streams, a SKIP of one DWORD, a SKIPBYTES of 2, a NOP. */
    static const v9x_u32 streams[] = {
        0x20000000ul, 0x40020000ul, 0x50010000ul, 0x40010001ul,
        0x00000000ul,
        0x20000001ul, 0x58020000ul, 0x40040002ul, 0xFFFFFFFFul
    };
    /* CONST(4, 2): two registers' sixteen bytes each follow it. */
    static const v9x_u32 with_const[] = {
        0x84000004ul, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u,
        0x20000000ul, 0x40020000ul, 0xFFFFFFFFul
    };
    /* EXT with one DWORD of its own. */
    static const v9x_u32 with_ext[] = {
        0x20000000ul, 0xA1000000ul, 0xDEADBEEFul, 0x40020000ul,
        0xFFFFFFFFul
    };
    static const v9x_u32 tessellated[] = {
        0x20000000ul, 0x40020000ul, 0x30000000ul, 0xFFFFFFFFul
    };
    static const v9x_u32 no_stream[] = { 0x40020000ul, 0xFFFFFFFFul };
    static const v9x_u32 no_end[] = { 0x20000000ul, 0x40020000ul };
    static const v9x_u32 bad_register[] = {
        0x20000000ul, 0x40020010ul, 0xFFFFFFFFul
    };
    static const v9x_u32 bad_type[] = {
        0x20000000ul, 0x40080000ul, 0xFFFFFFFFul
    };
    static const v9x_u32 bad_stream[] = {
        0x20000010ul, 0x40020000ul, 0xFFFFFFFFul
    };
    static const v9x_u32 short_const[] = { 0x84000004ul, 1u, 2u };
    V9X_VP_DECL decl;
    v9x_u32 constants = 0u;
    v9x_u32 bytes;

    bytes = put_tokens(streams, 9u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_OK);
    VCHECK(decl.count == 3u);
    VCHECK(decl.elements[1].offset == 16u);       /* 12, then a DWORD */
    VCHECK(decl.elements[2].stream == 1u);
    VCHECK(decl.elements[2].offset == 2u);        /* SKIPBYTES 2 */
    VCHECK(decl.streams_used == 3ul);
    VCHECK(decl.extent[0] == 24u);
    VCHECK(decl.extent[1] == 6u);

    bytes = put_tokens(with_const, 12u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_OK);
    VCHECK(constants == 2u);
    VCHECK(decl.count == 1u);

    bytes = put_tokens(with_ext, 5u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_OK);
    VCHECK(decl.count == 1u);

    bytes = put_tokens(tessellated, 4u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_UNSUPPORTED);

    bytes = put_tokens(no_stream, 2u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_INVALID);
    bytes = put_tokens(no_end, 2u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_INVALID);
    bytes = put_tokens(bad_register, 3u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_INVALID);
    bytes = put_tokens(bad_type, 3u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_INVALID);
    bytes = put_tokens(bad_stream, 3u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_INVALID);
    bytes = put_tokens(short_const, 3u);
    VCHECK(v9x_vp_decl_parse_dx8(rec, bytes, &decl, &constants) ==
           V9X_VP_INVALID);
    VCHECK(v9x_vp_decl_parse_dx8(0, 0u, &decl, &constants) ==
           V9X_VP_INVALID);
}

/* DX8's CREATEVERTEXSHADER entry: handle, declaration bytes, code bytes,
 * the declaration, the code. */
static void put_dx8_shader(v9x_u32 handle, const v9x_u32 *decl,
                           unsigned int decl_tokens, unsigned int code_tokens)
{
    unsigned int i;

    put32(handle);
    put32(decl_tokens * 4u);
    put32(code_tokens * 4u);
    for (i = 0u; i < decl_tokens; ++i) {
        put32(decl[i]);
    }
    for (i = 0u; i < code_tokens; ++i) {
        put32(i == 0u ? 0xFFFE0101ul : 0x0000FFFFul);
    }
}

/* v9x_vp_vs_inputs: dcl_position v0 and dcl_color v3 against a
 * declaration with POSITION FLOAT3 on stream 0 at 0 and COLOR D3DCOLOR on
 * stream 1 at 12: inputs 0 and 3, each its element's stream, offset and
 * type. A dcl_texcoord the declaration lacks is defaulted; a
 * non-default method is refused. */
static void test_vs_inputs(void)
{
    static const v9x_u32 tokens[] = {
        0xfffe0101u,
        0x0000001fu, 0x80000000u, 0x900f0000u,
        0x0000001fu, 0x8000000au, 0x900f0003u,
        0x0000ffffu
    };
    static const v9x_u32 texcoord[] = {
        0xfffe0101u,
        0x0000001fu, 0x80000005u, 0x900f0001u,
        0x0000ffffu
    };
    static V9X_SM_INST room[8];
    V9X_SM_PROGRAM program;
    V9X_VP_DECL decl;
    V9X_VP_VS_INPUTS in;
    v9x_u32 where = 0u;

    memset(&decl, 0, sizeof(decl));
    decl.count = 2u;
    decl.elements[0].stream = 0u;
    decl.elements[0].offset = 0u;
    decl.elements[0].type = 2u;
    decl.elements[0].usage = 0u;
    decl.elements[1].stream = 1u;
    decl.elements[1].offset = 12u;
    decl.elements[1].type = 4u;
    decl.elements[1].usage = 10u;

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 8u;
    VCHECK(v9x_sm_parse(tokens, 8u, &program, &where) == V9X_SM_OK);
    VCHECK(v9x_vp_vs_inputs(&program, &decl, &in) == V9X_VP_OK);
    VCHECK(in.inputs == 0x9u);
    VCHECK(in.stream[0] == 0u && in.offset[0] == 0u && in.type[0] == 2u);
    VCHECK(in.stream[3] == 1u && in.offset[3] == 12u && in.type[3] == 4u);

    decl.elements[1].method = 1u;
    VCHECK(v9x_vp_vs_inputs(&program, &decl, &in) == V9X_VP_UNSUPPORTED);

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 8u;
    VCHECK(v9x_sm_parse(texcoord, 5u, &program, &where) == V9X_SM_OK);
    /* dcl_texcoord v1 with no such element: not fetched, defaulted. */
    VCHECK(v9x_vp_vs_inputs(&program, &decl, &in) == V9X_VP_OK);
    VCHECK(in.inputs == 0u && in.defaulted == 0x2u);

    /* A vs_2_0's dcl is matched the same way (its length field set). */
    {
        static const v9x_u32 vs20[] = {
            0xfffe0200u,
            0x0200001fu, 0x8000000au, 0x900f0003u,
            0x0000ffffu
        };

        decl.elements[1].method = 0u;
        memset(&program, 0, sizeof(program));
        program.inst = room;
        program.room = 8u;
        VCHECK(v9x_sm_parse(vs20, 5u, &program, &where) == V9X_SM_OK);
        VCHECK(v9x_vp_vs_inputs(&program, &decl, &in) == V9X_VP_OK);
        VCHECK(in.inputs == 0x8u && in.offset[3] == 12u);
    }
}

/* DX9 vertex shader functions and constants (74-76, 48): kept by
 * handle with a fresh serial, chosen and unchosen, deleted, an oversized
 * one not kept, a truncated run refused; constants by register with a
 * version that moves, past c255 dropped. */
static void put_float(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    put32(bits);
}

/*
 * Step 6: the T&L records and render states a DDI 9 context keeps for
 * fixed function. SETTRANSFORM's world as DDI 9 names it (256), a light
 * set and enabled, a material, a lighting render state; each moves the
 * version, a render state set to the value it has does not.
 */
/*
 * 3DMark03's loading draw (the V9XD9TR trace, 2026-12-22): world and view
 * the identity, the projection a pixel-to-clip matrix in Direct3D's row
 * vectors (rows 1/512 0 0 0, 0 -1/384 0 0, 0 0 1 0, -1 1 0 1), recorded
 * as the DDI 9 context records them, and the declaration POSITION
 * FLOAT3, TEXCOORD0 FLOAT2. The centre pixel (512, 384, 0.5) must reach
 * clip (0, 0, 0.5, 1) through the constants' rows; V9XD9's HwvsFfOrtho
 * drew nothing on the t630.
 */
static V9X_R3D_TNL_KEY ortho_key;
static V9X_R3D_TNL_CONSTANTS ortho_constants;

static void test_ff_ortho(void)
{
    static const float projection[16] = {
        1.0f / 512.0f, 0.0f, 0.0f, 0.0f,
        0.0f, -1.0f / 384.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        -1.0f, 1.0f, 0.0f, 1.0f
    };
    static const float centre[4] = { 512.0f, 384.0f, 0.5f, 1.0f };
    static const float corner[4] = { 1024.0f, 768.0f, 0.5f, 1.0f };
    V9X_VP_DECL decl;
    V9X_D3D_TNL_LAYOUT layout;
    float clip[4];
    v9x_u32 type;
    v9x_u32 r;
    v9x_u32 i;

    v9x_vp_state_init(&vp_state);
    for (type = 0u; type < 3u; ++type) {
        static const v9x_u32 types[3] = { 256u, 2u, 3u };

        rec_used = 0u;
        put32(types[type]);
        for (i = 0u; i < 16u; ++i) {
            put_float(types[type] == 3u ? projection[i]
                                        : (i % 5u == 0u ? 1.0f : 0.0f));
        }
        VCHECK(v9x_vp_record(&vp_state, 36u, 1u, rec, rec_used) ==
               V9X_VP_OK);
    }
    VCHECK(vp_state.tnl.projection[3][0] == -1.0f &&
           vp_state.tnl.projection[3][1] == 1.0f);

    memset(&decl, 0, sizeof(decl));
    decl.count = 2u;
    decl.elements[0].type = V9X_VP_TYPE_FLOAT3;
    decl.elements[1].offset = 12u;
    decl.elements[1].type = V9X_VP_TYPE_FLOAT2;
    decl.elements[1].usage = 5u;
    decl.streams_used = 1u;
    decl.extent[0] = 20u;
    VCHECK(v9x_vp_ff_layout(&vp_state, &decl, &layout) == V9X_VP_OK);
    VCHECK(layout.sets == 1u && layout.tex[0] == 12u);

    v9x_d3d_tnl_key(&vp_state.tnl, &layout, &ortho_key, &ortho_constants);
    for (r = 0u; r < 4u; ++r) {
        clip[r] = 0.0f;
        for (i = 0u; i < 4u; ++i) {
            clip[r] += ortho_constants.model_view_projection[r][i] *
                       centre[i];
        }
    }
    VCHECK(clip[0] == 0.0f && clip[1] == 0.0f && clip[2] == 0.5f &&
           clip[3] == 1.0f);
    for (r = 0u; r < 4u; ++r) {
        clip[r] = 0.0f;
        for (i = 0u; i < 4u; ++i) {
            clip[r] += ortho_constants.model_view_projection[r][i] *
                       corner[i];
        }
    }
    VCHECK(clip[0] == 1.0f && clip[1] == -1.0f && clip[3] == 1.0f);
}

static void test_state_tnl(void)
{
    v9x_u32 version;
    v9x_u32 i;

    v9x_vp_state_init(&vp_state);
    VCHECK(vp_state.tnl_version != 0u);
    VCHECK(vp_state.tnl.world[3][0] == 0.0f);

    /* SETTRANSFORM (36): D3DTS_WORLDMATRIX(0), a translation by 5. */
    version = vp_state.tnl_version;
    rec_used = 0u;
    put32(256u);
    for (i = 0u; i < 16u; ++i) {
        put_float(i == 12u ? 5.0f : (i % 5u == 0u ? 1.0f : 0.0f));
    }
    VCHECK(v9x_vp_record(&vp_state, 36u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.tnl.world[3][0] == 5.0f);
    VCHECK(vp_state.tnl_version != version);

    /* SETLIGHT (34): light 2's data (a directional light), then enable. */
    version = vp_state.tnl_version;
    rec_used = 0u;
    put32(2u); put32(2u);   /* index, D3DHAL_SETLIGHT_DATA */
    put32(3u);              /* D3DLIGHT_DIRECTIONAL */
    for (i = 0u; i < 25u; ++i) {
        put_float(i == 17u ? -1.0f : 0.5f);   /* direction z */
    }
    put32(2u); put32(0u);   /* D3DHAL_SETLIGHT_ENABLE */
    VCHECK(v9x_vp_record(&vp_state, 34u, 2u, rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.tnl.light[2].type == 3u);
    VCHECK(vp_state.tnl.light[2].direction[2] == -1.0f);
    VCHECK((vp_state.tnl.light_enabled & 4u) != 0u);
    VCHECK(vp_state.tnl_version != version);

    /* SETMATERIAL (33): power last. */
    rec_used = 0u;
    for (i = 0u; i < 16u; ++i) {
        put_float(0.25f);
    }
    put_float(12.0f);
    VCHECK(v9x_vp_record(&vp_state, 33u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.tnl.material.power == 12.0f);

    /* LIGHTING (137) off moves the version; off again does not. */
    version = vp_state.tnl_version;
    v9x_vp_tnl_render_state(&vp_state, 137u, 0u);
    VCHECK(vp_state.tnl.lighting == 0u);
    VCHECK(vp_state.tnl_version != version);
    version = vp_state.tnl_version;
    v9x_vp_tnl_render_state(&vp_state, 137u, 0u);
    VCHECK(vp_state.tnl_version == version);
    /* A render state the T&L work does not read. */
    v9x_vp_tnl_render_state(&vp_state, 7u, 1u);
    VCHECK(vp_state.tnl_version == version);
}

/* One D3DVERTEXELEMENT9 into a declaration under test. */
static void ff_element(V9X_VP_DECL *decl, v9x_u32 offset, v9x_u32 type,
                       v9x_u32 usage, v9x_u32 index)
{
    V9X_VP_ELEMENT *e = &decl->elements[decl->count++];

    e->stream = 0u;
    e->offset = (v9x_u16)offset;
    e->type = (v9x_u8)type;
    e->method = 0u;
    e->usage = (v9x_u8)usage;
    e->usage_index = (v9x_u8)index;
}

/*
 * Step 6's routing: which declarations are fixed-function vertex work,
 * the layout the key is made from, and the stage states the key takes.
 * The first declaration is the one Phase 0's FVF draw made (FLOAT3
 * POSITION, D3DCOLOR COLOR).
 */
static void test_ff_layout(void)
{
    V9X_VP_DECL decl;
    V9X_D3D_TNL_LAYOUT layout;
    V9X_R3D_TNL_KEY key;
    static V9X_R3D_TNL_CONSTANTS constants;
    v9x_u32 version;

    v9x_vp_state_init(&vp_state);
    memset(&decl, 0, sizeof(decl));
    ff_element(&decl, 0u, 2u, 0u, 0u);      /* FLOAT3 POSITION */
    ff_element(&decl, 12u, 4u, 10u, 0u);    /* D3DCOLOR COLOR0 */
    VCHECK(v9x_vp_ff_layout(&vp_state, &decl, &layout) == V9X_VP_OK);
    VCHECK(layout.diffuse == 12u);
    VCHECK(layout.normal == V9X_D3D_TNL_ABSENT);
    VCHECK(layout.specular == V9X_D3D_TNL_ABSENT);
    VCHECK(layout.sets == 0u);

    /* A normal, specular, sets 0 and 1 and a stray set 3. */
    ff_element(&decl, 16u, 2u, 3u, 0u);     /* NORMAL */
    ff_element(&decl, 28u, 4u, 10u, 1u);    /* COLOR1 */
    ff_element(&decl, 32u, 1u, 5u, 0u);     /* TEXCOORD0 */
    ff_element(&decl, 40u, 1u, 5u, 1u);     /* TEXCOORD1 */
    ff_element(&decl, 48u, 1u, 5u, 3u);     /* TEXCOORD3 */
    VCHECK(v9x_vp_ff_layout(&vp_state, &decl, &layout) == V9X_VP_OK);
    VCHECK(layout.normal == 16u && layout.specular == 28u);
    VCHECK(layout.sets == 2u);
    VCHECK(layout.tex_floats[0] == 2u && layout.tex_floats[2] == 0u);

    /* The Far Cry demo's ground: stage 0 made from the eye position
     * (CAMERASPACEPOSITION) through a matrix (COUNT2). Taken, and in the
     * key; the version moves with each change and not without one. */
    version = vp_state.tnl_version;
    v9x_vp_tnl_stage_state(&vp_state, 0u, 11u, 0x00020000u);
    VCHECK(vp_state.tnl_version != version);
    v9x_vp_tnl_stage_state(&vp_state, 0u, 24u, 2u);
    version = vp_state.tnl_version;
    v9x_vp_tnl_stage_state(&vp_state, 0u, 24u, 2u);
    VCHECK(vp_state.tnl_version == version);
    /* A state the vertices do not depend on (COLOROP). */
    v9x_vp_tnl_stage_state(&vp_state, 0u, 1u, 4u);
    VCHECK(vp_state.tnl_version == version);
    VCHECK(v9x_vp_ff_layout(&vp_state, &decl, &layout) == V9X_VP_OK);
    v9x_d3d_tnl_key(&vp_state.tnl, &layout, &key, &constants);
    VCHECK(key.texture_gen == V9X_R3D_TNL_GEN_POSITION &&
           key.texture_matrix == 1u);
    /* A line strip's record, 16, is not a stage state. */
    rec_used = 0u;
    put32(0u | (24u << 16));
    put32(0u);
    (void)v9x_vp_record(&vp_state, 16u, 1u, rec, rec_used);
    VCHECK(vp_state.tnl_version == version);
    v9x_vp_tnl_stage_state(&vp_state, 0u, 11u, 0u);
    v9x_vp_tnl_stage_state(&vp_state, 0u, 24u, 0u);

    /* Blend weights: fixed function, not drawn here. */
    ff_element(&decl, 56u, 0u, 1u, 0u);
    VCHECK(v9x_vp_ff_layout(&vp_state, &decl, &layout) ==
           V9X_VP_UNSUPPORTED);

    /* Transformed positions (software processing) and no position: not
     * fixed-function vertex work at all. */
    memset(&decl, 0, sizeof(decl));
    ff_element(&decl, 0u, 3u, 9u, 0u);      /* FLOAT4 POSITIONT */
    ff_element(&decl, 16u, 4u, 10u, 0u);
    VCHECK(v9x_vp_ff_layout(&vp_state, &decl, &layout) == V9X_VP_EMPTY);
    /* POSITIONT wins over a POSITION beside it: transformed is the CPU's. */
    ff_element(&decl, 20u, 2u, 0u, 0u);
    VCHECK(v9x_vp_ff_layout(&vp_state, &decl, &layout) == V9X_VP_EMPTY);
    memset(&decl, 0, sizeof(decl));
    ff_element(&decl, 0u, 4u, 10u, 0u);
    VCHECK(v9x_vp_ff_layout(&vp_state, &decl, &layout) == V9X_VP_EMPTY);
    VCHECK(v9x_vp_ff_layout(&vp_state, 0, &layout) == V9X_VP_EMPTY);
}

/*
 * An FVF code as a declaration (3DMark03 draws its shaders under SetFVF:
 * docs\decisions\2026-12-21-gcn-hwvp-claim-first-3dmark03.md), and the
 * state answering it for SETVERTEXSHADERDECL with the code.
 */
static void check_element(const V9X_VP_DECL *decl, v9x_u32 i,
                          v9x_u32 offset, v9x_u32 type, v9x_u32 usage,
                          v9x_u32 index)
{
    const V9X_VP_ELEMENT *e = &decl->elements[i];

    VCHECK(e->stream == 0u && e->offset == offset && e->type == type &&
           e->usage == usage && e->usage_index == index &&
           e->method == 0u);
}

static void test_fvf_decl(void)
{
    V9X_VP_DECL decl;
    const V9X_VP_DECL *current;

    /* XYZ | NORMAL | DIFFUSE | TEX2, set 1 of three floats. */
    VCHECK(v9x_vp_fvf_decl(0x0002u | 0x10u | 0x40u | 0x200u | (1u << 18),
                           &decl) == V9X_VP_OK);
    VCHECK(decl.count == 5u);
    check_element(&decl, 0u, 0u, 2u, 0u, 0u);   /* FLOAT3 POSITION   */
    check_element(&decl, 1u, 12u, 2u, 3u, 0u);  /* FLOAT3 NORMAL     */
    check_element(&decl, 2u, 24u, 4u, 10u, 0u); /* D3DCOLOR COLOR0   */
    check_element(&decl, 3u, 28u, 1u, 5u, 0u);  /* FLOAT2 TEXCOORD0  */
    check_element(&decl, 4u, 36u, 2u, 5u, 1u);  /* FLOAT3 TEXCOORD1  */
    VCHECK(decl.extent[0] == 48u && decl.streams_used == 1u);

    /* XYZB3 | LASTBETA_UBYTE4 | PSIZE | SPECULAR | TEX1 of one float:
     * two weights, then the indices. */
    VCHECK(v9x_vp_fvf_decl(0x000Au | 0x1000u | 0x20u | 0x80u | 0x100u |
                               (3u << 16),
                           &decl) == V9X_VP_OK);
    VCHECK(decl.count == 6u);
    check_element(&decl, 1u, 12u, 1u, 1u, 0u);  /* FLOAT2 BLENDWEIGHT */
    check_element(&decl, 2u, 20u, 5u, 2u, 0u);  /* UBYTE4 BLENDINDICES */
    check_element(&decl, 3u, 24u, 0u, 4u, 0u);  /* FLOAT1 PSIZE       */
    check_element(&decl, 4u, 28u, 4u, 10u, 1u); /* D3DCOLOR COLOR1    */
    check_element(&decl, 5u, 32u, 0u, 5u, 0u);  /* FLOAT1 TEXCOORD0   */

    /* XYZRHW: a transformed position; XYZW four floats; none at all. */
    VCHECK(v9x_vp_fvf_decl(0x0004u | 0x40u, &decl) == V9X_VP_OK);
    check_element(&decl, 0u, 0u, 3u, 9u, 0u);
    VCHECK(v9x_vp_fvf_decl(0x4002u, &decl) == V9X_VP_OK);
    check_element(&decl, 0u, 0u, 3u, 0u, 0u);
    VCHECK(v9x_vp_fvf_decl(0x40u, &decl) == V9X_VP_UNSUPPORTED);

    /* SETVERTEXSHADERDECL (73) with an FVF code, then with none. */
    v9x_vp_state_init(&vp_state);
    rec_used = 0u;
    put32(0x0002u | 0x40u);
    VCHECK(v9x_vp_record(&vp_state, 73u, 1u, rec, rec_used) == V9X_VP_OK);
    current = v9x_vp_current_decl(&vp_state);
    VCHECK(current != 0 && current->count == 2u);
    rec_used = 0u;
    put32(0u);
    VCHECK(v9x_vp_record(&vp_state, 73u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(v9x_vp_current_decl(&vp_state) == 0);
}

/*
 * AquaMark 3 keeps more vertex shaders than the 48 there was room for
 * (the t630, 2026-12-26): the rest, set, looked like fixed function, and
 * its panels in pixel units covered the screen under an identity matrix.
 * 256 were too few as well (3.1 million of a run's draws had none). And
 * one set but not kept is told apart from none set, until another is.
 */
static void test_state_funcs_capacity(void)
{
    const v9x_u32 *tokens = 0;
    v9x_u32 dwords = 0u;
    v9x_u32 serial = 0u;
    v9x_u32 i;

    v9x_vp_state_init(&vp_state);
    VCHECK(!v9x_vp_func_unkept(&vp_state));
    for (i = 1u; i <= 2000u; ++i) {
        rec_used = 0u;
        put32(i); put32(12u);
        put32(0xfffe0101u); put32(i); put32(0x0000ffffu);
        VCHECK(v9x_vp_record(&vp_state, 74u, 1u, rec, rec_used) ==
               V9X_VP_OK);
    }
    for (i = 1u; i <= 2000u; ++i) {
        rec_used = 0u;
        put32(i);
        VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) ==
               V9X_VP_OK);
        VCHECK(v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial) &&
               tokens[1] == i && !v9x_vp_func_unkept(&vp_state));
    }

    /* Deleted and made again longer, round and round: the room of the
     * dead is used again, and the ones left keep their tokens. */
    {
        v9x_u32 round;
        v9x_u32 n;

        for (round = 0u; round < 60u; ++round) {
            for (i = 1u; i <= 100u; ++i) {
                rec_used = 0u;
                put32(i);
                VCHECK(v9x_vp_record(&vp_state, 75u, 1u, rec, rec_used) ==
                       V9X_VP_OK);
                rec_used = 0u;
                put32(i); put32(800u);
                for (n = 0u; n < 200u; ++n) {
                    put32(i * 1000u + round + n);
                }
                VCHECK(v9x_vp_record(&vp_state, 74u, 1u, rec, rec_used) ==
                       V9X_VP_OK);
            }
        }
        for (i = 1u; i <= 2000u; ++i) {
            rec_used = 0u;
            put32(i);
            VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) ==
                   V9X_VP_OK);
            VCHECK(v9x_vp_current_func(&vp_state, &tokens, &dwords,
                                       &serial));
            if (i <= 100u) {
                VCHECK(dwords == 200u && tokens[0] == i * 1000u + 59u &&
                       tokens[199] == i * 1000u + 59u + 199u);
            } else {
                VCHECK(dwords == 3u && tokens[1] == i);
            }
        }
    }

    /* One never created. */
    rec_used = 0u;
    put32(9000u);
    VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(!v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial));
    VCHECK(v9x_vp_func_unkept(&vp_state));
    /* None: fixed function. */
    rec_used = 0u;
    put32(0u);
    VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(!v9x_vp_func_unkept(&vp_state));
}

/* Half-Life 2: Episode One makes at least 4,903 on one device, 220 DWORDs
 * each on average (M-Y594FB, 2027-01-01): of 2,048 kept, those past them
 * lost their draws. */
static void test_state_funcs_episode(void)
{
    const v9x_u32 *tokens = 0;
    v9x_u32 dwords = 0u;
    v9x_u32 serial = 0u;
    v9x_u32 lost = 0u;
    v9x_u32 i;
    v9x_u32 n;

    v9x_vp_state_init(&vp_state);
    for (i = 1u; i <= 5200u; ++i) {
        rec_used = 0u;
        put32(i); put32(880u);
        for (n = 0u; n < 220u; ++n) {
            put32(i * 1000u + n);
        }
        VCHECK(v9x_vp_record(&vp_state, 74u, 1u, rec, rec_used) ==
               V9X_VP_OK);
    }
    for (i = 1u; i <= 5200u; ++i) {
        rec_used = 0u;
        put32(i);
        VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) ==
               V9X_VP_OK);
        if (!v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial) ||
            dwords != 220u || tokens[219] != i * 1000u + 219u) {
            ++lost;
        }
    }
    VCHECK(lost == 0u && vp_state.func_full == 0u);
}

static void test_state_funcs(void)
{
    const v9x_u32 *tokens = 0;
    v9x_u32 dwords = 0u;
    v9x_u32 serial = 0u;
    v9x_u32 first;
    v9x_u32 version;
    v9x_u32 i;

    v9x_vp_state_init(&vp_state);
    VCHECK(!v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial));

    /* Handles 1 (three tokens) and 2 (two) in one run. */
    rec_used = 0u;
    put32(1u); put32(12u);
    put32(0xfffe0101u); put32(0x11111111u); put32(0x0000ffffu);
    put32(2u); put32(8u);
    put32(0xfffe0101u); put32(0x0000ffffu);
    VCHECK(v9x_vp_record(&vp_state, 74u, 2u, rec, rec_used) == V9X_VP_OK);

    rec_used = 0u;
    put32(1u);
    VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial));
    VCHECK(dwords == 3u && tokens[1] == 0x11111111u);
    first = serial;

    /* Handle 0: fixed function, no function. */
    rec_used = 0u;
    put32(0u);
    VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(!v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial));

    /* Recreated under handle 1: new tokens, a new serial. */
    rec_used = 0u;
    put32(1u); put32(8u);
    put32(0xfffe0101u); put32(0x0000ffffu);
    VCHECK(v9x_vp_record(&vp_state, 74u, 1u, rec, rec_used) == V9X_VP_OK);
    rec_used = 0u;
    put32(1u);
    VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial));
    VCHECK(dwords == 2u && serial != first);

    /* Deleted while current: none. */
    rec_used = 0u;
    put32(1u);
    VCHECK(v9x_vp_record(&vp_state, 75u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(!v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial));

    /* A state made again in the same memory, as a second device's is:
     * its functions and versions are not the first's, which caches
     * keyed on the state's address and these would take them for (the
     * t630, 2026-12-23: a device's first shader ran as the last
     * device's first). */
    {
        v9x_u32 consts = vp_state.vs_const_version;
        v9x_u32 tnl = vp_state.tnl_version;

        v9x_vp_state_init(&vp_state);
        VCHECK(vp_state.vs_const_version != consts &&
               vp_state.vs_const_version != 0u);
        VCHECK(vp_state.tnl_version != tnl && vp_state.tnl_version != 0u);
        rec_used = 0u;
        put32(1u); put32(8u);
        put32(0xfffe0101u); put32(0x0000ffffu);
        VCHECK(v9x_vp_record(&vp_state, 74u, 1u, rec, rec_used) ==
               V9X_VP_OK);
        rec_used = 0u;
        put32(1u);
        VCHECK(v9x_vp_record(&vp_state, 76u, 1u, rec, rec_used) ==
               V9X_VP_OK);
        VCHECK(v9x_vp_current_func(&vp_state, &tokens, &dwords, &serial));
        VCHECK(serial != first && serial != 0u);
    }

    /* A size past the payload: refused. */
    rec_used = 0u;
    put32(3u); put32(64u); put32(0xfffe0101u);
    VCHECK(v9x_vp_record(&vp_state, 74u, 1u, rec, rec_used) ==
           V9X_VP_INVALID);

    /* Constants: c2-c3, then c255 and c256 (dropped). */
    version = vp_state.vs_const_version;
    rec_used = 0u;
    put32(2u); put32(2u);
    for (i = 0u; i < 8u; ++i) {
        put32(0x3f800000u + i);
    }
    VCHECK(v9x_vp_record(&vp_state, 48u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.vs_const[2][0] == 0x3f800000u &&
           vp_state.vs_const[3][3] == 0x3f800007u);
    VCHECK(vp_state.vs_const_version != version && version != 0u);
    rec_used = 0u;
    put32(255u); put32(2u);
    for (i = 0u; i < 8u; ++i) {
        put32(0x40000000u + i);
    }
    VCHECK(v9x_vp_record(&vp_state, 48u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.vs_const[255][3] == 0x40000003u);
    /* A count past the payload: refused. */
    rec_used = 0u;
    put32(0u); put32(4u); put32(0u);
    VCHECK(v9x_vp_record(&vp_state, 48u, 1u, rec, rec_used) ==
           V9X_VP_INVALID);

    /* Integer constants (77): i1-i2 in one entry, then i15 and i16
     * (dropped). Boolean (83): b0-b2 as 0, 5, 1: 5 is true. */
    rec_used = 0u;
    put32(1u); put32(2u);
    for (i = 0u; i < 8u; ++i) {
        put32(i + 1u);
    }
    put32(15u); put32(2u);
    for (i = 0u; i < 8u; ++i) {
        put32(0xffffffffu);
    }
    VCHECK(v9x_vp_record(&vp_state, 77u, 2u, rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.vs_int[1][0] == 1 && vp_state.vs_int[2][3] == 8);
    VCHECK(vp_state.vs_int[15][2] == -1 && vp_state.vs_int[0][0] == 0);
    rec_used = 0u;
    put32(0u); put32(3u); put32(0u); put32(5u); put32(1u);
    VCHECK(v9x_vp_record(&vp_state, 83u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.vs_bool[0] == 0u && vp_state.vs_bool[1] == 1u &&
           vp_state.vs_bool[2] == 1u && vp_state.vs_bool[3] == 0u);
    rec_used = 0u;
    put32(0u); put32(4u); put32(1u);
    VCHECK(v9x_vp_record(&vp_state, 83u, 1u, rec, rec_used) ==
           V9X_VP_INVALID);
}

static void test_state_dx8(void)
{
    static const v9x_u32 simple[] = {
        0x20000000ul, 0x40020000ul, 0x40010001ul, 0xFFFFFFFFul
    };
    static const v9x_u32 colour[] = {
        0x20000000ul, 0x40020000ul, 0x40040001ul, 0xFFFFFFFFul
    };
    const V9X_VP_DECL *decl;

    v9x_vp_state_init(&vp_state);

    /* Two shaders in one run, as 3DMark 2001 SE's handles 5 and 9. */
    rec_used = 0u;
    put_dx8_shader(5u, simple, 4u, 14u);
    put_dx8_shader(9u, colour, 4u, 2u);
    VCHECK(v9x_vp_record(&vp_state, 45u, 2u, rec, rec_used) == V9X_VP_OK);

    rec_used = 0u;
    put32(9u);
    VCHECK(v9x_vp_record(&vp_state, 47u, 1u, rec, rec_used) == V9X_VP_OK);
    decl = v9x_vp_current_decl(&vp_state);
    VCHECK(decl != 0 && decl->elements[1].type == V9X_VP_TYPE_D3DCOLOR);

    /* An FVF instead (bit 0 clear). */
    rec_used = 0u;
    put32(0x142u);
    VCHECK(v9x_vp_record(&vp_state, 47u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.current == V9X_VP_NONE);
    VCHECK(vp_state.fvf == 0x142u);

    /* Deleting a shader frees its slot. */
    rec_used = 0u;
    put32(5u);
    VCHECK(v9x_vp_record(&vp_state, 46u, 1u, rec, rec_used) == V9X_VP_OK);
    rec_used = 0u;
    put32(5u);
    VCHECK(v9x_vp_record(&vp_state, 47u, 1u, rec, rec_used) == V9X_VP_OK);
    VCHECK(v9x_vp_current_decl(&vp_state) == 0);

    /* An entry whose sizes run past the record. */
    rec_used = 0u;
    put32(13u);
    put32(64u);
    put32(0u);
    put32(0x20000000ul);
    VCHECK(v9x_vp_record(&vp_state, 45u, 1u, rec, rec_used) ==
           V9X_VP_INVALID);
}

/* DP2 opcodes (d3dhal.h), as the core's d3d_dp2.h numbers them. */
#define OP_SETSTREAMSOURCE    49u
#define OP_SETSTREAMSOURCEUM  50u
#define OP_SETINDICES         51u
#define OP_CREATEDECL         71u
#define OP_DELETEDECL         72u
#define OP_SETDECL            73u
#define OP_SETSTREAMSOURCE2   80u

/* CREATEVERTEXSHADERDECL's entry: handle, element count, elements. The
 * Phase 0 fixed-function declaration (FLOAT3 POSITION, D3DCOLOR COLOR). */
static void put_phase0_decl(v9x_u32 handle)
{
    put32(handle);
    put32(2u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 0u, 0u, 0u);
    put_element(0u, 12u, V9X_VP_TYPE_D3DCOLOR, 0u, 10u, 0u);
}

static void test_state_streams(void)
{
    unsigned int i;

    v9x_vp_state_init(&vp_state);
    VCHECK(vp_state.current == V9X_VP_NONE);
    VCHECK(v9x_vp_current_decl(&vp_state) == 0);
    VCHECK(vp_state.streams[0].bound == 0u);

    /* Phase 0: one SetStreamSource sent SETSTREAMSOURCE2 for all sixteen
     * streams, the others with handle 0. */
    rec_used = 0u;
    for (i = 0u; i < V9X_VP_STREAMS; ++i) {
        put32(i);
        put32(i == 0u ? 8u : 0u);
        put32(0u);
        put32(i == 0u ? 16u : 0u);
    }
    VCHECK(v9x_vp_record(&vp_state, OP_SETSTREAMSOURCE2, V9X_VP_STREAMS,
                         rec, rec_used) == V9X_VP_OK);
    VCHECK(vp_state.streams[0].bound == 1u);
    VCHECK(vp_state.stream_handle[0] == 8u);
    VCHECK(vp_state.streams[0].stride == 16u);
    VCHECK(vp_state.streams[0].offset == 0u);
    VCHECK(vp_state.streams[1].bound == 0u);
    VCHECK(vp_state.streams[15].bound == 0u);

    /* SETSTREAMSOURCE2's offset. */
    rec_used = 0u;
    put32(2u);
    put32(11u);
    put32(64u);
    put32(12u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETSTREAMSOURCE2, 1u, rec,
                         rec_used) == V9X_VP_OK);
    VCHECK(vp_state.streams[2].offset == 64u);
    VCHECK(vp_state.streams[2].stride == 12u);

    /* The DX8 record: no offset. */
    rec_used = 0u;
    put32(1u);
    put32(10u);
    put32(4u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETSTREAMSOURCE, 1u, rec,
                         rec_used) == V9X_VP_OK);
    VCHECK(vp_state.streams[1].bound == 1u);
    VCHECK(vp_state.stream_handle[1] == 10u);
    VCHECK(vp_state.streams[1].stride == 4u);
    VCHECK(vp_state.streams[1].offset == 0u);

    /* User memory: the call's own vertices, no handle. */
    rec_used = 0u;
    put32(0u);
    put32(12u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETSTREAMSOURCEUM, 1u, rec,
                         rec_used) == V9X_VP_OK);
    VCHECK((vp_state.stream_user & 1ul) != 0ul);
    VCHECK(vp_state.streams[0].bound == 1u);
    VCHECK(vp_state.stream_handle[0] == 0u);
    VCHECK(vp_state.streams[0].stride == 12u);

    /* A buffer again clears it. */
    rec_used = 0u;
    put32(0u);
    put32(8u);
    put32(0u);
    put32(16u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETSTREAMSOURCE2, 1u, rec,
                         rec_used) == V9X_VP_OK);
    VCHECK((vp_state.stream_user & 1ul) == 0ul);

    /* A stream past the sixteen: refused and counted. */
    rec_used = 0u;
    put32(16u);
    put32(8u);
    put32(0u);
    put32(16u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETSTREAMSOURCE2, 1u, rec,
                         rec_used) == V9X_VP_INVALID);
    VCHECK(vp_state.refused == 1u);

    /* A run shorter than its count. */
    VCHECK(v9x_vp_record(&vp_state, OP_SETSTREAMSOURCE2, 2u, rec,
                         rec_used) == V9X_VP_INVALID);
}

static void test_state_indices(void)
{
    v9x_vp_state_init(&vp_state);
    rec_used = 0u;
    put32(9u);
    put32(2u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETINDICES, 1u, rec, rec_used) ==
           V9X_VP_OK);
    VCHECK(vp_state.index_handle == 9u);
    VCHECK(vp_state.index_bytes == 2u);

    rec_used = 0u;
    put32(0u);
    put32(0u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETINDICES, 1u, rec, rec_used) ==
           V9X_VP_OK);
    VCHECK(vp_state.index_handle == 0u);

    rec_used = 0u;
    put32(9u);
    put32(3u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETINDICES, 1u, rec, rec_used) ==
           V9X_VP_INVALID);
    VCHECK(vp_state.refused == 1u);
}

static void test_state_decls(void)
{
    const V9X_VP_DECL *decl;
    v9x_u32 handle;

    v9x_vp_state_init(&vp_state);

    /* Phase 0's sequence: create 3, select it. */
    rec_used = 0u;
    put_phase0_decl(3u);
    VCHECK(v9x_vp_record(&vp_state, OP_CREATEDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    rec_used = 0u;
    put32(3u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    decl = v9x_vp_current_decl(&vp_state);
    VCHECK(decl != 0);
    if (decl != 0) {
        VCHECK(decl->count == 2u);
        VCHECK(decl->extent[0] == 16u);
    }

    /* Two in one run, of different lengths. */
    rec_used = 0u;
    put32(5u);
    put32(1u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 0u, 0u, 0u);
    put32(7u);
    put32(2u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 0u, 0u, 0u);
    put_element(1u, 0u, V9X_VP_TYPE_D3DCOLOR, 0u, 10u, 0u);
    VCHECK(v9x_vp_record(&vp_state, OP_CREATEDECL, 2u, rec, rec_used) ==
           V9X_VP_OK);
    rec_used = 0u;
    put32(7u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    decl = v9x_vp_current_decl(&vp_state);
    VCHECK(decl != 0 && decl->streams_used == 3ul);

    /* Deleting the one in use leaves none selected. */
    rec_used = 0u;
    put32(7u);
    VCHECK(v9x_vp_record(&vp_state, OP_DELETEDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    VCHECK(vp_state.current == V9X_VP_NONE);
    VCHECK(v9x_vp_current_decl(&vp_state) == 0);

    /* An FVF instead: bit 0 clear. */
    rec_used = 0u;
    put32(0x42u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    VCHECK(vp_state.current == V9X_VP_NONE);
    VCHECK(vp_state.fvf == 0x42u);

    /* Re-creating a handle replaces it in its slot. */
    rec_used = 0u;
    put32(3u);
    put32(1u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT4, 0u, 0u, 0u);
    VCHECK(v9x_vp_record(&vp_state, OP_CREATEDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    rec_used = 0u;
    put32(3u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    decl = v9x_vp_current_decl(&vp_state);
    VCHECK(decl != 0 && decl->extent[0] == 16u && decl->count == 1u);

    /* One that does not parse keeps its handle, and selects nothing. */
    rec_used = 0u;
    put32(9u);
    put32(1u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 1u, 0u, 0u);
    VCHECK(v9x_vp_record(&vp_state, OP_CREATEDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    rec_used = 0u;
    put32(9u);
    VCHECK(v9x_vp_record(&vp_state, OP_SETDECL, 1u, rec, rec_used) ==
           V9X_VP_OK);
    VCHECK(v9x_vp_current_decl(&vp_state) == 0);

    /* An entry counting more elements than the run holds. */
    rec_used = 0u;
    put32(11u);
    put32(4u);
    put_element(0u, 0u, V9X_VP_TYPE_FLOAT3, 0u, 0u, 0u);
    VCHECK(v9x_vp_record(&vp_state, OP_CREATEDECL, 1u, rec, rec_used) ==
           V9X_VP_INVALID);

    /* More declarations than slots: the extra counted, not stored. */
    v9x_vp_state_init(&vp_state);
    for (handle = 1u; handle <= (V9X_VP_DECLS + 1u) * 2u; handle += 2u) {
        rec_used = 0u;
        put_phase0_decl(handle);
        (void)v9x_vp_record(&vp_state, OP_CREATEDECL, 1u, rec, rec_used);
    }
    VCHECK(vp_state.full == 1u);

    /* 3DMark03's game test 4 holds more than 507 at once (255 kept and
     * 252 with no slot at 256, the t630): 600 distinct handles all
     * selectable, including two that share a home slot. */
    v9x_vp_state_init(&vp_state);
    for (handle = 1u; handle <= 1199u; handle += 2u) {
        rec_used = 0u;
        put_phase0_decl(handle);
        (void)v9x_vp_record(&vp_state, OP_CREATEDECL, 1u, rec, rec_used);
    }
    rec_used = 0u;
    put_phase0_decl(1u + 2u * V9X_VP_DECLS);
    (void)v9x_vp_record(&vp_state, OP_CREATEDECL, 1u, rec, rec_used);
    VCHECK(vp_state.full == 0u);
    VCHECK(v9x_vp_decls_parsed(&vp_state) == 601u);
    for (handle = 1u; handle <= 1199u; handle += 2u) {
        rec_used = 0u;
        put32(handle);
        (void)v9x_vp_record(&vp_state, OP_SETDECL, 1u, rec, rec_used);
        if (v9x_vp_current_decl(&vp_state) == 0 ||
            vp_state.decl_handle[vp_state.current] != handle) {
            VCHECK(handle == 0u);
            break;
        }
    }
    rec_used = 0u;
    put32(1u + 2u * V9X_VP_DECLS);
    (void)v9x_vp_record(&vp_state, OP_SETDECL, 1u, rec, rec_used);
    VCHECK(v9x_vp_current_decl(&vp_state) != 0 &&
           vp_state.decl_handle[vp_state.current] ==
               1u + 2u * V9X_VP_DECLS);

    /* Deletes are counted, and free their slots for reuse. */
    rec_used = 0u;
    put32(1u);
    (void)v9x_vp_record(&vp_state, OP_DELETEDECL, 1u, rec, rec_used);
    VCHECK(vp_state.deleted == 1u);
    VCHECK(v9x_vp_decls_parsed(&vp_state) == 600u);
    rec_used = 0u;
    put32(1u);
    (void)v9x_vp_record(&vp_state, OP_SETDECL, 1u, rec, rec_used);
    VCHECK(v9x_vp_current_decl(&vp_state) == 0);

    /* An op the state does not keep is ignored. */
    VCHECK(v9x_vp_record(&vp_state, 52u, 1u, rec, rec_used) == V9X_VP_OK);
}

/*
 * v9x_vp_fetch_draw against the walker it runs: the same draw through
 * v9x_dp2_draw into a sink that records each triangle's vertex numbers,
 * and the fetch's (first + index) triples, must agree corner for corner.
 */
#define FD_POOL     24u
#define FD_STRIDE   16u
#define FD_MAX_TRIS 64u

static v9x_u8 fd_pool[FD_POOL * FD_STRIDE];
static v9x_u32 fd_walked[FD_MAX_TRIS * 3u];
static v9x_u32 fd_walked_count;
static v9x_u16 fd_indices[FD_MAX_TRIS * 3u];
static v9x_u32 fd_sequence[FD_MAX_TRIS * 3u];
static v9x_u32 fd_sequence_count;
static v9x_u32 fd_made[FD_MAX_TRIS * 3u];
static v9x_u32 fd_made_count;

static v9x_u32 fd_number(const v9x_u8 *vertex)
{
    return (v9x_u32)(vertex - fd_pool) / FD_STRIDE;
}

static void fd_triangle(void *user, const v9x_u8 *a, const v9x_u8 *b,
                        const v9x_u8 *c)
{
    (void)user;
    fd_walked[fd_walked_count++] = fd_number(a);
    fd_walked[fd_walked_count++] = fd_number(b);
    fd_walked[fd_walked_count++] = fd_number(c);
}

static void fd_list(void *user, const v9x_u8 *first, v9x_u32 triangles)
{
    v9x_u32 i;

    for (i = 0u; i < triangles * 3u; ++i) {
        (void)user;
        fd_walked[fd_walked_count++] = fd_number(first) + i;
    }
}

static void fd_fan(void *user, const v9x_u8 *first, v9x_u32 vertices)
{
    v9x_u32 i;

    for (i = 1u; i + 1u < vertices; ++i) {
        fd_triangle(user, first + i * FD_STRIDE,
                    first + (i + 1u) * FD_STRIDE, first);
    }
}

static void fd_check(const char *name, const V9X_DP2_DRAW *draw)
{
    V9X_DP2_SINK sink;
    V9X_DP2_RESULT result;
    V9X_VP_FETCH_DRAW fetch;
    v9x_u32 i;
    int same = 1;

    memset(&sink, 0, sizeof(sink));
    sink.triangle = fd_triangle;
    sink.list = fd_list;
    sink.fan = fd_fan;
    fd_walked_count = 0u;
    memset(&result, 0, sizeof(result));
    VCHECK(v9x_dp2_draw(draw, &sink, &result) == V9X_DP2_OK);

    VCHECK(v9x_vp_fetch_draw(draw, fd_indices, FD_MAX_TRIS * 3u, &fetch) ==
           V9X_VP_OK);
    VCHECK(fetch.triangles == draw->count);
    VCHECK(fetch.primitive == draw->primitive);
    /* The fetch's vertex sequence (its indices, else first, first + 1,
     * ...), made into triangles as the GPU makes them from its primitive:
     * a strip's odd triangles with their last two swapped, a fan's hub
     * last. */
    fd_sequence_count = 0u;
    for (i = 0u; i < (fetch.index_count != 0u ? fetch.index_count
                                              : fetch.vertices); ++i) {
        v9x_u32 n = fetch.index_count != 0u ? fd_indices[i] : i;

        same = same && n < fetch.vertices;
        fd_sequence[fd_sequence_count++] = fetch.first + n;
    }
    fd_made_count = 0u;
    for (i = 0u; i < fetch.triangles; ++i) {
        if (fetch.primitive == V9X_D3DPT_TRIANGLELIST) {
            fd_made[fd_made_count++] = fd_sequence[3u * i];
            fd_made[fd_made_count++] = fd_sequence[3u * i + 1u];
            fd_made[fd_made_count++] = fd_sequence[3u * i + 2u];
        } else if (fetch.primitive == V9X_D3DPT_TRIANGLESTRIP) {
            fd_made[fd_made_count++] = fd_sequence[i];
            fd_made[fd_made_count++] = fd_sequence[i + ((i & 1u) ? 2u : 1u)];
            fd_made[fd_made_count++] = fd_sequence[i + ((i & 1u) ? 1u : 2u)];
        } else {
            fd_made[fd_made_count++] = fd_sequence[i + 1u];
            fd_made[fd_made_count++] = fd_sequence[i + 2u];
            fd_made[fd_made_count++] = fd_sequence[0];
        }
    }
    VCHECK(fd_made_count == fd_walked_count);
    for (i = 0u; i < fd_walked_count && i < fd_made_count; ++i) {
        same = same && fd_walked[i] == fd_made[i];
    }
    if (!same) {
        printf("FAIL %s: the fetch's triangles are not the walker's\n", name);
        ++vp_failures;
    }
}

/*
 * Points and lines (v9x_vp_fetch_points_lines). Points, indexed with base
 * 3 over indices 7 5 9: vertices 8..12, first 8, each point six indices
 * (vertex - 8) * 8 + corner 0 1 2 2 1 3; unindexed from 4, vertices 4 5
 * counted from 0. Lines: a strip of 2 from 1 unindexed; an indexed list
 * rebased. Triangles refused; a point span past 8192 refused.
 */
static void test_fetch_points_lines(void)
{
    static const v9x_u16 idx[] = { 7u, 5u, 9u, 6u };
    static const v9x_u16 corners[6] = { 0u, 1u, 2u, 2u, 1u, 3u };
    static const v9x_u16 far_idx[] = { 0u, 9000u };
    V9X_DP2_DRAW draw;
    V9X_VP_FETCH_DRAW fetch;
    v9x_u32 i;
    int same = 1;

    memset(&draw, 0, sizeof(draw));
    draw.vertices = fd_pool;
    draw.vertex_count = FD_POOL;
    draw.vertex_stride = FD_STRIDE;
    draw.index_bytes = 2u;

    draw.primitive = V9X_D3DPT_POINTLIST;
    draw.indices = (const v9x_u8 *)idx;
    draw.index_count = 4u;
    draw.base = 3l;
    draw.first = 0u;
    draw.count = 3u;
    VCHECK(v9x_vp_fetch_points_lines(&draw, fd_indices, FD_MAX_TRIS * 3u,
                                     &fetch) == V9X_VP_OK);
    VCHECK(fetch.first == 8u && fetch.vertices == 5u);
    VCHECK(fetch.primitive == V9X_D3DPT_TRIANGLELIST &&
           fetch.triangles == 6u && fetch.index_count == 18u &&
           fetch.point_corners == 1u);
    for (i = 0u; i < 18u; ++i) {
        same = same && fd_indices[i] ==
                           (v9x_u16)((idx[i / 6u] - 5u) * 8u + corners[i % 6u]);
    }
    VCHECK(same);

    draw.indices = 0;
    draw.first = 4u;
    draw.count = 2u;
    VCHECK(v9x_vp_fetch_points_lines(&draw, fd_indices, FD_MAX_TRIS * 3u,
                                     &fetch) == V9X_VP_OK);
    VCHECK(fetch.first == 4u && fetch.vertices == 2u &&
           fetch.index_count == 12u && fd_indices[6] == 8u &&
           fd_indices[11] == 11u);
    /* Room for one point's six only. */
    VCHECK(v9x_vp_fetch_points_lines(&draw, fd_indices, 6u, &fetch) ==
           V9X_VP_UNSUPPORTED);

    draw.primitive = V9X_D3DPT_LINESTRIP;
    draw.first = 1u;
    draw.count = 2u;
    VCHECK(v9x_vp_fetch_points_lines(&draw, fd_indices, FD_MAX_TRIS * 3u,
                                     &fetch) == V9X_VP_OK);
    VCHECK(fetch.primitive == V9X_D3DPT_LINESTRIP && fetch.first == 1u &&
           fetch.vertices == 3u && fetch.index_count == 0u &&
           fetch.point_corners == 0u);

    draw.primitive = V9X_D3DPT_LINELIST;
    draw.indices = (const v9x_u8 *)idx;
    draw.base = 0l;
    draw.first = 0u;
    draw.count = 2u;
    VCHECK(v9x_vp_fetch_points_lines(&draw, fd_indices, FD_MAX_TRIS * 3u,
                                     &fetch) == V9X_VP_OK);
    VCHECK(fetch.first == 5u && fetch.vertices == 5u &&
           fetch.index_count == 4u && fd_indices[0] == 2u &&
           fd_indices[1] == 0u && fd_indices[2] == 4u && fd_indices[3] == 1u);

    draw.primitive = V9X_D3DPT_TRIANGLELIST;
    VCHECK(v9x_vp_fetch_points_lines(&draw, fd_indices, FD_MAX_TRIS * 3u,
                                     &fetch) == V9X_VP_UNSUPPORTED);

    draw.primitive = V9X_D3DPT_POINTLIST;
    draw.indices = (const v9x_u8 *)far_idx;
    draw.index_count = 2u;
    draw.vertex_count = 10000u;
    VCHECK(v9x_vp_fetch_points_lines(&draw, fd_indices, FD_MAX_TRIS * 3u,
                                     &fetch) == V9X_VP_UNSUPPORTED);
}

/*
 * v9x_vp_point_piece: a list past one piece is cut at 8192 points, by the
 * 16-bit indices, or sooner by the index room; the pieces cover the list
 * once, and each is one v9x_vp_fetch_points_lines takes.
 */
static void test_point_piece(void)
{
    static v9x_u16 room[49152];
    V9X_DP2_DRAW draw;
    V9X_VP_FETCH_DRAW fetch;
    v9x_u32 left = 20000u;
    v9x_u32 pieces = 0u;

    VCHECK(v9x_vp_point_piece(0u, 49152u) == 0u);
    VCHECK(v9x_vp_point_piece(1u, 49152u) == 1u);
    VCHECK(v9x_vp_point_piece(8192u, 49152u) == 8192u);
    VCHECK(v9x_vp_point_piece(8193u, 49152u) == 8192u);
    VCHECK(v9x_vp_point_piece(8193u, 0xffffffffu) == 8192u);
    VCHECK(v9x_vp_point_piece(100u, 60u) == 10u);
    VCHECK(v9x_vp_point_piece(100u, 0u) == 1u);

    memset(&draw, 0, sizeof(draw));
    draw.primitive = V9X_D3DPT_POINTLIST;
    draw.vertex_stride = 1u;
    while (left != 0u && pieces < 10u) {
        draw.count = v9x_vp_point_piece(left, 49152u);
        draw.vertex_count = draw.count;
        VCHECK(v9x_vp_fetch_points_lines(&draw, room, 49152u, &fetch) ==
               V9X_VP_OK);
        VCHECK(fetch.index_count == 6u * draw.count);
        left -= draw.count;
        ++pieces;
    }
    VCHECK(left == 0u && pieces == 3u && draw.count == 3616u);
}

/*
 * v9x_vp_compact: indices 900 5 900 70 5 renumber to 0 1 0 2 1, order
 * 900 5 70; a second call (the next generation) is not confused by the
 * first's entries; points (shift 3) keep their corners; past max_unique,
 * or an index past the map, refused; the stamp's wrap clears the map.
 */
static v9x_u32 cp_map[1024];

static void test_compact(void)
{
    v9x_u16 idx[5] = { 900u, 5u, 900u, 70u, 5u };
    v9x_u16 again[3] = { 70u, 3u, 70u };
    v9x_u16 points[4] = { (v9x_u16)(40u * 8u + 1u), (v9x_u16)(9u * 8u + 3u),
                          (v9x_u16)(40u * 8u + 2u), (v9x_u16)(9u * 8u) };
    v9x_u16 over[3] = { 1u, 2u, 3u };
    v9x_u16 far_idx[1] = { 2000u };
    v9x_u16 order[8];
    v9x_u32 generation = 0u;
    v9x_u32 unique = 0u;

    memset(cp_map, 0, sizeof(cp_map));
    VCHECK(v9x_vp_compact(idx, 5u, 0u, cp_map, 1024u, &generation, order,
                          8u, &unique) == V9X_VP_OK);
    VCHECK(unique == 3u && order[0] == 900u && order[1] == 5u &&
           order[2] == 70u);
    VCHECK(idx[0] == 0u && idx[1] == 1u && idx[2] == 0u && idx[3] == 2u &&
           idx[4] == 1u);

    VCHECK(v9x_vp_compact(again, 3u, 0u, cp_map, 1024u, &generation, order,
                          8u, &unique) == V9X_VP_OK);
    VCHECK(unique == 2u && order[0] == 70u && order[1] == 3u &&
           again[0] == 0u && again[1] == 1u && again[2] == 0u);

    VCHECK(v9x_vp_compact(points, 4u, 3u, cp_map, 1024u, &generation,
                          order, 8u, &unique) == V9X_VP_OK);
    VCHECK(unique == 2u && order[0] == 40u && order[1] == 9u &&
           points[0] == 1u && points[1] == 8u + 3u && points[2] == 2u &&
           points[3] == 8u);

    VCHECK(v9x_vp_compact(over, 3u, 0u, cp_map, 1024u, &generation, order,
                          2u, &unique) == V9X_VP_UNSUPPORTED);
    VCHECK(v9x_vp_compact(far_idx, 1u, 0u, cp_map, 1024u, &generation,
                          order, 8u, &unique) == V9X_VP_UNSUPPORTED);

    /* The wrap: a map full of the last generation's stamp is cleared, not
     * read as this one's. */
    generation = 0xffffu;
    {
        v9x_u32 i;
        v9x_u16 one[2] = { 7u, 8u };

        for (i = 0u; i < 1024u; ++i) {
            cp_map[i] = (1u << 16) | 5u;
        }
        VCHECK(v9x_vp_compact(one, 2u, 0u, cp_map, 1024u, &generation,
                              order, 8u, &unique) == V9X_VP_OK);
        VCHECK(unique == 2u && one[0] == 0u && one[1] == 1u &&
               generation == 1u);
    }
}

static void test_fetch_draw(void)
{
    static const v9x_u16 list16[] = { 5u, 6u, 7u, 7u, 6u, 9u, 2u, 3u, 4u };
    static const v9x_u32 list32[] = { 1u, 2u, 3u };
    V9X_DP2_DRAW draw;
    V9X_VP_FETCH_DRAW fetch;

    memset(&draw, 0, sizeof(draw));
    draw.vertices = fd_pool;
    draw.vertex_count = FD_POOL;
    draw.vertex_stride = FD_STRIDE;
    draw.index_bytes = 2u;

    draw.primitive = V9X_D3DPT_TRIANGLELIST;
    draw.first = 2u;
    draw.count = 3u;
    fd_check("list", &draw);

    draw.primitive = V9X_D3DPT_TRIANGLESTRIP;
    draw.first = 1u;
    draw.count = 5u;
    fd_check("strip", &draw);

    draw.primitive = V9X_D3DPT_TRIANGLEFAN;
    draw.first = 4u;
    draw.count = 4u;
    fd_check("fan", &draw);

    /* Indexed: base 3, from index 1. */
    draw.primitive = V9X_D3DPT_TRIANGLELIST;
    draw.indices = (const v9x_u8 *)list16;
    draw.index_count = 9u;
    draw.base = 3l;
    draw.first = 0u;
    draw.count = 3u;
    fd_check("indexed-list", &draw);

    draw.primitive = V9X_D3DPT_TRIANGLESTRIP;
    draw.first = 1u;
    draw.count = 4u;
    fd_check("indexed-strip", &draw);

    draw.primitive = V9X_D3DPT_TRIANGLEFAN;
    draw.first = 2u;
    draw.count = 3u;
    fd_check("indexed-fan", &draw);

    /* 32-bit indices: taken, rebased into 16. */
    draw.primitive = V9X_D3DPT_TRIANGLELIST;
    draw.indices = (const v9x_u8 *)list32;
    draw.index_bytes = 4u;
    draw.index_count = 3u;
    draw.base = 0l;
    draw.first = 0u;
    draw.count = 1u;
    fd_check("indexed-32", &draw);

    /* An index past the pool: malformed, as the walker says. */
    draw.index_bytes = 2u;
    draw.indices = (const v9x_u8 *)list16;
    draw.index_count = 9u;
    draw.base = 20l;
    draw.count = 3u;
    VCHECK(v9x_vp_fetch_draw(&draw, fd_indices, FD_MAX_TRIS * 3u, &fetch) ==
           V9X_VP_INVALID);

    /* A negative base: index 7 at base -2 is vertex 5. */
    draw.base = -2l;
    draw.first = 0u;
    draw.count = 3u;
    fd_check("negative-base", &draw);
    /* Below vertex 0 with it: malformed. */
    draw.base = -6l;
    VCHECK(v9x_vp_fetch_draw(&draw, fd_indices, FD_MAX_TRIS * 3u, &fetch) ==
           V9X_VP_INVALID);
    /* Indices past the index buffer: malformed. */
    draw.base = 0l;
    draw.first = 2u;
    VCHECK(v9x_vp_fetch_draw(&draw, fd_indices, FD_MAX_TRIS * 3u, &fetch) ==
           V9X_VP_INVALID);
    draw.first = 0u;
    /* A non-indexed draw past the pool: malformed. */
    draw.indices = 0;
    draw.first = FD_POOL - 2u;
    draw.count = 1u;
    VCHECK(v9x_vp_fetch_draw(&draw, fd_indices, FD_MAX_TRIS * 3u, &fetch) ==
           V9X_VP_INVALID);
    draw.indices = (const v9x_u8 *)list16;
    draw.first = 0u;
    draw.count = 3u;

    /* Too many indices for the room given. */
    draw.base = 0l;
    VCHECK(v9x_vp_fetch_draw(&draw, fd_indices, 6u, &fetch) ==
           V9X_VP_UNSUPPORTED);
    /* A 32-bit span past 65536 vertices: not the fetch's. */
    {
        static const v9x_u32 wide[] = { 0u, 70000u, 1u };

        draw.indices = (const v9x_u8 *)wide;
        draw.index_bytes = 4u;
        draw.index_count = 3u;
        draw.vertex_count = 80000u;
        draw.count = 1u;
        VCHECK(v9x_vp_fetch_draw(&draw, fd_indices, FD_MAX_TRIS * 3u,
                                 &fetch) == V9X_VP_UNSUPPORTED);
        draw.vertex_count = FD_POOL;
        draw.index_bytes = 2u;
        draw.indices = (const v9x_u8 *)list16;
        draw.index_count = 9u;
    }

    /* Points and lines are not the fetch's. */
    draw.indices = 0;
    draw.primitive = V9X_D3DPT_POINTLIST;
    VCHECK(v9x_vp_fetch_draw(&draw, fd_indices, FD_MAX_TRIS * 3u, &fetch) ==
           V9X_VP_UNSUPPORTED);
}

unsigned int v9x_run_d3d_vp_tests(void)
{
    vp_failures = 0u;
    test_fetch_draw();
    test_fetch_points_lines();
    test_point_piece();
    test_compact();
    test_state_streams();
    test_state_indices();
    test_state_decls();
    test_decl_dx8_measured();
    test_decl_dx8_recalled();
    test_state_dx8();
    test_state_funcs();
    test_state_funcs_capacity();
    test_state_funcs_episode();
    test_state_tnl();
    test_ff_ortho();
    test_ff_layout();
    test_fvf_decl();
    test_vs_inputs();
    test_type_bytes();
    test_decl_phase0();
    test_decl_two_streams();
    test_decl_refused();
    test_prim_vertices();
    test_draw_ranges();
    test_index_range();
    if (vp_failures == 0u) {
        printf("d3d_vp: all passed\n");
    }
    return vp_failures;
}
