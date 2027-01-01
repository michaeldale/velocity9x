/*
 * Direct3D 9's queries; see d3d_query.h.
 */
#include "d3d_query.h"

/* D3DDP2OP_RESPONSEQUERY. */
#define V9X_D3D_QUERY_OP_RESPONSE 88u

v9x_u32 v9x_d3d_query_find(const V9X_D3D_QUERY_TABLE *table,
                           const void *owner, v9x_u32 id)
{
    v9x_u32 n;
    v9x_u32 slot = id % V9X_D3D_QUERIES;

    /* The runtime counts IDs up, so its own place finds most at once. */
    for (n = 0ul; n < V9X_D3D_QUERIES; ++n) {
        if (table->query[slot].owner == owner &&
            table->query[slot].id == id) {
            return slot;
        }
        slot = (slot + 1ul) % V9X_D3D_QUERIES;
    }
    return V9X_D3D_QUERY_NONE;
}

static void v9x_d3d_query_drop(V9X_D3D_QUERY_TABLE *table, v9x_u32 slot)
{
    V9X_D3D_QUERY *query = &table->query[slot];

    table->begun -= query->begun;
    table->waiting -= query->waiting;
    query->owner = 0;
    query->begun = 0ul;
    query->waiting = 0ul;
}

v9x_u32 v9x_d3d_query_create(V9X_D3D_QUERY_TABLE *table, const void *owner,
                             v9x_u32 id, v9x_u32 type)
{
    v9x_u32 slot = v9x_d3d_query_find(table, owner, id);
    v9x_u32 n;

    if (owner == 0) {
        return V9X_D3D_QUERY_NONE;
    }
    if (slot != V9X_D3D_QUERY_NONE) {
        v9x_d3d_query_drop(table, slot);
    } else {
        slot = id % V9X_D3D_QUERIES;
        for (n = 0ul; table->query[slot].owner != 0; ++n) {
            if (n == V9X_D3D_QUERIES) {
                return V9X_D3D_QUERY_NONE;
            }
            slot = (slot + 1ul) % V9X_D3D_QUERIES;
        }
    }
    table->query[slot].owner = owner;
    table->query[slot].id = id;
    table->query[slot].type = type;
    table->query[slot].number = 0ul;
    return slot;
}

void v9x_d3d_query_delete(V9X_D3D_QUERY_TABLE *table, const void *owner,
                          v9x_u32 id)
{
    v9x_u32 slot = v9x_d3d_query_find(table, owner, id);

    if (owner != 0 && slot != V9X_D3D_QUERY_NONE) {
        v9x_d3d_query_drop(table, slot);
    }
}

void v9x_d3d_query_forget(V9X_D3D_QUERY_TABLE *table, const void *owner)
{
    v9x_u32 slot;

    for (slot = 0ul; owner != 0 && slot < V9X_D3D_QUERIES; ++slot) {
        if (table->query[slot].owner == owner) {
            v9x_d3d_query_drop(table, slot);
        }
    }
}

void v9x_d3d_query_begin(V9X_D3D_QUERY_TABLE *table, v9x_u32 slot)
{
    V9X_D3D_QUERY *query = &table->query[slot];

    /* Begun again, its earlier end is no longer asked for. */
    table->waiting -= query->waiting;
    query->waiting = 0ul;
    table->begun += 1ul - query->begun;
    query->begun = 1ul;
}

void v9x_d3d_query_end(V9X_D3D_QUERY_TABLE *table, v9x_u32 slot,
                       v9x_u32 number)
{
    V9X_D3D_QUERY *query = &table->query[slot];

    table->begun -= query->begun;
    query->begun = 0ul;
    table->waiting += 1ul - query->waiting;
    query->waiting = 1ul;
    query->number = number;
    query->order = ++table->order;
}

static void v9x_d3d_query_put(v9x_u8 *out, v9x_u32 value)
{
    out[0] = (v9x_u8)value;
    out[1] = (v9x_u8)(value >> 8);
    out[2] = (v9x_u8)(value >> 16);
    out[3] = (v9x_u8)(value >> 24);
}

v9x_u32 v9x_d3d_query_respond(V9X_D3D_QUERY_TABLE *table, const void *owner,
                              v9x_d3d_query_read_fn read, v9x_u8 *out,
                              v9x_u32 room)
{
    V9X_D3D_QUERY *query;
    v9x_u32 written = 0ul;
    v9x_u32 pixels;
    v9x_u32 oldest;
    v9x_u32 slot;

    while (table->waiting != 0ul &&
           room - written >= V9X_D3D_QUERY_RECORD_BYTES) {
        oldest = V9X_D3D_QUERY_NONE;
        for (slot = 0ul; slot < V9X_D3D_QUERIES; ++slot) {
            /* The difference, so a count that wraps keeps its order. */
            if (table->query[slot].waiting != 0ul &&
                table->query[slot].owner == owner &&
                (oldest == V9X_D3D_QUERY_NONE ||
                 table->order - table->query[slot].order >
                     table->order - table->query[oldest].order)) {
                oldest = slot;
            }
        }
        if (oldest == V9X_D3D_QUERY_NONE) {
            break;
        }
        query = &table->query[oldest];
        pixels = 0ul;
        /* The engine does them in order: what follows is not done either. */
        if (query->number != 0ul && !read(oldest, query->number, &pixels)) {
            break;
        }
        query->waiting = 0ul;
        --table->waiting;
        /* bCommand, bReserved, wStateCount, dwTotalSize; dwQueryID, dwSize;
         * the DWORD. */
        v9x_d3d_query_put(out + written,
                          V9X_D3D_QUERY_OP_RESPONSE | (1ul << 16));
        v9x_d3d_query_put(out + written + 4ul, V9X_D3D_QUERY_RECORD_BYTES);
        v9x_d3d_query_put(out + written + 8ul, query->id);
        v9x_d3d_query_put(out + written + 12ul, 4ul);
        v9x_d3d_query_put(out + written + 16ul,
                          query->type == V9X_D3D_QUERY_EVENT ? 1ul : pixels);
        written += V9X_D3D_QUERY_RECORD_BYTES;
    }
    return written;
}
