/*
 * Tests for texture objects and images (src\opengl\gl_texture.c): names and
 * binding, the upload conversions (unpack alignment, each base format to
 * its 16-bit copy), the argument errors, completeness, the environment's
 * combine per base format (GL 1.1 table 3.18), and that deleted storage
 * goes back to the allocator.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/opengl/gl_texture.h"

static unsigned int gl_texture_failures;
static long outstanding;

#define TCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++gl_texture_failures; \
    } \
} while (0)

static void *test_alloc(v9x_u32 bytes)
{
    void *memory = malloc(bytes);

    if (memory != 0) {
        ++outstanding;
    }
    return memory;
}

static void test_free(void *memory)
{
    if (memory != 0) {
        --outstanding;
        free(memory);
    }
}

static void fresh(V9X_GL_STATE *s, V9X_GL_TEXTURES *t)
{
    v9x_gl_state_init(s);
    v9x_gl_textures_init(t, test_alloc, test_free);
}

static const V9X_GL_TEXOBJ *bound_object(V9X_GL_TEXTURES *t)
{
    GLuint bound = t->units[t->active].bound;
    GLuint i;

    if (bound == 0u) {
        return &t->default_object;
    }
    for (i = 0u; i < t->capacity; ++i) {
        if (t->objects[i].in_use && t->objects[i].name == bound) {
            return &t->objects[i];
        }
    }
    return 0;
}

static void test_names_and_binding(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    GLuint names[3];

    fresh(&s, &t);
    TCHECK(t.units[0].bound == 0u &&
           t.units[0].env_mode == V9X_GL_MODULATE &&
           t.unpack_alignment == 4);
    v9x_gl_tex_gen(&s, &t, 3, names);
    TCHECK(names[0] != 0u && names[1] != names[0] && names[2] != names[1]);
    /* Generated but never bound is not yet a texture (3.8.10). */
    TCHECK(v9x_gl_tex_is(&s, &t, names[0]) == 0);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, names[0]);
    TCHECK(t.units[0].bound == names[0] &&
           v9x_gl_tex_is(&s, &t, names[0]) == 1);
    /* A name never generated may be bound, and becomes a texture. */
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 5000u);
    TCHECK(v9x_gl_tex_is(&s, &t, 5000u) == 1);
    /* Deleting the bound texture binds 0 again. */
    v9x_gl_tex_delete(&s, &t, 1, names + 0);
    v9x_gl_tex_delete(&s, &t, 1, names + 0);     /* twice is harmless */
    TCHECK(t.units[0].bound == 5000u);
    v9x_gl_tex_delete(&s, &t, 1, (const GLuint *)"\x88\x13\0\0");
    TCHECK(t.units[0].bound == 0u);
    TCHECK(v9x_gl_tex_is(&s, &t, 0u) == 0);
    v9x_gl_tex_bind(&s, &t, 0x0DE0u, 1u);        /* TEXTURE_1D: not yet */
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_tex_gen(&s, &t, -1, names);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

static void test_uploads(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    const V9X_GL_TEXOBJ *o;
    /* 2x2 RGB with the default unpack alignment of 4: each 6-byte row is
     * padded to 8. Red, green / blue, white. */
    static const GLubyte rgb[16] = {
        255, 0, 0,  0, 255, 0,  99, 99,
        0, 0, 255,  255, 255, 255,  99, 99
    };
    static const GLubyte rgba[16] = {
        255, 0, 0, 255,  0, 255, 0, 136,  0, 0, 255, 0,  255, 255, 255, 17
    };
    static const GLubyte alpha[4] = { 0, 85, 170, 255 };
    static const GLubyte luminance[4] = { 0, 255, 255, 0 };

    fresh(&s, &t);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 2, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->storage_format == V9X_R3D_ABI_FORMAT_RGB565 &&
           o->base_format == V9X_GL_RGB);
    TCHECK(o->levels[0].width == 2ul && o->levels[0].height == 2ul);
    TCHECK(o->levels[0].texels[0] == 0xF800u && o->levels[0].texels[1] == 0x07E0u);
    TCHECK(o->levels[0].texels[2] == 0x001Fu && o->levels[0].texels[3] == 0xFFFFu);

    /* Alignment 1: the same bytes read unpadded give a different second
     * row; the conversion honours it. */
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, V9X_GL_RGB, 2, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[2] == 0x6300u);      /* 99,99,0: 12, 24, 0 */
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 3);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 4);

    /* RGBA to ARGB4444, alpha kept: 255 -> F, 136 -> 8, 17 -> 1. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 2, 2, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, rgba);
    o = bound_object(&t);
    TCHECK(o->storage_format == V9X_R3D_ABI_FORMAT_ARGB4444);
    TCHECK(o->levels[0].texels[0] == 0xFF00u && o->levels[0].texels[1] == 0x80F0u);
    TCHECK(o->levels[0].texels[2] == 0x000Fu && o->levels[0].texels[3] == 0x1FFFu);

    /* ALPHA: white colour, the alpha in the top nibble. Alignment 4 with a
     * 2-byte row pads to 4, so a 2x2 ALPHA image reads alpha[0], alpha[1]
     * then alpha[4]... use alignment 1 for a packed 2x2. */
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, V9X_GL_ALPHA, 2, 2, 0,
                        V9X_GL_ALPHA, V9X_GL_UNSIGNED_BYTE, alpha);
    o = bound_object(&t);
    TCHECK(o->base_format == V9X_GL_ALPHA);
    TCHECK(o->levels[0].texels[0] == 0x0FFFu && o->levels[0].texels[3] == 0xFFFFu);
    TCHECK(o->levels[0].texels[1] == 0x5FFFu);
    /* LUMINANCE to grey 565. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 1, 2, 2, 0,
                        V9X_GL_LUMINANCE, V9X_GL_UNSIGNED_BYTE, luminance);
    o = bound_object(&t);
    TCHECK(o->base_format == V9X_GL_LUMINANCE &&
           o->storage_format == V9X_R3D_ABI_FORMAT_RGB565);
    TCHECK(o->levels[0].texels[0] == 0x0000u && o->levels[0].texels[1] == 0xFFFFu);

    /* Sub-image into the top-right texel: now red. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 2, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb + 0);
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 1, 0, 1, 1,
                            V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    o = bound_object(&t);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    TCHECK(o->levels[0].texels[1] == 0xF800u);
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 1, 1, 2, 1,
                            V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 3, 0, 0, 1, 1,
                            V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);

    /* Argument errors, each with no effect. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 3, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 8192, 1, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 13, 3, 1, 1, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 5, 2, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 2, 2, 0,
                        0x1234u, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_tex_image_2d(&s, &t, 0x0DE0u, 0, 3, 2, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[1] == 0xF800u);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * UNSIGNED_SHORT components (3.6.4: c / 65535). Windows 98's GLU32.DLL
 * uploads every level gluBuild2DMipmaps makes with this type (its one
 * glTexImage2D call pushes 0x1403), and Tux Racer builds all its textures
 * that way: refused, none of them was ever complete (2026-10-23).
 */
static void test_unsigned_short_uploads(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    const V9X_GL_TEXOBJ *o;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    /* The bytes of test_uploads' RGBA image, widened as GLU widens them
     * (b * 257), so each must come back as the byte upload's texel. */
    static const GLubyte rgba[16] = {
        255, 0, 0, 255,  0, 255, 0, 136,  0, 0, 255, 0,  255, 255, 255, 17
    };
    GLushort wide[16];
    GLushort chain[4 * 4 * 4];
    v9x_u16 expected[4];
    GLsizei edge;
    GLint level;
    unsigned int i;

    for (i = 0u; i < 16u; ++i) {
        wide[i] = (GLushort)(rgba[i] * 257u);
    }
    fresh(&s, &t);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 2, 2, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, rgba);
    o = bound_object(&t);
    for (i = 0u; i < 4u; ++i) {
        expected[i] = o->levels[0].texels[i];
    }
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 2, 2, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_SHORT, wide);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == expected[0] &&
           o->levels[0].texels[1] == expected[1] &&
           o->levels[0].texels[2] == expected[2] &&
           o->levels[0].texels[3] == expected[3]);

    /* A component is the whole 16-bit value, most significant byte
     * first in weight: GLU's b * 257 has equal bytes, so these do not.
     * Green 0xFF00 is 254 of 255, 63 at 6 bits; 0x00FF is 1, so 0. */
    wide[0] = 0x0000u; wide[1] = 0xFF00u; wide[2] = 0x0000u;
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_SHORT, wide);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x07E0u);
    wide[1] = 0x00FFu;
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_SHORT, wide);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x0000u);

    /* UNPACK_SWAP_BYTES reverses each component's two bytes (3.6.4):
     * the 0x00FF just read as 1 / 255 reads as 0xFF00. */
    v9x_gl_pixel_store(&s, &t, 0x0CF0u, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_SHORT, wide);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x07E0u);
    v9x_gl_pixel_store(&s, &t, 0x0CF0u, 0);

    /* A sub-image in the same type. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 2, 2, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, rgba);
    for (i = 0u; i < 16u; ++i) {
        wide[i] = (GLushort)(rgba[i] * 257u);
    }
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 0, 0, 1, 1,
                            V9X_GL_RGBA, V9X_GL_UNSIGNED_SHORT, wide + 4);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == expected[1]);

    /* gluBuild2DMipmaps' sequence: every level in UNSIGNED_SHORT, then a
     * mipmapped minification filter. The texture is complete. */
    for (i = 0u; i < sizeof(chain) / sizeof(chain[0]); ++i) {
        chain[i] = 0xFFFFu;
    }
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 2);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR_MIPMAP_NEAREST);
    for (level = 0, edge = 4; level < 3; ++level, edge /= 2) {
        v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, level, 3, edge, edge,
                            0, V9X_GL_RGB, V9X_GL_UNSIGNED_SHORT, chain);
    }
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_CPU && d.level_count == 3ul);
    TCHECK(levels[0].width == 4ul &&
           ((const v9x_u16 *)levels[0].pixels)[0] == 0xFFFFu);

    /* The types still not converted are refused, not read wrongly. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        V9X_GL_RGB, 0x1406u, chain);       /* FLOAT */
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * GL_EXT_packed_pixels: one element per pixel, its fields the format's
 * components from the most significant bits down. Descent 3 uploads its
 * whole mip chain in UNSIGNED_SHORT_5_5_5_1 or 4_4_4_4 when the extension
 * is offered; without it, it uploads RGBA bytes and only five levels
 * (128 to 8), an incomplete texture, and the world draws untextured
 * (issue 36, 2026-12-03).
 */
static void test_packed_pixel_uploads(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    const V9X_GL_TEXOBJ *o;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    /* Red opaque, green transparent, blue opaque, white opaque. */
    static const GLushort p5551[4] = { 0xF801u, 0x07C0u, 0x003Fu, 0xFFFFu };
    /* Red at 0xF alpha 8, then green, blue, white at alpha 0xF. */
    static const GLushort p4444[4] = { 0xF008u, 0x0F0Fu, 0x00FFu, 0xFFFFu };
    static const GLubyte p332[2] = { 0xE0u, 0x1Cu };
    static const v9x_u32 p8888[1] = { 0x11223344ul };
    static const v9x_u32 p1010102[1] = { 0xFFC00003ul };
    GLushort chain[8 * 8];
    GLsizei edge;
    GLint level;
    unsigned int i;

    fresh(&s, &t);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 0x8057, 2, 2, 0,
                        V9X_GL_RGBA, 0x8034u, p5551);   /* RGB5_A1 */
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xFF00u &&
           o->levels[0].texels[1] == 0x00F0u &&
           o->levels[0].texels[2] == 0xF00Fu &&
           o->levels[0].texels[3] == 0xFFFFu);

    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 0x8056, 2, 2, 0,
                        V9X_GL_RGBA, 0x8033u, p4444);   /* RGBA4 */
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x8F00u &&
           o->levels[0].texels[1] == 0xF0F0u &&
           o->levels[0].texels[2] == 0xF00Fu &&
           o->levels[0].texels[3] == 0xFFFFu);

    /* 3_3_2 is RGB: full red, then full green, as RGB565. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 2, 1, 0,
                        V9X_GL_RGB, 0x8032u, p332);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xF800u &&
           o->levels[0].texels[1] == 0x07E0u);

    /* 8_8_8_8: R 11h, G 22h, B 33h, A 44h, each to four bits. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        V9X_GL_RGBA, 0x8035u, p8888);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x4123u);

    /* 10_10_10_2: full red, alpha 3 of 3. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        V9X_GL_RGBA, 0x8036u, p1010102);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xFF00u);

    /* UNPACK_SWAP_BYTES swaps the element's bytes. */
    v9x_gl_pixel_store(&s, &t, 0x0CF0u, 1);
    chain[0] = 0x01F8u;                 /* 0xF801 once swapped */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        V9X_GL_RGBA, 0x8034u, chain);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xFF00u);
    v9x_gl_pixel_store(&s, &t, 0x0CF0u, 0);

    /* A sub-image in a packed type. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 2, 2, 0,
                        V9X_GL_RGBA, 0x8034u, p5551);
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 1, 1, 1, 1,
                            V9X_GL_RGBA, 0x8034u, p5551);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[3] == 0xFF00u);

    /* A format whose component count the type does not have: the
     * extension's INVALID_OPERATION, nothing stored. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        V9X_GL_RGB, 0x8034u, p5551);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        V9X_GL_RGBA, 0x8032u, p332);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);

    /* Descent 3's packed path: 8x8 down to 1x1 in 5_5_5_1 with
     * LINEAR_MIPMAP_NEAREST is complete, four levels. */
    for (i = 0u; i < sizeof(chain) / sizeof(chain[0]); ++i) {
        chain[i] = 0xFFFFu;
    }
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR_MIPMAP_NEAREST);
    for (level = 0, edge = 8; level < 4; ++level, edge /= 2) {
        v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, level, 0x8057, edge,
                            edge, 0, V9X_GL_RGBA, 0x8034u, chain);
    }
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_CPU && d.level_count == 4ul);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * GL 1.2's BGR and BGRA formats and its reversed packed types, whose first
 * component is in the least significant bits. Minecraft 1.5.2 uploads its
 * textures in them; refused as INVALID_ENUM, none of its textures had an
 * image and its title screen drew as blank boxes (report V9X-QE89FR, an
 * HD 2500, 2026-12-04).
 */
static void test_bgra_and_reversed_uploads(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    const V9X_GL_TEXOBJ *o;
    /* Bytes B, G, R, A: R 11h, G 22h, B 33h, A 44h. */
    static const GLubyte bgra[4] = { 0x33u, 0x22u, 0x11u, 0x44u };
    /* Bytes B, G, R: blue, then red. */
    static const GLubyte bgr[8] = { 255u, 0u, 0u,  0u, 0u, 255u,  0u, 0u };
    /* 8_8_8_8_REV: A in the top byte, then B, G, R in the lowest, so in
     * memory R, G, B, A, the same bytes as RGBA UNSIGNED_BYTE. */
    static const v9x_u32 p8888rev[1] = { 0x44332211ul };
    v9x_u32 element[1];
    GLushort shorts[2];
    GLubyte byte[1];

    fresh(&s, &t);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        0x80E1u, V9X_GL_UNSIGNED_BYTE, bgra);   /* BGRA */
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x4123u);

    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 2, 1, 0,
                        0x80E0u, V9X_GL_UNSIGNED_BYTE, bgr);    /* BGR */
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x001Fu &&
           o->levels[0].texels[1] == 0xF800u);

    /* RGBA in 8_8_8_8_REV is RGBA's bytes. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        V9X_GL_RGBA, 0x8367u, p8888rev);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x4123u);

    /* Minecraft's: BGRA in 8_8_8_8_REV, an x86 0xAARRGGBB word. */
    element[0] = 0x44112233ul;
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, V9X_GL_RGBA, 1, 1, 0,
                        0x80E1u, 0x8367u, element);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x4123u);
    /* And as a sub-image. */
    element[0] = 0xFF0000FFul;          /* opaque blue */
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 0, 0, 1, 1,
                            0x80E1u, 0x8367u, element);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    TCHECK(o->levels[0].texels[0] == 0xF00Fu);

    /* 5_6_5 and 5_6_5_REV: RGB, red first or last. */
    shorts[0] = 0xF800u;
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        V9X_GL_RGB, 0x8363u, shorts);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xF800u);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        V9X_GL_RGB, 0x8364u, shorts);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x001Fu);

    /* 4_4_4_4_REV: R in the low nibble, A in the top. */
    shorts[0] = 0x8421u;
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        V9X_GL_RGBA, 0x8365u, shorts);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0x8124u);

    /* 1_5_5_5_REV: R in bits 0-4, A in bit 15 (Direct3D's ARGB1555
     * when the format is BGRA). */
    shorts[0] = 0x801Fu;
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        V9X_GL_RGBA, 0x8366u, shorts);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xFF00u);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        0x80E1u, 0x8366u, shorts);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xF00Fu);

    /* 2_3_3_REV: R in bits 0-2, B in bits 6-7. */
    byte[0] = 0x07u;
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        V9X_GL_RGB, 0x8362u, byte);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xF800u);

    /* 2_10_10_10_REV: R in bits 0-9, A in 30-31. */
    element[0] = 0xC00003FFul;
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1, 1, 0,
                        V9X_GL_RGBA, 0x8368u, element);
    o = bound_object(&t);
    TCHECK(o->levels[0].texels[0] == 0xFF00u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    /* A reversed type still needs its count of components. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0,
                        0x80E0u, 0x8367u, element);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * PROXY_TEXTURE_2D (GL 1.1, 3.8.1): an image checked, not stored; one the
 * implementation cannot take leaves the proxy's state zero, with no error.
 * Minecraft 1.5.2 finds its largest texture so, halving from 16384 until
 * the width reads back non-zero; every call was INVALID_ENUM.
 */
static void test_proxy_texture(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    const V9X_GL_TEXOBJ *o;
    GLfloat v[1];
    GLsizei edge;
    GLsizei found = 0;

    fresh(&s, &t);
    for (edge = 16384; edge > 0; edge /= 2) {
        v9x_gl_tex_image_2d(&s, &t, 0x8064u, 0, V9X_GL_RGBA, edge, edge, 0,
                            V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, 0);
        TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8064u, 0, 0x1000u,
                                              v) == 1u);
        if (v[0] != 0.0f) {
            found = edge;
            break;
        }
    }
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    TCHECK(found == (GLsizei)V9X_GL_TEXTURE_SIZE_MAX);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8064u, 0, 0x1001u, v) ==
               1u && v[0] == (GLfloat)V9X_GL_TEXTURE_SIZE_MAX);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8064u, 0, 0x1003u, v) ==
               1u && v[0] == (GLfloat)V9X_GL_RGBA);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8064u, 0, 0x805Cu, v) ==
               1u && v[0] == 4.0f);
    /* The proxy stores nothing: the bound texture has no image, and no
     * memory was taken. */
    o = bound_object(&t);
    TCHECK(o->levels[0].texels == 0 && outstanding == 0l);
    /* Too big again: the proxy's state back to zero. */
    v9x_gl_tex_image_2d(&s, &t, 0x8064u, 0, V9X_GL_RGBA, 8192, 8192, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, 0);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8064u, 0, 0x1000u, v) ==
               1u && v[0] == 0.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8064u, 0, 0x1003u, v) ==
               1u && v[0] == 0.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    /* Arguments no image could have are still errors. */
    v9x_gl_tex_image_2d(&s, &t, 0x8064u, 0, V9X_GL_RGBA, 3, 4, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, 0);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_image_2d(&s, &t, 0x8064u, 0, V9X_GL_RGBA, 4, 4, 0,
                        0x1234u, V9X_GL_UNSIGNED_BYTE, 0);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    /* A sub-image of a proxy is not a thing (3.8.2). */
    v9x_gl_tex_sub_image_2d(&s, &t, 0x8064u, 0, 0, 0, 1, 1, V9X_GL_RGBA,
                            V9X_GL_UNSIGNED_BYTE, v);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

static void upload_chain(V9X_GL_STATE *s, V9X_GL_TEXTURES *t,
                         unsigned int levels)
{
    static GLubyte white[4 * 8 * 8];
    unsigned int level;
    GLsizei edge = 8;
    unsigned int i;

    for (i = 0u; i < sizeof(white); ++i) {
        white[i] = 255u;
    }
    for (level = 0u; level < levels; ++level) {
        v9x_gl_tex_image_2d(s, t, V9X_GL_TEXTURE_2D, (GLint)level, 4, edge,
                            edge, 0, V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE,
                            white);
        edge = edge > 1 ? edge / 2 : 1;
    }
}

/* One complete level of edge x edge on the bound texture, LINEAR-minified
 * so that one level is all it needs. */
static void upload_one(V9X_GL_STATE *s, V9X_GL_TEXTURES *t, GLsizei edge)
{
    static GLubyte grey[4 * 8 * 8];

    v9x_gl_tex_image_2d(s, t, V9X_GL_TEXTURE_2D, 0, 4, edge, edge, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, grey);
    v9x_gl_tex_parameter(s, t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR);
}

/* The width describe reports for the bound texture; 0 when it has none. */
static v9x_u32 described_width(V9X_GL_STATE *s, V9X_GL_TEXTURES *t)
{
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];

    v9x_gl_tex_describe(s, t, &d, levels);
    return d.storage == V9X_R3D_ABI_TEXTURE_CPU ? levels[0].width : 0ul;
}

/*
 * Describe finds the bound object every time it is asked, which a draw
 * does once per polygon. Whatever makes that lookup fast must still find
 * the right object after its slot is freed and reused by another name, and
 * after the table grows and moves.
 */
static void test_lookup_after_reuse_and_growth(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    GLuint name;

    fresh(&s, &t);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 10u);
    upload_one(&s, &t, 8);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 11u);
    upload_one(&s, &t, 4);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 10u);
    TCHECK(described_width(&s, &t) == 8ul);
    TCHECK(described_width(&s, &t) == 8ul);
    /* 10's slot freed, then taken by 12: 12 is found, 10 is not. */
    name = 10u;
    v9x_gl_tex_delete(&s, &t, 1, &name);
    TCHECK(t.units[0].bound == 0u && described_width(&s, &t) == 0ul);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 12u);
    upload_one(&s, &t, 2);
    TCHECK(described_width(&s, &t) == 2ul);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 10u);
    TCHECK(described_width(&s, &t) == 0ul);
    /* Enough new objects to grow the table more than once (it grows by
     * 32, gl_texture.c). */
    for (name = 100u; name < 200u; ++name) {
        v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, name);
    }
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 11u);
    TCHECK(described_width(&s, &t) == 4ul);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 12u);
    TCHECK(described_width(&s, &t) == 2ul);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

static void test_completeness_and_describe(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];

    /* TEXTURE_2D off: none. */
    fresh(&s, &t);
    upload_chain(&s, &t, 1u);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_NONE);
    /* On, but the default minification filter wants mipmaps and there is
     * one level: incomplete, so still none (3.8.9). */
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_NONE);
    /* LINEAR minification: complete with one level. */
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_CPU && d.level_count == 1ul);
    TCHECK(d.format == V9X_R3D_ABI_FORMAT_ARGB4444);
    TCHECK(d.mip == V9X_R3D_ABI_MIP_NONE &&
           d.min_filter == V9X_R3D_ABI_FILTER_LINEAR &&
           d.mag_filter == V9X_R3D_ABI_FILTER_LINEAR);
    TCHECK(d.address == V9X_R3D_ABI_ADDRESS_WRAP);
    TCHECK(levels[0].width == 8ul && levels[0].pitch == 16ul &&
           levels[0].bytes == 128ul && levels[0].pixels != 0);
    /* The full chain with LINEAR_MIPMAP_NEAREST (GLQuake's): four levels,
     * POINT level selection, linear texels. */
    upload_chain(&s, &t, 4u);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR_MIPMAP_NEAREST);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_WRAP_S,
                         (GLint)V9X_GL_CLAMP);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_CPU && d.level_count == 4ul);
    TCHECK(d.mip == V9X_R3D_ABI_MIP_POINT &&
           d.min_filter == V9X_R3D_ABI_FILTER_LINEAR);
    TCHECK(levels[3].width == 1ul && levels[3].bytes == 2ul);
    TCHECK(d.address == V9X_R3D_ABI_ADDRESS_CLAMP);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_NEAREST_MIPMAP_LINEAR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.mip == V9X_R3D_ABI_MIP_LINEAR &&
           d.min_filter == V9X_R3D_ABI_FILTER_NEAREST);
    /* A missing level in the middle: incomplete. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 2, 4, 1, 1, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, "abcd");
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_NONE);
    /* Parameter errors. */
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MAG_FILTER,
                         (GLint)V9X_GL_LINEAR_MIPMAP_LINEAR);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0x1234u, 0);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * OpenGL 1.2's TEXTURE_MAX_LEVEL (3.8.10): a mipmapped texture is complete
 * once levels 0 to MAX_LEVEL are there, not only with the whole chain to
 * 1x1. Minecraft 1.7.10 uploads its block atlas as levels 0 to 4 and sets
 * MAX_LEVEL 4, then MIN_LOD 0, MAX_LOD 4 and LOD_BIAS 0; refusing the
 * pname left the atlas incomplete and every block untextured (report
 * V9X-5N8FTF, HD 2500).
 */
#define TEST_GL_TEXTURE_MIN_LOD   0x813Au
#define TEST_GL_TEXTURE_MAX_LOD   0x813Bu
#define TEST_GL_TEXTURE_MAX_LEVEL 0x813Du
#define TEST_GL_TEXTURE_LOD_BIAS  0x8501u

static void test_max_level(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    GLfloat value[4];
    int colour = 0;

    fresh(&s, &t);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    upload_chain(&s, &t, 3u);   /* 8, 4, 2: one short of 1x1 */
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_NEAREST_MIPMAP_LINEAR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_NONE);

    /* Minecraft 1.7.10's four calls, none an error. */
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                         TEST_GL_TEXTURE_MAX_LEVEL, 2);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                         TEST_GL_TEXTURE_MIN_LOD, 0);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                         TEST_GL_TEXTURE_MAX_LOD, 2);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                         TEST_GL_TEXTURE_LOD_BIAS, 0);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_CPU && d.level_count == 3ul);
    TCHECK(levels[2].width == 2ul && levels[2].height == 2ul);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                                    TEST_GL_TEXTURE_MAX_LEVEL, value,
                                    &colour) == 1u);
    TCHECK(value[0] == 2.0f);

    /* A full chain with MAX_LEVEL below it samples only to MAX_LEVEL. */
    upload_chain(&s, &t, 4u);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                         TEST_GL_TEXTURE_MAX_LEVEL, 1);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.level_count == 2ul);

    /* MAX_LEVEL 0 with a mipmap filter: level 0 alone is enough. */
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                         TEST_GL_TEXTURE_MAX_LEVEL, 0);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.level_count == 1ul);

    /* A negative MAX_LEVEL is INVALID_VALUE and changes nothing. */
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                         TEST_GL_TEXTURE_MAX_LEVEL, -1);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.level_count == 1ul);

    /* The default is 1000: the whole chain, as before. */
    v9x_gl_textures_release(&t);
    fresh(&s, &t);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                                    TEST_GL_TEXTURE_MAX_LEVEL, value,
                                    &colour) == 1u);
    TCHECK(value[0] == 1000.0f);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * A texture past the device's largest edge (the Mach64's and the Rage
 * IIC's 256, against the 512 this implementation accepts): its own smaller
 * levels where it has them, else a box-filtered copy kept on the object.
 */
static void test_fit_to_size_max(void)
{
    static GLubyte stripes[4 * 8 * 8];
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    const void *reduced;
    long held;
    unsigned int i;

    /* A chain: the top level goes, the rest stays complete. */
    fresh(&s, &t);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    upload_chain(&s, &t, 4u);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR_MIPMAP_NEAREST);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    held = outstanding;
    v9x_gl_tex_fit(&t, 0ul, &d, levels, 4ul);
    TCHECK(d.level_count == 3ul && d.levels == levels);
    TCHECK(levels[0].width == 4ul && levels[2].width == 1ul);
    TCHECK(d.mip == V9X_R3D_ABI_MIP_POINT && outstanding == held);
    /* Within the limit, or no limit: untouched. */
    v9x_gl_tex_describe(&s, &t, &d, levels);
    v9x_gl_tex_fit(&t, 0ul, &d, levels, 8ul);
    TCHECK(d.level_count == 4ul && levels[0].width == 8ul);
    v9x_gl_tex_fit(&t, 0ul, &d, levels, 0ul);
    TCHECK(d.level_count == 4ul);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);

    /* One level: red in alternate columns, so each 2x2 box averages two
     * texels of 15 and two of 0 to 7 (4444, truncated). */
    for (i = 0u; i < 8u * 8u; ++i) {
        stripes[i * 4u + 0u] = (i & 1u) != 0u ? 255u : 0u;
        stripes[i * 4u + 1u] = 0u;
        stripes[i * 4u + 2u] = 0u;
        stripes[i * 4u + 3u] = 255u;
    }
    fresh(&s, &t);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 8, 8, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, stripes);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    v9x_gl_tex_fit(&t, 0ul, &d, levels, 4ul);
    TCHECK(d.level_count == 1ul && d.storage == V9X_R3D_ABI_TEXTURE_CPU);
    TCHECK(levels[0].width == 4ul && levels[0].height == 4ul &&
           levels[0].pitch == 8ul && levels[0].bytes == 32ul);
    TCHECK(levels[0].pixels != 0 &&
           ((const v9x_u16 *)levels[0].pixels)[0] == 0xf700u);
    TCHECK(((const v9x_u16 *)levels[0].pixels)[15] == 0xf700u);
    /* The copy is kept: a second draw allocates nothing. */
    reduced = levels[0].pixels;
    held = outstanding;
    v9x_gl_tex_describe(&s, &t, &d, levels);
    v9x_gl_tex_fit(&t, 0ul, &d, levels, 4ul);
    TCHECK(levels[0].pixels == reduced && outstanding == held);
    /* A new image is a new copy. */
    for (i = 0u; i < 8u * 8u; ++i) {
        stripes[i * 4u + 0u] = 255u;
    }
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 0, 0, 8, 8,
                            V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, stripes);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    v9x_gl_tex_fit(&t, 0ul, &d, levels, 4ul);
    TCHECK(((const v9x_u16 *)levels[0].pixels)[0] == 0xff00u);
    /* Two halvings at once: 8 to 2. */
    v9x_gl_tex_describe(&s, &t, &d, levels);
    v9x_gl_tex_fit(&t, 0ul, &d, levels, 2ul);
    TCHECK(levels[0].width == 2ul && levels[0].bytes == 8ul &&
           ((const v9x_u16 *)levels[0].pixels)[3] == 0xff00u);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * 1024 textures (VLC 0.8.6's video texture is 1024x512 for 640x360 video,
 * docs\issues\2026-12-09-gl-icd-512-texture-cap-vlc.md): accepted, 8192
 * not; the CPU path's copy fits the software rasterizer's 512 and the
 * render interface's ten levels, a single level by a box-filtered copy,
 * a chain by dropping its top; a texture already inside is untouched.
 */
static void test_1024_and_cpu_fit(void)
{
    static GLubyte image[4 * 1024 * 512];
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    V9X_R3D_ABI_LEVEL scratch[V9X_GL_TEXTURE_LEVELS];
    GLsizei edge;
    GLint level;
    unsigned int i;

    for (i = 0u; i < sizeof(image); ++i) {
        image[i] = 255u;
    }
    fresh(&s, &t);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 8192, 4, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, image);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 1024, 512, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, image);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_CPU && d.level_count == 1ul &&
           levels[0].width == 1024ul && levels[0].height == 512ul);
    v9x_gl_tex_fit_cpu(&t, 0u, &d, scratch);
    TCHECK(d.levels == scratch && d.level_count == 1ul &&
           scratch[0].width == 512ul && scratch[0].height == 256ul &&
           scratch[0].pitch == 1024ul &&
           ((const v9x_u16 *)scratch[0].pixels)[0] == 0xffffu);
    /* The described levels are left as they were, for the next draw. */
    TCHECK(levels[0].width == 1024ul);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);

    /* A complete 1024 chain: eleven levels, the CPU copy the lower ten. */
    fresh(&s, &t);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    edge = 1024;
    for (level = 0; level < 11; ++level) {
        v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, level, 4, edge, edge,
                            0, V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, image);
        edge = edge > 1 ? edge / 2 : 1;
    }
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR_MIPMAP_NEAREST);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.level_count == 11ul && levels[0].width == 1024ul);
    v9x_gl_tex_fit_cpu(&t, 0u, &d, scratch);
    TCHECK(d.levels == scratch && d.level_count == 10ul &&
           scratch[0].width == 512ul && scratch[9].width == 1ul);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);

    /* Inside the CPU limit: untouched, the described array kept. */
    fresh(&s, &t);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 512, 512, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, image);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    v9x_gl_tex_fit_cpu(&t, 0u, &d, scratch);
    TCHECK(d.levels == levels && levels[0].width == 512ul);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * The largest texture (docs\issues\2026-12-16-vlc-large-video-textures.md).
 * VLC asks for 2048x1024 for 720p video, 2048x2048 for 1080p and 4096x4096
 * for 4K, and never reads the limit: each is taken whatever the card's is,
 * and drawn reduced to it. The limit reported, and the proxy's answer, are
 * the card's.
 */
static void test_large_textures(void)
{
    static const GLsizei sizes[3][2] = {
        { 2048, 1024 }, { 2048, 2048 }, { 4096, 4096 }
    };
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    V9X_R3D_ABI_LEVEL scratch[V9X_GL_TEXTURE_LEVELS];
    GLfloat v[1];
    GLsizei edge;
    GLint level;
    unsigned int i;

    for (i = 0u; i < 3u; ++i) {
        fresh(&s, &t);
        v9x_gl_textures_set_size_max(&t, 2048ul);
        v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
        v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, sizes[i][0],
                            sizes[i][1], 0, V9X_GL_RGBA,
                            V9X_GL_UNSIGNED_BYTE, 0);
        TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
        v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                             V9X_GL_TEXTURE_MIN_FILTER, (GLint)V9X_GL_LINEAR);
        v9x_gl_tex_describe(&s, &t, &d, levels);
        TCHECK(d.storage == V9X_R3D_ABI_TEXTURE_CPU &&
               levels[0].width == (v9x_u32)sizes[i][0] &&
               levels[0].height == (v9x_u32)sizes[i][1]);
        /* What a card whose largest is 2048 is given, shape kept. */
        v9x_gl_tex_fit(&t, 0ul, &d, levels, 2048ul);
        TCHECK(levels[0].width == 2048ul &&
               levels[0].height ==
                   (i == 0u ? 1024ul : 2048ul));
        /* And the software rasterizer. */
        v9x_gl_tex_fit_cpu(&t, 0u, &d, scratch);
        TCHECK(scratch[0].width == 512ul &&
               scratch[0].height == (i == 0u ? 256ul : 512ul));
        v9x_gl_textures_release(&t);
        TCHECK(outstanding == 0l);
    }

    /* A complete 4096 chain is thirteen levels; a 2048 card gets twelve. */
    fresh(&s, &t);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    edge = 4096;
    for (level = 0; level < 13; ++level) {
        v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, level, 4, edge, edge,
                            0, V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, 0);
        edge = edge > 1 ? edge / 2 : 1;
    }
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR_MIPMAP_NEAREST);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.level_count == 13ul && levels[0].width == 4096ul);
    v9x_gl_tex_fit(&t, 0ul, &d, levels, 2048ul);
    TCHECK(d.level_count == 12ul && levels[0].width == 2048ul);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);

    /* The proxy answers for the card: 2048 yes, 4096 no. */
    fresh(&s, &t);
    v9x_gl_textures_set_size_max(&t, 2048ul);
    v9x_gl_tex_image_2d(&s, &t, 0x8064u, 0, V9X_GL_RGBA, 4096, 4096, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, 0);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8064u, 0, 0x1000u, v) ==
               1u && v[0] == 0.0f);
    v9x_gl_tex_image_2d(&s, &t, 0x8064u, 0, V9X_GL_RGBA, 2048, 2048, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, 0);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8064u, 0, 0x1000u, v) ==
               1u && v[0] == 2048.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    /* A card that takes more than this does is held to it; one that says
     * nothing leaves it. */
    v9x_gl_textures_set_size_max(&t, 16384ul);
    TCHECK(t.size_max == V9X_GL_TEXTURE_SIZE_MAX);
    v9x_gl_textures_set_size_max(&t, 256ul);
    v9x_gl_textures_set_size_max(&t, 0ul);
    TCHECK(t.size_max == 256ul);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * The row-by-table path against the general one. An UNSIGNED_SHORT image
 * whose components are the bytes times 257 stands for the same values
 * exactly and is converted pixel by pixel, so the two must agree for every
 * byte value, layout and base format, whole images and parts, with a row
 * length and skips in play. 72 pixels a row, so that neither image's rows
 * are padded to the alignment.
 */
static void test_row_conversion(void)
{
    static const GLenum formats[4] = { V9X_GL_RGB, 0x80E0u, V9X_GL_RGBA,
                                       0x80E1u };   /* BGR, BGRA */
    static const GLint internals[4] = { 3, 4, 1, 2 };
    static GLubyte eight[72 * 20 * 4];
    static v9x_u16 sixteen[72 * 20 * 4];
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    GLuint names[2];
    unsigned int f;
    unsigned int n;
    unsigned int i;
    v9x_u32 seed = 1ul;

    for (i = 0u; i < sizeof(eight); ++i) {
        seed = seed * 1103515245ul + 12345ul;
        /* Every value at least once, then noise. */
        eight[i] = (GLubyte)(i < 1024u ? i / 4u : (seed >> 16) & 0xfful);
        sixteen[i] = (v9x_u16)(eight[i] * 257u);
    }
    for (f = 0u; f < 4u; ++f) {
        for (n = 0u; n < 4u; ++n) {
            const V9X_GL_TEXOBJ *a;
            const V9X_GL_TEXOBJ *b;

            fresh(&s, &t);
            v9x_gl_tex_gen(&s, &t, 2, names);
            v9x_gl_pixel_store(&s, &t, 0x0CF2u, 72);  /* ROW_LENGTH */
            v9x_gl_pixel_store(&s, &t, 0x0CF3u, 1);   /* SKIP_ROWS */
            v9x_gl_pixel_store(&s, &t, 0x0CF4u, 3);   /* SKIP_PIXELS */
            for (i = 0u; i < 2u; ++i) {
                const void *image = i == 0u ? (const void *)eight
                                            : (const void *)sixteen;
                GLenum type = i == 0u ? V9X_GL_UNSIGNED_BYTE
                                      : V9X_GL_UNSIGNED_SHORT;

                v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, names[i]);
                v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                    internals[n], 64, 16, 0, formats[f],
                                    type, image);
                v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 5, 2,
                                        37, 11, formats[f], type, image);
            }
            TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
            a = v9x_gl_tex_object(&t, names[0]);
            b = v9x_gl_tex_object(&t, names[1]);
            TCHECK(a != 0 && b != 0 && a->levels[0].texels != 0 &&
                   memcmp(a->levels[0].texels, b->levels[0].texels,
                          64u * 16u * 2u) == 0);
            v9x_gl_textures_release(&t);
        }
    }
    TCHECK(outstanding == 0l);
}

static void expect_env(GLenum mode, GLenum base, v9x_u32 color_op,
                       v9x_u32 alpha_op, unsigned int line)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    GLfloat value = (GLfloat)mode;
    static const GLubyte texel[4] = { 1, 2, 3, 4 };

    fresh(&s, &t);
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);
    /* INTENSITY is an internal format only; its data arrives as
     * LUMINANCE. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, (GLint)base, 1, 1, 0,
                        base == V9X_GL_INTENSITY ? V9X_GL_LUMINANCE : base,
                        V9X_GL_UNSIGNED_BYTE, texel);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_NEAREST);
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_TEXTURE_ENV_MODE, &value);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    if (d.color_op != color_op || d.alpha_op != alpha_op ||
        d.storage != V9X_R3D_ABI_TEXTURE_CPU) {
        printf("FAIL %s:%u: env %04X on base %04X gave %lu/%lu\n", __FILE__,
               line, mode, base, d.color_op, d.alpha_op);
        ++gl_texture_failures;
    }
    v9x_gl_textures_release(&t);
}

static void test_environment_table(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_LEVEL levels[V9X_GL_TEXTURE_LEVELS];
    GLfloat colour[4] = { 1.0f, 0.5f, 0.0f, 1.0f };
    GLfloat bad = 1.0f;

    /* GL 1.1 table 3.18, as the interface's two ops. ALPHA textures are
     * stored white, so "colour from the fragment" is MODULATE. */
    expect_env(V9X_GL_MODULATE, V9X_GL_RGB, V9X_R3D_ABI_COLOROP_MODULATE,
               V9X_R3D_ABI_ALPHAOP_FRAGMENT, __LINE__);
    expect_env(V9X_GL_MODULATE, V9X_GL_RGBA, V9X_R3D_ABI_COLOROP_MODULATE,
               V9X_R3D_ABI_ALPHAOP_MODULATE, __LINE__);
    expect_env(V9X_GL_MODULATE, V9X_GL_ALPHA, V9X_R3D_ABI_COLOROP_MODULATE,
               V9X_R3D_ABI_ALPHAOP_MODULATE, __LINE__);
    expect_env(V9X_GL_MODULATE, V9X_GL_LUMINANCE, V9X_R3D_ABI_COLOROP_MODULATE,
               V9X_R3D_ABI_ALPHAOP_FRAGMENT, __LINE__);
    expect_env(V9X_GL_MODULATE, V9X_GL_INTENSITY, V9X_R3D_ABI_COLOROP_MODULATE,
               V9X_R3D_ABI_ALPHAOP_MODULATE, __LINE__);
    expect_env(V9X_GL_REPLACE, V9X_GL_RGB, V9X_R3D_ABI_COLOROP_REPLACE,
               V9X_R3D_ABI_ALPHAOP_FRAGMENT, __LINE__);
    expect_env(V9X_GL_REPLACE, V9X_GL_RGBA, V9X_R3D_ABI_COLOROP_REPLACE,
               V9X_R3D_ABI_ALPHAOP_REPLACE, __LINE__);
    expect_env(V9X_GL_REPLACE, V9X_GL_ALPHA, V9X_R3D_ABI_COLOROP_MODULATE,
               V9X_R3D_ABI_ALPHAOP_REPLACE, __LINE__);
    expect_env(V9X_GL_REPLACE, V9X_GL_LUMINANCE_ALPHA,
               V9X_R3D_ABI_COLOROP_REPLACE, V9X_R3D_ABI_ALPHAOP_REPLACE,
               __LINE__);
    expect_env(V9X_GL_DECAL, V9X_GL_RGB, V9X_R3D_ABI_COLOROP_REPLACE,
               V9X_R3D_ABI_ALPHAOP_FRAGMENT, __LINE__);
    expect_env(V9X_GL_DECAL, V9X_GL_RGBA, V9X_R3D_ABI_COLOROP_DECALALPHA,
               V9X_R3D_ABI_ALPHAOP_FRAGMENT, __LINE__);
    expect_env(V9X_GL_BLEND_ENV, V9X_GL_RGB, V9X_R3D_ABI_COLOROP_BLEND,
               V9X_R3D_ABI_ALPHAOP_FRAGMENT, __LINE__);
    expect_env(V9X_GL_BLEND_ENV, V9X_GL_RGBA, V9X_R3D_ABI_COLOROP_BLEND,
               V9X_R3D_ABI_ALPHAOP_MODULATE, __LINE__);

    /* The environment colour, packed; a bad mode is INVALID_ENUM. */
    fresh(&s, &t);
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_TEXTURE_ENV_COLOR,
                   colour);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0, V9X_GL_RGB,
                        V9X_GL_UNSIGNED_BYTE, "abc");
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_NEAREST);
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_describe(&s, &t, &d, levels);
    TCHECK(d.env_color == 0x00ff8000ul);
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_TEXTURE_ENV_MODE, &bad);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/* GL_SGIS_multitexture's units: each its own binding, images, environment
 * and enable, selected by the SGIS tokens, and described apart. */
static void test_sgis_units(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_R3D_ABI_TEXTURE d0;
    V9X_R3D_ABI_TEXTURE d1;
    V9X_R3D_ABI_LEVEL levels0[V9X_GL_TEXTURE_LEVELS];
    V9X_R3D_ABI_LEVEL levels1[V9X_GL_TEXTURE_LEVELS];
    GLfloat replace = (GLfloat)V9X_GL_REPLACE;
    GLfloat blend = (GLfloat)V9X_GL_BLEND_ENV;
    GLfloat colour[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    GLboolean enabled = 0;
    const V9X_GL_TEXOBJ *first;
    const V9X_GL_TEXOBJ *second;
    GLuint name;

    fresh(&s, &t);
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);

    /* Unit 0: texture 1, RGB, REPLACE. */
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 1u);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 1, 1, 0, V9X_GL_RGB,
                        V9X_GL_UNSIGNED_BYTE, "abc");
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_NEAREST);
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_TEXTURE_ENV_MODE,
                   &replace);
    first = bound_object(&t);

    /* Unit 1: texture 2, a luminance lightmap, BLEND toward green. */
    v9x_gl_tex_select(&s, &t, V9X_GL_TEXTURE1_SGIS);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR && t.active == 1ul);
    TCHECK(t.units[1].bound == 0u && t.units[1].env_mode == V9X_GL_MODULATE);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, 2u);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 1, 1, 1, 0,
                        V9X_GL_LUMINANCE, V9X_GL_UNSIGNED_BYTE, "z");
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_NEAREST);
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_TEXTURE_ENV_MODE, &blend);
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_TEXTURE_ENV_COLOR,
                   colour);
    second = bound_object(&t);
    TCHECK(first != second && t.units[0].bound == 1u &&
           t.units[1].bound == 2u &&
           t.units[0].env_mode == V9X_GL_REPLACE &&
           t.units[0].env_color_packed == 0ul);

    /* Unit 1's enable is its own, not the state's TEXTURE_2D. */
    TCHECK(v9x_gl_tex_enable_selected(&t, V9X_GL_TEXTURE_2D, 1));
    TCHECK(!v9x_gl_state_cap(&s, V9X_GL_TEXTURE_2D));
    TCHECK(v9x_gl_tex_is_enabled_selected(&t, V9X_GL_TEXTURE_2D, &enabled) &&
           enabled == 1);
    TCHECK(!v9x_gl_tex_enable_selected(&t, 0x0B71u, 1));    /* DEPTH_TEST */

    /* Unit 0 off, unit 1 on: only unit 1 describes. */
    v9x_gl_tex_describe_unit(&s, &t, 0ul, &d0, levels0);
    v9x_gl_tex_describe_unit(&s, &t, 1ul, &d1, levels1);
    TCHECK(d0.storage == V9X_R3D_ABI_TEXTURE_NONE);
    TCHECK(d1.storage == V9X_R3D_ABI_TEXTURE_CPU &&
           d1.color_op == V9X_R3D_ABI_COLOROP_BLEND &&
           d1.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT &&
           d1.env_color == 0x0000ff00ul && d1.levels == levels1 &&
           levels1[0].pixels == second->levels[0].texels);

    /* With unit 0 selected, TEXTURE_2D is the state's again. */
    v9x_gl_tex_select(&s, &t, V9X_GL_TEXTURE0_SGIS);
    TCHECK(t.active == 0ul);
    TCHECK(!v9x_gl_tex_enable_selected(&t, V9X_GL_TEXTURE_2D, 1));
    TCHECK(!v9x_gl_tex_is_enabled_selected(&t, V9X_GL_TEXTURE_2D, &enabled));
    v9x_gl_state_enable(&s, V9X_GL_TEXTURE_2D, 1);
    v9x_gl_tex_describe_unit(&s, &t, 0ul, &d0, levels0);
    TCHECK(d0.storage == V9X_R3D_ABI_TEXTURE_CPU &&
           d0.color_op == V9X_R3D_ABI_COLOROP_REPLACE &&
           levels0[0].pixels == first->levels[0].texels);
    v9x_gl_tex_describe(&s, &t, &d1, levels1);
    TCHECK(d1.storage == d0.storage && levels1[0].pixels ==
           levels0[0].pixels);
    TCHECK(t.units[1].enabled == 1);

    /* Any other target is INVALID_ENUM and selects nothing; a unit past
     * the last describes nothing. */
    v9x_gl_tex_select(&s, &t, V9X_GL_TEXTURE1_SGIS + 1u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM &&
           t.active == 0ul);
    v9x_gl_tex_describe_unit(&s, &t, V9X_GL_TEXTURE_UNITS, &d0, levels0);
    TCHECK(d0.storage == V9X_R3D_ABI_TEXTURE_NONE);

    /* glActiveTextureARB selects the same units by the ARB tokens, and
     * refuses the SGIS ones and any unit past the last. */
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE1_ARB);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR && t.active == 1ul);
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE0_ARB + V9X_GL_TEXTURE_UNITS);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM &&
           t.active == 1ul);
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE0_SGIS);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM &&
           t.active == 1ul);
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE0_ARB);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR && t.active == 0ul);

    /* Deleting a texture unbinds it from whichever unit holds it. */
    name = 2u;
    v9x_gl_tex_delete(&s, &t, 1, &name);
    TCHECK(t.units[1].bound == 0u && t.units[0].bound == 1u);

    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

/*
 * What a hardware copy at a revision must refill: nothing when current, the
 * union of glTexSubImage2D's rectangles per level since the last reset, or
 * the whole object when it is older than that (an image was specified, or
 * the copy predates the rectangles).
 */
static void test_dirty_rectangles(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_GL_TEXOBJ *object;
    V9X_GL_TEXRECT rect;
    static v9x_u8 image[16 * 16 * 3];
    v9x_u32 copy;

    fresh(&s, &t);
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 16, 16, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, image);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 1, 3, 8, 8, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, image);
    object = v9x_gl_tex_bound_object(&t);
    copy = object->revision;

    /* A copy made now is current: nothing to refill on any level. */
    TCHECK(v9x_gl_tex_dirty_rect(object, copy, 0u, &rect) == 1 &&
           rect.right <= rect.left);
    TCHECK(v9x_gl_tex_dirty_rect(object, copy, 1u, &rect) == 1 &&
           rect.right <= rect.left);

    /* Two sub-images on level 0: their union, level 1 untouched. */
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 2, 3, 4, 2,
                            V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, image);
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 10, 1, 3, 3,
                            V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, image);
    TCHECK(object->revision == copy + 2ul);
    TCHECK(v9x_gl_tex_dirty_rect(object, copy, 0u, &rect) == 1 &&
           rect.left == 2ul && rect.top == 1ul && rect.right == 13ul &&
           rect.bottom == 5ul);
    TCHECK(v9x_gl_tex_dirty_rect(object, copy, 1u, &rect) == 1 &&
           rect.right <= rect.left);

    /* After the copy is refilled and the rectangles reset, a later
     * sub-image is all there is. */
    v9x_gl_tex_dirty_reset(object);
    copy = object->revision;
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 1, 0, 0, 1, 1,
                            V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, image);
    TCHECK(v9x_gl_tex_dirty_rect(object, copy, 0u, &rect) == 1 &&
           rect.right <= rect.left);
    TCHECK(v9x_gl_tex_dirty_rect(object, copy, 1u, &rect) == 1 &&
           rect.left == 0ul && rect.right == 1ul && rect.bottom == 1ul);

    /* A copy older than the reset cannot be brought up by rectangles. */
    TCHECK(v9x_gl_tex_dirty_rect(object, copy - 1ul, 0u, &rect) == 0);
    /* Nor one older than an image specification, which restarts them. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 1, 3, 8, 8, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, image);
    TCHECK(v9x_gl_tex_dirty_rect(object, copy, 0u, &rect) == 0);
    TCHECK(v9x_gl_tex_dirty_rect(object, object->revision, 1u, &rect) ==
               1 &&
           rect.right <= rect.left);
    /* A level past the chain is refused. */
    TCHECK(v9x_gl_tex_dirty_rect(object, object->revision,
                                 V9X_GL_TEXTURE_LEVELS, &rect) == 0);
    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

static v9x_u32 hw_released;
static void *hw_last;

static void test_hw_release(void *hw)
{
    ++hw_released;
    hw_last = hw;
}

/* The hardware-copy bookkeeping: revisions, the release hook on delete,
 * release and drop, and the alpha normalisation. */
static void test_hardware_copy_bookkeeping(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_GL_TEXOBJ *object;
    V9X_R3D_ABI_TEXTURE d;
    GLuint name = 0u;
    int token_a = 1;
    int token_b = 2;
    int token_c = 3;
    v9x_u32 before;

    v9x_gl_state_init(&s);
    v9x_gl_textures_init(&t, test_alloc, test_free);
    t.hw_release = test_hw_release;
    hw_released = 0ul;
    hw_last = 0;

    v9x_gl_tex_gen(&s, &t, 1, &name);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, name);
    object = v9x_gl_tex_bound_object(&t);
    TCHECK(object != &t.default_object && object->name == name);
    before = object->revision;
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 2, 2, 0, V9X_GL_RGB,
                        V9X_GL_UNSIGNED_BYTE, "abcdefghijkl");
    TCHECK(object->revision != before);
    before = object->revision;
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 1, 1, 1, 1,
                            V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, "xyz");
    TCHECK(object->revision != before);
    before = object->revision;
    /* A parameter is not image content. */
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_NEAREST);
    TCHECK(object->revision == before);

    /* Deleting the object releases its copy through the hook. */
    object->hw = &token_a;
    v9x_gl_tex_delete(&s, &t, 1, &name);
    TCHECK(hw_released == 1ul && hw_last == (void *)&token_a);

    /* So do the context's release and a mode change's drop. */
    object = v9x_gl_tex_bound_object(&t);
    TCHECK(object == &t.default_object);
    object->hw = &token_b;
    v9x_gl_textures_drop_hw(&t);
    TCHECK(hw_released == 2ul && hw_last == (void *)&token_b &&
           object->hw == 0);
    v9x_gl_textures_drop_hw(&t);
    TCHECK(hw_released == 2ul);
    object->hw = &token_c;
    v9x_gl_textures_release(&t);
    TCHECK(hw_released == 3ul && hw_last == (void *)&token_c);
    TCHECK(outstanding == 0l);

    /* The normalisation: REPLACE on RGB565 with the fragment's alpha
     * becomes REPLACE/REPLACE; alpha-bearing textures and MODULATE are
     * left as they are. */
    d.format = V9X_R3D_ABI_FORMAT_RGB565;
    d.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    v9x_gl_tex_fragment_alpha_unused(&d);
    TCHECK(d.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
    d.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    v9x_gl_tex_fragment_alpha_unused(&d);
    TCHECK(d.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    d.format = V9X_R3D_ABI_FORMAT_ARGB4444;
    d.color_op = V9X_R3D_ABI_COLOROP_DECALALPHA;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    v9x_gl_tex_fragment_alpha_unused(&d);
    TCHECK(d.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    /* An alpha-bearing texture under REPLACE or MODULATE: with no reader
     * of the result's alpha, the texel's serves (so an engine that has
     * MODULATE but not MODULATEALPHA draws it). */
    d.format = V9X_R3D_ABI_FORMAT_ARGB4444;
    d.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    v9x_gl_tex_fragment_alpha_unused(&d);
    TCHECK(d.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
    d.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    v9x_gl_tex_fragment_alpha_unused(&d);
    TCHECK(d.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
}

/*
 * REPLACE on RGB565 beside the fragment's alpha, which is no Direct3D
 * texture op: rewritten as MODULATE by white vertices that keep their
 * alpha. Tux Racer's fogged, blended sky was refused as this on the
 * HD 4600 (V9X-YP59WN).
 */
static void test_replace_as_modulate(void)
{
    V9X_R3D_ABI_TEXTURE d;
    V9X_R3D_ABI_VERTEX in[3];
    V9X_R3D_ABI_VERTEX out[3];
    unsigned int i;

    for (i = 0u; i < 3u; ++i) {
        in[i].sx = (float)i;
        in[i].sy = 2.0f;
        in[i].sz = 0.5f;
        in[i].rhw = 1.0f;
        in[i].color = 0x80123456ul + i;
        in[i].specular = 0x40ABCDEFul;
        in[i].tu = 0.25f;
        in[i].tv = 0.75f;
        out[i].color = 0ul;
    }
    d.format = V9X_R3D_ABI_FORMAT_RGB565;
    d.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    TCHECK(v9x_gl_tex_replace_as_modulate(&d, in, out, 3ul) == 1);
    TCHECK(d.color_op == V9X_R3D_ABI_COLOROP_MODULATE &&
           d.alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT);
    for (i = 0u; i < 3u; ++i) {
        TCHECK(out[i].color == 0x80FFFFFFul);
        TCHECK(out[i].specular == 0x40ABCDEFul);
        TCHECK(out[i].sx == (float)i && out[i].tu == 0.25f &&
               out[i].tv == 0.75f && out[i].rhw == 1.0f);
        TCHECK(in[i].color == 0x80123456ul + i);
    }

    /* In place, as the ICD's scaled-coordinate copy is rewritten. */
    d.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    TCHECK(v9x_gl_tex_replace_as_modulate(&d, in, in, 3ul) == 1);
    TCHECK(in[2].color == 0x80FFFFFFul);

    /* Every other combination is a texture op already, or not this one,
     * and is left alone with the vertices unread. */
    out[0].color = 0x11223344ul;
    d.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    TCHECK(v9x_gl_tex_replace_as_modulate(&d, in, out, 3ul) == 0);
    TCHECK(d.color_op == V9X_R3D_ABI_COLOROP_REPLACE);
    d.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    TCHECK(v9x_gl_tex_replace_as_modulate(&d, in, out, 3ul) == 0);
    d.format = V9X_R3D_ABI_FORMAT_ARGB4444;
    d.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    TCHECK(v9x_gl_tex_replace_as_modulate(&d, in, out, 3ul) == 0);
    TCHECK(d.color_op == V9X_R3D_ABI_COLOROP_REPLACE);
    TCHECK(out[0].color == 0x11223344ul);
}

/* RGB565 retargeted to ARGB1555 for an engine without 565. */
static void test_retarget_to_1555(void)
{
    V9X_R3D_ABI_TEXTURE d;
    unsigned int i;

    /* White, black, pure red, pure green (six bits to five), pure blue,
     * and a mixed value: F800 red, 07E0 green, 001F blue. */
    TCHECK(v9x_gl_tex_565_to_1555(0xFFFFu) == 0xFFFFu);
    TCHECK(v9x_gl_tex_565_to_1555(0x0000u) == 0x8000u);
    TCHECK(v9x_gl_tex_565_to_1555(0xF800u) == 0xFC00u);
    TCHECK(v9x_gl_tex_565_to_1555(0x07E0u) == 0x83E0u);
    TCHECK(v9x_gl_tex_565_to_1555(0x001Fu) == 0x801Fu);
    TCHECK(v9x_gl_tex_565_to_1555(0x0020u) == 0x8000u);  /* green LSB drops */
    TCHECK(v9x_gl_tex_565_to_1555(0x0040u) == 0x8020u);
    TCHECK(v9x_gl_tex_565_to_1555(0x8410u) == 0xC210u);

    for (i = 0u; i < sizeof(d); ++i) {
        ((v9x_u8 *)&d)[i] = 0u;
    }
    d.format = V9X_R3D_ABI_FORMAT_RGB565;
    d.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    v9x_gl_tex_as_1555(&d, 1);
    TCHECK(d.format == V9X_R3D_ABI_FORMAT_ARGB1555 &&
           d.color_op == V9X_R3D_ABI_COLOROP_MODULATE &&
           d.alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE);
    d.format = V9X_R3D_ABI_FORMAT_RGB565;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    v9x_gl_tex_as_1555(&d, 0);
    TCHECK(d.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
    d.format = V9X_R3D_ABI_FORMAT_RGB565;
    d.color_op = V9X_R3D_ABI_COLOROP_REPLACE;
    d.alpha_op = V9X_R3D_ABI_ALPHAOP_REPLACE;
    v9x_gl_tex_as_1555(&d, 1);
    TCHECK(d.color_op == V9X_R3D_ABI_COLOROP_REPLACE &&
           d.alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE);
}

/*
 * ARGB4444 whose alpha is all or nothing, as ARGB1555 for an engine without
 * 4444 (the MGA-2164W): colour widened by replicating its top bit, the
 * alpha bit set from 8 up. Half-Life OpenGL's fences are such images, and
 * drawn from the CPU under a lightmap pass from the engine they came out
 * solid (A8U4I5, 2026-10-19).
 */
static void test_4444_as_1555(void)
{
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_GL_TEXOBJ *object;
    GLuint name = 0u;
    /* 2x2: opaque red, clear blue, opaque white, clear black. */
    static const GLubyte binary[16] = {
        255, 0, 0, 255,  0, 0, 255, 0,  255, 255, 255, 255,  0, 0, 0, 0
    };
    static const GLubyte half[4] = { 255, 255, 255, 136 };
    static const GLubyte opaque[12] = {
        255, 0, 0,  0, 255, 0,  0, 0, 255,  255, 255, 255
    };

    TCHECK(v9x_gl_tex_4444_to_1555(0xFF00u) == 0xFC00u);
    TCHECK(v9x_gl_tex_4444_to_1555(0x0F0Fu) == 0x7C1Fu);
    TCHECK(v9x_gl_tex_4444_to_1555(0xFFFFu) == 0xFFFFu);
    TCHECK(v9x_gl_tex_4444_to_1555(0x0000u) == 0x0000u);
    /* 4 to 5 bits: 4 -> 8, 2 -> 4, 1 -> 2; alpha 8 sets the bit. */
    TCHECK(v9x_gl_tex_4444_to_1555(0x8421u) == 0xA082u);
    TCHECK(v9x_gl_tex_4444_to_1555(0x7FFFu) == 0x7FFFu);

    v9x_gl_state_init(&s);
    v9x_gl_textures_init(&t, test_alloc, test_free);
    v9x_gl_tex_gen(&s, &t, 1, &name);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, name);
    object = v9x_gl_tex_bound_object(&t);
    v9x_gl_pixel_store(&s, &t, V9X_GL_UNPACK_ALIGNMENT, 1);

    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 2, 2, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, binary);
    TCHECK(object->storage_format == V9X_R3D_ABI_FORMAT_ARGB4444);
    TCHECK(v9x_gl_tex_alpha_binary(object) == 1);
    /* Asked again, the same answer from the record. */
    TCHECK(v9x_gl_tex_alpha_binary(object) == 1);

    /* One texel of alpha 136 makes it partial; the revision says so. */
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 1, 1, 1, 1,
                            V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, half);
    TCHECK(v9x_gl_tex_alpha_binary(object) == 0);

    /* Back to all or nothing. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 4, 2, 2, 0,
                        V9X_GL_RGBA, V9X_GL_UNSIGNED_BYTE, binary);
    TCHECK(v9x_gl_tex_alpha_binary(object) == 1);

    /* Not 4444 at all: no. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 2, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, opaque);
    TCHECK(object->storage_format == V9X_R3D_ABI_FORMAT_RGB565);
    TCHECK(v9x_gl_tex_alpha_binary(object) == 0);
}

/*
 * A square-only sampler of at least side_min (the Mach64: 8 to 256) takes
 * a square copy. A wrapped image repeats across it, so with s and t scaled
 * by width/side and height/side it samples the same texels, repeats
 * included; a clamped one keeps its last row and column out to the edge.
 */
static void test_square_copy(void)
{
    static const v9x_u16 image[2][4] = {
        { 0x0001u, 0x0002u, 0x0003u, 0x0004u },
        { 0x0011u, 0x0012u, 0x0013u, 0x0014u } };
    v9x_u16 square[8 * 8];
    v9x_u32 x;
    v9x_u32 y;
    int wrap_ok = 1;
    int clamp_ok = 1;

    TCHECK(v9x_gl_tex_square_side(4ul, 2ul, 1ul, 256ul) == 4ul);
    TCHECK(v9x_gl_tex_square_side(64ul, 32ul, 8ul, 256ul) == 64ul);
    TCHECK(v9x_gl_tex_square_side(2ul, 4ul, 8ul, 256ul) == 8ul);
    TCHECK(v9x_gl_tex_square_side(1ul, 1ul, 8ul, 256ul) == 8ul);
    TCHECK(v9x_gl_tex_square_side(512ul, 16ul, 8ul, 256ul) == 0ul);

    v9x_gl_tex_square_fill(&image[0][0], 8ul, 4ul, 2ul, square, 4ul, 0);
    for (y = 0ul; y < 4ul; ++y) {
        for (x = 0ul; x < 4ul; ++x) {
            if (square[y * 4ul + x] != image[y % 2ul][x]) {
                wrap_ok = 0;
            }
        }
    }
    TCHECK(wrap_ok);

    v9x_gl_tex_square_fill(&image[0][0], 8ul, 4ul, 2ul, square, 8ul, 1);
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            if (square[y * 8ul + x] !=
                image[y < 2ul ? y : 1ul][x < 4ul ? x : 3ul]) {
                clamp_ok = 0;
            }
        }
    }
    TCHECK(clamp_ok);

    /* A 1x1 level (the chain's end) fills the whole square. */
    v9x_gl_tex_square_fill(&image[0][0], 8ul, 1ul, 1ul, square, 2ul, 0);
    TCHECK(square[0] == 0x0001u && square[1] == 0x0001u &&
           square[2] == 0x0001u && square[3] == 0x0001u);
}

/* glGetTexParameter, glGetTexLevelParameter and glGetTexEnv. */
static void test_texture_queries(void)
{
    static const GLubyte rgb[4 * 2 * 3] = { 0 };
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    GLfloat v[4];
    GLfloat colour[4];
    GLuint name;
    int is_colour = -1;

    fresh(&s, &t);
    v9x_gl_tex_gen(&s, &t, 1, &name);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, name);

    /* Parameters: the initial filters and wraps, then set ones; border
     * colour 0,0,0,0 as a colour; priority 1; resident. */
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                                    V9X_GL_TEXTURE_MIN_FILTER, v,
                                    &is_colour) == 1u);
    TCHECK(v[0] == (GLfloat)V9X_GL_NEAREST_MIPMAP_LINEAR && !is_colour);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                                    V9X_GL_TEXTURE_WRAP_T, v,
                                    &is_colour) == 1u &&
           v[0] == (GLfloat)V9X_GL_REPEAT);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_MAG_FILTER,
                         (GLint)V9X_GL_NEAREST);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_2D, V9X_GL_TEXTURE_WRAP_S,
                         (GLint)V9X_GL_CLAMP);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                                    V9X_GL_TEXTURE_MAG_FILTER, v,
                                    &is_colour) == 1u &&
           v[0] == (GLfloat)V9X_GL_NEAREST);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                                    V9X_GL_TEXTURE_WRAP_S, v,
                                    &is_colour) == 1u &&
           v[0] == (GLfloat)V9X_GL_CLAMP);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0x1004u, v,
                                    &is_colour) == 4u);
    TCHECK(is_colour && v[0] == 0.0f && v[3] == 0.0f);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0x8066u, v,
                                    &is_colour) == 1u && v[0] == 1.0f);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0x8067u, v,
                                    &is_colour) == 1u && v[0] == 1.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    /* An empty level: 0 by 0, internal format 1, no bits. */
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x1000u, v) == 1u && v[0] == 0.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x1003u, v) == 1u && v[0] == 1.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x805Cu, v) == 1u && v[0] == 0.0f);

    /* A 4x2 RGB image: its size, its base format, stored 5-6-5. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, 3, 4, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x1000u, v) == 1u && v[0] == 4.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x1001u, v) == 1u && v[0] == 2.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x1003u, v) == 1u &&
           v[0] == (GLfloat)V9X_GL_RGB);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x1005u, v) == 1u && v[0] == 0.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x805Cu, v) == 1u && v[0] == 5.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x805Du, v) == 1u && v[0] == 6.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x805Fu, v) == 1u && v[0] == 0.0f);
    /* RGBA is stored 4-4-4-4; LUMINANCE as 5-6-5 grey, so luminance 5. */
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, V9X_GL_RGBA, 2, 2, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x805Fu, v) == 1u && v[0] == 4.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x805Cu, v) == 1u && v[0] == 4.0f);
    v9x_gl_tex_image_2d(&s, &t, V9X_GL_TEXTURE_2D, 0, V9X_GL_LUMINANCE, 2, 2,
                        0, V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x8060u, v) == 1u && v[0] == 5.0f);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x805Cu, v) == 1u && v[0] == 0.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    /* The environment: MODULATE and black, then what was set. */
    TCHECK(v9x_gl_tex_get_env(&s, &t, V9X_GL_TEXTURE_ENV,
                              V9X_GL_TEXTURE_ENV_MODE, v, &is_colour) == 1u);
    TCHECK(v[0] == (GLfloat)V9X_GL_MODULATE && !is_colour);
    colour[0] = 0.25f;
    colour[1] = 0.5f;
    colour[2] = 0.75f;
    colour[3] = 1.0f;
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_TEXTURE_ENV_COLOR,
                   colour);
    TCHECK(v9x_gl_tex_get_env(&s, &t, V9X_GL_TEXTURE_ENV,
                              V9X_GL_TEXTURE_ENV_COLOR, v, &is_colour) == 4u);
    TCHECK(is_colour && v[0] == 0.25f && v[2] == 0.75f && v[3] == 1.0f);

    /* Errors, each recorded and answering nothing. */
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, 0x0DE0u, V9X_GL_TEXTURE_WRAP_S,
                                    v, &is_colour) == 0u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0x1234u, v,
                                    &is_colour) == 0u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, -1,
                                          0x1000u, v) == 0u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D,
                                          (GLint)V9X_GL_TEXTURE_LEVELS,
                                          0x1000u, v) == 0u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, 0x8063u, 0, 0x1000u,
                                          v) == 0u);   /* PROXY_TEXTURE_1D */
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t, V9X_GL_TEXTURE_2D, 0,
                                          0x1234u, v) == 0u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    TCHECK(v9x_gl_tex_get_env(&s, &t, V9X_GL_TEXTURE_2D,
                              V9X_GL_TEXTURE_ENV_MODE, v, &is_colour) == 0u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    s.in_begin = 1;
    TCHECK(v9x_gl_tex_get_env(&s, &t, V9X_GL_TEXTURE_ENV,
                              V9X_GL_TEXTURE_ENV_MODE, v, &is_colour) == 0u);
    s.in_begin = 0;
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    v9x_gl_textures_release(&t);
}


/* glTexEnvf of one value, then glGetTexEnv's answer for the same name:
 * the value, or -1 when the query answered nothing. */
static GLfloat env_set_get(V9X_GL_STATE *s, V9X_GL_TEXTURES *t, GLenum pname,
                           GLfloat value)
{
    GLfloat out[4];
    int is_colour = -1;

    v9x_gl_tex_env(s, t, V9X_GL_TEXTURE_ENV, pname, &value);
    if (v9x_gl_tex_get_env(s, t, V9X_GL_TEXTURE_ENV, pname, out,
                           &is_colour) != 1u) {
        return -1.0f;
    }
    return out[0];
}

static GLfloat env_get(V9X_GL_STATE *s, V9X_GL_TEXTURES *t, GLenum pname)
{
    GLfloat out[4];
    int is_colour = -1;

    if (v9x_gl_tex_get_env(s, t, V9X_GL_TEXTURE_ENV, pname, out,
                           &is_colour) != 1u || is_colour) {
        return -1.0f;
    }
    return out[0];
}

/*
 * GL_ARB_texture_env_combine and _dot3's state (step 1 of
 * docs\plans\opengl-doom3-arb-path.md): the defaults of the extension's
 * state table, every value each name takes, INVALID_ENUM or INVALID_VALUE
 * for the rest with the state left as it was, one unit's state apart from
 * the other's, and the unit's save and restore keeping it.
 */
static void test_combine_state(void)
{
    static const GLenum rgb_functions[8] = {
        V9X_GL_REPLACE, V9X_GL_MODULATE, V9X_GL_ADD, V9X_GL_ADD_SIGNED_ARB,
        V9X_GL_INTERPOLATE_ARB, V9X_GL_SUBTRACT_ARB, V9X_GL_DOT3_RGB_ARB,
        V9X_GL_DOT3_RGBA_ARB
    };
    static const GLenum sources[4] = {
        V9X_GL_TEXTURE, V9X_GL_CONSTANT_ARB, V9X_GL_PRIMARY_COLOR_ARB,
        V9X_GL_PREVIOUS_ARB
    };
    static const GLenum rgb_operands[4] = {
        V9X_GL_SRC_COLOR, V9X_GL_ONE_MINUS_SRC_COLOR, V9X_GL_SRC_ALPHA,
        V9X_GL_ONE_MINUS_SRC_ALPHA
    };
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    V9X_GL_TEXUNIT_SAVED saved[V9X_GL_TEXTURE_UNITS];
    v9x_u32 saved_active;
    GLfloat value;
    unsigned int i;
    unsigned int arg;

    fresh(&s, &t);

    /* The state table's initial values. */
    TCHECK(env_get(&s, &t, V9X_GL_COMBINE_RGB_ARB) ==
           (GLfloat)V9X_GL_MODULATE);
    TCHECK(env_get(&s, &t, V9X_GL_COMBINE_ALPHA_ARB) ==
           (GLfloat)V9X_GL_MODULATE);
    TCHECK(env_get(&s, &t, V9X_GL_SOURCE0_RGB_ARB) == (GLfloat)V9X_GL_TEXTURE);
    TCHECK(env_get(&s, &t, V9X_GL_SOURCE0_RGB_ARB + 1u) ==
           (GLfloat)V9X_GL_PREVIOUS_ARB);
    TCHECK(env_get(&s, &t, V9X_GL_SOURCE0_RGB_ARB + 2u) ==
           (GLfloat)V9X_GL_CONSTANT_ARB);
    TCHECK(env_get(&s, &t, V9X_GL_SOURCE0_ALPHA_ARB) ==
           (GLfloat)V9X_GL_TEXTURE);
    TCHECK(env_get(&s, &t, V9X_GL_SOURCE0_ALPHA_ARB + 1u) ==
           (GLfloat)V9X_GL_PREVIOUS_ARB);
    TCHECK(env_get(&s, &t, V9X_GL_SOURCE0_ALPHA_ARB + 2u) ==
           (GLfloat)V9X_GL_CONSTANT_ARB);
    TCHECK(env_get(&s, &t, V9X_GL_OPERAND0_RGB_ARB) ==
           (GLfloat)V9X_GL_SRC_COLOR);
    TCHECK(env_get(&s, &t, V9X_GL_OPERAND0_RGB_ARB + 1u) ==
           (GLfloat)V9X_GL_SRC_COLOR);
    TCHECK(env_get(&s, &t, V9X_GL_OPERAND0_RGB_ARB + 2u) ==
           (GLfloat)V9X_GL_SRC_ALPHA);
    for (arg = 0u; arg < V9X_GL_COMBINE_ARGS; ++arg) {
        TCHECK(env_get(&s, &t, V9X_GL_OPERAND0_ALPHA_ARB + arg) ==
               (GLfloat)V9X_GL_SRC_ALPHA);
    }
    TCHECK(env_get(&s, &t, V9X_GL_RGB_SCALE_ARB) == 1.0f);
    TCHECK(env_get(&s, &t, V9X_GL_ALPHA_SCALE) == 1.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    /* COMBINE is an environment mode. */
    TCHECK(env_set_get(&s, &t, V9X_GL_TEXTURE_ENV_MODE,
                       (GLfloat)V9X_GL_COMBINE_ARB) ==
           (GLfloat)V9X_GL_COMBINE_ARB);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    /* Every function COMBINE_RGB takes, the two DOT3 ones included; the
     * alpha takes all but those two. */
    for (i = 0u; i < 8u; ++i) {
        TCHECK(env_set_get(&s, &t, V9X_GL_COMBINE_RGB_ARB,
                           (GLfloat)rgb_functions[i]) ==
               (GLfloat)rgb_functions[i]);
        TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    }
    for (i = 0u; i < 6u; ++i) {
        TCHECK(env_set_get(&s, &t, V9X_GL_COMBINE_ALPHA_ARB,
                           (GLfloat)rgb_functions[i]) ==
               (GLfloat)rgb_functions[i]);
        TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    }
    TCHECK(env_set_get(&s, &t, V9X_GL_COMBINE_ALPHA_ARB,
                       (GLfloat)V9X_GL_DOT3_RGB_ARB) ==
           (GLfloat)V9X_GL_SUBTRACT_ARB);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    TCHECK(env_set_get(&s, &t, V9X_GL_COMBINE_RGB_ARB,
                       (GLfloat)V9X_GL_DECAL) ==
           (GLfloat)V9X_GL_DOT3_RGBA_ARB);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);

    /* Sources: four for each of the six names. */
    for (arg = 0u; arg < V9X_GL_COMBINE_ARGS; ++arg) {
        for (i = 0u; i < 4u; ++i) {
            TCHECK(env_set_get(&s, &t, V9X_GL_SOURCE0_RGB_ARB + arg,
                               (GLfloat)sources[i]) == (GLfloat)sources[i]);
            TCHECK(env_set_get(&s, &t, V9X_GL_SOURCE0_ALPHA_ARB + arg,
                               (GLfloat)sources[i]) == (GLfloat)sources[i]);
        }
        TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
        TCHECK(env_set_get(&s, &t, V9X_GL_SOURCE0_RGB_ARB + arg,
                           (GLfloat)V9X_GL_TEXTURE0_ARB) ==
               (GLfloat)V9X_GL_PREVIOUS_ARB);
        TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    }

    /* Operands: the four for RGB, the two alpha ones for alpha. */
    for (arg = 0u; arg < V9X_GL_COMBINE_ARGS; ++arg) {
        for (i = 0u; i < 4u; ++i) {
            TCHECK(env_set_get(&s, &t, V9X_GL_OPERAND0_RGB_ARB + arg,
                               (GLfloat)rgb_operands[i]) ==
                   (GLfloat)rgb_operands[i]);
        }
        for (i = 2u; i < 4u; ++i) {
            TCHECK(env_set_get(&s, &t, V9X_GL_OPERAND0_ALPHA_ARB + arg,
                               (GLfloat)rgb_operands[i]) ==
                   (GLfloat)rgb_operands[i]);
        }
        TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
        TCHECK(env_set_get(&s, &t, V9X_GL_OPERAND0_ALPHA_ARB + arg,
                           (GLfloat)V9X_GL_SRC_COLOR) ==
               (GLfloat)V9X_GL_ONE_MINUS_SRC_ALPHA);
        TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    }

    /* Scales: 1, 2 and 4, and INVALID_VALUE for any other number. */
    TCHECK(env_set_get(&s, &t, V9X_GL_RGB_SCALE_ARB, 2.0f) == 2.0f);
    TCHECK(env_set_get(&s, &t, V9X_GL_ALPHA_SCALE, 4.0f) == 4.0f);
    TCHECK(env_set_get(&s, &t, V9X_GL_RGB_SCALE_ARB, 1.0f) == 1.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    TCHECK(env_set_get(&s, &t, V9X_GL_RGB_SCALE_ARB, 3.0f) == 1.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    TCHECK(env_set_get(&s, &t, V9X_GL_ALPHA_SCALE, 0.5f) == 4.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);

    /* Unit 1's combiner is its own, at the defaults still. */
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE1_ARB);
    TCHECK(env_get(&s, &t, V9X_GL_RGB_SCALE_ARB) == 1.0f);
    TCHECK(env_get(&s, &t, V9X_GL_ALPHA_SCALE) == 1.0f);
    TCHECK(env_get(&s, &t, V9X_GL_COMBINE_RGB_ARB) ==
           (GLfloat)V9X_GL_MODULATE);
    TCHECK(env_set_get(&s, &t, V9X_GL_COMBINE_RGB_ARB,
                       (GLfloat)V9X_GL_DOT3_RGB_ARB) ==
           (GLfloat)V9X_GL_DOT3_RGB_ARB);
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE0_ARB);
    TCHECK(env_get(&s, &t, V9X_GL_COMBINE_RGB_ARB) ==
           (GLfloat)V9X_GL_DOT3_RGBA_ARB);

    /* The unit's save keeps the combiner; a restore brings it back. */
    v9x_gl_tex_save_units(&t, saved, &saved_active);
    value = (GLfloat)V9X_GL_REPLACE;
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_COMBINE_RGB_ARB, &value);
    value = 2.0f;
    v9x_gl_tex_env(&s, &t, V9X_GL_TEXTURE_ENV, V9X_GL_ALPHA_SCALE, &value);
    TCHECK(v9x_gl_tex_restore_units(&t, saved, saved_active) == 1);
    TCHECK(env_get(&s, &t, V9X_GL_COMBINE_RGB_ARB) ==
           (GLfloat)V9X_GL_DOT3_RGBA_ARB);
    TCHECK(env_get(&s, &t, V9X_GL_ALPHA_SCALE) == 4.0f);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    v9x_gl_textures_release(&t);
}

/* Uploads a size x size RGB image filled with `value` to `target`. */
static void cube_face(V9X_GL_STATE *s, V9X_GL_TEXTURES *t, GLenum target,
                      GLint level, GLsizei width, GLsizei height,
                      GLubyte value)
{
    static GLubyte rgb[8u * 8u * 3u];
    unsigned int i;

    for (i = 0u; i < sizeof(rgb); ++i) {
        rgb[i] = value;
    }
    v9x_gl_tex_image_2d(s, t, target, level, V9X_GL_RGB, width, height, 0,
                        V9X_GL_RGB, V9X_GL_UNSIGNED_BYTE, rgb);
}

/*
 * GL_ARB_texture_cube_map's objects (step 1 of
 * docs\plans\opengl-doom3-arb-path.md): a binding of its own per unit,
 * six face targets for images, CUBE_MAP for parameters, cube completeness,
 * the object's target fixed at its first binding, a default cube object
 * apart from the 2D one, deletion and the unit's enable.
 */
static void test_cube_maps(void)
{
    static const GLubyte one[3] = { 255u, 255u, 255u };
    V9X_GL_STATE s;
    V9X_GL_TEXTURES t;
    GLuint names[2];
    GLfloat out[4];
    GLboolean enabled = 0;
    const V9X_GL_TEXLEVEL *face;
    unsigned int f;
    int is_colour = 0;

    outstanding = 0l;
    fresh(&s, &t);
    v9x_gl_tex_gen(&s, &t, 2, names);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB, names[0]);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    TCHECK(t.units[0].bound_cube == names[0] && t.units[0].bound == 0u);
    TCHECK(v9x_gl_tex_bound_cube(&t)->target == V9X_GL_TEXTURE_CUBE_MAP_ARB);

    /* Five faces: not yet complete. A sixth: complete, one level. */
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB,
                         V9X_GL_TEXTURE_MIN_FILTER, (GLint)V9X_GL_LINEAR);
    for (f = 0u; f < 5u; ++f) {
        cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB + f, 0, 4,
                  4, (GLubyte)(f * 40u));
    }
    TCHECK(v9x_gl_tex_cube_complete(v9x_gl_tex_bound_cube(&t)) == 0ul);
    cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_ARB, 0, 4, 4, 200u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    TCHECK(v9x_gl_tex_cube_complete(v9x_gl_tex_bound_cube(&t)) == 1ul);
    face = v9x_gl_tex_face_level(v9x_gl_tex_bound_cube(&t), 5ul, 0ul);
    TCHECK(face != 0 && face->width == 4ul && face->texels != 0);
    /* Each face keeps its own image: -Z is 200, +X 0. */
    TCHECK(face != 0 && face->texels[0] != v9x_gl_tex_face_level(
                            v9x_gl_tex_bound_cube(&t), 0ul, 0ul)->texels[0]);

    /* A face of another size breaks completeness; so does a missing
     * mipmap level once the filter wants them. */
    cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB + 2u, 0, 8, 8,
              7u);
    TCHECK(v9x_gl_tex_cube_complete(v9x_gl_tex_bound_cube(&t)) == 0ul);
    cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB + 2u, 0, 4, 4,
              7u);
    TCHECK(v9x_gl_tex_cube_complete(v9x_gl_tex_bound_cube(&t)) == 1ul);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB,
                         V9X_GL_TEXTURE_MIN_FILTER,
                         (GLint)V9X_GL_LINEAR_MIPMAP_LINEAR);
    TCHECK(v9x_gl_tex_cube_complete(v9x_gl_tex_bound_cube(&t)) == 0ul);
    for (f = 0u; f < V9X_GL_CUBE_FACES; ++f) {
        cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB + f, 1, 2,
                  2, 1u);
        cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB + f, 2, 1,
                  1, 1u);
    }
    TCHECK(v9x_gl_tex_cube_complete(v9x_gl_tex_bound_cube(&t)) == 3ul);

    /* The parameter went to the cube object, not to the 2D default. */
    TCHECK(t.default_object.min_filter == V9X_GL_NEAREST_MIPMAP_LINEAR);
    TCHECK(v9x_gl_tex_get_parameter(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB,
                                    V9X_GL_TEXTURE_MIN_FILTER, out,
                                    &is_colour) == 1u &&
           out[0] == (GLfloat)V9X_GL_LINEAR_MIPMAP_LINEAR);

    /* Level queries take a face; sub-images write one face. */
    TCHECK(v9x_gl_tex_get_level_parameter(&s, &t,
                                          V9X_GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_ARB,
                                          1, 0x1000u, out) == 1u &&
           out[0] == 2.0f);
    v9x_gl_tex_sub_image_2d(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB +
                                        1u, 2, 0, 0, 1, 1, V9X_GL_RGB,
                            V9X_GL_UNSIGNED_BYTE, one);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    TCHECK(v9x_gl_tex_face_level(v9x_gl_tex_bound_cube(&t), 1ul, 2ul)
               ->texels[0] == 0xFFFFu);
    TCHECK(v9x_gl_tex_face_level(v9x_gl_tex_bound_cube(&t), 0ul, 2ul)
               ->texels[0] != 0xFFFFu);

    /* Errors: CUBE_MAP is no image target and a face no parameter one; a
     * face must be square; a name keeps the target it was first bound
     * to. */
    cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB, 0, 4, 4, 1u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    v9x_gl_tex_parameter(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB,
                         V9X_GL_TEXTURE_MIN_FILTER, (GLint)V9X_GL_LINEAR);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_ENUM);
    cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB, 0, 4, 2, 1u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_VALUE);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, names[0]);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    TCHECK(t.units[0].bound == 0u);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_2D, names[1]);
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB, names[1]);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_INVALID_OPERATION);
    TCHECK(t.units[0].bound_cube == names[0]);

    /* Name 0: a default cube apart from the default 2D texture. */
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB, 0u);
    cube_face(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB, 0, 2, 2, 9u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);
    TCHECK(t.default_cube_object.levels[0].width == 2ul);
    TCHECK(t.default_object.levels[0].texels == 0);

    /* Texgen enables: unit 0's are the state's capabilities (left to the
     * state), unit 1's are its own, S to Q as bits 0-3. */
    TCHECK(v9x_gl_tex_enable_selected(&t, 0x0C60u, 1) == 0);
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE1_ARB);
    TCHECK(v9x_gl_tex_enable_selected(&t, 0x0C60u, 1) == 1);
    TCHECK(v9x_gl_tex_enable_selected(&t, 0x0C63u, 1) == 1);
    TCHECK(t.units[1].gen_enabled == 9ul);
    TCHECK(v9x_gl_tex_is_enabled_selected(&t, 0x0C63u, &enabled) == 1 &&
           enabled);
    TCHECK(v9x_gl_tex_enable_selected(&t, 0x0C60u, 0) == 1);
    TCHECK(t.units[1].gen_enabled == 8ul && t.units[0].gen_enabled == 0ul);
    v9x_gl_tex_active(&s, &t, V9X_GL_TEXTURE0_ARB);

    /* The enable is the unit's, on unit 0 as on unit 1. */
    TCHECK(v9x_gl_tex_enable_selected(&t, V9X_GL_TEXTURE_CUBE_MAP_ARB, 1) ==
           1);
    TCHECK(v9x_gl_tex_is_enabled_selected(&t, V9X_GL_TEXTURE_CUBE_MAP_ARB,
                                          &enabled) == 1 && enabled);
    TCHECK(t.units[0].cube_enabled && !t.units[1].cube_enabled);

    /* Deleting a bound cube reverts the unit to the default cube. */
    v9x_gl_tex_bind(&s, &t, V9X_GL_TEXTURE_CUBE_MAP_ARB, names[0]);
    v9x_gl_tex_delete(&s, &t, 1, &names[0]);
    TCHECK(t.units[0].bound_cube == 0u);
    TCHECK(v9x_gl_state_get_error(&s) == V9X_GL_NO_ERROR);

    v9x_gl_textures_release(&t);
    TCHECK(outstanding == 0l);
}

unsigned int v9x_run_gl_texture_tests(void)
{
    gl_texture_failures = 0u;
    outstanding = 0l;
    test_texture_queries();
    test_combine_state();
    test_cube_maps();
    test_names_and_binding();
    test_uploads();
    test_unsigned_short_uploads();
    test_packed_pixel_uploads();
    test_bgra_and_reversed_uploads();
    test_proxy_texture();
    test_completeness_and_describe();
    test_max_level();
    test_fit_to_size_max();
    test_1024_and_cpu_fit();
    test_large_textures();
    test_row_conversion();
    test_lookup_after_reuse_and_growth();
    test_environment_table();
    test_sgis_units();
    test_dirty_rectangles();
    test_hardware_copy_bookkeeping();
    test_replace_as_modulate();
    test_retarget_to_1555();
    test_4444_as_1555();
    test_square_copy();
    if (gl_texture_failures == 0u) {
        printf("PASS: OpenGL texture objects and images\n");
    }
    return gl_texture_failures;
}
