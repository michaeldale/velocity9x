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
    /* A colour as a D3DCOLOR's bytes or, from a declaration, its floats
     * unclamped (v9x_dp2_fvf_color). */
    if (!v9x_dp2_fvf_color(layout, 0ul, source, out + V9X_D3D_PS9_WIDE_V0)) {
        for (i = 0ul; i < 4ul; ++i) {
            out[V9X_D3D_PS9_WIDE_V0 + i] = 1.0f;
        }
    }
    if (!v9x_dp2_fvf_color(layout, 1ul, source, out + V9X_D3D_PS9_WIDE_V1)) {
        for (i = 0ul; i < 3ul; ++i) {
            out[V9X_D3D_PS9_WIDE_V1 + i] = 0.0f;
        }
        out[V9X_D3D_PS9_WIDE_V1 + 3ul] = 1.0f;
    }
    /* Fog: a declaration's own element, else the specular alpha, where
     * an FVF vertex carries it. */
    out[V9X_D3D_PS9_WIDE_FOG] =
        layout->fog != V9X_DP2_FVF_ABSENT
            ? v9x_d3d_ps9_float(v9x_d3d_ps9_word(source + layout->fog))
            : out[V9X_D3D_PS9_WIDE_V1 + 3ul];
    /* Direct3D holds the factor to 0..1 before the rasterizer; its
     * software vertex processing leaves that to the driver, and a pixel
     * shader's fog blend goes past both colours otherwise. */
    if (!(out[V9X_D3D_PS9_WIDE_FOG] > 0.0f)) {
        out[V9X_D3D_PS9_WIDE_FOG] = 0.0f;
    } else if (out[V9X_D3D_PS9_WIDE_FOG] > 1.0f) {
        out[V9X_D3D_PS9_WIDE_FOG] = 1.0f;
    }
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

void v9x_d3d_ps9_cache_reset(V9X_D3D_PS9_CACHE *cache, v9x_u32 stride)
{
    /* Generation 0 is never current, so zeroed tags never match. */
    ++cache->generation;
    if (cache->generation == 0ul) {
        v9x_u32 slot;

        for (slot = 0ul; slot < V9X_D3D_PS9_CACHE_SLOTS; ++slot) {
            cache->generation_of[slot] = 0ul;
        }
        cache->generation = 1ul;
    }
    cache->stride = stride;
}

float *v9x_d3d_ps9_cache_find(V9X_D3D_PS9_CACHE *cache,
                              const v9x_u8 *source, int *hit)
{
    v9x_u32 slot;

    *hit = 0;
    if (cache->stride == 0ul) {
        return 0;
    }
    slot = ((v9x_u32)source / cache->stride) %
           (v9x_u32)V9X_D3D_PS9_CACHE_SLOTS;
    if (cache->generation_of[slot] == cache->generation &&
        cache->source[slot] == source) {
        *hit = 1;
        ++cache->hits;
        return cache->wide[slot];
    }
    cache->generation_of[slot] = cache->generation;
    cache->source[slot] = source;
    ++cache->misses;
    return cache->wide[slot];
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

/* entry's run in the pool, as [start, end), when it is live. */
static int v9x_d3d_ps9_run(const V9X_D3D_PS9_SHADER *entry,
                           const V9X_SM_INST *pool, v9x_u32 *start,
                           v9x_u32 *end)
{
    if (entry->serial == 0ul || entry->program.inst == 0) {
        return 0;
    }
    *start = (v9x_u32)(entry->program.inst - pool);
    *end = *start + entry->program.room;
    return 1;
}

/*
 * The largest free run of the pool into *start and *length (0 when the
 * pool is full); or, while the pool's end has room for the longest program,
 * what lies past every live run. A run starts at 0 or where a live one ends,
 * and goes to the next live start or the pool's end. Every pair is tried
 * only once the pool has filled: at each of thousands of creations that
 * would be seconds of a level's loading.
 */
static void v9x_d3d_ps9_largest_run(const V9X_D3D_PS9_SHADER *table,
                                    v9x_u32 slots, const V9X_SM_INST *pool,
                                    v9x_u32 pool_size, v9x_u32 *start,
                                    v9x_u32 *length)
{
    v9x_u32 candidate;
    v9x_u32 run_start;
    v9x_u32 run_end;
    v9x_u32 end;
    v9x_u32 i;
    v9x_u32 j;
    int inside;

    *start = 0ul;
    *length = 0ul;
    end = 0ul;
    for (i = 0ul; i < slots; ++i) {
        if (v9x_d3d_ps9_run(&table[i], pool, &run_start, &run_end) &&
            run_end > end) {
            end = run_end;
        }
    }
    if (pool_size >= end && pool_size - end >= V9X_D3D_PS9_PROGRAM_MAX) {
        *start = end;
        *length = pool_size - end;
        return;
    }
    for (i = 0ul; i <= slots; ++i) {
        if (i == slots) {
            candidate = 0ul;
        } else if (!v9x_d3d_ps9_run(&table[i], pool, &run_start,
                                    &candidate)) {
            continue;
        }
        end = pool_size;
        inside = candidate >= pool_size;
        for (j = 0ul; j < slots && !inside; ++j) {
            if (!v9x_d3d_ps9_run(&table[j], pool, &run_start, &run_end)) {
                continue;
            }
            if (candidate >= run_start && candidate < run_end) {
                inside = 1;
            } else if (run_start >= candidate && run_start < end) {
                end = run_start;
            }
        }
        if (!inside && end - candidate > *length) {
            *start = candidate;
            *length = end - candidate;
        }
    }
}

/*
 * Out with what the program writes to oC1-oC3. One render target is claimed
 * (NumSimultaneousRTs), so it goes nowhere, and a game's shader may write
 * them all the same; no engine then has to have a place for it.
 */
static void v9x_d3d_ps9_one_target(V9X_SM_PROGRAM *program)
{
    v9x_u32 kept = 0ul;
    v9x_u32 n;

    for (n = 0ul; n < program->count; ++n) {
        const V9X_SM_INST *inst = &program->inst[n];

        if ((inst->flags & V9X_SM_INST_HAS_DST) != 0u &&
            inst->dst.file == V9X_SM_FILE_COLOROUT &&
            inst->dst.index != 0u) {
            continue;
        }
        if (kept != n) {
            program->inst[kept] = *inst;
        }
        ++kept;
    }
    program->count = kept;
}

/*
 * A live shader's slot, or null. The runtime counts a context's handles up
 * from 1, so the handle's own place holds it unless another context's
 * shader was there first: this runs at every draw.
 */
static V9X_D3D_PS9_SHADER *v9x_d3d_ps9_slot(V9X_D3D_PS9_SHADER *table,
                                            v9x_u32 slots, const void *owner,
                                            v9x_u32 handle)
{
    v9x_u32 i;
    v9x_u32 at = slots != 0ul ? handle % slots : 0ul;

    for (i = 0ul; i < slots; ++i) {
        if (table[at].serial != 0ul && table[at].owner == owner &&
            table[at].handle == handle) {
            return &table[at];
        }
        at = at + 1ul == slots ? 0ul : at + 1ul;
    }
    return 0;
}

v9x_u32 v9x_d3d_ps9_create(V9X_D3D_PS9_SHADER *table, v9x_u32 slots,
                           V9X_SM_INST *pool, v9x_u32 pool_size,
                           v9x_u32 *serial, const void *owner,
                           v9x_u32 handle, const v9x_u32 *tokens,
                           v9x_u32 dwords)
{
    V9X_D3D_PS9_SHADER *slot = 0;
    v9x_u32 where;
    v9x_u32 status;
    v9x_u32 start;
    v9x_u32 length;
    v9x_u32 at;
    v9x_u32 i;

    /* A live handle is replaced; otherwise the first free slot from the
     * handle's own place on, where v9x_d3d_ps9_find looks first. */
    slot = v9x_d3d_ps9_slot(table, slots, owner, handle);
    at = slots != 0ul ? handle % slots : 0ul;
    for (i = 0ul; slot == 0 && i < slots; ++i) {
        if (table[at].serial == 0ul) {
            slot = &table[at];
        }
        at = (at + 1ul) % slots;
    }
    if (slot == 0) {
        return V9X_D3D_PS9_FULL;
    }
    /* Free the slot's own run first, then parse into the largest free
     * run, at most one program's worth; keep what it took. */
    slot->serial = 0ul;
    v9x_d3d_ps9_largest_run(table, slots, pool, pool_size, &start, &length);
    if (length == 0ul) {
        return V9X_D3D_PS9_FULL;
    }
    slot->program.inst = pool + start;
    slot->program.room = length < V9X_D3D_PS9_PROGRAM_MAX
                             ? length : V9X_D3D_PS9_PROGRAM_MAX;
    slot->program.count = 0ul;
    status = v9x_sm_parse(tokens, dwords, &slot->program, &where);
    if (status == V9X_SM_FULL && length < V9X_D3D_PS9_PROGRAM_MAX) {
        return V9X_D3D_PS9_FULL;    /* the pool, not the program */
    }
    if (status != V9X_SM_OK) {
        return status;
    }
    v9x_d3d_ps9_one_target(&slot->program);
    slot->program.room = slot->program.count;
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
    return v9x_d3d_ps9_slot((V9X_D3D_PS9_SHADER *)table, slots, owner,
                            handle);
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
