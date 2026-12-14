#include "d3d_dp2.h"
#include "d3d_sblock.h"

/* D3DHAL_DP2COMMAND: opcode byte, reserved byte, WORD count. */
#define V9X_D3D_SB_HEADER 4u
/* The length word before each record in the arena. */
#define V9X_D3D_SB_LENGTH 4u

/* The HAL links no C library, so the copies are written out. Forward, so
 * a copy to a lower address within the arena (closing a gap) is safe. */
static void v9x_d3d_sb_copy(v9x_u8 *to, const v9x_u8 *from, v9x_u32 bytes)
{
    v9x_u32 i;

    for (i = 0u; i < bytes; ++i) {
        to[i] = from[i];
    }
}

static v9x_u32 v9x_d3d_sb_load(const v9x_u8 *p)
{
    return (v9x_u32)p[0] | ((v9x_u32)p[1] << 8) | ((v9x_u32)p[2] << 16) |
           ((v9x_u32)p[3] << 24);
}

static void v9x_d3d_sb_store32(v9x_u8 *p, v9x_u32 value)
{
    p[0] = (v9x_u8)value;
    p[1] = (v9x_u8)(value >> 8);
    p[2] = (v9x_u8)(value >> 16);
    p[3] = (v9x_u8)(value >> 24);
}

void v9x_d3d_sb_init(V9X_D3D_SB_STORE *store)
{
    v9x_u8 *p = (v9x_u8 *)store;
    v9x_u32 i;

    /* Everything but the arena, which is written before it is read. */
    for (i = 0u; i < (v9x_u32)(sizeof(*store) - sizeof(store->arena));
         ++i) {
        p[i] = 0u;
    }
}

/*
 * The records a state block holds: the states a DirectX 7 or 8 state
 * block captures (render and stage states, viewport, w and z range,
 * material, light parameters and enables, transforms, clip planes, and
 * DirectX 8's shaders, constants, stream and index bindings).
 * CREATELIGHT allocates and is applied at once. SETSTREAMSOURCEUM names
 * the call's own vertices, which do not outlive it.
 */
int v9x_d3d_sb_recordable(v9x_u32 op)
{
    switch (op) {
    case V9X_DP2OP_RENDERSTATE:
    case V9X_DP2OP_TEXTURESTAGESTATE:
    case V9X_DP2OP_VIEWPORTINFO:
    case V9X_DP2OP_WINFO:
    case V9X_DP2OP_ZRANGE:
    case V9X_DP2OP_SETMATERIAL:
    case V9X_DP2OP_SETLIGHT:
    case V9X_DP2OP_SETTRANSFORM:
    case V9X_DP2OP_SETCLIPPLANE:
    case V9X_DP2OP_SETVERTEXSHADER:
    case V9X_DP2OP_SETVERTEXSHADERCONST:
    case V9X_DP2OP_SETSTREAMSOURCE:
    case V9X_DP2OP_SETINDICES:
    case V9X_DP2OP_SETPIXELSHADER:
    case V9X_DP2OP_SETPIXELSHADERCONST:
        return 1;
    default:
        return 0;
    }
}

static v9x_u32 v9x_d3d_sb_index(const V9X_D3D_SB_STORE *store,
                                v9x_u32 handle)
{
    v9x_u32 i;

    for (i = 0u; i < store->count; ++i) {
        if (store->entry[i].handle == handle) {
            return i;
        }
    }
    return V9X_D3D_SB_BLOCKS;
}

/* Remove entry i and close the gap its bytes leave in the arena, so the
 * free space is always the arena's tail. */
static void v9x_d3d_sb_remove(V9X_D3D_SB_STORE *store, v9x_u32 i)
{
    v9x_u32 offset = store->entry[i].offset;
    v9x_u32 bytes = store->entry[i].bytes;
    v9x_u32 k;

    v9x_d3d_sb_copy(store->arena + offset, store->arena + offset + bytes,
                    store->used - offset - bytes);
    store->used -= bytes;
    for (k = 0u; k < store->count; ++k) {
        if (store->entry[k].offset > offset) {
            store->entry[k].offset -= bytes;
        }
    }
    if (store->recording && store->record_offset > offset) {
        store->record_offset -= bytes;
    }
    store->entry[i] = store->entry[store->count - 1u];
    --store->count;
}

void v9x_d3d_sb_begin(V9X_D3D_SB_STORE *store, v9x_u32 handle)
{
    if (store->recording) {
        /* A BEGIN with no END: the half-made block is discarded. */
        store->used = store->record_offset;
    }
    v9x_d3d_sb_delete(store, handle);
    store->recording = 1u;
    store->record_handle = handle;
    store->record_offset = store->used;
    store->record_overflow = 0u;
    ++store->begun;
}

int v9x_d3d_sb_append(V9X_D3D_SB_STORE *store, const v9x_u8 *record,
                      v9x_u32 bytes)
{
    v9x_u32 length = bytes;

    if (!store->recording) {
        return 0;
    }
    if (store->record_overflow ||
        bytes > V9X_D3D_SB_ARENA - V9X_D3D_SB_LENGTH - store->used) {
        store->record_overflow = 1u;
        return 1;
    }
    v9x_d3d_sb_store32(store->arena + store->used, length);
    v9x_d3d_sb_copy(store->arena + store->used + V9X_D3D_SB_LENGTH, record,
                    bytes);
    store->used += V9X_D3D_SB_LENGTH + bytes;
    return 1;
}

int v9x_d3d_sb_end(V9X_D3D_SB_STORE *store)
{
    V9X_D3D_SB_ENTRY *e;

    if (!store->recording) {
        return 1;
    }
    store->recording = 0u;
    if (store->record_overflow || store->count >= V9X_D3D_SB_BLOCKS) {
        store->used = store->record_offset;
        ++store->dropped;
        return 0;
    }
    e = &store->entry[store->count++];
    e->handle = store->record_handle;
    e->offset = store->record_offset;
    e->bytes = store->used - store->record_offset;
    return 1;
}

void v9x_d3d_sb_delete(V9X_D3D_SB_STORE *store, v9x_u32 handle)
{
    v9x_u32 i = v9x_d3d_sb_index(store, handle);

    if (i < store->count) {
        v9x_d3d_sb_remove(store, i);
    }
}

v9x_u8 *v9x_d3d_sb_find(V9X_D3D_SB_STORE *store, v9x_u32 handle,
                        v9x_u32 *bytes)
{
    v9x_u32 i = v9x_d3d_sb_index(store, handle);

    if (i >= store->count) {
        *bytes = 0u;
        return 0;
    }
    *bytes = store->entry[i].bytes;
    return store->arena + store->entry[i].offset;
}

v9x_u8 *v9x_d3d_sb_next(v9x_u8 *block, v9x_u32 block_bytes, v9x_u32 *at,
                        v9x_u32 *record_bytes)
{
    v9x_u32 length;

    if (*at >= block_bytes || block_bytes - *at < V9X_D3D_SB_LENGTH) {
        return 0;
    }
    length = v9x_d3d_sb_load(block + *at);
    if (length < V9X_D3D_SB_HEADER ||
        length > block_bytes - *at - V9X_D3D_SB_LENGTH) {
        return 0;
    }
    *record_bytes = length;
    *at += V9X_D3D_SB_LENGTH + length;
    return block + *at - length;
}

void v9x_d3d_sb_note_stage(V9X_D3D_SB_STORE *store, v9x_u32 stage,
                           v9x_u32 state, v9x_u32 value)
{
    if (stage < V9X_D3D_SB_STAGES && state < V9X_D3D_SB_STAGE_STATES) {
        store->stage_state[stage][state] = value;
    }
}

static v9x_u32 v9x_d3d_sb_word(const v9x_u8 *p)
{
    return (v9x_u32)p[0] | ((v9x_u32)p[1] << 8);
}

v9x_u32 v9x_d3d_sb_capture(V9X_D3D_SB_STORE *store, v9x_u32 handle,
                           const v9x_u32 *render_states,
                           v9x_u32 render_count)
{
    v9x_u32 bytes;
    v9x_u32 at = 0u;
    v9x_u32 record_bytes;
    v9x_u32 refreshed = 0u;
    v9x_u8 *block = v9x_d3d_sb_find(store, handle, &bytes);
    v9x_u8 *record;

    if (block == 0) {
        return 0u;
    }
    while ((record = v9x_d3d_sb_next(block, bytes, &at, &record_bytes)) !=
           0) {
        v9x_u32 op = record[0];
        v9x_u32 count = v9x_d3d_sb_word(record + 2);
        v9x_u8 *data = record + V9X_D3D_SB_HEADER;
        v9x_u32 i;

        /* Records are whole as the walker measured them, so count
         * entries of 8 bytes fit; checked again all the same. */
        if (count * 8u > record_bytes - V9X_D3D_SB_HEADER) {
            continue;
        }
        for (i = 0u; i < count; ++i) {
            v9x_u8 *e = data + i * 8u;
            v9x_u32 value;

            if (op == V9X_DP2OP_RENDERSTATE) {
                v9x_u32 state = v9x_d3d_sb_load(e);

                if (render_states == 0 || state >= render_count) {
                    continue;
                }
                value = render_states[state];
            } else if (op == V9X_DP2OP_TEXTURESTAGESTATE) {
                v9x_u32 stage = v9x_d3d_sb_word(e);
                v9x_u32 state = v9x_d3d_sb_word(e + 2);

                if (stage >= V9X_D3D_SB_STAGES ||
                    state >= V9X_D3D_SB_STAGE_STATES) {
                    continue;
                }
                value = store->stage_state[stage][state];
            } else {
                break;
            }
            v9x_d3d_sb_store32(e + 4, value);
            ++refreshed;
        }
    }
    ++store->captured;
    return refreshed;
}
