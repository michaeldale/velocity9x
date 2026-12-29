/*
 * DirectX 9's render and sampler states on Gen3 (velocity9x\i9xx_dx9.h):
 * passes over a built state block, and the packets sent ahead of it. 32-bit
 * HAL and host tests only.
 */
#include "velocity9x/i9xx_dx9.h"
#include "velocity9x/i9xx_vbuf.h"

#if V9X_I9XX_TWO_UNITS

/* The S2..S6 load that ends every block: its header and five dwords. */
#define V9X_I9XX_DX9_LOAD_DWORDS 6ul
#define V9X_I9XX_DX9_LOAD_HEADER \
    (V9X_I9XX_3DSTATE_LOAD_STATE_IMM1 | V9X_I9XX_I1_LOAD_S2 | \
     V9X_I9XX_I1_LOAD_S3 | V9X_I9XX_I1_LOAD_S4 | V9X_I9XX_I1_LOAD_S5 | \
     V9X_I9XX_I1_LOAD_S6 | 4ul)

v9x_u16 v9x_i9xx_dx9_state_known(const struct v9x_i9xx_dx9_state *state,
                                 v9x_u32 blends, v9x_u32 depthed)
{
    if (state == 0 || state->blend_func > V9X_I9XX_BLENDFUNC_MAX ||
        (state->write_disable & ~V9X_I9XX_S5_WRITEDISABLE_MASK) != 0ul) {
        return V9X_FALSE;
    }
    /* A function or a constant colour says nothing without blending. */
    if (blends == 0ul &&
        (state->blend_func != V9X_I9XX_BLENDFUNC_ADD ||
         state->blend_colour_set != 0ul)) {
        return V9X_FALSE;
    }
    /* A depth that is not finite would reach the depth test of every pixel
     * the draw covers. */
    if (state->offset_set != 0ul &&
        (depthed == 0ul ||
         v9x_i9xx_float_finite(state->offset_constant) == V9X_FALSE ||
         v9x_i9xx_float_finite(state->offset_scale) == V9X_FALSE)) {
        return V9X_FALSE;
    }
    return V9X_TRUE;
}

static v9x_u16 v9x_i9xx_dx9_mode_known(v9x_u32 mode)
{
    return mode == V9X_I9XX_TEXCOORDMODE_WRAP ||
           mode == V9X_I9XX_TEXCOORDMODE_MIRROR ||
           mode == V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE ||
           mode == V9X_I9XX_TEXCOORDMODE_BORDER ||
           mode == V9X_I9XX_TEXCOORDMODE_MIRRORONCE ? V9X_TRUE : V9X_FALSE;
}

v9x_u16 v9x_i9xx_dx9_sampler_known(
    const struct v9x_i9xx_dx9_sampler *sampler)
{
    return v9x_i9xx_dx9_mode_known(sampler->mode_u) != V9X_FALSE &&
           v9x_i9xx_dx9_mode_known(sampler->mode_v) != V9X_FALSE &&
           v9x_i9xx_dx9_mode_known(sampler->mode_w) != V9X_FALSE &&
           sampler->lod_bias <= V9X_I9XX_SS2_LOD_BIAS_FIELD &&
           (sampler->aniso == 0ul || sampler->aniso == 2ul ||
            sampler->aniso == V9X_I9XX_ANISO_RATIO_MAX) &&
           sampler->depth <= V9X_I9XX_MS4_VOLUME_DEPTH_MASK
               ? V9X_TRUE : V9X_FALSE;
}

v9x_u32 v9x_i9xx_dx9_packet_dwords(const struct v9x_i9xx_dx9_state *state)
{
    return (state->blend_colour_set != 0ul ? 2ul : 0ul) +
           (state->offset_set != 0ul ? 4ul : 0ul);
}

v9x_u32 v9x_i9xx_dx9_emit_packets(const struct v9x_i9xx_dx9_state *state,
                                  v9x_u32 *stream, v9x_u32 capacity)
{
    v9x_u32 at = 0ul;

    if (stream == 0 || capacity < v9x_i9xx_dx9_packet_dwords(state)) {
        return 0ul;
    }
    if (state->blend_colour_set != 0ul) {
        stream[at++] = V9X_I9XX_3DSTATE_CONST_BLEND;
        stream[at++] = state->blend_colour;
    }
    if (state->offset_set != 0ul) {
        stream[at++] = V9X_I9XX_3DSTATE_DEPTH_SCALE;
        stream[at++] = state->offset_scale;
        stream[at++] = V9X_I9XX_LOAD_S7_DWORD;
        stream[at++] = state->offset_constant;
    }
    return at;
}

v9x_status v9x_i9xx_dx9_apply_state(const struct v9x_i9xx_dx9_state *state,
                                    v9x_u32 *stream, v9x_u32 written)
{
    v9x_u32 *load;
    v9x_u32 blends;
    v9x_u32 depthed;

    if (state == 0 || stream == 0 || written < V9X_I9XX_DX9_LOAD_DWORDS) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    load = stream + written - V9X_I9XX_DX9_LOAD_DWORDS;
    if (load[0] != V9X_I9XX_DX9_LOAD_HEADER) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    blends = load[5] & V9X_I9XX_S6_BLEND_ENABLE;
    depthed = load[5] & V9X_I9XX_S6_DEPTH_TEST_ENABLE;
    if (v9x_i9xx_dx9_state_known(state, blends, depthed) == V9X_FALSE) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    load[4] |= state->write_disable |
               (state->offset_set != 0ul ? V9X_I9XX_S5_DEPTH_OFFSET_ENABLE
                                         : 0ul);
    load[5] = (load[5] & ~V9X_I9XX_S6_BLEND_FUNC_MASK) |
              (state->blend_func << V9X_I9XX_S6_BLEND_FUNC_SHIFT);
    return V9X_STATUS_OK;
}

void v9x_i9xx_dx9_sampler_words(const struct v9x_i9xx_dx9_sampler *sampler,
                                const v9x_u32 *plain, v9x_u32 *words)
{
    v9x_u32 ss2 = plain[0];

    /* The filter the plain word has, where anisotropy replaces it: the
     * minifying one, and the magnifying one when that is linear, as Mesa
     * sets both. A point magnification was asked for and stays. */
    if (sampler->aniso != 0ul) {
        ss2 &= ~(V9X_I9XX_SS2_FILTER_FIELD << V9X_I9XX_SS2_MIN_FILTER_SHIFT);
        ss2 |= V9X_I9XX_FILTER_ANISOTROPIC << V9X_I9XX_SS2_MIN_FILTER_SHIFT;
        if ((plain[0] & V9X_I9XX_SS2_MAG_LINEAR) != 0ul) {
            ss2 &= ~V9X_I9XX_SS2_MAG_LINEAR;
            ss2 |= V9X_I9XX_FILTER_ANISOTROPIC <<
                   V9X_I9XX_SS2_MAG_FILTER_SHIFT;
        }
        if (sampler->aniso == V9X_I9XX_ANISO_RATIO_MAX) {
            ss2 |= V9X_I9XX_SS2_MAX_ANISO_4;
        }
    }
    words[0] = ss2 | (sampler->lod_bias << V9X_I9XX_SS2_LOD_BIAS_SHIFT);
    words[1] = (plain[1] &
                ~((V9X_I9XX_TEXCOORDMODE_FIELD << V9X_I9XX_SS3_TCX_SHIFT) |
                  (V9X_I9XX_TEXCOORDMODE_FIELD << V9X_I9XX_SS3_TCY_SHIFT) |
                  (V9X_I9XX_TEXCOORDMODE_FIELD << V9X_I9XX_SS3_TCZ_SHIFT))) |
               (sampler->mode_u << V9X_I9XX_SS3_TCX_SHIFT) |
               (sampler->mode_v << V9X_I9XX_SS3_TCY_SHIFT) |
               (sampler->mode_w << V9X_I9XX_SS3_TCZ_SHIFT);
    words[2] = sampler->border;
}

v9x_status v9x_i9xx_dx9_apply_samplers(
    const struct v9x_i9xx_dx9_sampler *samplers, v9x_u32 units,
    v9x_u32 *stream, v9x_u32 written)
{
    v9x_u32 count = 0ul;
    v9x_u32 tail = V9X_I9XX_DX9_LOAD_DWORDS;
    v9x_u32 packet;
    v9x_u32 *map;
    v9x_u32 *sampler;
    v9x_u32 unit;

    if (samplers == 0 || stream == 0 || units == 0ul ||
        (units >> V9X_I9XX_SHADER_STAGES) != 0ul ||
        written < V9X_I9XX_DX9_LOAD_DWORDS ||
        stream[written - V9X_I9XX_DX9_LOAD_DWORDS] !=
            V9X_I9XX_DX9_LOAD_HEADER) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (unit = 0ul; unit < V9X_I9XX_SHADER_STAGES; ++unit) {
        if ((units & (1ul << unit)) != 0ul) {
            ++count;
            if (samplers[unit].set != 0ul &&
                v9x_i9xx_dx9_sampler_known(&samplers[unit]) == V9X_FALSE) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
        }
    }

    /* The builders end a block MAP_STATE, SAMPLER_STATE, the IAB disable
     * when it blends, the load: found from the end, and both headers and
     * masks checked before anything is written. */
    if ((stream[written - 1ul] & V9X_I9XX_S6_BLEND_ENABLE) != 0ul) {
        ++tail;
    }
    packet = 2ul + 3ul * count;
    if (written < tail + 2ul * packet) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    sampler = stream + written - tail - packet;
    map = sampler - packet;
    if ((map[0] & 0xffff0000ul) != V9X_I9XX_3DSTATE_MAP_STATE ||
        (sampler[0] & 0xffff0000ul) != V9X_I9XX_3DSTATE_SAMPLER_STATE ||
        map[1] != units || sampler[1] != units) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    map += 2;
    sampler += 2;
    for (unit = 0ul; unit < V9X_I9XX_SHADER_STAGES; ++unit) {
        if ((units & (1ul << unit)) == 0ul) {
            continue;
        }
        if (samplers[unit].set != 0ul) {
            v9x_u32 words[3];

            v9x_i9xx_dx9_sampler_words(&samplers[unit], sampler, words);
            sampler[0] = words[0];
            sampler[1] = words[1];
            sampler[2] = words[2];
            map[2] |= samplers[unit].depth;
        }
        map += 3;
        sampler += 3;
    }
    return V9X_STATUS_OK;
}

#endif /* V9X_I9XX_TWO_UNITS */
