/*
 * CreateSurfaceEx handles (d3d_handles.h).
 */
#include "d3d_handles.h"

#define V9X_D3D_HANDLE_MASK (V9X_D3D_SURFACE_HANDLES - 1u)
/* V9X_D3D_HANDLE_HOME gives 14 bits. */
typedef char v9x_d3d_handles_home_bits[
    V9X_D3D_SURFACE_HANDLES == (1u << 14) ? 1 : -1];

typedef char v9x_d3d_assert_handles_pow2[
    (V9X_D3D_SURFACE_HANDLES & V9X_D3D_HANDLE_MASK) == 0u ? 1 : -1];

typedef char v9x_d3d_handles_chain_bits[
    V9X_D3D_HANDLE_CHAINS == (1u << 12) ? 1 : -1];

/* The chain a surface's entries are in: the top 12 bits of a product. The
 * lowest bits of a heap block's address say nothing. */
static unsigned int v9x_d3d_handles_chain_of(const void *surface)
{
    v9x_u32 key = (v9x_u32)((unsigned long)surface >> 2);

    return (unsigned int)(((key * 2654435761ul) & 0xfffffffful) >> 20);
}

static void v9x_d3d_handles_link(V9X_D3D_HANDLES *table, unsigned int index)
{
    v9x_u16 *head;

    if (table->entry[index].surface == 0) {
        return;
    }
    head = &table->chain[v9x_d3d_handles_chain_of(
        table->entry[index].surface)];
    table->next[index] = *head;
    table->previous[index] = 0u;
    if (*head != 0u) {
        table->previous[*head - 1u] = (v9x_u16)(index + 1u);
    }
    *head = (v9x_u16)(index + 1u);
}

/* Before the entry's surface changes: it says which chain. */
static void v9x_d3d_handles_unlink(V9X_D3D_HANDLES *table,
                                   unsigned int index)
{
    unsigned int next = table->next[index];
    unsigned int previous = table->previous[index];

    if (table->entry[index].surface == 0) {
        return;
    }
    if (previous != 0u) {
        table->next[previous - 1u] = (v9x_u16)next;
    } else {
        table->chain[v9x_d3d_handles_chain_of(
            table->entry[index].surface)] = (v9x_u16)next;
    }
    if (next != 0u) {
        table->previous[next - 1u] = (v9x_u16)previous;
    }
    table->next[index] = 0u;
    table->previous[index] = 0u;
}

void v9x_d3d_handles_init(V9X_D3D_HANDLES *table)
{
    unsigned int i;

    for (i = 0u; i < V9X_D3D_HANDLE_CHAINS; ++i) {
        table->chain[i] = 0u;
    }
    for (i = 0u; i < V9X_D3D_SURFACE_HANDLES; ++i) {
        table->entry[i].handle = 0ul;
        table->entry[i].used = 0ul;
        table->entry[i].local = 0;
        table->entry[i].surface = 0;
        table->entry[i].user = 0ul;
        table->next[i] = 0u;
        table->previous[i] = 0u;
    }
}

V9X_D3D_SURFACE_HANDLE *v9x_d3d_handles_find(V9X_D3D_HANDLES *table,
                                             const void *local,
                                             v9x_u32 handle)
{
    unsigned int home;
    unsigned int probe;

    if (handle == 0ul) {
        return 0;
    }
    home = V9X_D3D_HANDLE_HOME(local, handle);
    for (probe = 0u; probe < V9X_D3D_SURFACE_HANDLES; ++probe) {
        V9X_D3D_SURFACE_HANDLE *entry =
            &table->entry[(home + probe) & V9X_D3D_HANDLE_MASK];

        if (!entry->used) {
            return 0;
        }
        if (entry->handle == handle && entry->local == local) {
            return entry;
        }
    }
    return 0;
}

V9X_D3D_SURFACE_HANDLE *v9x_d3d_handles_set(V9X_D3D_HANDLES *table,
                                            const void *local,
                                            v9x_u32 handle, void *surface)
{
    V9X_D3D_SURFACE_HANDLE *entry = v9x_d3d_handles_find(table, local,
                                                        handle);
    unsigned int probe;

    if (handle == 0ul) {
        return 0;
    }
    if (entry != 0) {
        if (entry->surface != surface) {
            unsigned int index = (unsigned int)(entry - table->entry);

            v9x_d3d_handles_unlink(table, index);
            entry->surface = surface;
            v9x_d3d_handles_link(table, index);
            entry->user = 0ul;
            entry->memory = 0;
            entry->bytes = 0ul;
            entry->held = 0ul;
            entry->caps2 = 0ul;
            entry->pool = 0ul;
        }
        return entry;
    }
    /* The first free slot on the probe path, freed or never used. */
    for (probe = 0u; probe < V9X_D3D_SURFACE_HANDLES; ++probe) {
        entry = &table->entry[(V9X_D3D_HANDLE_HOME(local, handle) + probe) &
                              V9X_D3D_HANDLE_MASK];
        if (entry->handle == 0ul) {
            entry->handle = handle;
            entry->used = 1ul;
            entry->local = local;
            entry->surface = surface;
            v9x_d3d_handles_link(table,
                                 (unsigned int)(entry - table->entry));
            entry->user = 0ul;
            entry->memory = 0;
            entry->bytes = 0ul;
            entry->held = 0ul;
            entry->caps2 = 0ul;
            entry->pool = 0ul;
            return entry;
        }
    }
    return 0;
}

static void v9x_d3d_handles_free(V9X_D3D_HANDLES *table,
                                 V9X_D3D_SURFACE_HANDLE *entry)
{
    v9x_d3d_handles_unlink(table, (unsigned int)(entry - table->entry));
    entry->handle = 0ul;
    entry->local = 0;
    entry->surface = 0;
    entry->user = 0ul;
}

v9x_u32 v9x_d3d_handles_drop(V9X_D3D_HANDLES *table, const void *local,
                             v9x_u32 handle)
{
    V9X_D3D_SURFACE_HANDLE *entry = v9x_d3d_handles_find(table, local,
                                                        handle);

    if (entry == 0) {
        return 0ul;
    }
    v9x_d3d_handles_free(table, entry);
    return 1ul;
}

v9x_u32 v9x_d3d_handles_drop_local(V9X_D3D_HANDLES *table,
                                   const void *local)
{
    v9x_u32 freed = 0ul;
    unsigned int i;

    for (i = 0u; i < V9X_D3D_SURFACE_HANDLES; ++i) {
        if (table->entry[i].handle != 0ul && table->entry[i].local == local) {
            v9x_d3d_handles_free(table, &table->entry[i]);
            ++freed;
        }
    }
    return freed;
}

v9x_u32 v9x_d3d_handles_drop_surface(V9X_D3D_HANDLES *table,
                                     const void *surface)
{
    v9x_u32 freed = 0ul;
    unsigned int link;

    if (surface == 0) {
        return 0ul;
    }
    link = table->chain[v9x_d3d_handles_chain_of(surface)];
    while (link != 0u) {
        V9X_D3D_SURFACE_HANDLE *entry = &table->entry[link - 1u];

        /* Before the entry is freed, which clears it. */
        link = table->next[link - 1u];
        if (entry->surface == surface) {
            v9x_d3d_handles_free(table, entry);
            ++freed;
        }
    }
    return freed;
}
