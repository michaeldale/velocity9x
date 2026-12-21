/*
 * GCN vertex fetch (vi_fetch.h): each Direct3D 9 declaration type as a
 * buffer resource's word 3. Data only; host-tested in
 * tests\host\test_vi_fetch.c. The pairings are recalled from Mesa and not
 * yet measured on a card (vi_fetch.h).
 */
#include "velocity9x/vi_fetch.h"

/* D3DDECLTYPE's count, UNUSED excluded (d3d_vp.h's V9X_VP_TYPE_UNUSED). */
#define V9X_VI_FETCH_TYPES 17u

#define V9X_VI_WORD3(x, y, z, w, num, data) \
    ((v9x_u32)(x) | ((v9x_u32)(y) << 3) | ((v9x_u32)(z) << 6) | \
     ((v9x_u32)(w) << 9) | ((v9x_u32)(num) << 12) | ((v9x_u32)(data) << 15))

/*
 * In D3DDECLTYPE order. A type with fewer than four components reads 0 for
 * the missing ones and 1 for a missing w, as Direct3D expands it.
 * D3DCOLOR is B, G, R, A in memory and its x is red, so X selects the
 * third byte. UDEC3 and DEC3N hold x in bits 9:0 and ignore the top two,
 * so w is 1, not the 2-bit field.
 */
static const v9x_u32 v9x_vi_fetch_words[V9X_VI_FETCH_TYPES] = {
    /* FLOAT1 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_0, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_32),
    /* FLOAT2 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_32_32),
    /* FLOAT3 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_32_32_32),
    /* FLOAT4 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_32_32_32_32),
    /* D3DCOLOR */
    V9X_VI_WORD3(V9X_VI_SEL_Z, V9X_VI_SEL_Y, V9X_VI_SEL_X, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_UNORM, V9X_VI_BUF_DATA_8_8_8_8),
    /* UBYTE4 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_USCALED, V9X_VI_BUF_DATA_8_8_8_8),
    /* SHORT2 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_SSCALED, V9X_VI_BUF_DATA_16_16),
    /* SHORT4 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_SSCALED, V9X_VI_BUF_DATA_16_16_16_16),
    /* UBYTE4N */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_UNORM, V9X_VI_BUF_DATA_8_8_8_8),
    /* SHORT2N */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_SNORM, V9X_VI_BUF_DATA_16_16),
    /* SHORT4N */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_SNORM, V9X_VI_BUF_DATA_16_16_16_16),
    /* USHORT2N */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_UNORM, V9X_VI_BUF_DATA_16_16),
    /* USHORT4N */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_UNORM, V9X_VI_BUF_DATA_16_16_16_16),
    /* UDEC3 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_USCALED, V9X_VI_BUF_DATA_2_10_10_10),
    /* DEC3N */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_SNORM, V9X_VI_BUF_DATA_2_10_10_10),
    /* FLOAT16_2 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_0, V9X_VI_SEL_1,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_16_16),
    /* FLOAT16_4 */
    V9X_VI_WORD3(V9X_VI_SEL_X, V9X_VI_SEL_Y, V9X_VI_SEL_Z, V9X_VI_SEL_W,
                 V9X_VI_BUF_NUM_FLOAT, V9X_VI_BUF_DATA_16_16_16_16)
};

int v9x_vi_fetch_word3(v9x_u32 type, v9x_u32 *word3)
{
    if (word3 == 0 || type >= V9X_VI_FETCH_TYPES) {
        return V9X_FALSE;
    }
    *word3 = v9x_vi_fetch_words[type];
    return V9X_TRUE;
}
