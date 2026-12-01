/*
 * The neutral draw description to the Radeon 9250's (RV280, R200) 3D
 * builder state.
 *
 * Pure: no DDHAL header, so scripts\build-host.ps1 compiles it and
 * tests\host\test_d3d_rv280_map.c holds it to its rules. What depends on
 * DirectDraw surfaces - a texture's format, size, pitch and offset - arrives
 * already resolved by d3d_rv280.c, which owns them. d3d_rs690_map.h is the
 * model.
 *
 * Accepted is what the builder (src\chipsets\ati\rv280\rv280_3d.c)
 * expresses and the V9XR23D probes drew right on M-HNBJNV at 16 and 32 bpp:
 * flat and Gouraud TL vertices with 1/W, Z16 with every function (LESS
 * measured), SRCALPHA / INVSRCALPHA blending and the other factors from the
 * same register field, the alpha test, textures (RGB565 and ARGB8888
 * measured; ARGB1555, ARGB4444 and XRGB8888 from r200_reg.h) nearest
 * or bilinear, wrapped or clamped, perspective-correct, decal or modulate,
 * vertex fog from the specular alpha, specular, and the render interface's
 * scissor and write mask (docs\decisions\2026-11-15-rv280-*-probe.md).
 * Everything else is a refusal with a reason: Direct3D's skip-and-count,
 * the render interface's UNSUPPORTED (no software fallback: the tiled Z
 * cannot be shared with the CPU). The vertices need no translation: V9X_R3D_VERTEX is D3DTLVERTEX
 * dword for dword, the builder's X, Y, Z, W, colour, specular, S, T.
 *
 * Plan: docs\plans\ati-rv280-radeon-9250.md, phase 5.
 */
#ifndef VELOCITY9X_D3D_RV280_MAP_H
#define VELOCITY9X_D3D_RV280_MAP_H

#include "velocity9x/types.h"
#include "velocity9x/rv280_3d.h"
#include "../r3d/r3d.h"

/* A texture format no RV280 path here samples. */
#define V9X_D3D_RV280_TEXTURE_UNKNOWN 0xfffffffful

/* The bound texture as the engine resolved it: bytes_per_pixel 2 or 4, or
 * V9X_D3D_RV280_TEXTURE_UNKNOWN, and its V9X_RV280_TEXFMT_* (DEFAULT for
 * RGB565 and ARGB8888); offset is from the framebuffer mapping, as every
 * surface offset in a draw is. Level 0 only. */
typedef struct v9x_d3d_rv280_texture {
    v9x_u32 bytes_per_pixel;
    v9x_u32 format;
    int has_alpha;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 pitch_bytes;
    v9x_u32 offset;
    /* The surface has a source colour key (DDRAWISURF_HASCKEYSRCBLT), and
     * its low value in the surface's pixel format. */
    int has_key;
    v9x_u32 key;
    /* What the key pass last left in the texels (V9X_D3D_RV280_KEY_RECORD
     * of the key it keyed them for), 0 for texels as the application wrote
     * them, or V9X_D3D_RV280_KEY_RECORD_FULL when no record could be kept.
     * d3d_rv280.c keeps it per surface and clears it on Unlock, a Blt into
     * the surface and TextureSwap (ddhal_internal.h, V9X_D3D_ALPHA_MASK). */
    v9x_u32 key_record;
} V9X_D3D_RV280_TEXTURE;

/*
 * Source colour keys by the alpha test, not the texture unit's chroma key:
 * no source names the R200's key colour register, and the guess (the
 * R100's CLR_CMP_CLR_3D) hung vico's PC in Croc (docs\issues\2026-11-30-
 * rv280-colour-keyed-draws-refused.md). Before a keyed draw the texels are
 * rewritten so that those matching the key in their colour bits have
 * alpha 0, and the draw adds an alpha test passing alpha above 0. The
 * ViRGE keys the same way (d3d_virge.c). Per pass:
 *   ARGB1555, ARGB4444, ARGB8888: a matching texel's alpha is cleared;
 *     others keep theirs.
 *   XRGB8888: a matching texel gets alpha 00h, others FFh; sampled as
 *     ARGB8888.
 *   RGB565: no alpha bit, so the texels are converted in place to ARGB1555
 *     (green loses its low bit), alpha 0 where the 565 texel equals the
 *     key; the texture is sampled as ARGB1555 from then on, keyed or not,
 *     until the application writes it again. 565_AGAIN re-keys texels
 *     already converted, for a changed key.
 */
#define V9X_D3D_RV280_KEY_PASS_NONE       0ul
#define V9X_D3D_RV280_KEY_PASS_1555       1ul
#define V9X_D3D_RV280_KEY_PASS_4444       2ul
#define V9X_D3D_RV280_KEY_PASS_8888       3ul
#define V9X_D3D_RV280_KEY_PASS_XRGB       4ul
#define V9X_D3D_RV280_KEY_PASS_565        5ul
#define V9X_D3D_RV280_KEY_PASS_565_AGAIN  6ul

#define V9X_D3D_RV280_KEY_RECORD(key) (0x80000000ul | ((key) & 0x00fffffful))
#define V9X_D3D_RV280_KEY_RECORD_FULL 0x7ffffffful

/* One texel after a key pass: 16-bit texels in the low half. */
v9x_u32 v9x_d3d_rv280_key_texel(v9x_u32 pass, v9x_u32 key, v9x_u32 texel);

/* A TL vertex's depth bits as the engine is given them, clamped to [0, 1]
 * (d3d_rv280_map.c says why). */
v9x_u32 v9x_d3d_rv280_vertex_z(v9x_u32 z_bits);

#define V9X_D3D_RV280_REFUSE_NONE            0ul
#define V9X_D3D_RV280_REFUSE_TARGET          1ul  /* not RGB565/XRGB8888 */
#define V9X_D3D_RV280_REFUSE_EXPLICIT        2ul  /* a bad scissor, CPU
                                                     levels or a second
                                                     unit */
#define V9X_D3D_RV280_REFUSE_DEPTH_FUNC      3ul
#define V9X_D3D_RV280_REFUSE_BLEND           4ul
#define V9X_D3D_RV280_REFUSE_ALPHA_FUNC      5ul
#define V9X_D3D_RV280_REFUSE_DEPTH_SURFACE   6ul  /* not Z16 */
#define V9X_D3D_RV280_REFUSE_SHADE           7ul  /* neither flat nor
                                                     Gouraud */
#define V9X_D3D_RV280_REFUSE_COLOR_KEY       8ul  /* a key the alpha test
                                                     cannot express, or no
                                                     record to keep */
#define V9X_D3D_RV280_REFUSE_TEXTURE_FORMAT  9ul
#define V9X_D3D_RV280_REFUSE_TEXTURE_SHAPE   10ul
#define V9X_D3D_RV280_REFUSE_TEXTURE_OP      11ul /* DECALALPHA, ADD */
#define V9X_D3D_RV280_REFUSE_TEXTURE_ADDRESS 12ul
#define V9X_D3D_RV280_REFUSE_TEXTURE_FILTER  13ul
#define V9X_D3D_RV280_REFUSE_STATE           16ul /* the builder refused */

/* One draw's builder state. target.raster points at raster in the same
 * struct: copy the struct and set it again. textured says whether texture
 * and combine apply; layout is the vertex layout to send. */
typedef struct v9x_d3d_rv280_state {
    struct v9x_rv280_3d_target target;
    struct v9x_rv280_3d_raster raster;
    struct v9x_rv280_3d_texture texture;
    v9x_u32 combine;
    v9x_u32 textured;
    v9x_u32 gouraud;
    v9x_u32 layout;
    /* A keyed draw: key_draw is non-zero; key_pass is the rewrite to run
     * over level 0 before it (NONE when the texels are already keyed for
     * this key), with key the texture's key and key_record what to keep
     * for the surface afterwards. */
    v9x_u32 key_draw;
    v9x_u32 key_pass;
    v9x_u32 key;
    v9x_u32 key_record;
} V9X_D3D_RV280_STATE;

/*
 * One draw's builder state. fb_gpu_base is the frame buffer's GPU address
 * (MC_FB_LOCATION); vram_base is where the framebuffer mapping starts in the
 * frame buffer (the desktop's offset), and every offset in the draw is moved
 * by it; vram_bytes is the memory the draw may reach from vram_base.
 * depth_bytes is the bound depth surface's bytes per pixel, 0 when none is
 * bound. resolved may be null for an untextured draw. Returns a
 * V9X_D3D_RV280_REFUSE_* reason; on NONE, state is ready for
 * v9x_rv280_build_3d_target or _textured_target, which make the remaining
 * range checks.
 */
v9x_u32 v9x_d3d_rv280_map_draw(const V9X_R3D_DRAW *draw,
                               const V9X_D3D_RV280_TEXTURE *resolved,
                               v9x_u32 fb_gpu_base,
                               v9x_u32 vram_base,
                               v9x_u32 vram_bytes,
                               v9x_u32 depth_bytes,
                               V9X_D3D_RV280_STATE *state);

#endif
