/*
 * OpenGL 1.1 texture objects and images (docs\plans\opengl-1.1-icd.md,
 * Phase 4): names, binding, glTexImage2D/glTexSubImage2D, parameters,
 * completeness and the texture environment, down to the render interface's
 * CPU texture description. Pure; storage comes from an allocator the ICD
 * supplies (HeapAlloc there, malloc in the host tests).
 *
 * Each level is kept as the sampler-ready 16-bit copy the plan calls for,
 * converted at upload: base formats without alpha to RGB565, with alpha to
 * ARGB4444, ALPHA with white colour so that the environment's
 * colour-from-fragment cases come out of the rasterizer's ops exactly. The
 * logical image (for glGetTexImage and restore) is a later slice; until
 * then the queries that need it are not offered.
 */
#ifndef VELOCITY9X_GL_TEXTURE_H
#define VELOCITY9X_GL_TEXTURE_H

#include "velocity9x/r3d_abi.h"
#include "gl_state.h"

#define V9X_GL_TEXTURE_2D          0x0DE1u
#define V9X_GL_PROXY_TEXTURE_2D    0x8064u
#define V9X_GL_TEXTURE_MAG_FILTER  0x2800u
#define V9X_GL_TEXTURE_MIN_FILTER  0x2801u
#define V9X_GL_TEXTURE_WRAP_S      0x2802u
#define V9X_GL_TEXTURE_WRAP_T      0x2803u
/* OpenGL 1.2's level and LOD range (3.8.4), and EXT_texture_lod_bias's
 * per-object bias, which programs that assume 1.2 set unasked (Minecraft
 * 1.7.10): MAX_LEVEL bounds completeness; the LOD values are accepted and
 * not kept. */
#define V9X_GL_TEXTURE_MIN_LOD     0x813Au
#define V9X_GL_TEXTURE_MAX_LOD     0x813Bu
#define V9X_GL_TEXTURE_MAX_LEVEL   0x813Du
#define V9X_GL_TEXTURE_LOD_BIAS    0x8501u
#define V9X_GL_TEXTURE_MAX_LEVEL_DEFAULT 1000ul
#define V9X_GL_NEAREST             0x2600u
#define V9X_GL_LINEAR              0x2601u
#define V9X_GL_NEAREST_MIPMAP_NEAREST 0x2700u
#define V9X_GL_LINEAR_MIPMAP_NEAREST  0x2701u
#define V9X_GL_NEAREST_MIPMAP_LINEAR  0x2702u
#define V9X_GL_LINEAR_MIPMAP_LINEAR   0x2703u
#define V9X_GL_CLAMP               0x2900u
#define V9X_GL_REPEAT              0x2901u

#define V9X_GL_TEXTURE_ENV         0x2300u
#define V9X_GL_TEXTURE_ENV_MODE    0x2200u
#define V9X_GL_TEXTURE_ENV_COLOR   0x2201u
#define V9X_GL_MODULATE            0x2100u
#define V9X_GL_DECAL               0x2101u
#define V9X_GL_REPLACE             0x1E01u
#define V9X_GL_BLEND_ENV           0x0BE2u   /* GL_BLEND, as an env mode */

#define V9X_GL_UNSIGNED_BYTE       0x1401u
#define V9X_GL_UNSIGNED_SHORT      0x1403u
#define V9X_GL_ALPHA               0x1906u
#define V9X_GL_RGB                 0x1907u
#define V9X_GL_RGBA                0x1908u
#define V9X_GL_LUMINANCE           0x1909u
#define V9X_GL_LUMINANCE_ALPHA     0x190Au
#define V9X_GL_INTENSITY           0x8049u
#define V9X_GL_UNPACK_ALIGNMENT    0x0CF5u

/*
 * GL_ARB_texture_cube_map (the ARB's 1999 specification;
 * docs\plans\opengl-doom3-arb-path.md step 1). CUBE_MAP is a binding,
 * parameter and enable target; the six faces, +X, -X, +Y, -Y, +Z, -Z in
 * token order, are image targets.
 */
#define V9X_GL_TEXTURE_CUBE_MAP_ARB          0x8513u
#define V9X_GL_TEXTURE_BINDING_CUBE_MAP_ARB  0x8514u
#define V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB 0x8515u
#define V9X_GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_ARB 0x851Au
#define V9X_GL_MAX_CUBE_MAP_TEXTURE_SIZE_ARB 0x851Cu
#define V9X_GL_CUBE_FACES 6u

/* TEXTURE_GEN_S to _Q as capabilities (gl_texgen.h names the same
 * values for unit 0's). */
#define V9X_GL_TEXTURE_GEN_S_CAP 0x0C60u
#define V9X_GL_TEXTURE_GEN_Q_CAP 0x0C63u

/*
 * The largest level 0 edge this implementation accepts, and the thirteen
 * levels to 1x1 a 4096 chain has: what 4K video needs. VLC rounds a video
 * up to a power of two and never reads GL_MAX_TEXTURE_SIZE, so a cap below
 * that leaves its OpenGL output blank: 512 did for 640x360 video and 1024
 * for 720p (docs\issues\2026-12-16-vlc-large-video-textures.md).
 *
 * So an image is accepted up to this whatever the card takes, though the
 * specification would have the ICD refuse one past what it reports.
 * V9X_GL_TEXTURES.size_max is the card's own limit, which is what
 * MAX_TEXTURE_SIZE and the proxy answer with; a larger image is drawn
 * reduced to it (v9x_gl_tex_fit), and by the CPU path to
 * V9X_GL_TEXTURE_CPU_MAX (v9x_gl_tex_fit_cpu).
 */
#define V9X_GL_TEXTURE_SIZE_MAX 4096u
#define V9X_GL_TEXTURE_LEVELS   13u

/* What a CPU-described texture may be: the software rasterizer's 512
 * (d3d_soft.c's texture_size_max), whose chain is the render interface's
 * V9X_R3D_ABI_LEVELS_MAX levels. An engine that samples surfaces refuses
 * CPU levels, so the software fallback is what draws them. */
#define V9X_GL_TEXTURE_CPU_MAX  512u

typedef void *(*V9X_GL_ALLOC_FN)(v9x_u32 bytes);
typedef void (*V9X_GL_FREE_FN)(void *memory);

typedef struct v9x_gl_texlevel {
    v9x_u16 *texels;        /* width * height, tightly packed */
    v9x_u32 width;
    v9x_u32 height;
} V9X_GL_TEXLEVEL;

/* One level of PROXY_TEXTURE_2D (3.8.1): what the last proxy image would
 * have been, all zero when it could not have been made. No texels. */
typedef struct v9x_gl_texproxy {
    v9x_u32 width;
    v9x_u32 height;
    GLenum base_format;
} V9X_GL_TEXPROXY;

/* A half-open rectangle of texels; empty when right <= left. */
typedef struct v9x_gl_texrect {
    v9x_u32 left;
    v9x_u32 top;
    v9x_u32 right;
    v9x_u32 bottom;
} V9X_GL_TEXRECT;

typedef struct v9x_gl_texobj {
    GLuint name;
    int in_use;
    /* The base internal format of level 0 (GL_ALPHA, _RGB, _RGBA,
     * _LUMINANCE, _LUMINANCE_ALPHA, _INTENSITY), and the 16-bit layout
     * every level is stored in (V9X_R3D_ABI_FORMAT_*). */
    GLenum base_format;
    v9x_u32 storage_format;
    V9X_GL_TEXLEVEL levels[V9X_GL_TEXTURE_LEVELS];
    GLenum min_filter;
    GLenum mag_filter;
    GLenum wrap_s;
    GLenum wrap_t;
    /* TEXTURE_MAX_LEVEL: the last level a mipmapped texture needs to be
     * complete (1000, the whole chain, until set). */
    v9x_u32 max_level;
    /* Bumped by every glTexImage2D and glTexSubImage2D on any level, so a
     * copy made from the images can tell it is stale. */
    v9x_u32 revision;
    /*
     * What changed since revision `dirty_from`: per level, the union of the
     * rectangles glTexSubImage2D wrote. A glTexImage2D restarts it with
     * nothing dirty, so a copy older than that refills whole. Lets the
     * ICD's hardware copy refill only what an update touched
     * (v9x_gl_tex_dirty_rect); Quake 2 and Half-Life update a lightmap a
     * surface at a time under multitexture (2026-10-05).
     */
    v9x_u32 dirty_from;
    V9X_GL_TEXRECT dirty[V9X_GL_TEXTURE_LEVELS];
    /* The ICD's hardware copy of the images, opaque here; released through
     * V9X_GL_TEXTURES.hw_release when the object's storage goes. */
    void *hw;
    /* Level 0 box-filtered to fit a device's largest edge
     * (v9x_gl_tex_fit), made for `reduced_revision` and `reduced_limit`. */
    v9x_u16 *reduced;
    v9x_u32 reduced_revision;
    v9x_u32 reduced_limit;
    v9x_u32 reduced_width;
    v9x_u32 reduced_height;
    /* v9x_gl_tex_alpha_binary's answer, for revision alpha_binary_for - 1
     * (0: not asked since the object was made). */
    v9x_u32 alpha_binary_for;
    int alpha_binary;
    /* The target the name was first bound to (TEXTURE_2D or
     * TEXTURE_CUBE_MAP_ARB), 0 before that; binding it to the other is
     * INVALID_OPERATION. A cube's +X face is `levels`; `faces` holds the
     * other five, V9X_GL_TEXTURE_LEVELS each, allocated at its first
     * binding as a cube. Base and storage formats are set by any face's
     * level 0, and the dirty rectangles track `levels` only. */
    GLenum target;
    V9X_GL_TEXLEVEL *faces;
} V9X_GL_TEXOBJ;

/*
 * GL_SGIS_multitexture's two units (docs\plans\gen3-sgis-multitexture.md),
 * named by the tokens GLQuake, Quake 2 and Half-Life use. The census found
 * them at 0x835E and 0x835F in all three
 * (docs\decisions\2026-09-26-opengl-icd-interface-research.md).
 */
#define V9X_GL_TEXTURE_UNITS    2u
#define V9X_GL_TEXTURE0_SGIS    0x835Eu
#define V9X_GL_TEXTURE1_SGIS    0x835Fu

/* GL_ARB_multitexture's names for the same units, and its queries
 * (docs\plans\opengl-arb-multitexture.md; the ARB's 1998 specification). */
#define V9X_GL_TEXTURE0_ARB                 0x84C0u
#define V9X_GL_TEXTURE1_ARB                 0x84C1u
#define V9X_GL_ACTIVE_TEXTURE_ARB           0x84E0u
#define V9X_GL_CLIENT_ACTIVE_TEXTURE_ARB    0x84E1u
#define V9X_GL_MAX_TEXTURE_UNITS_ARB        0x84E2u

/*
 * GL_ARB_texture_env_combine and GL_ARB_texture_env_dot3 (the ARB's 2001
 * specifications; docs\plans\opengl-doom3-arb-path.md step 1). COMBINE is
 * a fifth TEXTURE_ENV_MODE; the rest are glTexEnv names whose state is the
 * unit's. ADD is GL 1.1's GL_ADD; TEXTURE and the operands are GL 1.1's
 * tokens too (the same values gl_matrix.h and gl_prim.h give them).
 */
#define V9X_GL_COMBINE_ARB          0x8570u
#define V9X_GL_COMBINE_RGB_ARB      0x8571u
#define V9X_GL_COMBINE_ALPHA_ARB    0x8572u
#define V9X_GL_RGB_SCALE_ARB        0x8573u
#define V9X_GL_ALPHA_SCALE          0x0D1Cu
#define V9X_GL_SOURCE0_RGB_ARB      0x8580u
#define V9X_GL_SOURCE0_ALPHA_ARB    0x8588u
#define V9X_GL_OPERAND0_RGB_ARB     0x8590u
#define V9X_GL_OPERAND0_ALPHA_ARB   0x8598u

#define V9X_GL_ADD                  0x0104u
#define V9X_GL_ADD_SIGNED_ARB       0x8574u
#define V9X_GL_INTERPOLATE_ARB      0x8575u
#define V9X_GL_SUBTRACT_ARB         0x84E7u
#define V9X_GL_DOT3_RGB_ARB         0x86AEu
#define V9X_GL_DOT3_RGBA_ARB        0x86AFu

#define V9X_GL_TEXTURE              0x1702u
#define V9X_GL_CONSTANT_ARB         0x8576u
#define V9X_GL_PRIMARY_COLOR_ARB    0x8577u
#define V9X_GL_PREVIOUS_ARB         0x8578u

#define V9X_GL_SRC_COLOR            0x0300u
#define V9X_GL_ONE_MINUS_SRC_COLOR  0x0301u
#define V9X_GL_SRC_ALPHA            0x0302u
#define V9X_GL_ONE_MINUS_SRC_ALPHA  0x0303u

/* The combiner's arguments: three sources and operands per part. */
#define V9X_GL_COMBINE_ARGS 3u

/* A unit's combiner, read only while its env_mode is COMBINE. The scales
 * are kept as given: 1, 2 or 4, nothing else is accepted. */
typedef struct v9x_gl_combine {
    GLenum rgb;
    GLenum alpha;
    GLenum source_rgb[V9X_GL_COMBINE_ARGS];
    GLenum source_alpha[V9X_GL_COMBINE_ARGS];
    GLenum operand_rgb[V9X_GL_COMBINE_ARGS];
    GLenum operand_alpha[V9X_GL_COMBINE_ARGS];
    GLfloat rgb_scale;
    GLfloat alpha_scale;
} V9X_GL_COMBINE;

/* What each unit has of its own: a binding and an environment, and unit
 * 1's enable. Unit 0's enable is the state's TEXTURE_2D capability, which
 * glIsEnabled and glPushAttrib already keep. */
typedef struct v9x_gl_texunit {
    GLuint bound;
    GLenum env_mode;
    GLfloat env_color[4];
    /* env_color as the interface's 0x00RRGGBB, packed when it is set
     * rather than at every describe (2026-10-01). */
    v9x_u32 env_color_packed;
    /* The same with its alpha, 0xAARRGGBB: the shader draw's texture
     * factor, which COMBINE's CONSTANT reads (gl_combine.c). */
    v9x_u32 env_color_argb;
    int enabled;
    /* Part of the unit, so TEXTURE_BIT's save of the unit keeps it. */
    V9X_GL_COMBINE combine;
    /* The cube map binding and its enable, both units'. Unit 0's enable
     * lives here rather than among the state's capabilities, so
     * ENABLE_BIT does not save it; TEXTURE_BIT's save of the unit does. */
    GLuint bound_cube;
    int cube_enabled;
    /* Unit 1's TEXTURE_GEN_S to _Q enables, bits 0-3 (unit 0's are the
     * state's capabilities); the planes are the pipeline's texgen1. */
    v9x_u32 gen_enabled;
} V9X_GL_TEXUNIT;

typedef struct v9x_gl_textures {
    V9X_GL_ALLOC_FN alloc;
    V9X_GL_FREE_FN release;
    /* Releases an object's `hw`; null when the ICD keeps none. */
    V9X_GL_FREE_FN hw_release;
    /* Object 0 is the default texture, one per target (3.8.8); the rest
     * grow on demand. */
    V9X_GL_TEXOBJ default_object;
    V9X_GL_TEXOBJ default_cube_object;
    V9X_GL_TEXOBJ *objects;
    v9x_u32 capacity;
    /* The slot the last lookup found, tried first by the next: a draw
     * describes the bound texture once per polygon, and a table scan per
     * polygon cost Half-Life about a tenth of its frame (2026-10-01). It
     * is an index, so the table moving when it grows does not stale it,
     * and a hit is checked against in_use and the name every time. */
    v9x_u32 find_hint;
    GLuint next_name;
    /* The units, and the one glSelectTextureSGIS chose: binding, texture
     * images and parameters, the environment and TEXTURE_2D's enable are
     * all the selected unit's. */
    V9X_GL_TEXUNIT units[V9X_GL_TEXTURE_UNITS];
    v9x_u32 active;
    GLint unpack_alignment;
    /* UNPACK_SWAP_BYTES, as 0 or 1: reverses each 16-bit component. */
    GLint unpack_swap_bytes;
    GLint unpack_row_length;
    GLint unpack_skip_rows;
    GLint unpack_skip_pixels;
    /* The pack parameters, indexed by pname - PACK_SWAP_BYTES, which
     * glReadPixels reads (gl_pixels.c). */
    GLint pack[6];
    /* The proxy target's levels: one per context, not per unit or object,
     * as the proxy is not a texture object (3.8.1). */
    V9X_GL_TEXPROXY proxy[V9X_GL_TEXTURE_LEVELS];
    /* The card's largest texture edge, at most V9X_GL_TEXTURE_SIZE_MAX,
     * which it is until v9x_gl_textures_set_size_max. */
    v9x_u32 size_max;
} V9X_GL_TEXTURES;

void v9x_gl_textures_init(V9X_GL_TEXTURES *textures, V9X_GL_ALLOC_FN alloc,
                          V9X_GL_FREE_FN release);

/* The card's largest texture edge, from the render interface's
 * description. 0, a card that says nothing, changes nothing. */
void v9x_gl_textures_set_size_max(V9X_GL_TEXTURES *textures,
                                  v9x_u32 size_max);

/* A unit's part of glPushAttrib's TEXTURE_BIT: its binding, environment
 * and enable, and the parameters of the object it had bound. */
typedef struct v9x_gl_texunit_saved {
    V9X_GL_TEXUNIT unit;
    GLenum min_filter;
    GLenum mag_filter;
    GLenum wrap_s;
    GLenum wrap_t;
} V9X_GL_TEXUNIT_SAVED;

void v9x_gl_tex_save_units(V9X_GL_TEXTURES *textures,
                           V9X_GL_TEXUNIT_SAVED *units, v9x_u32 *active);
/* The units as saved, the selected one too, and each saved binding's
 * parameters on the object it names. A name deleted since the save is made
 * an object again with the saved parameters. Zero when one could not be
 * made (out of memory); that unit is left bound to the default texture. */
int v9x_gl_tex_restore_units(V9X_GL_TEXTURES *textures,
                             const V9X_GL_TEXUNIT_SAVED *units,
                             v9x_u32 active);

/*
 * glGetTexParameter, glGetTexLevelParameter and glGetTexEnv (6.1.3): the
 * values as floats in `out` (up to four), and the count; zero after
 * recording an error - INVALID_OPERATION inside Begin/End, INVALID_ENUM for
 * a target or name not taken (TEXTURE_2D, and PROXY_TEXTURE_2D for the
 * level query: no 1D textures), INVALID_VALUE for a level outside the
 * chain. *colour is set non-zero when the values are a colour, which an
 * integer query maps rather than rounds (6.1.2).
 *
 * A level with no image answers width, height and sizes 0 and internal
 * format 1, the state table's initial values. An image's internal format
 * is its base format; the sizes are those it is stored with: RGB565 for
 * RGB and LUMINANCE (luminance 5), ARGB4444 for the rest. A proxy level
 * answers the image its last glTexImage2D would have made, every value 0
 * (internal format too) when that one could not have been made.
 */
unsigned int v9x_gl_tex_get_parameter(V9X_GL_STATE *state,
                                      V9X_GL_TEXTURES *textures,
                                      GLenum target, GLenum pname,
                                      GLfloat *out, int *colour);
unsigned int v9x_gl_tex_get_level_parameter(V9X_GL_STATE *state,
                                            V9X_GL_TEXTURES *textures,
                                            GLenum target, GLint level,
                                            GLenum pname, GLfloat *out);
unsigned int v9x_gl_tex_get_env(V9X_GL_STATE *state,
                                V9X_GL_TEXTURES *textures, GLenum target,
                                GLenum pname, GLfloat *out, int *colour);
/* Every object's storage back to the allocator (context deletion). */
void v9x_gl_textures_release(V9X_GL_TEXTURES *textures);

void v9x_gl_tex_gen(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                    GLsizei n, GLuint *names);
void v9x_gl_tex_delete(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                       GLsizei n, const GLuint *names);
GLboolean v9x_gl_tex_is(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                        GLuint name);
void v9x_gl_tex_bind(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                     GLenum target, GLuint name);
void v9x_gl_tex_parameter(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                          GLenum target, GLenum pname, GLint value);
void v9x_gl_tex_env(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                    GLenum target, GLenum pname, const GLfloat *values);
void v9x_gl_pixel_store(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                        GLenum pname, GLint value);
/*
 * glTexImage2D and glTexSubImage2D. Formats: ALPHA, LUMINANCE,
 * LUMINANCE_ALPHA, RED/GREEN/BLUE, RGB, RGBA and GL 1.2's BGR and BGRA.
 * Types: UNSIGNED_BYTE, UNSIGNED_SHORT, EXT_packed_pixels' five and GL
 * 1.2's reversed packed types. glTexImage2D also takes PROXY_TEXTURE_2D,
 * which checks the image and stores only its size and format.
 */
void v9x_gl_tex_image_2d(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                         GLenum target, GLint level, GLint internal_format,
                         GLsizei width, GLsizei height, GLint border,
                         GLenum format, GLenum type, const void *pixels);
void v9x_gl_tex_sub_image_2d(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                             GLenum target, GLint level, GLint xoffset,
                             GLint yoffset, GLsizei width, GLsizei height,
                             GLenum format, GLenum type, const void *pixels);

/* glSelectTextureSGIS: TEXTURE0_SGIS or TEXTURE1_SGIS, INVALID_ENUM for
 * anything else. */
void v9x_gl_tex_select(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                       GLenum target);
/* glActiveTextureARB: the same selection by TEXTURE0_ARB and
 * TEXTURE1_ARB, INVALID_ENUM for anything else. */
void v9x_gl_tex_active(V9X_GL_STATE *state, V9X_GL_TEXTURES *textures,
                       GLenum target);
/*
 * glEnable/glDisable/glIsEnabled of TEXTURE_2D with unit 1 selected, which
 * is unit 1's enable and not the state's capability, and of
 * TEXTURE_CUBE_MAP_ARB on either unit. Non-zero when `cap` was one and is
 * done; zero leaves the call to the state.
 */
int v9x_gl_tex_enable_selected(V9X_GL_TEXTURES *textures, GLenum cap,
                               int enable);
int v9x_gl_tex_is_enabled_selected(const V9X_GL_TEXTURES *textures,
                                   GLenum cap, GLboolean *enabled);

/*
 * The render interface's texture for a draw from `unit`: NONE unless its
 * TEXTURE_2D is enabled and its bound object is complete (3.8.9);
 * otherwise CPU storage naming `levels`, which must have room for
 * V9X_GL_TEXTURE_LEVELS and stays valid until the next texture command.
 * v9x_gl_tex_describe is unit 0's.
 */
void v9x_gl_tex_describe_unit(const V9X_GL_STATE *state,
                              V9X_GL_TEXTURES *textures, v9x_u32 unit,
                              V9X_R3D_ABI_TEXTURE *out,
                              V9X_R3D_ABI_LEVEL *levels);
void v9x_gl_tex_describe(const V9X_GL_STATE *state,
                         V9X_GL_TEXTURES *textures,
                         V9X_R3D_ABI_TEXTURE *out,
                         V9X_R3D_ABI_LEVEL *levels);

/*
 * A described texture made to fit a device whose largest edge is
 * `size_max` (zero: no limit). Levels past it are dropped from the top,
 * which leaves a mipmapped chain complete; a single level past it is
 * replaced by a box-filtered copy kept on the bound object until its next
 * image. The Mach64 and the Rage IIC sample to 256 and have no software
 * fallback, so a 512 texture's draw was refused as invalid and not drawn.
 * `levels` is the array `texture` names; `unit` the unit it was described
 * from, whose bound object keeps the copy.
 */
void v9x_gl_tex_fit(V9X_GL_TEXTURES *textures, v9x_u32 unit,
                    V9X_R3D_ABI_TEXTURE *texture,
                    V9X_R3D_ABI_LEVEL *levels, v9x_u32 size_max);

/*
 * A described texture of object `name`, about to be drawn from the CPU,
 * made to fit V9X_GL_TEXTURE_CPU_MAX, as v9x_gl_tex_fit does. When it is
 * past that, its levels are copied into `scratch` (room for
 * V9X_GL_TEXTURE_LEVELS) and fitted there, and `texture` names `scratch`:
 * the described array is left whole, since the same description may still
 * go to the hardware path. Inside the limit nothing changes.
 */
void v9x_gl_tex_fit_cpu(V9X_GL_TEXTURES *textures, GLuint name,
                        V9X_R3D_ABI_TEXTURE *texture,
                        V9X_R3D_ABI_LEVEL *scratch);

/*
 * For a copy of `object` made at revision `copy_revision`: 1 with `rect`
 * the part of `level` to refill (empty for none), or 0 when the copy cannot
 * be brought up to date by rectangles and must refill whole - it predates
 * dirty_from, or `level` is past the chain. v9x_gl_tex_dirty_reset starts
 * the rectangles again from the current revision, once the one copy that
 * reads them is current.
 */
int v9x_gl_tex_dirty_rect(const V9X_GL_TEXOBJ *object, v9x_u32 copy_revision,
                          v9x_u32 level, V9X_GL_TEXRECT *rect);
void v9x_gl_tex_dirty_reset(V9X_GL_TEXOBJ *object);

/*
 * A cube object's levels: the number it samples when cube complete, or
 * zero (ARB_texture_cube_map's cube completeness: six faces each complete
 * as a 2D texture would be, square, all the same size and base format).
 * v9x_gl_tex_face_level is face 0-5 (+X to -Z) at `level`, null for a face
 * the object has no storage for.
 */
v9x_u32 v9x_gl_tex_cube_complete(const V9X_GL_TEXOBJ *object);
const V9X_GL_TEXLEVEL *v9x_gl_tex_face_level(const V9X_GL_TEXOBJ *object,
                                             v9x_u32 face, v9x_u32 level);
/* The selected unit's bound cube object (never null). */
V9X_GL_TEXOBJ *v9x_gl_tex_bound_cube(V9X_GL_TEXTURES *textures);

/* The selected unit's bound object (never null: name 0 is the default
 * texture). */
V9X_GL_TEXOBJ *v9x_gl_tex_bound_object(V9X_GL_TEXTURES *textures);
/* The object named `name` (0 the default), or null when there is none. */
V9X_GL_TEXOBJ *v9x_gl_tex_object(V9X_GL_TEXTURES *textures, GLuint name);
/* Every object's hardware copy released through the hook and forgotten:
 * a mode change has made them all lost. */
void v9x_gl_textures_drop_hw(V9X_GL_TEXTURES *textures);
/*
 * When nothing reads the result's alpha, the alpha op may be whichever
 * the hardware has: REPLACE on a texture without alpha takes the texel's
 * one instead of the fragment's (Direct3D's DECAL), and REPLACE or
 * MODULATE on a texture with alpha take the texel's (DECAL, MODULATE)
 * instead of the product. The pixels written are identical.
 */
void v9x_gl_tex_fragment_alpha_unused(V9X_R3D_ABI_TEXTURE *texture);
/*
 * REPLACE on a texture without alpha keeps the fragment's alpha (table
 * 3.18), which is no Direct3D texture op, so a one-unit engine refuses it.
 * MODULATE by a white vertex is the same pixel: the texel's colour, the
 * fragment's alpha. Returns 1 with the op rewritten and `count` vertices
 * copied to `out` (which may be `in`) with their colour white and their
 * alpha kept; 0, with nothing written, for any other combination.
 */
int v9x_gl_tex_replace_as_modulate(V9X_R3D_ABI_TEXTURE *texture,
                                   const V9X_R3D_ABI_VERTEX *in,
                                   V9X_R3D_ABI_VERTEX *out, v9x_u32 count);

/* An RGB565 texel as ARGB1555 with alpha one: red and blue keep their five
 * bits, green drops its lowest. For an engine that samples no 565 (the
 * ViRGE's S3D takes 1555 and 4444). */
v9x_u16 v9x_gl_tex_565_to_1555(v9x_u16 texel);

/*
 * An ARGB4444 texel as ARGB1555: each colour nibble widened to five bits by
 * repeating its top bit, the alpha bit set where the alpha is 8 or more.
 * Exact for an alpha of 0 or 15, the only two a one-bit alpha holds; for
 * an engine with 1555 and no 4444 (the MGA-2164W, whose 4444 draws
 * garbage, 2026-10-10).
 */
v9x_u16 v9x_gl_tex_4444_to_1555(v9x_u16 texel);

/* Which conversion a hardware copy's upload makes (gl_surface.h). */
#define V9X_GL_TO_1555_NONE 0
#define V9X_GL_TO_1555_FROM_565 1
#define V9X_GL_TO_1555_FROM_4444 2

/*
 * Whether an ARGB4444 object's level 0 has only alphas of 0 and 15, so
 * that 1555 holds it exactly: Half-Life's alpha-tested fences and grates.
 * The answer is kept for the object's revision, so a draw does not scan
 * the image again. Zero for any other storage format.
 */
int v9x_gl_tex_alpha_binary(V9X_GL_TEXOBJ *object);

/*
 * The square copy for a sampler that takes only squares of side_min to
 * side_max (the Mach64's 8 to 256): side max(width, height, side_min), or 0
 * when that is over side_max. Level n of the copy is side >> n square,
 * filled from the image's level n (or its last, 1x1, once the image's chain
 * is shorter) by v9x_gl_tex_square_fill; s and t are then drawn scaled by
 * width / side and height / side.
 *
 * Wrap repeats the image across the square: the scaled coordinates reach
 * the same texel at every repeat, and a filter's neighbours across a repeat
 * are the image's own. Clamp repeats its last row and column instead, which
 * is what the clamped image gives past its edge. Both are exact at level 0;
 * a padded clamp level below it can average the edge a little wider.
 */
v9x_u32 v9x_gl_tex_square_side(v9x_u32 width, v9x_u32 height,
                               v9x_u32 side_min, v9x_u32 side_max);
void v9x_gl_tex_square_fill(const v9x_u16 *source, v9x_u32 source_pitch,
                            v9x_u32 width, v9x_u32 height, v9x_u16 *square,
                            v9x_u32 side, int clamp);
/*
 * A description of an RGB565 texture retargeted to the same images stored
 * as ARGB1555 with alpha one. The colour op is unchanged; the alpha op
 * becomes the one that gives the same result with a texel alpha of one:
 * REPLACE when nothing reads the fragment's alpha (`alpha_used` zero, so
 * any alpha is as good), MODULATE for the fragment's (one times it), and
 * REPLACE stays REPLACE (one either way).
 */
void v9x_gl_tex_as_1555(V9X_R3D_ABI_TEXTURE *texture, int alpha_used);

#endif /* VELOCITY9X_GL_TEXTURE_H */
