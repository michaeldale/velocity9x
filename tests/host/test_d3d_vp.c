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

/* DP2 opcodes (d3dhal.h), as the core's d3d_dp2.h numbers them. */
#define OP_SETSTREAMSOURCE    49u
#define OP_SETSTREAMSOURCEUM  50u
#define OP_SETINDICES         51u
#define OP_CREATEDECL         71u
#define OP_DELETEDECL         72u
#define OP_SETDECL            73u
#define OP_SETSTREAMSOURCE2   80u

static V9X_VP_STATE vp_state;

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

    /* An op the state does not keep is ignored. */
    VCHECK(v9x_vp_record(&vp_state, 52u, 1u, rec, rec_used) == V9X_VP_OK);
}

unsigned int v9x_run_d3d_vp_tests(void)
{
    vp_failures = 0u;
    test_state_streams();
    test_state_indices();
    test_state_decls();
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
