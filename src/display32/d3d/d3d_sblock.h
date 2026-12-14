/*
 * Direct3D state blocks at DDI 7 (D3DDP2OP_STATESET).
 *
 * A DirectX 7 or 8 runtime driving a DDI 7 T&L device sends its state
 * blocks to the driver. STATESETBEGIN(h) starts recording, and the state
 * records that follow are kept instead of applied: render and stage
 * states, the viewport, z range, material, lights, transforms and clip
 * planes. STATESETEND stops recording. STATESETEXECUTE(h) applies the
 * kept records, STATESETCAPTURE(h) refreshes their values from the
 * current state, and STATESETDELETE(h) drops the block. This is the
 * DDK's Permedia 2 sample's scheme (3dlabs d3dstate.c,
 * __BeginStateSet ff.).
 *
 * Before this, the HAL handed every STATESET back to the runtime as
 * unparsed. With no parser callback that discarded the rest of the
 * command buffer: Ballance on the HD 4600 (GitHub 53) lost about 96% of
 * its DrawPrimitives2 calls that way.
 *
 * The store keeps whole DP2 records, so executing a block is walking its
 * records through the same sink that would have applied them. In the
 * arena each record is preceded by its length in bytes, as a v9x_u32.
 *
 * Pure: no DDHAL header and no HAL state. scripts\build-host.ps1 compiles
 * it, and tests\host\test_d3d_sblock.c holds it. d3d_core.c owns one store
 * per DDI 7 context, in the creating process's memory.
 */
#ifndef VELOCITY9X_D3D_SBLOCK_H
#define VELOCITY9X_D3D_SBLOCK_H

#include "velocity9x/types.h"

/* D3DHAL_DP2STATESET.dwOperation (d3dhal.h). */
#define V9X_D3D_SB_BEGIN   0ul
#define V9X_D3D_SB_END     1ul
#define V9X_D3D_SB_DELETE  2ul
#define V9X_D3D_SB_EXECUTE 3ul
#define V9X_D3D_SB_CAPTURE 4ul

/* Blocks and record bytes one context keeps. Ballance makes about 140
 * blocks of a few render and stage states each. */
#define V9X_D3D_SB_BLOCKS 512u
#define V9X_D3D_SB_ARENA  (128u * 1024u)

/* The stage states mirrored for CAPTURE: stages 0-7, D3DTSS_ 0-32. */
#define V9X_D3D_SB_STAGES      8u
#define V9X_D3D_SB_STAGE_STATES 33u

typedef struct v9x_d3d_sb_entry {
    v9x_u32 handle;   /* the runtime's; 0: free                   */
    v9x_u32 offset;   /* into the arena                           */
    v9x_u32 bytes;    /* record bytes, length words included      */
} V9X_D3D_SB_ENTRY;

typedef struct v9x_d3d_sb_store {
    v9x_u32 count;              /* entries in use, packed from 0       */
    v9x_u32 used;               /* arena bytes in use                  */
    v9x_u32 recording;          /* 1 between BEGIN and END             */
    v9x_u32 record_handle;
    v9x_u32 record_offset;      /* where the recording block starts    */
    v9x_u32 record_overflow;    /* 1 when a record did not fit         */
    /* Counters for the context's summary line. */
    v9x_u32 begun;
    v9x_u32 executed;
    v9x_u32 captured;
    v9x_u32 missing;            /* EXECUTE or CAPTURE of no block      */
    v9x_u32 dropped;            /* blocks lost to a full table/arena   */
    v9x_u32 stage_state[V9X_D3D_SB_STAGES][V9X_D3D_SB_STAGE_STATES];
    V9X_D3D_SB_ENTRY entry[V9X_D3D_SB_BLOCKS];
    v9x_u8 arena[V9X_D3D_SB_ARENA];
} V9X_D3D_SB_STORE;

void v9x_d3d_sb_init(V9X_D3D_SB_STORE *store);

/* Whether a record with this DP2 opcode is kept while recording. */
int v9x_d3d_sb_recordable(v9x_u32 op);

/* Start recording block `handle`, replacing one of that handle. */
void v9x_d3d_sb_begin(V9X_D3D_SB_STORE *store, v9x_u32 handle);

/* While recording, keep one whole record (opcode, count, payload) and
 * answer 1; otherwise answer 0 and keep nothing. A record that does not
 * fit marks the block incomplete; it is still answered 1, so it is not
 * applied out of place. */
int v9x_d3d_sb_append(V9X_D3D_SB_STORE *store, const v9x_u8 *record,
                      v9x_u32 bytes);

/* Stop recording and file the block. 0 when it was lost (full table or
 * arena); 1 otherwise, and when nothing was recording. */
int v9x_d3d_sb_end(V9X_D3D_SB_STORE *store);

void v9x_d3d_sb_delete(V9X_D3D_SB_STORE *store, v9x_u32 handle);

/* A filed block's arena bytes (length-prefixed records) and their
 * length, or null. The bytes may be changed in place (CAPTURE). */
v9x_u8 *v9x_d3d_sb_find(V9X_D3D_SB_STORE *store, v9x_u32 handle,
                        v9x_u32 *bytes);

/* Walk a block's records: the next record after *at (start at 0), its
 * length in *record_bytes, or null at the end or on a damaged length. */
v9x_u8 *v9x_d3d_sb_next(v9x_u8 *block, v9x_u32 block_bytes, v9x_u32 *at,
                        v9x_u32 *record_bytes);

/* Note a stage state as applied, for CAPTURE. */
void v9x_d3d_sb_note_stage(V9X_D3D_SB_STORE *store, v9x_u32 stage,
                           v9x_u32 state, v9x_u32 value);

/* CAPTURE's render and stage states: each RENDERSTATE entry in the block
 * takes render_states[state] where state < render_count (the runtime's
 * mirror), and each TEXTURESTAGESTATE entry the stage state last noted.
 * Other records keep the values they were recorded with. Answers the
 * number of entries refreshed. */
v9x_u32 v9x_d3d_sb_capture(V9X_D3D_SB_STORE *store, v9x_u32 handle,
                           const v9x_u32 *render_states,
                           v9x_u32 render_count);

#endif
