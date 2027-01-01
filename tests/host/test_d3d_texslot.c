/*
 * Tests for texture record slots by surface (src\display32\d3d\
 * d3d_texslot.c): whatever is made, freed and swapped, looking as far as the
 * reach finds what reading the whole table finds.
 */
#include <stdio.h>
#include "../../src/display32/d3d/d3d_texslot.h"

static unsigned int texslot_failures;

#define TCHECK(e) do { if (!(e)) { ++texslot_failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define SURFACES 6000u

static v9x_u16 reach[V9X_D3D_TEXSLOTS];
static const void *record[V9X_D3D_TEXSLOTS];
static char surface[SURFACES * 104u];
static unsigned long seed = 12345ul;

static unsigned int pick(unsigned int below)
{
    seed = (seed * 1103515245ul + 12345ul) & 0x7ffffffful;
    return (unsigned int)((seed >> 8) % below);
}

/* 104 bytes apart, as DirectDraw's surfaces lie on a heap. */
static const void *surface_at(unsigned int index)
{
    return &surface[index * 104u];
}

static int make(const void *of)
{
    unsigned int home = v9x_d3d_texslot_home(of);
    unsigned int d;

    for (d = 0u; d < V9X_D3D_TEXSLOTS; ++d) {
        unsigned int slot = v9x_d3d_texslot_at(home, d);

        if (record[slot] == 0) {
            v9x_d3d_texslot_note(reach, of, slot);
            record[slot] = of;
            return 1;
        }
    }
    return 0;
}

static unsigned int count_all(const void *of)
{
    unsigned int i;
    unsigned int n = 0u;

    for (i = 0u; i < V9X_D3D_TEXSLOTS; ++i) {
        n += record[i] == of ? 1u : 0u;
    }
    return n;
}

static unsigned int drop(const void *of, unsigned long *looked)
{
    unsigned int home = v9x_d3d_texslot_home(of);
    unsigned int d;
    unsigned int n = 0u;

    for (d = 0u; d <= reach[home]; ++d) {
        unsigned int slot = v9x_d3d_texslot_at(home, d);

        ++*looked;
        if (record[slot] == of) {
            record[slot] = 0;
            ++n;
        }
    }
    return n;
}

unsigned int v9x_run_d3d_texslot_tests(void)
{
    unsigned long looked = 0ul;
    unsigned long drops = 0ul;
    unsigned int i;

    texslot_failures = 0u;

    TCHECK(v9x_d3d_texslot_at(V9X_D3D_TEXSLOTS - 1u, 1u) == 0u);
    for (i = 0u; i < SURFACES; ++i) {
        TCHECK(v9x_d3d_texslot_home(surface_at(i)) < V9X_D3D_TEXSLOTS);
    }

    /* A program's life: some 3,000 records live, some of them two to a
     * surface (two contexts). */
    for (i = 0u; i < 40000u; ++i) {
        const void *of = surface_at(pick(SURFACES));

        if (pick(2u) == 0u) {
            TCHECK(make(of));
        } else if (i % 16u == 0u) {
            unsigned int all = count_all(of);

            TCHECK(drop(of, &looked) == all);
            ++drops;
        } else {
            (void)drop(of, &looked);
            ++drops;
        }
    }
    /* The point of it: a look is a few slots and not the table. */
    TCHECK(looked / drops < 32ul);
    printf("INFO d3d_texslot: %lu slots a look\n", looked / drops);

    /* TextureSwap puts a surface in a slot its home never chose. */
    for (i = 0u; i < 200u; ++i) {
        unsigned int a = pick(V9X_D3D_TEXSLOTS);
        unsigned int b = pick(V9X_D3D_TEXSLOTS);
        const void *was = record[a];

        v9x_d3d_texslot_note(reach, record[b], a);
        v9x_d3d_texslot_note(reach, was, b);
        record[a] = record[b];
        record[b] = was;
    }
    for (i = 0u; i < SURFACES; ++i) {
        unsigned int all = count_all(surface_at(i));

        TCHECK(drop(surface_at(i), &looked) == all);
    }

    if (texslot_failures == 0u) {
        printf("PASS: texture record slots\n");
    }
    return texslot_failures;
}
