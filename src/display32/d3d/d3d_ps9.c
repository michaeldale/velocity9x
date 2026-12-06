/*
 * Pixel shaders 2.0 in the Direct3D core; see d3d_ps9.h. The vertex and
 * table rules are d3d_ps.c's for PS 1.1, widened.
 */
#include "d3d_ps9.h"

static float v9x_d3d_ps9_float(v9x_u32 bits)
{
    union {
        v9x_u32 bits;
        float value;
    } convert;

    convert.bits = bits;
    return convert.value;
}

/* A vertex dword, little-endian, from any alignment. */
static v9x_u32 v9x_d3d_ps9_word(const v9x_u8 *at)
{
    return (v9x_u32)at[0] | ((v9x_u32)at[1] << 8) |
           ((v9x_u32)at[2] << 16) | ((v9x_u32)at[3] << 24);
}

/* A D3DCOLOR (A8R8G8B8) as r g b a on [0, 1]. */
static void v9x_d3d_ps9_color(v9x_u32 color, float *out)
{
    out[0] = (float)((color >> 16) & 0xfful) / 255.0f;
    out[1] = (float)((color >> 8) & 0xfful) / 255.0f;
    out[2] = (float)(color & 0xfful) / 255.0f;
    out[3] = (float)((color >> 24) & 0xfful) / 255.0f;
}

void v9x_d3d_ps9_wide_vertex(const V9X_DP2_FVF *layout,
                             const v9x_u32 set[V9X_D3D_PS9_TEXCOORDS],
                             const v9x_u8 *source,
                             float out[V9X_D3D_PS9_WIDE_FLOATS])
{
    v9x_u32 n;
    v9x_u32 i;

    /* XYZRHW leads every layout v9x_dp2_fvf_layout accepts. */
    for (i = 0ul; i < 4ul; ++i) {
        out[i] = v9x_d3d_ps9_float(v9x_d3d_ps9_word(source + 4ul * i));
    }
    if (layout->diffuse != V9X_DP2_FVF_ABSENT) {
        v9x_d3d_ps9_color(v9x_d3d_ps9_word(source + layout->diffuse),
                          out + V9X_D3D_PS9_WIDE_V0);
    } else {
        for (i = 0ul; i < 4ul; ++i) {
            out[V9X_D3D_PS9_WIDE_V0 + i] = 1.0f;
        }
    }
    if (layout->specular != V9X_DP2_FVF_ABSENT) {
        v9x_d3d_ps9_color(v9x_d3d_ps9_word(source + layout->specular),
                          out + V9X_D3D_PS9_WIDE_V1);
    } else {
        for (i = 0ul; i < 3ul; ++i) {
            out[V9X_D3D_PS9_WIDE_V1 + i] = 0.0f;
        }
        out[V9X_D3D_PS9_WIDE_V1 + 3ul] = 1.0f;
    }
    out[V9X_D3D_PS9_WIDE_FOG] = out[V9X_D3D_PS9_WIDE_V1 + 3ul];
    for (i = V9X_D3D_PS9_WIDE_FOG + 1ul; i < V9X_D3D_PS9_WIDE_FLOATS; ++i) {
        out[i] = 0.0f;
    }

    for (n = 0ul; n < V9X_D3D_PS9_TEXCOORDS; ++n) {
        float *t = out + V9X_D3D_PS9_WIDE_T + 4ul * n;
        v9x_u32 s = set[n];

        t[0] = 0.0f;
        t[1] = 0.0f;
        t[2] = 0.0f;
        t[3] = 1.0f;
        if (s >= layout->tex_sets || s >= V9X_D3D_PS9_TEXCOORDS) {
            continue;
        }
        for (i = 0ul; i < layout->tex_floats[s] && i < 4ul; ++i) {
            t[i] = v9x_d3d_ps9_float(
                v9x_d3d_ps9_word(source + layout->tex[s] + 4ul * i));
        }
    }
}

v9x_u32 v9x_d3d_ps9_set_constants(float c[V9X_D3D_PS9_CONSTANTS][4],
                                  v9x_u32 first, v9x_u32 count,
                                  const v9x_u32 *values)
{
    v9x_u32 written = 0ul;
    v9x_u32 r;
    v9x_u32 k;

    for (r = 0ul; r < count; ++r) {
        if (first + r >= V9X_D3D_PS9_CONSTANTS || first + r < first) {
            break;
        }
        for (k = 0ul; k < 4ul; ++k) {
            c[first + r][k] = v9x_d3d_ps9_float(values[4ul * r + k]);
        }
        ++written;
    }
    return written;
}

v9x_u32 v9x_d3d_ps9_create(V9X_D3D_PS9_SHADER *table, v9x_u32 slots,
                           v9x_u32 *serial, const void *owner,
                           v9x_u32 handle, const v9x_u32 *tokens,
                           v9x_u32 dwords)
{
    V9X_D3D_PS9_SHADER *slot = 0;
    v9x_u32 where;
    v9x_u32 status;
    v9x_u32 i;

    /* A live handle is replaced; otherwise the first free slot. */
    for (i = 0ul; i < slots; ++i) {
        if (table[i].owner == owner && table[i].handle == handle &&
            table[i].serial != 0ul) {
            slot = &table[i];
            break;
        }
    }
    for (i = 0ul; slot == 0 && i < slots; ++i) {
        if (table[i].serial == 0ul) {
            slot = &table[i];
        }
    }
    if (slot == 0) {
        return V9X_D3D_PS9_FULL;
    }
    slot->serial = 0ul;
    slot->program.inst = slot->inst;
    slot->program.room = V9X_D3D_PS9_INSTS;
    slot->program.count = 0ul;
    status = v9x_sm_parse(tokens, dwords, &slot->program, &where);
    if (status != V9X_SM_OK) {
        return status;
    }
    slot->owner = owner;
    slot->handle = handle;
    if (++*serial == 0ul) {
        ++*serial;
    }
    slot->serial = *serial;
    return V9X_SM_OK;
}

const V9X_D3D_PS9_SHADER *v9x_d3d_ps9_find(const V9X_D3D_PS9_SHADER *table,
                                           v9x_u32 slots, const void *owner,
                                           v9x_u32 handle)
{
    v9x_u32 i;

    for (i = 0ul; i < slots; ++i) {
        if (table[i].serial != 0ul && table[i].owner == owner &&
            table[i].handle == handle) {
            return &table[i];
        }
    }
    return 0;
}

void v9x_d3d_ps9_delete(V9X_D3D_PS9_SHADER *table, v9x_u32 slots,
                        const void *owner, v9x_u32 handle)
{
    v9x_u32 i;

    for (i = 0ul; i < slots; ++i) {
        if (table[i].owner == owner && table[i].handle == handle) {
            table[i].serial = 0ul;
        }
    }
}

void v9x_d3d_ps9_forget(V9X_D3D_PS9_SHADER *table, v9x_u32 slots,
                        const void *owner)
{
    v9x_u32 i;

    for (i = 0ul; i < slots; ++i) {
        if (table[i].owner == owner) {
            table[i].serial = 0ul;
        }
    }
}
