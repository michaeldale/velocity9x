/*
 * GCN vertex fetch: a DirectX 9 declaration type (d3d_vp.h's
 * V9X_VP_TYPE_*) as a buffer resource's word 3 (SQ_BUF_RSRC_WORD3), so a
 * typed buffer_load_format reads the application's bytes as Direct3D
 * expands them (step 3 of docs\plans\ati-gcn-hardware-vertex-processing.md).
 *
 * Word 3 here is GFX6's layout, which the tree already uses on GFX8 and
 * GFX9 (vi_3d.c, v9x_vi_3d_vertex_resource): DST_SEL_X..W at 2:0, 5:3,
 * 8:6, 11:9, NUM_FORMAT at 14:12, DATA_FORMAT at 18:15.
 *
 * The format codes and their pairing with each type are from Mesa's sid.h
 * and radeonsi's buffer format translation, RECALLED, not measured on any
 * card here. Direct3D fills a missing component with 0, and a missing w
 * with 1. A V9XD9 row per type is what checks the table (step 8).
 */
#ifndef VELOCITY9X_VI_FETCH_H
#define VELOCITY9X_VI_FETCH_H

#include "velocity9x/types.h"

/* SQ_BUF_RSRC_WORD3 DST_SEL values. */
#define V9X_VI_SEL_0 0u
#define V9X_VI_SEL_1 1u
#define V9X_VI_SEL_X 4u
#define V9X_VI_SEL_Y 5u
#define V9X_VI_SEL_Z 6u
#define V9X_VI_SEL_W 7u

/* BUF_NUM_FORMAT. */
#define V9X_VI_BUF_NUM_UNORM   0u
#define V9X_VI_BUF_NUM_SNORM   1u
#define V9X_VI_BUF_NUM_USCALED 2u
#define V9X_VI_BUF_NUM_SSCALED 3u
#define V9X_VI_BUF_NUM_FLOAT   7u

/* BUF_DATA_FORMAT. */
#define V9X_VI_BUF_DATA_32          4u
#define V9X_VI_BUF_DATA_16_16       5u
#define V9X_VI_BUF_DATA_2_10_10_10  9u
#define V9X_VI_BUF_DATA_8_8_8_8     10u
#define V9X_VI_BUF_DATA_32_32       11u
#define V9X_VI_BUF_DATA_16_16_16_16 12u
#define V9X_VI_BUF_DATA_32_32_32    13u
#define V9X_VI_BUF_DATA_32_32_32_32 14u

/* Word 3 for one declaration type; V9X_FALSE for a type there is no
 * fetch for (UNUSED, or out of range). */
int v9x_vi_fetch_word3(v9x_u32 type, v9x_u32 *word3);

#endif
