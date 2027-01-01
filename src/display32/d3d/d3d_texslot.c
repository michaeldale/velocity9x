/*
 * Texture record slots by surface (d3d_texslot.h).
 */
#include "d3d_texslot.h"

/* V9X_D3D_TEXSLOTS is 2^14: the top 14 bits of the product. */
typedef char v9x_d3d_texslot_bits[V9X_D3D_TEXSLOTS == (1u << 14) ? 1 : -1];

unsigned int v9x_d3d_texslot_home(const void *surface)
{
    /* Surfaces are heap blocks, so the lowest bits say nothing. */
    v9x_u32 key = (v9x_u32)((unsigned long)surface >> 2);

    return (unsigned int)(((key * 2654435761ul) & 0xfffffffful) >> 18);
}

unsigned int v9x_d3d_texslot_at(unsigned int home, unsigned int distance)
{
    return (home + distance) & (V9X_D3D_TEXSLOTS - 1u);
}

void v9x_d3d_texslot_note(v9x_u16 *reach, const void *surface,
                          unsigned int slot)
{
    volatile v9x_u16 *at = &reach[v9x_d3d_texslot_home(surface)];
    unsigned int distance = (slot - v9x_d3d_texslot_home(surface)) &
                            (V9X_D3D_TEXSLOTS - 1u);

    /* Read back: another process may have stored a shorter one between the
     * compare and the store. */
    while (*at < distance) {
        *at = (v9x_u16)distance;
    }
}
