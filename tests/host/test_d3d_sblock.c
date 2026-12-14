#include <stdio.h>
#include <string.h>
#include "../../src/display32/d3d/d3d_dp2.h"
#include "../../src/display32/d3d/d3d_sblock.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

/* Large: the store carries its arena. */
static V9X_D3D_SB_STORE store;

/* A RENDERSTATE record with one entry, as the walker hands it over. */
static void render_record(v9x_u8 *r, v9x_u32 state, v9x_u32 value)
{
    r[0] = (v9x_u8)V9X_DP2OP_RENDERSTATE; r[1] = 0u; r[2] = 1u; r[3] = 0u;
    memcpy(r + 4, &state, 4u);
    memcpy(r + 8, &value, 4u);
}

static void stage_record(v9x_u8 *r, v9x_u32 stage, v9x_u32 state,
                         v9x_u32 value)
{
    r[0] = (v9x_u8)V9X_DP2OP_TEXTURESTAGESTATE; r[1] = 0u; r[2] = 1u;
    r[3] = 0u;
    r[4] = (v9x_u8)stage; r[5] = 0u;
    r[6] = (v9x_u8)state; r[7] = 0u;
    memcpy(r + 8, &value, 4u);
}

static v9x_u32 value_of(const v9x_u8 *record)
{
    v9x_u32 v;

    memcpy(&v, record + 8, 4u);
    return v;
}

unsigned int v9x_run_d3d_sblock_tests(void)
{
    v9x_u8 rec[12];
    v9x_u8 *block;
    v9x_u8 *r;
    v9x_u32 bytes;
    v9x_u32 at;
    v9x_u32 rb;
    v9x_u32 rstates[64];

    failures = 0u;
    v9x_d3d_sb_init(&store);

    /* What a block keeps: states, not draws, not STATESET itself, not
     * CREATELIGHT, not the call's own vertices. */
    CHECK(v9x_d3d_sb_recordable(V9X_DP2OP_RENDERSTATE));
    CHECK(v9x_d3d_sb_recordable(V9X_DP2OP_TEXTURESTAGESTATE));
    CHECK(v9x_d3d_sb_recordable(V9X_DP2OP_SETTRANSFORM));
    CHECK(v9x_d3d_sb_recordable(V9X_DP2OP_VIEWPORTINFO));
    CHECK(!v9x_d3d_sb_recordable(V9X_DP2OP_STATESET));
    CHECK(!v9x_d3d_sb_recordable(V9X_DP2OP_TRIANGLELIST));
    CHECK(!v9x_d3d_sb_recordable(V9X_DP2OP_CREATELIGHT));
    CHECK(!v9x_d3d_sb_recordable(V9X_DP2OP_SETSTREAMSOURCEUM));
    CHECK(!v9x_d3d_sb_recordable(V9X_DP2OP_CLEAR));

    /* Not recording: nothing is kept. */
    render_record(rec, 7u, 1u);
    CHECK(v9x_d3d_sb_append(&store, rec, 12u) == 0);

    /* BEGIN 5, two records, END: filed and found in order. */
    v9x_d3d_sb_begin(&store, 5u);
    render_record(rec, 7u, 1u);
    CHECK(v9x_d3d_sb_append(&store, rec, 12u) == 1);
    stage_record(rec, 1u, 4u, 2u);
    CHECK(v9x_d3d_sb_append(&store, rec, 12u) == 1);
    CHECK(v9x_d3d_sb_end(&store) == 1);
    CHECK(store.count == 1u && !store.recording);
    block = v9x_d3d_sb_find(&store, 5u, &bytes);
    CHECK(block != 0 && bytes == 32u);
    at = 0u;
    r = v9x_d3d_sb_next(block, bytes, &at, &rb);
    CHECK(r != 0 && rb == 12u && r[0] == V9X_DP2OP_RENDERSTATE &&
          value_of(r) == 1u);
    r = v9x_d3d_sb_next(block, bytes, &at, &rb);
    CHECK(r != 0 && r[0] == V9X_DP2OP_TEXTURESTAGESTATE);
    CHECK(v9x_d3d_sb_next(block, bytes, &at, &rb) == 0);
    CHECK(v9x_d3d_sb_find(&store, 6u, &bytes) == 0 && bytes == 0u);

    /* A second block, then deleting the first closes its gap: the
     * second is found whole at the arena's start. */
    v9x_d3d_sb_begin(&store, 6u);
    render_record(rec, 9u, 3u);
    (void)v9x_d3d_sb_append(&store, rec, 12u);
    (void)v9x_d3d_sb_end(&store);
    v9x_d3d_sb_delete(&store, 5u);
    CHECK(store.count == 1u && store.used == 16u);
    block = v9x_d3d_sb_find(&store, 6u, &bytes);
    CHECK(block == store.arena && bytes == 16u);
    at = 0u;
    r = v9x_d3d_sb_next(block, bytes, &at, &rb);
    CHECK(r != 0 && value_of(r) == 3u);

    /* BEGIN of a handle in use replaces the block. */
    v9x_d3d_sb_begin(&store, 6u);
    render_record(rec, 9u, 4u);
    (void)v9x_d3d_sb_append(&store, rec, 12u);
    (void)v9x_d3d_sb_end(&store);
    CHECK(store.count == 1u && store.used == 16u);
    block = v9x_d3d_sb_find(&store, 6u, &bytes);
    at = 0u;
    r = v9x_d3d_sb_next(block, bytes, &at, &rb);
    CHECK(r != 0 && value_of(r) == 4u);

    /* CAPTURE refreshes render states from the runtime's mirror and
     * stage states from those noted. */
    v9x_d3d_sb_begin(&store, 8u);
    render_record(rec, 9u, 4u);
    (void)v9x_d3d_sb_append(&store, rec, 12u);
    stage_record(rec, 1u, 4u, 2u);
    (void)v9x_d3d_sb_append(&store, rec, 12u);
    (void)v9x_d3d_sb_end(&store);
    memset(rstates, 0, sizeof(rstates));
    rstates[9] = 0x55u;
    v9x_d3d_sb_note_stage(&store, 1u, 4u, 0x66u);
    CHECK(v9x_d3d_sb_capture(&store, 8u, rstates, 64u) == 2u);
    block = v9x_d3d_sb_find(&store, 8u, &bytes);
    at = 0u;
    r = v9x_d3d_sb_next(block, bytes, &at, &rb);
    CHECK(r != 0 && value_of(r) == 0x55u);
    r = v9x_d3d_sb_next(block, bytes, &at, &rb);
    CHECK(r != 0 && value_of(r) == 0x66u);
    CHECK(v9x_d3d_sb_capture(&store, 99u, rstates, 64u) == 0u);

    /* A BEGIN with no END: the half block is discarded. */
    v9x_d3d_sb_begin(&store, 10u);
    (void)v9x_d3d_sb_append(&store, rec, 12u);
    v9x_d3d_sb_begin(&store, 11u);
    (void)v9x_d3d_sb_end(&store);
    CHECK(v9x_d3d_sb_find(&store, 10u, &bytes) == 0);
    CHECK(v9x_d3d_sb_find(&store, 11u, &bytes) != 0 && bytes == 0u);

    /* A record that does not fit: still swallowed, block dropped. */
    v9x_d3d_sb_begin(&store, 12u);
    CHECK(v9x_d3d_sb_append(&store, rec, V9X_D3D_SB_ARENA) == 1);
    CHECK(v9x_d3d_sb_end(&store) == 0);
    CHECK(v9x_d3d_sb_find(&store, 12u, &bytes) == 0 && store.dropped == 1u);

    return failures;
}
