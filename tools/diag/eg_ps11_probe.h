/*
 * V9XEG3D /ps11:N's draw and its judge: step 3 of
 * docs\plans\ati-terascale-ps11.md. Pixel shader 1.1 program N, translated
 * by ts_ps11.c and encoded by eg_shader.c, drawn as one rectangle, and
 * every pixel judged against the reference interpreter (d3d_ps11_ref.c)
 * given the same inputs and nearest samples of the same texels.
 *
 * Included by tools\diag\evergreen_3d_win32.c, which draws it on the card,
 * and by tests\host\test_eg_ps11_draw.c, which runs the same bytes through
 * the host's model of the chip first. No I/O and no Windows types here, and
 * nothing that needs a C runtime.
 *
 * Programs 0 to 5, their planes, texels and tolerances are V9XSICP
 * /ps11:0-5's (tools\diag\si_cp_win32.c), which the GT218's and the Oland's
 * probes ran before: 0 Arith (every arithmetic instruction and source
 * modifier, shifts, saturation, co-issue, cnd and a def), 1 FourTex, 2 Kill
 * (texkill over part of the rectangle), 3 Bem (a dependent read through
 * stage 1's bump matrix), 4 Cnd (a select either way), 5 Fog. Program 6,
 * Largest, is this chip's own: tex, three projected texbeml and eight lrp,
 * fogged - the most clauses and words a 1.1 program was found to need. It
 * takes 18 registers and the most any took is 21, with cube maps, which
 * nothing here binds yet (tests\host\test_ts_ps11.c). So its registers
 * after the inputs are moved up by three: the draw allocates 21 and uses
 * the last.
 *
 * The draw: eg_shader.h's wide VS over six 112-byte vertices, two triangles
 * (8, 4)-(56, 44), w 1, the six parameters planes over the rectangle; four
 * 8x8 A8R8G8B8 textures, nearest, clamped; into 64x48 of A8R8G8B8 or
 * R5G6B5, the guard everywhere first.
 *
 * A judged pixel must be within two steps a channel at 8 bits (alpha too)
 * and one at 5 or 6. A sample within V9X_EGP_MARGIN of a texel edge, or a
 * kill coordinate within V9X_EGP_KILL_MARGIN of zero, leaves the pixel
 * unjudged; a killed pixel must still be the guard, and so must everything
 * outside the rectangle.
 */
#ifndef V9X_EG_PS11_PROBE_H
#define V9X_EG_PS11_PROBE_H

#include "velocity9x/eg_3d.h"
#include "velocity9x/eg_shader.h"
#include "velocity9x/ps11.h"
#include "velocity9x/ts_ps11.h"

#define V9X_EGP_VARIANTS       7ul
/* Not one of /ps11:N's: tex t0; mov r0, t0, for /bcmap, which nothing here
 * judges. */
#define V9X_EGP_BCMAP          7ul
/* Stages whose texture is a cube, for v9x_egp_prepare: /bcface's. */
static v9x_u32 v9x_egp_cubes;
#define V9X_EGP_FOG_PROGRAM    5ul
#define V9X_EGP_LARGEST        6ul
#define V9X_EGP_LARGEST_MOVE   3ul          /* registers, 18 to 21 */

/* Where each part goes in the probe's 64 KiB window. */
#define V9X_EGP_VS             0x5000ul
#define V9X_EGP_PS             0x5100ul     /* up to 6000h */
#define V9X_EGP_TABLE          0x6000ul
#define V9X_EGP_VERTICES       0x6100ul
#define V9X_EGP_TEXTURES       0x6800ul
#define V9X_EGP_TEXTURE_STEP   0x0200ul
#define V9X_EGP_TARGET         0x8000ul

#define V9X_EGP_PITCH          64ul
#define V9X_EGP_HEIGHT         48ul
#define V9X_EGP_X0             8ul
#define V9X_EGP_Y0             4ul
#define V9X_EGP_X1             56ul
#define V9X_EGP_Y1             44ul
#define V9X_EGP_SIDE           8ul
#define V9X_EGP_TEXTURE_PITCH  16ul         /* 64 bytes, the least a row is */
#define V9X_EGP_TEXTURE_DWORDS (V9X_EGP_TEXTURE_PITCH * V9X_EGP_SIDE)
#define V9X_EGP_STAGES         4ul
#define V9X_EGP_VERTEX_COUNT   6ul
#define V9X_EGP_VERTEX_FLOATS  28ul
#define V9X_EGP_PS_MAX         960ul        /* V9X_EGP_PS to _TABLE */
#define V9X_EGP_MARGIN         0.05f
#define V9X_EGP_KILL_MARGIN    0.01f
#define V9X_EGP_GUARD          0x5a5a5a5aul
#define V9X_EGP_GUARD16        0x5a5aul
#define V9X_EGP_TARGET_DWORDS  (V9X_EGP_PITCH * V9X_EGP_HEIGHT)
/* The guard filled and read back: the 32 bpp target and 1 KB after it. */
#define V9X_EGP_READBACK_DWORDS (V9X_EGP_TARGET_DWORDS + 256ul)

/* Shader tokens, as test_d3d_ps11.c builds them. */
#define V9X_PT_VER(minor)    (0xffff0100ul | (minor))
#define V9X_PT_END           0x0000fffful
#define V9X_PT_COISSUE       0x40000000ul
#define V9X_PT_DST(file, reg, mask, mod, shift) \
    (0x80000000ul | ((v9x_u32)(file) << 28) | ((v9x_u32)(shift) << 24) | \
     ((v9x_u32)(mod) << 20) | ((v9x_u32)(mask) << 16) | (v9x_u32)(reg))
#define V9X_PT_SRC(file, reg, swizzle, mod) \
    (0x80000000ul | ((v9x_u32)(file) << 28) | ((v9x_u32)(mod) << 24) | \
     ((v9x_u32)(swizzle) << 16) | (v9x_u32)(reg))
#define V9X_PT_R  0ul
#define V9X_PT_V  1ul
#define V9X_PT_C  2ul
#define V9X_PT_T  3ul
#define V9X_PT_XYZW 0xe4ul
#define V9X_PT_AAAA 0xfful
#define V9X_PT_OP_MOV  1ul
#define V9X_PT_OP_ADD  2ul
#define V9X_PT_OP_SUB  3ul
#define V9X_PT_OP_MAD  4ul
#define V9X_PT_OP_MUL  5ul
#define V9X_PT_OP_DP3  8ul
#define V9X_PT_OP_LRP  18ul
#define V9X_PT_OP_CND  80ul
#define V9X_PT_OP_DEF  81ul
#define V9X_PT_OP_TEXKILL 65ul
#define V9X_PT_OP_TEX     66ul
#define V9X_PT_OP_TEXBEM  67ul
#define V9X_PT_OP_TEXBEML 68ul
#define V9X_PT_TO_R(n, mask) V9X_PT_DST(V9X_PT_R, n, mask, 0ul, 0ul)
#define V9X_PT_TO_T(n)       V9X_PT_DST(V9X_PT_T, n, 0xful, 0ul, 0ul)
#define V9X_PT_SRC_PLAIN(file, n) V9X_PT_SRC(file, n, V9X_PT_XYZW, 0ul)
/* Largest's: texbeml tN, t0_bx2, and lrp_x2 rD, tT_bx2, 1 - bias, 1 - c. */
#define V9X_PT_BEML(n) \
    V9X_PT_OP_TEXBEML, V9X_PT_TO_T(n), \
    V9X_PT_SRC(V9X_PT_T, 0ul, V9X_PT_XYZW, V9X_PS11_SRC_SIGN)
#define V9X_PT_BIG_LRP(d, t, v, c) \
    V9X_PT_OP_LRP, V9X_PT_DST(V9X_PT_R, d, 0xful, 0ul, 1ul), \
    V9X_PT_SRC(V9X_PT_T, t, V9X_PT_XYZW, V9X_PS11_SRC_SIGN), \
    V9X_PT_SRC(V9X_PT_V, v, V9X_PT_XYZW, V9X_PS11_SRC_BIASNEG), \
    V9X_PT_SRC(V9X_PT_C, c, V9X_PT_XYZW, V9X_PS11_SRC_COMP)

struct v9x_egp_program {
    const char *name;
    v9x_u32 tokens[64];
};

static const struct v9x_egp_program v9x_egp_programs[V9X_EGP_VARIANTS + 1ul] = {
    { "Arith", {
        V9X_PT_VER(1ul),
        V9X_PT_OP_DEF, V9X_PT_DST(V9X_PT_C, 1ul, 0xful, 0ul, 0ul),
        0x3f400000ul, 0xbf000000ul, 0x3e800000ul, 0x3fc00000ul,
        V9X_PT_OP_MOV, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_V, 0ul),
        V9X_PT_OP_MAD, V9X_PT_DST(V9X_PT_R, 1ul, 0xful, 1ul, 1ul),
        V9X_PT_SRC(V9X_PT_C, 1ul, V9X_PT_XYZW, 4ul),
        V9X_PT_SRC(V9X_PT_V, 1ul, V9X_PT_XYZW, 6ul),
        V9X_PT_SRC(V9X_PT_R, 0ul, V9X_PT_AAAA, 1ul),
        V9X_PT_OP_DP3, V9X_PT_DST(V9X_PT_R, 0ul, 0x7ul, 0ul, 15ul),
        V9X_PT_SRC(V9X_PT_R, 1ul, V9X_PT_XYZW, 2ul),
        V9X_PT_SRC(V9X_PT_C, 2ul, V9X_PT_XYZW, 3ul),
        V9X_PT_OP_LRP | V9X_PT_COISSUE, V9X_PT_TO_R(0ul, 0x8ul),
        V9X_PT_SRC_PLAIN(V9X_PT_V, 0ul), V9X_PT_SRC_PLAIN(V9X_PT_R, 1ul),
        V9X_PT_SRC_PLAIN(V9X_PT_C, 2ul),
        V9X_PT_OP_CND, V9X_PT_TO_R(1ul, 0xful),
        V9X_PT_SRC(V9X_PT_R, 0ul, V9X_PT_AAAA, 0ul),
        V9X_PT_SRC_PLAIN(V9X_PT_R, 0ul),
        V9X_PT_SRC(V9X_PT_V, 1ul, V9X_PT_XYZW, 5ul),
        V9X_PT_OP_ADD, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_R, 1ul),
        V9X_PT_SRC(V9X_PT_C, 3ul, V9X_PT_XYZW, 1ul),
        V9X_PT_OP_SUB, V9X_PT_TO_R(0ul, 0x7ul),
        V9X_PT_SRC_PLAIN(V9X_PT_R, 0ul), V9X_PT_SRC_PLAIN(V9X_PT_C, 1ul),
        V9X_PT_OP_MUL, V9X_PT_DST(V9X_PT_R, 0ul, 0xful, 0ul, 2ul),
        V9X_PT_SRC_PLAIN(V9X_PT_R, 0ul), V9X_PT_SRC_PLAIN(V9X_PT_V, 0ul),
        V9X_PT_END } },
    /* tex t0-t3; mul r1, t0, t1; mul r0, t2, t3; lrp r0, c0, r1, r0. */
    { "FourTex", {
        V9X_PT_VER(1ul),
        V9X_PT_OP_TEX, V9X_PT_TO_T(0ul), V9X_PT_OP_TEX, V9X_PT_TO_T(1ul),
        V9X_PT_OP_TEX, V9X_PT_TO_T(2ul), V9X_PT_OP_TEX, V9X_PT_TO_T(3ul),
        V9X_PT_OP_MUL, V9X_PT_TO_R(1ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_T, 0ul), V9X_PT_SRC_PLAIN(V9X_PT_T, 1ul),
        V9X_PT_OP_MUL, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_T, 2ul), V9X_PT_SRC_PLAIN(V9X_PT_T, 3ul),
        V9X_PT_OP_LRP, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_C, 0ul), V9X_PT_SRC_PLAIN(V9X_PT_R, 1ul),
        V9X_PT_SRC_PLAIN(V9X_PT_R, 0ul),
        V9X_PT_END } },
    /* tex t0; texkill t1; mov r0, t0. */
    { "Kill", {
        V9X_PT_VER(0ul),
        V9X_PT_OP_TEX, V9X_PT_TO_T(0ul), V9X_PT_OP_TEXKILL, V9X_PT_TO_T(1ul),
        V9X_PT_OP_MOV, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_T, 0ul),
        V9X_PT_END } },
    /* tex t0; texbem t1, t0; mov r0, t1. */
    { "Bem", {
        V9X_PT_VER(1ul),
        V9X_PT_OP_TEX, V9X_PT_TO_T(0ul),
        V9X_PT_OP_TEXBEM, V9X_PT_TO_T(1ul), V9X_PT_SRC_PLAIN(V9X_PT_T, 0ul),
        V9X_PT_OP_MOV, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_T, 1ul),
        V9X_PT_END } },
    /* add r0.a, v0.a, v1.a; cnd r0, r0.a, c0, v1. */
    { "Cnd", {
        V9X_PT_VER(1ul),
        V9X_PT_OP_ADD, V9X_PT_TO_R(0ul, 0x8ul),
        V9X_PT_SRC(V9X_PT_V, 0ul, V9X_PT_AAAA, 0ul),
        V9X_PT_SRC(V9X_PT_V, 1ul, V9X_PT_AAAA, 0ul),
        V9X_PT_OP_CND, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC(V9X_PT_R, 0ul, V9X_PT_AAAA, 0ul),
        V9X_PT_SRC_PLAIN(V9X_PT_C, 0ul), V9X_PT_SRC_PLAIN(V9X_PT_V, 1ul),
        V9X_PT_END } },
    /* tex t0; mad r0, c2, c5, t0; add r0.rgb, r0, c5_bx2; fogged. */
    { "Fog", {
        V9X_PT_VER(1ul),
        V9X_PT_OP_TEX, V9X_PT_TO_T(0ul),
        V9X_PT_OP_MAD, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_C, 2ul), V9X_PT_SRC_PLAIN(V9X_PT_C, 5ul),
        V9X_PT_SRC_PLAIN(V9X_PT_T, 0ul),
        V9X_PT_OP_ADD, V9X_PT_TO_R(0ul, 0x7ul),
        V9X_PT_SRC_PLAIN(V9X_PT_R, 0ul),
        V9X_PT_SRC(V9X_PT_C, 5ul, V9X_PT_XYZW, 4ul),
        V9X_PT_END } },
    /* tex t0; texbeml t1-t3, t0_bx2, all four stages projected; then eight
     * lrp_x2, each source needing a step of its own; fogged. */
    { "Largest", {
        V9X_PT_VER(1ul),
        V9X_PT_OP_TEX, V9X_PT_TO_T(0ul),
        V9X_PT_BEML(1ul), V9X_PT_BEML(2ul), V9X_PT_BEML(3ul),
        V9X_PT_BIG_LRP(0ul, 0ul, 0ul, 0ul), V9X_PT_BIG_LRP(1ul, 1ul, 1ul, 1ul),
        V9X_PT_BIG_LRP(0ul, 2ul, 0ul, 2ul), V9X_PT_BIG_LRP(1ul, 3ul, 1ul, 3ul),
        V9X_PT_BIG_LRP(0ul, 0ul, 0ul, 4ul), V9X_PT_BIG_LRP(1ul, 1ul, 1ul, 5ul),
        V9X_PT_BIG_LRP(0ul, 2ul, 0ul, 6ul), V9X_PT_BIG_LRP(1ul, 3ul, 1ul, 7ul),
        V9X_PT_END } },
    { "BcMap", {
        V9X_PT_VER(1ul),
        V9X_PT_OP_TEX, V9X_PT_TO_T(0ul),
        V9X_PT_OP_MOV, V9X_PT_TO_R(0ul, 0xful),
        V9X_PT_SRC_PLAIN(V9X_PT_T, 0ul),
        V9X_PT_END } }
};

/* The fog colour, r g b, for the programs that are fogged. */
static const float v9x_egp_fog_rgb[3] = { 0.25f, 0.5f, 1.0f };

/* What v9x_egp_prepare makes, ready for the window. */
static V9X_PS11_PROGRAM v9x_egp_program;
static V9X_PS11_ENV v9x_egp_env;
static struct v9x_ts_program v9x_egp_list;
static v9x_u32 v9x_egp_vs[V9X_EG_SHADER_DWORDS_MAX];
static v9x_u32 v9x_egp_vs_dwords;
static v9x_u32 v9x_egp_ps[V9X_EGP_PS_MAX];
static v9x_u32 v9x_egp_ps_dwords;
static v9x_u32 v9x_egp_table[V9X_TS_PS11_TABLE_DWORDS];
static v9x_u32 v9x_egp_vertices[V9X_EGP_VERTEX_COUNT * V9X_EGP_VERTEX_FLOATS];
static v9x_u32 v9x_egp_texels[V9X_EGP_STAGES * V9X_EGP_TEXTURE_DWORDS];

struct v9x_egp_verdict {
    v9x_u32 judged;
    v9x_u32 bad;
    v9x_u32 unjudged;
    v9x_u32 killed;
    v9x_u32 outside_bad;
    v9x_u32 worst_step;
    v9x_u32 first_bad;          /* its index, all ones for none */
    v9x_u32 first_bad_pixel;
    v9x_u32 first_bad_expected;
};

#ifdef __WATCOMC__
/* Float to long by fistp, rounding to nearest: a cast would call Watcom's
 * __CHP, from the C runtime the probe does not link. */
static long v9x_egp_long(float value);
#pragma aux v9x_egp_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_egp_long(float value)
{
    return (long)(value < 0.0f ? value - 0.5f : value + 0.5f);
}
#endif

static v9x_u32 v9x_egp_bits(float value)
{
    union {
        float f;
        v9x_u32 u;
    } convert;

    convert.f = value;
    return convert.u;
}

static int v9x_egp_fogged(v9x_u32 variant)
{
    return variant == V9X_EGP_FOG_PROGRAM || variant == V9X_EGP_LARGEST;
}

/* Stage N's texel (x, y), A8R8G8B8. */
static v9x_u32 v9x_egp_texel(v9x_u32 stage, v9x_u32 x, v9x_u32 y)
{
    v9x_u32 a;
    v9x_u32 r;
    v9x_u32 g;
    v9x_u32 b;

    if (stage == 0ul) {
        a = 0xfful - x * 8ul;
        r = 0x58ul + x * 12ul;
        g = 0x58ul + y * 12ul;
        b = 0xe0ul - (x + y) * 4ul;
    } else if (stage == 1ul) {
        a = 0x90ul + y * 8ul;
        r = x * 32ul + 16ul;
        g = 0xfful - y * 32ul;
        b = 0x40ul + ((x + y) & 1ul) * 0x80ul;
    } else if (stage == 2ul) {
        a = 0x70ul + x * 16ul;
        r = 0x20ul + y * 28ul;
        g = 0x30ul + x * 20ul;
        b = 0xc0ul - y * 16ul;
    } else {
        a = 0xd0ul - (x + y) * 4ul;
        r = 0xf0ul - x * 16ul;
        g = 0x10ul + x * y * 3ul;
        b = y * 32ul + 8ul;
    }
    return (a << 24) | (r << 16) | (g << 8) | b;
}

/* Parameter a's component c as a plane over the rectangle: colours in
 * [0, 1], coordinate x and y a little past [0, 1], set 1's x from below
 * zero so Kill kills part of it, z positive, and w 1 but for Largest, whose
 * stages divide by it. */
static float v9x_egp_plane(v9x_u32 variant, v9x_u32 a, v9x_u32 c, float fx,
                           float fy)
{
    float p;
    float q;
    float r;

    if (a < 2ul) {
        p = 0.05f + 0.1f * (float)(long)c + 0.05f * (float)(long)a;
        q = 0.4f - 0.05f * (float)(long)c;
        r = 0.2f + 0.1f * (float)(long)a;
    } else if (c == 0ul) {
        p = a == 3ul ? -0.3f : -0.05f + 0.02f * (float)(long)a;
        q = 1.15f;
        r = 0.1f;
    } else if (c == 1ul) {
        p = -0.04f;
        q = 0.08f;
        r = 1.1f - 0.03f * (float)(long)a;
    } else if (c == 2ul) {
        p = 0.3f;
        q = -0.2f;
        r = 0.25f;
    } else {
        p = 1.0f;
        q = variant == V9X_EGP_LARGEST ? 0.25f : 0.0f;
        r = variant == V9X_EGP_LARGEST ? 0.125f : 0.0f;
    }
    return p + q * fx + r * fy;
}

static void v9x_egp_make_env(v9x_u32 variant, V9X_PS11_ENV *env)
{
    unsigned char *bytes = (unsigned char *)env;
    v9x_u32 k;

    for (k = 0ul; k < sizeof(*env); ++k) {
        bytes[k] = 0u;
    }
    for (k = 0ul; k < 8ul; ++k) {
        env->c[k][0] = 0.1f * (float)(long)k - 0.3f;
        env->c[k][1] = 1.5f - 0.2f * (float)(long)k;
        env->c[k][2] = -1.25f + 0.25f * (float)(long)k;
        env->c[k][3] = 0.45f;
    }
    if (variant == 1ul) {
        env->c[0][0] = 0.25f;
        env->c[0][1] = 0.5f;
        env->c[0][2] = 0.75f;
        env->c[0][3] = 0.6f;
    }
    for (k = 1ul; k < V9X_EGP_STAGES; ++k) {
        env->bump[k][0] = 0.25f;
        env->bump[k][1] = -0.1f;
        env->bump[k][2] = 0.05f;
        env->bump[k][3] = 0.3f;
    }
    if (variant == V9X_EGP_LARGEST) {
        env->projected = 0xful;
        for (k = 1ul; k < V9X_EGP_STAGES; ++k) {
            env->luminance[k][0] = 0.25f * (float)(long)k;
            env->luminance[k][1] = 0.125f;
        }
    }
}

/* Every register after the inputs moved up by count: the same program, on
 * registers it would not have reached. */
static void v9x_egp_move_registers(struct v9x_ts_program *list, v9x_u8 count)
{
    struct v9x_ts_slot *slot;
    struct v9x_ts_fetch *fetch;
    v9x_u32 n;
    v9x_u32 s;

    for (n = 0ul; n < list->slot_count; ++n) {
        slot = &list->slot[n];
        if (slot->dst >= list->input_count) {
            slot->dst = (v9x_u8)(slot->dst + count);
        }
        for (s = 0ul; s < 3ul; ++s) {
            if (slot->src[s].kind == V9X_TS_SRC_GPR &&
                slot->src[s].reg >= list->input_count) {
                slot->src[s].reg = (v9x_u8)(slot->src[s].reg + count);
            }
        }
    }
    for (n = 0ul; n < list->fetch_count; ++n) {
        fetch = &list->fetch[n];
        if (fetch->src >= list->input_count) {
            fetch->src = (v9x_u8)(fetch->src + count);
        }
        if (fetch->dst >= list->input_count) {
            fetch->dst = (v9x_u8)(fetch->dst + count);
        }
    }
    if (list->colour >= list->input_count) {
        list->colour += count;
    }
    list->gprs += count;
}

/* Everything the draw puts in the window. 0 when all is built, else what
 * stopped it: the parse 1xxh, the translation 2xxh, the encoding 3xxh. */
static v9x_u32 v9x_egp_prepare(v9x_u32 variant)
{
    static const v9x_u8 right[V9X_EGP_VERTEX_COUNT] = { 0, 1, 0, 1, 1, 0 };
    static const v9x_u8 bottom[V9X_EGP_VERTEX_COUNT] = { 0, 0, 1, 0, 1, 1 };
    const struct v9x_egp_program *program = &v9x_egp_programs[variant];
    struct v9x_ts_ps11_desc desc;
    v9x_status status;
    v9x_u32 dwords = 0ul;
    v9x_u32 where = 0ul;
    v9x_u32 *out;
    v9x_u32 n;
    v9x_u32 a;
    v9x_u32 c;
    float fx;
    float fy;

    while (program->tokens[dwords] != V9X_PT_END) {
        ++dwords;
    }
    if (v9x_ps11_parse(program->tokens, dwords + 1ul, &v9x_egp_program,
                       &where) != V9X_PS11_OK) {
        return 0x100ul | where;
    }
    v9x_egp_make_env(variant, &v9x_egp_env);
    desc.cube = v9x_egp_cubes;
    desc.projected = v9x_egp_env.projected;
    desc.unbound = 0ul;
    desc.fog = v9x_egp_fogged(variant) ? 1ul : 0ul;
    status = v9x_ts_ps11_build(&v9x_egp_program, &desc, &v9x_egp_list);
    if (status != V9X_STATUS_OK) {
        return 0x200ul | (v9x_u32)status;
    }
    if (variant == V9X_EGP_LARGEST) {
        v9x_egp_move_registers(&v9x_egp_list, (v9x_u8)V9X_EGP_LARGEST_MOVE);
    }
    status = v9x_eg_shader_from_ts(&v9x_egp_list, v9x_egp_ps, V9X_EGP_PS_MAX,
                                   &v9x_egp_ps_dwords);
    if (status != V9X_STATUS_OK) {
        return 0x300ul | (v9x_u32)status;
    }
    v9x_egp_vs_dwords = v9x_eg_shader_wide_vs(v9x_egp_vs);

    for (n = 0ul; n < V9X_TS_PS11_TABLE_DWORDS; ++n) {
        v9x_egp_table[n] = 0ul;
    }
    v9x_ts_ps11_constants(&v9x_egp_program, &v9x_egp_env, v9x_egp_table);
    for (c = 0ul; c < 3ul; ++c) {
        v9x_egp_table[V9X_TS_PS11_FOG * 4ul + c] =
            v9x_egp_bits(v9x_egp_fog_rgb[c]);
    }

    /* The texels, the guard in the rows' unused halves. */
    for (n = 0ul; n < V9X_EGP_STAGES * V9X_EGP_TEXTURE_DWORDS; ++n) {
        c = n % V9X_EGP_TEXTURE_PITCH;
        v9x_egp_texels[n] = c >= V9X_EGP_SIDE ? V9X_EGP_GUARD :
            v9x_egp_texel(n / V9X_EGP_TEXTURE_DWORDS, c,
                          (n % V9X_EGP_TEXTURE_DWORDS) /
                              V9X_EGP_TEXTURE_PITCH);
    }

    /* Two triangles: top-left, top-right, bottom-left; top-right,
     * bottom-right, bottom-left. */
    for (n = 0ul; n < V9X_EGP_VERTEX_COUNT; ++n) {
        out = v9x_egp_vertices + n * V9X_EGP_VERTEX_FLOATS;
        fx = right[n] != 0u ? 1.0f : 0.0f;
        fy = bottom[n] != 0u ? 1.0f : 0.0f;
        out[0] = v9x_egp_bits((float)(long)(right[n] != 0u ? V9X_EGP_X1
                                                           : V9X_EGP_X0));
        out[1] = v9x_egp_bits((float)(long)(bottom[n] != 0u ? V9X_EGP_Y1
                                                            : V9X_EGP_Y0));
        out[2] = v9x_egp_bits(0.5f);
        out[3] = v9x_egp_bits(1.0f);
        for (a = 0ul; a < V9X_EG_WIDE_PARAMS; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                out[4ul + 4ul * a + c] =
                    v9x_egp_bits(v9x_egp_plane(variant, a, c, fx, fy));
            }
        }
    }
    return 0ul;
}

/* The draw's packets, the window at GPU address g: the default state, the
 * batch's, what the shader adds, the triangles and the flush. */
static v9x_status v9x_egp_stream(v9x_u32 g, v9x_u32 bpp16,
                                 struct v9x_eg_pm4 *stream)
{
    struct v9x_eg_3d_state state;
    struct v9x_eg_3d_ps11 ps11;
    unsigned char *bytes = (unsigned char *)&state;
    v9x_status status;
    v9x_u32 n;

    for (n = 0ul; n < sizeof(state); ++n) {
        bytes[n] = 0u;
    }
    state.target_gpu = g + V9X_EGP_TARGET;
    state.target_pitch = V9X_EGP_PITCH;
    state.target_height = V9X_EGP_HEIGHT;
    state.target_format = bpp16 != 0ul ? V9X_EG_COLOR_5_6_5
                                       : V9X_EG_COLOR_8_8_8_8;
    state.write_alpha = 1ul;
    state.scissor_right = V9X_EGP_PITCH;
    state.scissor_bottom = V9X_EGP_HEIGHT;
    state.blend_control = v9x_eg_3d_blend(0ul, 0ul, 0ul);
    state.alpha_test_control = v9x_eg_3d_alpha_test(0ul, V9X_EG_FUNC_ALWAYS);
    state.perspective = 1ul;
    state.pixel_centre_half = 1ul;
    state.vs_gpu = g + V9X_EGP_VS;
    state.vs_gprs = V9X_EG_WIDE_VS_GPRS;
    state.ps_gpu = g + V9X_EGP_PS;
    state.ps_gprs = v9x_egp_list.gprs;
    state.interpolants = 1ul;       /* v9x_eg_3d_build_ps11 gives the rest */
    state.kill = v9x_egp_list.kills;
    state.vertex_gpu = g + V9X_EGP_VERTICES;
    state.vertex_stride = V9X_EG_WIDE_STRIDE;
    state.vertex_bytes = sizeof(v9x_egp_vertices);

    ps11.export_count = V9X_EG_WIDE_PARAMS;
    ps11.input_count = v9x_egp_list.input_count;
    for (n = 0ul; n < V9X_EG_PS11_INPUTS_MAX; ++n) {
        ps11.input[n] = n < v9x_egp_list.input_count ? v9x_egp_list.input[n]
                                                     : 0u;
    }
    ps11.textures = v9x_egp_program.samples;
    for (n = 0ul; n < V9X_EG_PS11_STAGES; ++n) {
        ps11.texture[n].gpu = g + V9X_EGP_TEXTURES + n * V9X_EGP_TEXTURE_STEP;
        ps11.texture[n].width = V9X_EGP_SIDE;
        ps11.texture[n].height = V9X_EGP_SIDE;
        ps11.texture[n].pitch = V9X_EGP_TEXTURE_PITCH;
        ps11.texture[n].format = V9X_EG_COLOR_8_8_8_8;
        ps11.texture[n].opaque = 0ul;
        ps11.texture[n].sampler_word0 = v9x_eg_3d_sampler(
            0ul, 0ul, V9X_EG_TEX_CLAMP_LAST_TEXEL,
            V9X_EG_TEX_CLAMP_LAST_TEXEL);
        ps11.texture[n].levels = 1ul;
        ps11.texture[n].mip_gpu = 0ul;
        ps11.texture[n].mip_filter = V9X_EG_MIP_NONE;
        ps11.texture[n].snorm = 0ul;
        ps11.texture[n].cube = 0ul;
        ps11.texture[n].depth = 0ul;
        ps11.texture[n].lod_bias = 0ul;
    }
    ps11.constants_gpu = g + V9X_EGP_TABLE;
    ps11.constants_bytes = sizeof(v9x_egp_table);
    ps11.position = 0ul;
    ps11.face = 0ul;

    v9x_eg_3d_default_state(stream, V9X_EG_CHIP_CEDAR);
    status = v9x_eg_3d_build_state(&state, stream);
    if (status == V9X_STATUS_OK) {
        status = v9x_eg_3d_build_ps11(&state, &ps11, stream);
    }
    if (status == V9X_STATUS_OK) {
        v9x_eg_3d_draw(stream, V9X_EGP_VERTEX_COUNT);
        v9x_eg_3d_flush(stream);
    }
    return status;
}

/* ---- The judge ------------------------------------------------------- */

/* A nearest texel index under CLAMP; near a texel edge, unjudged. */
static v9x_u32 v9x_egp_index(float coord, int *unjudged)
{
    float scaled = coord * (float)(long)V9X_EGP_SIDE;
    long index;
    float fraction;

    if (scaled <= 0.0f) {
        if (scaled > -V9X_EGP_MARGIN) {
            *unjudged = 1;
        }
        return 0ul;
    }
    if (scaled >= (float)(long)V9X_EGP_SIDE) {
        if (scaled < (float)(long)V9X_EGP_SIDE + V9X_EGP_MARGIN) {
            *unjudged = 1;
        }
        return V9X_EGP_SIDE - 1ul;
    }
    index = v9x_egp_long(scaled - 0.5f);
    fraction = scaled - (float)index;
    if (fraction < V9X_EGP_MARGIN || fraction > 1.0f - V9X_EGP_MARGIN) {
        *unjudged = 1;
    }
    if (index < 0l) {
        index = 0l;
    }
    if (index >= (long)V9X_EGP_SIDE) {
        index = (long)V9X_EGP_SIDE - 1l;
    }
    return (v9x_u32)index;
}

static void v9x_egp_sample(void *user, v9x_u32 stage, v9x_u32 count,
                           const float *coords, float rgba[4])
{
    int *unjudged = (int *)user;
    v9x_u32 x = v9x_egp_index(coords[0], unjudged);
    v9x_u32 y = v9x_egp_index(coords[1], unjudged);
    v9x_u32 texel = v9x_egp_texel(stage, x, y);

    (void)count;
    rgba[0] = (float)(long)((texel >> 16) & 0xfful) / 255.0f;
    rgba[1] = (float)(long)((texel >> 8) & 0xfful) / 255.0f;
    rgba[2] = (float)(long)(texel & 0xfful) / 255.0f;
    rgba[3] = (float)(long)(texel >> 24) / 255.0f;
}

/* value on [0, 1] as an integer of steps steps, rounded. */
static long v9x_egp_unorm(float value, v9x_u32 steps)
{
    if (!(value > 0.0f)) {
        return 0l;
    }
    if (value >= 1.0f) {
        return (long)steps;
    }
    return v9x_egp_long(value * (float)(long)steps);
}

/* One pixel's inputs, and whether a kill coordinate is too near zero. */
static void v9x_egp_inputs(v9x_u32 variant, v9x_u32 kills, v9x_u32 x,
                           v9x_u32 y, V9X_PS11_PIXEL *inputs, int *unjudged)
{
    float fx = ((float)(long)(x - V9X_EGP_X0) + 0.5f) /
               (float)(long)(V9X_EGP_X1 - V9X_EGP_X0);
    float fy = ((float)(long)(y - V9X_EGP_Y0) + 0.5f) /
               (float)(long)(V9X_EGP_Y1 - V9X_EGP_Y0);
    float value;
    v9x_u32 a;
    v9x_u32 c;

    for (a = 0ul; a < V9X_EG_WIDE_PARAMS; ++a) {
        for (c = 0ul; c < 4ul; ++c) {
            value = v9x_egp_plane(variant, a, c, fx, fy);
            if (a < 2ul) {
                inputs->v[a][c] = value;
                continue;
            }
            inputs->tc[a - 2ul][c] = value;
            if ((kills & (1ul << (a - 2ul))) != 0ul && c < 3ul &&
                value < V9X_EGP_KILL_MARGIN && value > -V9X_EGP_KILL_MARGIN) {
                *unjudged = 1;
            }
        }
    }
}

/* Every pixel of the read-back target against the interpreter, for the
 * program v9x_egp_prepare last built. */
static void v9x_egp_judge(v9x_u32 variant, v9x_u32 bpp16,
                          const v9x_u32 *target,
                          struct v9x_egp_verdict *verdict)
{
    const v9x_u16 *target16 = (const v9x_u16 *)target;
    v9x_u32 guard = bpp16 != 0ul ? V9X_EGP_GUARD16 : V9X_EGP_GUARD;
    v9x_u32 channels = bpp16 != 0ul ? 3ul : 4ul;
    long slack = bpp16 != 0ul ? 1l : 2l;
    V9X_PS11_PIXEL inputs;
    float out[4];
    long want[4];
    long got[4];
    long diff;
    v9x_u32 kills = 0ul;
    v9x_u32 expected;
    v9x_u32 pixel;
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 c;
    int unjudged;
    int good;

    verdict->judged = 0ul;
    verdict->bad = 0ul;
    verdict->unjudged = 0ul;
    verdict->killed = 0ul;
    verdict->outside_bad = 0ul;
    verdict->worst_step = 0ul;
    verdict->first_bad = 0xfffffffful;
    verdict->first_bad_pixel = 0ul;
    verdict->first_bad_expected = 0ul;
    for (c = 0ul; c < v9x_egp_program.count; ++c) {
        if (v9x_egp_program.inst[c].op == V9X_PS11_TEXKILL) {
            kills |= 1ul << v9x_egp_program.inst[c].dst_reg;
        }
    }
    /* A 16 bpp target ends half way: the guard goes on after either. */
    for (c = V9X_EGP_TARGET_DWORDS / (bpp16 != 0ul ? 2ul : 1ul);
         c < V9X_EGP_READBACK_DWORDS; ++c) {
        if (target[c] != V9X_EGP_GUARD) {
            ++verdict->outside_bad;
        }
    }

    for (y = 0ul; y < V9X_EGP_HEIGHT; ++y) {
        for (x = 0ul; x < V9X_EGP_PITCH; ++x) {
            pixel = bpp16 != 0ul ? (v9x_u32)target16[y * V9X_EGP_PITCH + x]
                                 : target[y * V9X_EGP_PITCH + x];
            if (x < V9X_EGP_X0 || x >= V9X_EGP_X1 || y < V9X_EGP_Y0 ||
                y >= V9X_EGP_Y1) {
                if (pixel != guard) {
                    ++verdict->outside_bad;
                }
                continue;
            }
            unjudged = 0;
            v9x_egp_inputs(variant, kills, x, y, &inputs, &unjudged);
            good = v9x_ps11_run(&v9x_egp_program, &v9x_egp_env, &inputs,
                                v9x_egp_sample, &unjudged, out);
            if (unjudged) {
                ++verdict->unjudged;
                continue;
            }
            if (!good) {
                expected = guard;
                good = pixel == guard;
                verdict->killed += good ? 1ul : 0ul;
            } else {
                /* Fog as ts_ps11.h applies it: r0 clamped, then
                 * (r0 - fog) f + fog, f the specular alpha. */
                for (c = 0ul; v9x_egp_fogged(variant) && c < 4ul; ++c) {
                    out[c] = out[c] < 0.0f ? 0.0f :
                             out[c] > 1.0f ? 1.0f : out[c];
                    if (c < 3ul) {
                        out[c] = (out[c] - v9x_egp_fog_rgb[c]) *
                                 inputs.v[1][3] + v9x_egp_fog_rgb[c];
                    }
                }
                if (bpp16 != 0ul) {
                    want[0] = v9x_egp_unorm(out[0], 31ul);
                    want[1] = v9x_egp_unorm(out[1], 63ul);
                    want[2] = v9x_egp_unorm(out[2], 31ul);
                    got[0] = (long)((pixel >> 11) & 0x1ful);
                    got[1] = (long)((pixel >> 5) & 0x3ful);
                    got[2] = (long)(pixel & 0x1ful);
                    expected = ((v9x_u32)want[0] << 11) |
                               ((v9x_u32)want[1] << 5) | (v9x_u32)want[2];
                } else {
                    for (c = 0ul; c < 4ul; ++c) {
                        want[c] = v9x_egp_unorm(out[c], 255ul);
                    }
                    got[0] = (long)((pixel >> 16) & 0xfful);
                    got[1] = (long)((pixel >> 8) & 0xfful);
                    got[2] = (long)(pixel & 0xfful);
                    got[3] = (long)(pixel >> 24);
                    expected = ((v9x_u32)want[3] << 24) |
                               ((v9x_u32)want[0] << 16) |
                               ((v9x_u32)want[1] << 8) | (v9x_u32)want[2];
                }
                for (c = 0ul; c < channels; ++c) {
                    diff = got[c] - want[c];
                    if (diff < 0l) {
                        diff = -diff;
                    }
                    if ((v9x_u32)diff > verdict->worst_step) {
                        verdict->worst_step = (v9x_u32)diff;
                    }
                    if (diff > slack) {
                        good = 0;
                    }
                }
            }
            ++verdict->judged;
            if (!good && verdict->bad++ == 0ul) {
                verdict->first_bad = y * V9X_EGP_PITCH + x;
                verdict->first_bad_pixel = pixel;
                verdict->first_bad_expected = expected;
            }
        }
    }
}

#endif
