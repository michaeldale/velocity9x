/*
 * Tests for the CreateSurfaceEx handle table (src\display32\d3d\
 * d3d_handles.c): handles are per local object, a handle re-announced with
 * another surface forgets its user value, colliding handles probe past each
 * other and past freed slots, and the three drops free what they name.
 */
#include <stdio.h>
#include "../../src/display32/d3d/d3d_handles.h"

static unsigned int handle_failures;

#define HCHECK(e) do { if (!(e)) { ++handle_failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

static V9X_D3D_HANDLES table;

/*
 * Slots past its home an entry is looked for in, over all of a program's:
 * two local objects, each numbering its surfaces from 1, as Far Cry's do.
 * With the handle itself for a home the second's lay behind all of the
 * first's, some 80 slots on average there.
 */
static void short_probes(void)
{
    static int locals[2][64];
    static int surface;
    V9X_D3D_SURFACE_HANDLE *e;
    unsigned long most = 0ul;
    unsigned long total = 0ul;
    unsigned long at;
    v9x_u32 handle;
    int who;

    v9x_d3d_handles_init(&table);
    for (who = 0; who < 2; ++who) {
        for (handle = 1ul; handle <= 2500ul; ++handle) {
            HCHECK(v9x_d3d_handles_set(&table, locals[who], handle,
                                       &surface) != 0);
        }
    }
    for (who = 0; who < 2; ++who) {
        for (handle = 1ul; handle <= 2500ul; ++handle) {
            e = v9x_d3d_handles_find(&table, locals[who], handle);
            HCHECK(e != 0 && e->handle == handle &&
                   e->local == (const void *)locals[who]);
            if (e == 0) {
                return;
            }
            at = (unsigned long)(e - table.entry) + V9X_D3D_SURFACE_HANDLES -
                 V9X_D3D_HANDLE_HOME(locals[who], handle);
            at %= V9X_D3D_SURFACE_HANDLES;
            total += at;
            most = at > most ? at : most;
        }
    }
    HCHECK(total < 5000ul);
    HCHECK(most < 32ul);
}

/*
 * DropSurface goes by chains and must free what reading the table would:
 * handles announced, re-announced with another surface, retired singly and
 * by local object, over few enough surfaces that many entries share one.
 */
static void surface_chains(void)
{
    static int locals[3];
    static int surfaces[700];
    unsigned long seed = 99ul;
    unsigned long freed = 0ul;
    unsigned int step;

    v9x_d3d_handles_init(&table);
    for (step = 0u; step < 30000u; ++step) {
        void *surface;
        void *local;
        v9x_u32 handle;
        unsigned int what;

        seed = (seed * 1103515245ul + 12345ul) & 0x7ffffffful;
        surface = &surfaces[(seed >> 8) % 700ul];
        local = &locals[(seed >> 5) % 3ul];
        handle = (seed >> 12) % 3000ul + 1ul;
        what = (unsigned int)((seed >> 20) % 16ul);
        if (what < 11u) {
            HCHECK(v9x_d3d_handles_set(&table, local, handle, surface) != 0);
        } else if (what < 13u) {
            (void)v9x_d3d_handles_drop(&table, local, handle);
        } else {
            v9x_u32 named = 0ul;
            unsigned int i;

            for (i = 0u; i < V9X_D3D_SURFACE_HANDLES; ++i) {
                named += table.entry[i].handle != 0ul &&
                         table.entry[i].surface == surface ? 1ul : 0ul;
            }
            HCHECK(v9x_d3d_handles_drop_surface(&table, surface) == named);
            freed += named;
            for (i = 0u; i < V9X_D3D_SURFACE_HANDLES; ++i) {
                HCHECK(table.entry[i].surface != surface);
            }
        }
        if (step == 15000u) {
            (void)v9x_d3d_handles_drop_local(&table, &locals[1]);
        }
    }
    HCHECK(freed > 1000ul);
    /* Nothing left behind once every surface has gone. */
    for (step = 0u; step < 700u; ++step) {
        (void)v9x_d3d_handles_drop_surface(&table, &surfaces[step]);
    }
    for (step = 0u; step < V9X_D3D_SURFACE_HANDLES; ++step) {
        HCHECK(table.entry[step].handle == 0ul);
        HCHECK(table.next[step] == 0u && table.previous[step] == 0u);
    }
    for (step = 0u; step < V9X_D3D_HANDLE_CHAINS; ++step) {
        HCHECK(table.chain[step] == 0u);
    }
}

unsigned int v9x_run_d3d_handles_tests(void)
{
    int local_a;
    int local_b;
    int surface[4];
    V9X_D3D_SURFACE_HANDLE *e;
    v9x_u32 other;

    handle_failures = 0u;
    short_probes();
    v9x_d3d_handles_init(&table);

    /* Per local object: handle 1 of A and of B are different entries. */
    HCHECK(v9x_d3d_handles_set(&table, &local_a, 1ul, &surface[0]) != 0);
    HCHECK(v9x_d3d_handles_set(&table, &local_b, 1ul, &surface[1]) != 0);
    e = v9x_d3d_handles_find(&table, &local_a, 1ul);
    HCHECK(e != 0 && e->surface == &surface[0]);
    e = v9x_d3d_handles_find(&table, &local_b, 1ul);
    HCHECK(e != 0 && e->surface == &surface[1]);
    HCHECK(v9x_d3d_handles_find(&table, &local_a, 2ul) == 0);
    HCHECK(v9x_d3d_handles_set(&table, &local_a, 0ul, &surface[0]) == 0);

    /* The user value stays while the surface does. */
    e = v9x_d3d_handles_find(&table, &local_a, 1ul);
    e->user = 77ul;
    HCHECK(v9x_d3d_handles_set(&table, &local_a, 1ul, &surface[0])->user ==
           77ul);
    HCHECK(v9x_d3d_handles_set(&table, &local_a, 1ul, &surface[2])->user ==
           0ul);

    /* A buffer's memory and size (DDI 8) follow the same rule: a new entry
     * has none, the same surface keeps them, a new surface drops them. */
    e = v9x_d3d_handles_set(&table, &local_a, 3ul, &surface[0]);
    HCHECK(e != 0 && e->memory == 0 && e->bytes == 0ul && e->held == 0ul);
    e->memory = &surface[1];
    e->bytes = 64ul;
    e->held = 1ul;
    e = v9x_d3d_handles_set(&table, &local_a, 3ul, &surface[0]);
    HCHECK(e->memory == &surface[1] && e->bytes == 64ul && e->held == 1ul);
    e = v9x_d3d_handles_set(&table, &local_a, 3ul, &surface[2]);
    HCHECK(e->memory == 0 && e->bytes == 0ul && e->held == 0ul);
    HCHECK(v9x_d3d_handles_drop(&table, &local_a, 3ul) == 1ul);

    /* So does the DDSCAPS2 recorded at announcement (a cube map's bit):
     * a handle re-announced with another surface is not still a cube. */
    e = v9x_d3d_handles_set(&table, &local_a, 4ul, &surface[0]);
    HCHECK(e != 0 && e->caps2 == 0ul);
    e->caps2 = 0x200ul;
    HCHECK(v9x_d3d_handles_set(&table, &local_a, 4ul, &surface[0])->caps2 ==
           0x200ul);
    HCHECK(v9x_d3d_handles_set(&table, &local_a, 4ul, &surface[3])->caps2 ==
           0ul);
    HCHECK(v9x_d3d_handles_drop(&table, &local_a, 4ul) == 1ul);

    /* A handle at home where A's 1 is probes on; freeing what is on its way
     * keeps it findable. */
    for (other = 6ul; V9X_D3D_HANDLE_HOME(&local_a, other) !=
                      V9X_D3D_HANDLE_HOME(&local_a, 1ul); ++other) {
    }
    HCHECK(v9x_d3d_handles_set(&table, &local_a, other, &surface[3]) != 0);
    HCHECK(v9x_d3d_handles_drop(&table, &local_b, 1ul) == 1ul);
    e = v9x_d3d_handles_find(&table, &local_a, other);
    HCHECK(e != 0 && e->surface == &surface[3]);
    HCHECK(v9x_d3d_handles_drop(&table, &local_a, 1ul) == 1ul);
    e = v9x_d3d_handles_find(&table, &local_a, other);
    HCHECK(e != 0 && e->surface == &surface[3]);
    HCHECK(v9x_d3d_handles_find(&table, &local_b, 1ul) == 0);
    HCHECK(v9x_d3d_handles_set(&table, &local_a, 1ul, &surface[2]) != 0);

    /* By surface, then by local object. */
    HCHECK(v9x_d3d_handles_drop_surface(&table, &surface[3]) == 1ul);
    HCHECK(v9x_d3d_handles_set(&table, &local_b, 5ul, &surface[1]) != 0);
    HCHECK(v9x_d3d_handles_drop_local(&table, &local_a) == 1ul);
    HCHECK(v9x_d3d_handles_find(&table, &local_a, 1ul) == 0);
    HCHECK(v9x_d3d_handles_find(&table, &local_b, 5ul) != 0);

    surface_chains();

    if (handle_failures == 0u) {
        printf("PASS: CreateSurfaceEx handle table\n");
    }
    return handle_failures;
}
