/*
 * The GCN pixel shader 2.0 programs (src\chipsets\ati\vi\vi_ps20.c), each
 * run in the GCN 3 model (gcn_sim.c) over two quads, a quad at a time,
 * and held to the reference interpreter (d3d_shader9_ref.c): oC0 within a
 * stated tolerance, the exported FP16 colour within FP16's, the same
 * pixels killed, the same depth, and every texture lookup asking for the
 * same sampler, coordinates and bias, with a 2D lookup's implicit
 * derivatives across the quad the interpreter's. The second quad's lane 3
 * is a helper, so derivatives show that whole-quad mode ran it. Each
 * program's GCN 2 and GCN 1 rewrites must translate. Steps 3a and 3b of
 * docs\plans\directx9c-shader-model-3.md.
 *
 * The model starts every register the program does not load as garbage
 * and refuses any instruction reading two scalars (the constant bus).
 * What it cannot show is the hardware disagreeing with the ISA guide;
 * that is a card's run.
 *
 * Every shader is ps_2_0 as the runtime's validator would pass it, hand
 * assembled; the token macros are test_d3d_shader9_ref.c's.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "gcn_sim.h"
#include "velocity9x/cik_shader.h"
#include "velocity9x/shader9.h"
#include "velocity9x/vi_ps20.h"
#include "velocity9x/vi_shader.h"
#include "../../src/display32/d3d/d3d_ps.h"
#include "svga_ps_check.h"
#include "ga102_ps20_check.h"
#include "ts_ps20_check.h"

/* V9XD9's SM3 shaders as fxc compiled them (scripts\compile-sm3-
 * effects.ps1), so the host runs the tokens the card row draws. */
#define DWORD v9x_u32
#include "../../tools/diag/d3d9_probe_sm3.h"
#include "../../tools/diag/d3d9_probe_sm3_asm.h"
#undef DWORD

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define PS(major, minor) (0xffff0000ul | ((major) << 8) | (minor))
#define OP(op, length) ((v9x_u32)(op) | ((v9x_u32)(length) << 24))
#define OPC(op, length, ctl) (OP(op, length) | ((v9x_u32)(ctl) << 16))
#define END 0x0000fffful
#define FILEBITS(f) ((((v9x_u32)(f) & 7ul) << 28) | \
                     ((((v9x_u32)(f) >> 3) & 3ul) << 11))
#define DST(f, n, mask) (0x80000000ul | FILEBITS(f) | (n) | \
                         ((v9x_u32)(mask) << 16))
#define SRC(f, n, swz) (0x80000000ul | FILEBITS(f) | (n) | \
                        ((v9x_u32)(swz) << 16))
#define SAT    0x00100000ul
#define NEGATE (1ul << 24)
#define XYZW 0xe4ul
#define YZWX 0x39ul
#define WZYX 0x1bul
#define XXXX 0x00ul
#define YYYY 0x55ul
#define ZZZZ 0xaaul
#define WWWW 0xfful
/* dcl's usage token: a t or v register, or a sampler's type (30:27). */
#define DCL_REG    0x80000000ul
#define DCL_2D     0x90000000ul
#define DCL_CUBE   0x98000000ul
#define DCL_VOLUME 0xa0000000ul
#define DCL(f, n) OP(31, 2), ((f) == S ? DCL_2D : DCL_REG), DST(f, n, 0xf)
#define DCL_C(n)  OP(31, 2), DCL_CUBE, DST(S, n, 0xf)
/* dcl_volume, slice 5f5; a type past it (5, unknown) stays refused. */
#define DCL_V(n)  OP(31, 2), DCL_VOLUME, DST(S, n, 0xf)
#define DCL_UNKNOWN 0xa8000000ul
/* ps_3_0 inputs: v n declared with a D3DDECLUSAGE and its index. */
#define DCL_IN(usage, index, n) \
    OP(31, 2), (DCL_REG | (usage) | ((v9x_u32)(index) << 16)), \
    DST(V, n, 0xf)
#define U_TEXCOORD 5u
#define U_COLOR    10u
#define U_NORMAL   3u
#define DEF(n, x, y, z, w) OP(81, 5), DST(C, n, 0xf), x, y, z, w
/* Files. */
#define R 0u
#define V 1u
#define C 2u
#define T 3u
#define OC 8u
#define OD 9u
#define S 10u
/* Opcodes (D3DSIO_*). */
#define MOV 1u
#define ADD 2u
#define SUB 3u
#define MAD 4u
#define MUL 5u
#define RCP 6u
#define RSQ 7u
#define DP3 8u
#define DP4 9u
#define MIN 10u
#define MAX 11u
#define EXP 14u
#define LOG 15u
#define LRP 18u
#define FRC 19u
#define M4X4 20u
#define M4X3 21u
#define M3X4 22u
#define M3X3 23u
#define M3X2 24u
#define POW 32u
#define CRS 33u
#define ABS 35u
#define NRM 36u
#define SINCOS 37u
#define TEXKILL 65u
#define TEX 66u
#define CMP 88u
#define DP2ADD 90u
#define IF 40u
#define ENDIF 43u
/* Float bits. */
#define F0     0x00000000ul
#define F1     0x3f800000ul
#define F2     0x40000000ul
#define F3     0x40400000ul
#define F4     0x40800000ul
#define F8     0x41000000ul
#define FHALF  0x3f000000ul
#define FQ     0x3e800000ul     /* 0.25 */
#define F3Q    0x3f400000ul     /* 0.75 */
#define F1H    0x3fc00000ul     /* 1.5 */
#define F2H    0x40200000ul     /* 2.5 */
#define FM1    0xbf800000ul
#define FM2    0xc0000000ul
#define FM3    0xc0400000ul
#define FM4    0xc0800000ul
#define FM8    0xc1000000ul
#define FMQ    0xbe800000ul     /* -0.25 */
#define FM3Q   0xbf400000ul     /* -0.75 */
#define FMH    0xbf000000ul     /* -0.5 */
#define F0_3   0x3e99999aul
#define F0_6   0x3f19999aul
#define FM0_4  0xbecccccdul
#define F0_9   0x3f666666ul
#define FPI    0x40490fdbul
/* D3DSINCOSCONST1 and 2 (d3d9types.h), which sincos's 2.x form takes and
 * the interpreter, like this lowering, does not need. */
#define SC1 OP(81, 5), DST(C, 0, 0xf), \
            0xb5d00d01ul, 0xb7b60b61ul, 0x3b2aaaabul, 0x39888889ul
#define SC2 OP(81, 5), DST(C, 1, 0xf), \
            0xbcaaaaabul, 0xbe000000ul, 0x3f800000ul, 0x3f000000ul

#define PROGRAM_DWORDS 16384ul
#define QUADS          2ul
#define LANES          4ul
#define ATTRIBUTES     11ul      /* v0, v1, t0-t7, the fog factor */
#define GARBAGE        0xccccccccul
/* Arithmetic within 2^-12 of the interpreter, relative above 1; the
 * transcendentals, run approximately on both sides, within 2^-10. */
#define TOLERANCE      2.5e-4f
#define LOOSE          1.0e-3f
/* The export is FP16 rounded toward zero: 2^-10 relative. Values past
 * FP16's range are not compared there. */
#define FP16_TOLERANCE 2.0e-3f
#define FP16_LARGEST   65504.0f

/* The T# TYPE (dword 3, 31:28; SQ_RSRC_IMG_*); the test puts sampler N
 * in the T#'s dword 0 and N + 100h in the S#'s. The constant table
 * follows the descriptors, CONST_TABLE dwords in (vi_ps20.h). */
#define TYPE_2D        9ul
#define TYPE_CUBE      11ul
#define TYPE_3D        10ul
#define TABLE_LOW      0x00800000ul
#define TABLE_HIGH     0x00000001ul
#define CONST_AT       V9X_VI_PS20_CONST_TABLE
#define MEMORY_DWORDS  V9X_VI_PS20_TABLE30_DWORDS
#define REQUESTS       32ul

static V9X_SM_INST room[800];     /* d3d_ps9.h's PROGRAM_MAX */
static V9X_SM_PROGRAM program;
static V9X_SM_CONSTANTS constants;
static V9X_SM_QUAD quad;
static V9X_SM_RESULT result;
static float app_c[V9X_VI_PS20_CONSTANTS30][4];
static v9x_u32 program_words[PROGRAM_DWORDS];
static v9x_u32 again[PROGRAM_DWORDS];
static v9x_u32 rewritten[PROGRAM_DWORDS];
static v9x_u32 memory[MEMORY_DWORDS];
static struct v9x_gcn_sim sim;
/* The interpreter's lookups, by lane, and the model's progress through
 * them, by lane. */
static V9X_SM_TEXREQ requests[LANES][REQUESTS];
static v9x_u32 request_count[LANES];
static v9x_u32 sim_calls[LANES];
static const char *sampler_wrong;
static v9x_u32 derivatives_checked;
/* Fog after the shader for the next cases, and its colour. */
static v9x_u32 fog_on;
/* The samplers with no texture, and the alpha test (its v_cmpx and
 * reference), for the next cases. */
static v9x_u32 unbound_on;
/* GFX9 (the Cezanne) for the next cases: built with desc.gfx9 and run
 * with the model's GFX9 rules (no v_movrels, GPR index mode). */
static v9x_u32 gfx9_on;
/* A 1.4 program's stages: bump matrices and cube maps; and the range
 * every 1.x case runs with, 8, the least a 1.4 device may claim. */
static V9X_SM_STAGES stages14;
/* The application's integer and boolean constants (3.0 flow control). */
static v9x_s32 app_i[16][4];
static v9x_u32 app_b[16];
#define MAX1X 8.0f
static v9x_u32 alpha_on;
static v9x_u32 alpha_func;
static float alpha_ref;
static float fog_rgb[3];
/* Programs run through the model, the largest, and the most SGPRs. */
static v9x_u32 checked;
static v9x_u32 largest;
static v9x_u32 most_sgprs;
static struct v9x_vi_ps20_info last_info;

static float as_float(v9x_u32 bits)
{
    float value;

    memcpy(&value, &bits, sizeof(value));
    return value;
}

static v9x_u32 as_bits(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* got against want: equal (infinities, -FLT_MAX), or within tol, relative
 * above 1. */
static int close_enough(float got, float want, float tol)
{
    double scale = fabs((double)want) > 1.0 ? fabs((double)want) : 1.0;

    if (got == want) {
        return 1;
    }
    return fabs((double)got - (double)want) <= (double)tol * scale;
}

/* A smooth texture: test_vi_ps11.c's, with the bias moving it too. */
static void texel(v9x_u32 sampler, v9x_u32 count, const float *coords,
                  float bias, float rgba[4])
{
    float s = 0.23f * bias;
    v9x_u32 k;

    for (k = 0ul; k < count; ++k) {
        s += coords[k] * (0.31f + 0.17f * (float)k);
    }
    for (k = 0ul; k < 4ul; ++k) {
        rgba[k] = 0.5f + 0.45f * (float)sin((double)(s + 0.7f * (float)k +
                                                     0.3f * (float)sampler));
    }
}

/* A cube direction over its largest magnitude: the point on the cube the
 * model's address names. */
static void cube_point(const float *in, float out[3])
{
    double big = fabs((double)in[0]);
    v9x_u32 k;

    if (fabs((double)in[1]) > big) {
        big = fabs((double)in[1]);
    }
    if (fabs((double)in[2]) > big) {
        big = fabs((double)in[2]);
    }
    for (k = 0ul; k < 3ul; ++k) {
        out[k] = big > 0.0 ? (float)((double)in[k] / big) : 0.0f;
    }
}

/* What a lookup's level of detail adds to the texel (texel's bias): a
 * texldb bias or a texldl level as given, texldd's four gradients
 * weighted apart so a swapped pair shows. */
static float gradient_term(float ddx_s, float ddx_t, float ddy_s,
                           float ddy_t)
{
    return 0.3f * ddx_s + 0.5f * ddx_t + 0.7f * ddy_s + 1.1f * ddy_t;
}

static void interpreter_sample(void *user, const V9X_SM_TEXREQ *req,
                               float rgba[4])
{
    float point[3];
    float bias = req->lod == V9X_SM_LOD_BIASED ||
                 req->lod == V9X_SM_LOD_EXPLICIT ? req->value : 0.0f;

    if (req->lod == V9X_SM_LOD_GRADIENTS) {
        bias = gradient_term(req->ddx[0], req->ddx[1], req->ddy[0],
                             req->ddy[1]);
    }

    (void)user;
    /* A sampler with no texture: (0, 0, 0, 1), and no lookup for the
     * model to match. */
    if ((unbound_on & (1ul << req->sampler)) != 0ul) {
        rgba[0] = 0.0f;
        rgba[1] = 0.0f;
        rgba[2] = 0.0f;
        rgba[3] = 1.0f;
        return;
    }
    if (req->lane < LANES && request_count[req->lane] < REQUESTS) {
        requests[req->lane][request_count[req->lane]] = *req;
    }
    if (req->lane < LANES) {
        ++request_count[req->lane];
    }
    if (req->type == 3ul) {
        cube_point(req->coord, point);
        texel(req->sampler, 3ul, point, bias, rgba);
        return;
    }
    /* A volume reads three coordinates as they stand. */
    texel(req->sampler, req->type == 4ul ? 3ul : 2ul, req->coord, bias,
          rgba);
}

/*
 * The model's sampler. The sampler and its type come from the T# the
 * program loaded, so a descriptor from the wrong slot shows. A 2D image
 * reads u and v; a cube's address is (sc / |ma| + 1.5, tc / |ma| + 1.5,
 * face), turned back into a point on the cube by v_cube*'s face table
 * (test_vi_ps11.c's sim_sample). image_sample_b puts the bias first.
 * Each lookup must be the interpreter's next one for this pixel.
 *
 * A 2D lookup's implicit derivatives are what the hardware would take
 * across the quad: the address in the lane beside and the lane below,
 * whether EXEC has them or not (sim.address). They must be the
 * interpreter's ddx and ddy, which shows the whole quad ran (whole-quad
 * mode) up to the lookup. A cube's are taken after the face projection,
 * which the interpreter does not model, so they are not compared.
 */
static void sim_sample(const v9x_u32 *t_sharp, const v9x_u32 *s_sharp,
                       const float *address, v9x_u32 dmask, float rgba[4])
{
    v9x_u32 lane = sim.lane;
    v9x_u32 op = sim.mimg_word & V9X_VI_MIMG_OP_MASK;
    int biased = op == V9X_VI_MIMG_SAMPLE_B;
    int levelled = op == V9X_VI_MIMG_SAMPLE_L;
    int graded = op == V9X_VI_MIMG_SAMPLE_D;
    /* The coordinates' first address VGPR: after _b's bias, after _d's
     * four derivatives. */
    v9x_u32 base = biased ? 1ul : (graded ? 4ul : 0ul);
    v9x_u32 left = lane & 2ul;
    v9x_u32 top = lane & 1ul;
    v9x_u32 sampler = t_sharp[0];
    v9x_u32 type = t_sharp[3] >> 28;
    int da = (sim.mimg_word & V9X_VI_MIMG_DA) != 0ul;
    const float *a = address + base;
    float bias = biased ? address[0] : 0.0f;
    const V9X_SM_TEXREQ *want;
    float coords[3];
    float point[3];
    float sn;
    float tn;
    long face;
    v9x_u32 count = 2ul;
    v9x_u32 k;

    if (sampler >= V9X_VI_PS20_SAMPLERS || s_sharp[0] != 0x100ul + sampler) {
        sampler_wrong = "T# and S# not one sampler's";
        sampler &= 15ul;
    }
    if (dmask != 0xful) {
        sampler_wrong = "dmask";
    }
    if (da != (type == TYPE_CUBE)) {
        sampler_wrong = "DA";
    }
    coords[0] = a[0];
    coords[1] = a[1];
    coords[2] = 0.0f;
    /* _l's level follows the coordinates (s t, or a cube's s t face);
     * _d's derivatives come first. */
    if (levelled) {
        bias = a[type == TYPE_CUBE || type == TYPE_3D ? 3 : 2];
    }
    /* A volume's third coordinate is r as it stands. */
    if (type == TYPE_3D) {
        count = 3ul;
        coords[2] = a[2];
    }
    if (graded) {
        bias = gradient_term(address[0], address[1], address[2], address[3]);
    }
    if (type == TYPE_CUBE) {
        count = 3ul;
        sn = (a[0] - 1.5f) * 2.0f;
        tn = (a[1] - 1.5f) * 2.0f;
        face = (long)floor((double)a[2] + 0.5);
        switch (face) {
        case 0L: coords[0] = 1.0f;  coords[1] = -tn;   coords[2] = -sn;  break;
        case 1L: coords[0] = -1.0f; coords[1] = -tn;   coords[2] = sn;   break;
        case 2L: coords[0] = sn;    coords[1] = 1.0f;  coords[2] = tn;   break;
        case 3L: coords[0] = sn;    coords[1] = -1.0f; coords[2] = -tn;  break;
        case 4L: coords[0] = sn;    coords[1] = -tn;   coords[2] = 1.0f; break;
        case 5L: coords[0] = -sn;   coords[1] = -tn;   coords[2] = -1.0f; break;
        default:
            sampler_wrong = "cube face";
            break;
        }
    }
    if (sim_calls[lane] >= request_count[lane] || sim_calls[lane] >= REQUESTS) {
        sampler_wrong = "a lookup the interpreter did not make";
    } else {
        want = &requests[lane][sim_calls[lane]];
        if ((want->lod == V9X_SM_LOD_EXPLICIT) != levelled ||
            (levelled && !close_enough(bias, want->value, TOLERANCE))) {
            sampler_wrong = "level";
        }
        if ((want->lod == V9X_SM_LOD_GRADIENTS) != graded ||
            (graded && (!close_enough(address[0], want->ddx[0], TOLERANCE) ||
                        !close_enough(address[1], want->ddx[1], TOLERANCE) ||
                        !close_enough(address[2], want->ddy[0], TOLERANCE) ||
                        !close_enough(address[3], want->ddy[1], TOLERANCE)))) {
            sampler_wrong = "gradients";
        }
        if (type != TYPE_CUBE && !levelled && !graded) {
            for (k = 0ul; k < 2ul; ++k) {
                float ddx = sim.address[left + 1ul][base + k] -
                            sim.address[left][base + k];
                float ddy = sim.address[top + 2ul][base + k] -
                            sim.address[top][base + k];

                if (!close_enough(ddx, want->ddx[k], TOLERANCE) ||
                    !close_enough(ddy, want->ddy[k], TOLERANCE)) {
                    sampler_wrong = "implicit derivatives";
                }
            }
            ++derivatives_checked;
        }
        if (want->sampler != sampler) {
            sampler_wrong = "sampler";
        }
        if ((want->lod == V9X_SM_LOD_BIASED) != biased ||
            (biased && !close_enough(bias, want->value, TOLERANCE))) {
            sampler_wrong = "bias";
        }
        if (type == TYPE_CUBE) {
            cube_point(want->coord, point);
        } else {
            point[0] = want->coord[0];
            point[1] = want->coord[1];
            point[2] = want->coord[2];
        }
        for (k = 0ul; k < count; ++k) {
            if (!close_enough(coords[k], point[k], TOLERANCE)) {
                sampler_wrong = "coordinates";
            }
        }
    }
    ++sim_calls[lane];
    texel(sampler, count, coords, bias, rgba);
}

/* Lane's pixel in quad q, axis 0 x or 1 y, as D3D9's vPos gives it (the
 * pixel's centre, a whole number): quad 0 at (10, 20), quad 1 at (37, 3).
 * Quad 0's primitive faces front, quad 1's back. */
static float pixel_at(v9x_u32 q, v9x_u32 lane, v9x_u32 axis)
{
    if (axis == 0ul) {
        return (float)((q == 0ul ? 10ul : 37ul) + (lane & 1ul));
    }
    return (float)((q == 0ul ? 20ul : 3ul) + (lane >> 1));
}

/* What the hardware hands the program for them (vi_ps20.h): POS_X_FLOAT
 * and POS_Y_FLOAT at the pixel's centre in its own frame, half a pixel
 * on from D3D9's, and FRONT_FACE with FRONT_FACE_ALL_BITS, all ones for
 * front and zero for back. Checked on the card by V9XD9's Sm3VposVface. */
#define HW_CENTRE  0.5f
#define HW_FRONT   0xfffffffful
#define HW_BACK    0x00000000ul

/* Input a, component c at pixel p (a 10 is the fog factor): planes that
 * cross zero between pixels, so kills and cmp split them. */
static float attribute(v9x_u32 p, v9x_u32 a, v9x_u32 c)
{
    float b1 = 0.05f + 0.11f * (float)p;
    float b2 = 0.9f - 0.1f * (float)p;
    float pp = 0.6f - 0.13f * (float)a + 0.07f * (float)c;
    float q = -0.4f + 0.11f * (float)c - 0.05f * (float)a;
    float r = 0.15f + 0.09f * (float)((a * 3ul + c) % 7ul) - 0.2f;

    if (a == ATTRIBUTES - 1ul) {
        return 0.2f + 0.08f * (float)p;     /* fog factor on [0, 1] */
    }
    return pp * b1 + q * b2 + r;
}

/* The tables a draw would hand the program: each sampler's T# typed as
 * its dcl declares it, its S#, the constants, the fog colour. */
static void fill_memory(void)
{
    v9x_u32 n;
    v9x_u32 i;

    for (i = 0ul; i < MEMORY_DWORDS; ++i) {
        memory[i] = GARBAGE;
    }
    for (n = 0ul; n < V9X_VI_PS20_SAMPLERS; ++n) {
        v9x_u32 type = TYPE_2D;

        for (i = 0ul; i < program.count; ++i) {
            const V9X_SM_INST *inst = &program.inst[i];

            if (inst->op == 31u && inst->dst.file == S &&
                inst->dst.index == n && inst->imm[2] == 3ul) {
                type = TYPE_CUBE;
            }
            if (inst->op == 31u && inst->dst.file == S &&
                inst->dst.index == n && inst->imm[2] == 4ul) {
                type = TYPE_3D;
            }
        }
        /* 1.4 declares no samplers: the stage's own type. */
        if (program.major == 1ul && (stages14.cube & (1ul << n)) != 0ul) {
            type = TYPE_CUBE;
        }
        for (i = 0ul; i < 8ul; ++i) {
            memory[V9X_VI_PS20_T_SHARP + 8ul * n + i] = 0ul;
        }
        memory[V9X_VI_PS20_T_SHARP + 8ul * n] = n;
        memory[V9X_VI_PS20_T_SHARP + 8ul * n + 3ul] = type << 28;
        memory[V9X_VI_PS20_S_SHARP + 4ul * n] = 0x100ul + n;
    }
    v9x_vi_ps20_constants(&program, (const float (*)[4])app_c,
                          V9X_VI_PS20_CONSTANTS30,
                          memory + CONST_AT);
    for (i = 0ul; i < 3ul; ++i) {
        memory[CONST_AT + V9X_VI_PS20_FOG + i] = as_bits(fog_rgb[i]);
    }
    memory[CONST_AT + V9X_VI_PS20_ALPHA_REF] = as_bits(alpha_ref);
    v9x_vi_ps20_bump((const float (*)[4])stages14.bump, memory + CONST_AT);
    v9x_vi_ps20_luminance((const float (*)[2])stages14.luminance,
                          memory + CONST_AT);
    v9x_vi_ps20_ints(&program, (const v9x_s32 (*)[4])app_i, memory + CONST_AT);
    v9x_vi_ps20_bools(&program, app_b, memory + CONST_AT);
}

static int parse(const char *name, const v9x_u32 *tokens, v9x_u32 count)
{
    v9x_u32 where;

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = (v9x_u32)(sizeof(room) / sizeof(room[0]));
    if (v9x_sm_parse(tokens, count, &program, &where) != V9X_SM_OK) {
        printf("FAIL %s: does not parse at token %lu\n", name,
               (unsigned long)where);
        ++failures;
        return 0;
    }
    return 1;
}

/* Quad q through the model, its live pixels exec: the inputs, the
 * tables, garbage in everything else. */
static int run_quad(const char *name, v9x_u32 q, v9x_u32 exec,
                    v9x_u32 words)
{
    v9x_u32 lane;
    v9x_u32 a;
    v9x_u32 c;

    v9x_gcn_sim_reset(&sim);
    sim.lanes = LANES;
    sim.exec[0] = exec;
    sim.gfx9 = gfx9_on;
    for (lane = 0ul; lane < LANES; ++lane) {
        for (a = 2ul; a < V9X_GCN_SIM_VGPRS; ++a) {
            sim.v[lane][a] = GARBAGE;
        }
        /* After PERSP_CENTER's i and j, the inputs SPI_PS_INPUT_ENA
         * adds, in its bit order: POS_X_FLOAT, POS_Y_FLOAT, FRONT_FACE. */
        a = 2ul;
        if (last_info.position != 0ul) {
            sim.v[lane][a++] = as_bits(pixel_at(q, lane, 0ul) +
                                          HW_CENTRE);
            sim.v[lane][a++] = as_bits(pixel_at(q, lane, 1ul) +
                                          HW_CENTRE);
        }
        if (last_info.face != 0ul) {
            sim.v[lane][a] = q == 0ul ? HW_FRONT : HW_BACK;
        }
        for (a = 0ul; a < V9X_GCN_SIM_ATTRS; ++a) {
            for (c = 0ul; c < 4ul; ++c) {
                sim.attr[lane][a][c] = a < ATTRIBUTES
                    ? attribute(q * LANES + lane, a, c) : as_float(GARBAGE);
            }
        }
        sim_calls[lane] = 0ul;
    }
    for (a = 3ul; a < V9X_GCN_SIM_SGPRS; ++a) {
        sim.s[a] = GARBAGE;
    }
    sim.s[0] = TABLE_LOW;
    sim.s[1] = TABLE_HIGH;
    sim.s[2] = 0x12345678ul;            /* PRIM_MASK */
    sim.memory = memory;
    sim.memory_low = TABLE_LOW;
    sim.memory_high = TABLE_HIGH;
    /* Only the table the program says it reads (info->table_dwords). */
    sim.memory_dwords = last_info.table_dwords;
    sim.sample = sim_sample;
    sampler_wrong = 0;
    if (!v9x_gcn_sim_run(&sim, program_words, words)) {
        printf("FAIL %s: the model stopped at word %lu (%08lx): %s\n", name,
               (unsigned long)sim.error_at,
               (unsigned long)(sim.error_at < words ?
                               program_words[sim.error_at] : 0ul),
               sim.error);
        return 0;
    }
    return 1;
}

static void check_rewrites(const char *name, v9x_u32 words, int *bad)
{
    v9x_u32 failed_at = 0ul;

    /* A GFX9 build runs on the Cezanne only; GCN 1 and 2 get theirs from
     * the GFX8 build. */
    if (gfx9_on != 0ul) {
        return;
    }
    memcpy(rewritten, program_words, words * sizeof(v9x_u32));
    if (v9x_cik_shader_from_vi(rewritten, words, &failed_at) !=
        V9X_STATUS_OK) {
        printf("FAIL %s: the GCN 2 rewrite refuses word %lu (%08lx)\n", name,
               (unsigned long)failed_at,
               (unsigned long)program_words[failed_at]);
        *bad = 1;
    }
    memcpy(rewritten, program_words, words * sizeof(v9x_u32));
    if (v9x_si_shader_from_vi(rewritten, words, &failed_at) !=
        V9X_STATUS_OK) {
        printf("FAIL %s: the GCN 1 rewrite refuses word %lu (%08lx)\n", name,
               (unsigned long)failed_at,
               (unsigned long)program_words[failed_at]);
        *bad = 1;
    }
}

/*
 * Build the shader, then run it over two quads in the interpreter and,
 * a quad at a time, in the model. tol bounds oC0; expect_killed_some asks
 * that the inputs kill some pixels and not all.
 */
static const v9x_u32 ps_temps_past_12[];

static void check(const char *name, const v9x_u32 *tokens, v9x_u32 count,
                  float tol, v9x_u32 expect_killed_some)
{
    struct v9x_vi_ps20_desc desc;
    struct v9x_vi_ps20_info info;
    struct v9x_ts_ps20_case with;
    v9x_status status;
    v9x_u32 q;
    v9x_u32 lane;
    v9x_u32 a;
    v9x_u32 c;
    v9x_u32 killed = 0ul;
    v9x_u32 pixels = 0ul;
    v9x_u32 alpha_killed = 0ul;
    int bad = 0;

    if (!parse(name, tokens, count)) {
        return;
    }
    desc.fog = fog_on;
    desc.unbound = unbound_on;
    desc.alpha_test = alpha_on;
    desc.alpha_func = alpha_func;
    desc.cube = stages14.cube;
    desc.max1x = as_bits(MAX1X);
    desc.projected = stages14.projected;
    desc.gfx9 = gfx9_on;
    /* Flat: only which vertex the colours come from changes, seven
     * v_interp_movs from P0 for v0 and v1.rgb in place of p1 p2 pairs.
     * The model gives an input its value either way. */
    desc.flat = 0ul;
    if (v9x_vi_ps20_build(program_words, PROGRAM_DWORDS, &program, &desc,
                          &info) == V9X_STATUS_OK) {
        v9x_u32 smooth = info.words;
        v9x_u32 movs = 0ul;
        v9x_u32 smooth_alpha = 0ul;
        v9x_u32 want = ((info.params & 1ul) != 0ul ? 4ul : 0ul) +
                       ((info.params & 2ul) != 0ul ? 3ul : 0ul);

        desc.flat = 1ul;
        CHECK(v9x_vi_ps20_build(program_words, PROGRAM_DWORDS, &program,
                                &desc, &info) == V9X_STATUS_OK);
        for (c = 0ul; c < info.words; ++c) {
            /* VINTRP, op 2, P0, attribute 0 or 1. */
            if ((program_words[c] & 0xfc03f8fful) == 0xd4020002ul) {
                ++movs;
            }
            /* v1's alpha, p1 or p2 of input 11's w. */
            if ((program_words[c] & 0xfc02ff00ul) == 0xd4002f00ul) {
                ++smooth_alpha;
            }
        }
        CHECK(movs == want && info.words == smooth - want);
        CHECK(smooth_alpha == ((info.params & 2ul) != 0ul ? 2ul : 0ul));
        desc.flat = 0ul;
    }
    status = v9x_vi_ps20_build(program_words, PROGRAM_DWORDS, &program,
                               &desc, &info);
    if (status != V9X_STATUS_OK) {
        printf("FAIL %s: does not build (status %lu)\n", name,
               (unsigned long)status);
        ++failures;
        return;
    }
    last_info = info;
    /* At least the fixed VGPRs; more only for r12 up, as far as
     * the highest. The table is the base one unless c32 up is read. */
    CHECK(info.vgprs >= V9X_VI_PS20_VGPRS &&
          info.vgprs <= V9X_VI_PS20_VGPRS30 &&
          (program.major == 3ul || tokens == ps_temps_past_12 ||
           info.vgprs == V9X_VI_PS20_VGPRS));
    CHECK(info.table_dwords == V9X_VI_PS20_TABLE_DWORDS ||
          (program.major == 3ul &&
           info.table_dwords == V9X_VI_PS20_TABLE30_DWORDS));
    CHECK(info.sgprs <= 96ul);
    ++checked;
    if (info.words > largest) {
        largest = info.words;
    }
    if (info.sgprs > most_sgprs) {
        most_sgprs = info.sgprs;
    }

    /* The kernel is exactly info.words: one word less is refused, and
     * the same words come back with exactly enough room. */
    if (v9x_vi_ps20_build(again, info.words - 1ul, &program, &desc, &info) !=
        V9X_STATUS_INSUFFICIENT_MEMORY) {
        printf("FAIL %s: builds into %lu words, one short\n", name,
               (unsigned long)(last_info.words - 1ul));
        bad = 1;
    }
    if (v9x_vi_ps20_build(again, last_info.words, &program, &desc, &info) !=
            V9X_STATUS_OK || info.words != last_info.words ||
        memcmp(again, program_words, info.words * sizeof(v9x_u32)) != 0) {
        printf("FAIL %s: does not rebuild the same into its own size\n",
               name);
        bad = 1;
    }
    info = last_info;
    check_rewrites(name, info.words, &bad);

    fill_memory();
    for (q = 0ul; q < QUADS; ++q) {
        memset(&quad, 0, sizeof(quad));
        memset(&result, 0, sizeof(result));
        memset(request_count, 0, sizeof(request_count));
        for (lane = 0ul; lane < LANES; ++lane) {
            for (c = 0ul; c < 4ul; ++c) {
                for (a = 0ul; a < 2ul; ++a) {
                    quad.v[lane][a][c] = attribute(q * LANES + lane, a, c);
                }
                for (a = 0ul; a < 8ul; ++a) {
                    quad.t[lane][a][c] =
                        attribute(q * LANES + lane, 2ul + a, c);
                }
            }
            /* 3.0 reads its inputs by register, each the parameter its
             * dcl's semantic names: COLORk parameter k, TEXCOORDk 2 + k
             * (the program's own mapping; the lowering must find it). */
            if (program.major == 3ul) {
                v9x_u32 i;

                for (i = 0ul; i < program.count; ++i) {
                    const V9X_SM_INST *d = &program.inst[i];
                    v9x_u32 p;

                    if (d->op != 31u || d->dst.file != V ||
                        d->dst.index >= 10u) {
                        continue;
                    }
                    p = d->imm[0] == U_COLOR ? d->imm[1]
                                             : 2ul + d->imm[1];
                    for (c = 0ul; c < 4ul; ++c) {
                        quad.v[lane][d->dst.index][c] =
                            attribute(q * LANES + lane, p, c);
                    }
                }
            }
            quad.pos[lane][0] = pixel_at(q, lane, 0ul);
            quad.pos[lane][1] = pixel_at(q, lane, 1ul);
        }
        {
            /* vFace: its sign is all D3D9 promises; the interpreter
             * hands on what it is given. */
            quad.face = q == 0ul ? 1.0f : -1.0f;
        }
        memset(&constants, 0, sizeof(constants));
        constants.c = (const float (*)[4])app_c;
        constants.c_count = V9X_VI_PS20_CONSTANTS30;
        constants.stages = &stages14;
        constants.ps1x_max = MAX1X;
        memcpy(constants.i, app_i, sizeof(constants.i));
        memcpy(constants.b, app_b, sizeof(constants.b));
        /* The same shader as VMware's tokens (svga_ps_check.h). */
        if (q == 0ul) {
            failures += v9x_check_svga_ps(name, &program, &constants, fog_on,
                                          unbound_on, tol);
        }
        if (v9x_sm_run(&program, &constants, &quad, interpreter_sample, 0,
                       &result) != V9X_SM_OK) {
            printf("FAIL %s: the interpreter does not run it\n", name);
            ++failures;
            return;
        }
        /* And as TeraScale's words (ts_ps20_check.h). */
        with.unbound = unbound_on;
        with.fog = fog_on;
        with.texel = texel;
        with.tolerance = tol;
        for (c = 0ul; c < 3ul; ++c) {
            with.fog_rgb[c] = fog_rgb[c];
        }
        for (lane = 0ul; lane < LANES; ++lane) {
            with.fog_factor[lane] = attribute(q * LANES + lane,
                                              ATTRIBUTES - 1ul, 0ul);
        }
        failures += v9x_ts_check_ps20(name, &program, &constants, &quad,
                                      &result, &with);
        failures += v9x_ga102_check_ps20(name, &program, &constants, &quad,
                                         &result, &with);
        failures += v9x_gf108_check_ps20(name, &program, &constants, &quad,
                                         &result, &with);
        failures += v9x_gf108_tight_check_ps20(name, &program, &constants,
                                         &quad, &result, &with);

        /* The model runs the quad at once. In the second quad lane 3 is
         * a helper: not a pixel, so never exported, but run in
         * whole-quad mode for its neighbours' derivatives. */
        if (!run_quad(name, q, q == 0ul ? 0xful : 0x7ul, info.words)) {
            ++failures;
            return;
        }
        if (sampler_wrong != 0) {
            printf("FAIL %s: quad %lu sampled wrong (%s)\n", name,
                   (unsigned long)q, sampler_wrong);
            bad = 1;
        }
        if (!sim.done) {
            printf("FAIL %s: quad %lu ended without a done export\n", name,
                   (unsigned long)q);
            bad = 1;
        }

        for (lane = 0ul; lane < LANES; ++lane) {
            v9x_u32 p = q * LANES + lane;
            int live = q == 0ul || lane != 3ul;
            int kept = (result.killed & (1ul << lane)) == 0ul;
            int exported = (sim.exported & (1ul << lane)) != 0ul;
            float want[4];

            if (sim_calls[lane] != request_count[lane]) {
                printf("FAIL %s: pixel %lu made %lu lookups, the "
                       "interpreter %lu\n", name, (unsigned long)p,
                       (unsigned long)sim_calls[lane],
                       (unsigned long)request_count[lane]);
                bad = 1;
            }
            if (!live) {
                if (exported || (sim.depth_exported & (1ul << lane)) != 0ul) {
                    printf("FAIL %s: helper lane %lu exported\n", name,
                           (unsigned long)p);
                    bad = 1;
                }
                continue;
            }

            for (c = 0ul; c < 4ul; ++c) {
                want[c] = result.oc[lane][0][c];
            }
            /* Fog as vi_ps11's test applies it: oC0 clamped, then
             * (c - fog) f + fog. */
            if (fog_on) {
                float f = attribute(p, ATTRIBUTES - 1ul, 0ul);

                for (c = 0ul; c < 4ul; ++c) {
                    want[c] = want[c] < 0.0f ? 0.0f :
                              (want[c] > 1.0f ? 1.0f : want[c]);
                }
                for (c = 0ul; c < 3ul; ++c) {
                    want[c] = (want[c] - fog_rgb[c]) * f + fog_rgb[c];
                }
            }
            /* The alpha test on oC0.a clamped: GE or LT, the two the
             * cases use, as test_vi_ps11.c's. */
            if (alpha_on && kept) {
                float al = want[3] < 0.0f ? 0.0f :
                           (want[3] > 1.0f ? 1.0f : want[3]);
                int pass = alpha_func == V9X_VI_VOPC_CMPX_GE_F32
                               ? al >= alpha_ref : al < alpha_ref;

                if (!pass) {
                    kept = 0;
                    ++alpha_killed;
                }
            }
            if (!kept) {
                ++killed;
            }
            ++pixels;
            if (kept != exported) {
                printf("FAIL %s: pixel %lu kill differs (interpreter %s)\n",
                       name, (unsigned long)p, kept ? "kept" : "killed");
                bad = 1;
            }
            if (!kept) {
                continue;
            }
            for (c = 0ul; c < 4ul; ++c) {
                float got = v9x_gcn_sim_lane_vgpr(&sim, lane,
                                                  V9X_VI_PS20_OC0 + c);

                if (!close_enough(got, want[c], tol)) {
                    printf("FAIL %s: pixel %lu channel %lu: program %g, "
                           "interpreter %g\n", name, (unsigned long)p,
                           (unsigned long)c, (double)got, (double)want[c]);
                    bad = 1;
                }
                if (fabs((double)want[c]) <= (double)FP16_LARGEST &&
                    !close_enough(sim.mrt0[lane][c], want[c],
                                  FP16_TOLERANCE)) {
                    printf("FAIL %s: pixel %lu channel %lu: exported %g, "
                           "interpreter %g\n", name, (unsigned long)p,
                           (unsigned long)c, (double)sim.mrt0[lane][c],
                           (double)want[c]);
                    bad = 1;
                }
            }
            if ((result.depth_written & (1ul << lane)) != 0ul) {
                if ((sim.depth_exported & (1ul << lane)) == 0ul ||
                    !close_enough(sim.depth[lane], result.depth[lane], tol)) {
                    printf("FAIL %s: pixel %lu depth %g, interpreter %g\n",
                           name, (unsigned long)p, (double)sim.depth[lane],
                           (double)result.depth[lane]);
                    bad = 1;
                }
            } else if ((sim.depth_exported & (1ul << lane)) != 0ul) {
                printf("FAIL %s: pixel %lu exported a depth it did not "
                       "write\n", name, (unsigned long)p);
                bad = 1;
            }
        }
    }
    CHECK((info.kills != 0ul) ==
          (killed != 0ul || expect_killed_some != 0ul || alpha_on != 0ul));
    if (alpha_on && (alpha_killed == 0ul || alpha_killed == pixels)) {
        printf("FAIL %s: the alpha test killed %lu of %lu; the test needs "
               "some of each\n", name, (unsigned long)alpha_killed,
               (unsigned long)pixels);
        bad = 1;
    }
    if (expect_killed_some && (killed == 0ul || killed == pixels)) {
        printf("FAIL %s: the inputs killed %lu of %lu; the test needs some "
               "of each\n", name, (unsigned long)killed,
               (unsigned long)pixels);
        bad = 1;
    }
    if (bad) {
        ++failures;
    }
}

/* A shader the lowering must refuse with status, not mistranslate. */
static void refused(const char *name, const v9x_u32 *tokens, v9x_u32 count,
                    v9x_status status)
{
    struct v9x_vi_ps20_desc desc;
    struct v9x_vi_ps20_info info;
    v9x_status got;

    if (!parse(name, tokens, count)) {
        return;
    }
    desc.fog = 0ul;
    desc.unbound = 0ul;
    desc.alpha_test = 0ul;
    desc.alpha_func = 0ul;
    desc.cube = stages14.cube;     /* 0 but where a case sets it */
    desc.max1x = 0ul;
    desc.projected = 0ul;
    desc.gfx9 = gfx9_on;
    desc.flat = 0ul;
    got = v9x_vi_ps20_build(program_words, PROGRAM_DWORDS, &program, &desc,
                            &info);
    if (got != status) {
        printf("FAIL %s: status %lu, wanted %lu\n", name,
               (unsigned long)got, (unsigned long)status);
        ++failures;
    }
}

/* The GFX9 relative read's two mode words (vi_shader.h). */
#define GPR_IDX_ON_M0_SRC0 \
    V9X_VI_SOPC(V9X_VI_SOPC_SET_GPR_IDX_ON, V9X_VI_M0, V9X_VI_GPR_IDX_SRC0)
#define GPR_IDX_OFF V9X_VI_SOPP(V9X_VI_SOPP_OP_SET_GPR_IDX_OFF, 0ul)

/* In the last built program: the VOP1 words of op vop1 when it is not 0,
 * else the words equal to exact. A literal could match either; none of
 * the cases this counts in has one that does (the counts are checked
 * both ways, VI and GFX9). */
static v9x_u32 count_words(v9x_u32 vop1, v9x_u32 exact)
{
    v9x_u32 i;
    v9x_u32 n = 0ul;

    for (i = 0ul; i < last_info.words; ++i) {
        v9x_u32 w = program_words[i];

        if (vop1 != 0ul) {
            if ((w & 0xfe000000ul) == 0x7e000000ul &&
                ((w >> 9) & 0xfful) == vop1) {
                ++n;
            }
        } else if (w == exact) {
            ++n;
        }
    }
    return n;
}

#define CHECK_PS(name, t, tol, kills) \
    check((name), (t), (v9x_u32)(sizeof(t) / sizeof((t)[0])), (tol), (kills))
#define REFUSED(name, t, status) \
    refused((name), (t), (v9x_u32)(sizeof(t) / sizeof((t)[0])), (status))

/* ---- The shaders --------------------------------------------------- */

/* mov add sub mul mad min max abs: negation and swizzles on sources,
 * partial write masks, _sat, a destination that is also a source, and two
 * constants in one mad (the constant bus). */
static const v9x_u32 ps_arithmetic[] = {
    PS(2, 0),
    DEF(0, F1, F2, F3, F4),
    DEF(1, FHALF, FMQ, F3Q, FM2),
    DCL(T, 0), DCL(T, 1), DCL(V, 0),
    OP(ADD, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(C, 0, XYZW),
    OP(MUL, 3), DST(R, 1, 0xf), SRC(R, 0, XYZW), SRC(C, 1, WZYX) | NEGATE,
    OP(MAD, 4), DST(R, 2, 0xf), SRC(C, 0, XYZW), SRC(C, 1, YZWX), SRC(R, 1, XYZW),
    OP(SUB, 3), DST(R, 3, 0xf), SRC(V, 0, XYZW), SRC(T, 1, ZZZZ),
    OP(MIN, 3), DST(R, 4, 0x5), SRC(R, 2, XYZW), SRC(R, 3, XYZW) | NEGATE,
    OP(MAX, 3), DST(R, 4, 0xa), SRC(R, 2, YZWX), SRC(C, 1, XXXX),
    OP(MOV, 2), DST(R, 5, 0xf) | SAT, SRC(R, 4, XYZW),
    OP(MAD, 4), DST(R, 0, 0xf), SRC(R, 0, YZWX), SRC(R, 0, XYZW), SRC(R, 0, WZYX) | NEGATE,
    OP(ABS, 2), DST(R, 6, 0xf), SRC(R, 3, XYZW) | NEGATE,
    OP(ADD, 3), DST(R, 7, 0xf), SRC(R, 0, XYZW), SRC(R, 5, XYZW),
    OP(MAD, 4), DST(R, 7, 0xf), SRC(R, 6, XYZW), SRC(C, 1, XYZW), SRC(R, 7, XYZW),
    OP(SUB, 3), DST(R, 7, 0x3) | SAT, SRC(R, 7, XYZW), SRC(T, 0, WWWW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 7, XYZW),
    END
};

/* A shader marked 2.0 with more than r0-r11, as Portal's are where the caps
 * offer 32 (docs\issues\2026-12-30-portal-pixel-shaders-refused.md). */
static const v9x_u32 ps_temps_past_12[] = {
    PS(2, 0),
    DEF(0, F1, F2, F3, F4),
    DEF(1, FHALF, FMQ, F3Q, FM2),
    DCL(T, 0), DCL(T, 1),
    OP(ADD, 3), DST(R, 12, 0xf), SRC(T, 0, XYZW), SRC(C, 0, XYZW),
    OP(MUL, 3), DST(R, 15, 0xf), SRC(T, 1, XYZW), SRC(C, 1, WZYX),
    OP(DP3, 3), DST(R, 13, 0x8), SRC(R, 12, XYZW), SRC(R, 15, XYZW),
    OP(MOV, 2), DST(R, 13, 0x7), SRC(R, 12, YZWX),
    OP(MAD, 4), DST(R, 31, 0xf), SRC(R, 13, XYZW), SRC(C, 1, XYZW), SRC(R, 15, XYZW),
    OP(SUB, 3), DST(R, 3, 0xf), SRC(R, 31, XYZW), SRC(R, 12, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 3, XYZW),
    END
};

/* dp3 dp4 dp2add lrp cmp frc crs. */
static const v9x_u32 ps_dots[] = {
    PS(2, 0),
    DEF(0, FHALF, FM3Q, F2, FQ),
    DEF(1, FM3Q, F1, FHALF, F3),
    DCL(T, 0), DCL(T, 1), DCL(V, 1),
    OP(DP3, 3), DST(R, 0, 0x1), SRC(T, 0, XYZW), SRC(C, 0, XYZW),
    OP(DP4, 3), DST(R, 0, 0x2), SRC(T, 1, XYZW), SRC(C, 1, XYZW),
    OP(DP2ADD, 4), DST(R, 0, 0x4), SRC(T, 0, XYZW), SRC(T, 1, YZWX), SRC(C, 0, WWWW),
    OP(DP3, 3), DST(R, 0, 0x8) | SAT, SRC(T, 0, XYZW), SRC(T, 1, XYZW),
    OP(LRP, 4), DST(R, 1, 0xf), SRC(V, 1, XYZW), SRC(T, 0, XYZW), SRC(T, 1, XYZW),
    OP(CMP, 4), DST(R, 2, 0xf), SRC(T, 1, XYZW) | NEGATE, SRC(C, 0, XYZW), SRC(C, 1, XYZW),
    OP(FRC, 2), DST(R, 3, 0xf), SRC(R, 1, XYZW),
    OP(CRS, 3), DST(R, 4, 0x7), SRC(T, 0, XYZW), SRC(T, 1, XYZW),
    OP(MOV, 2), DST(R, 4, 0x8), SRC(C, 1, XXXX),
    OP(DP4, 3), DST(R, 5, 0xf), SRC(R, 4, XYZW), SRC(R, 4, XYZW),
    OP(ADD, 3), DST(R, 6, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(ADD, 3), DST(R, 6, 0xf), SRC(R, 6, XYZW), SRC(R, 2, XYZW),
    OP(MAD, 4), DST(R, 6, 0xf), SRC(R, 3, XYZW), SRC(R, 4, XYZW), SRC(R, 6, XYZW),
    OP(MAD, 4), DST(R, 6, 0xf), SRC(R, 5, XYZW), SRC(C, 0, WWWW), SRC(R, 6, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 6, XYZW),
    END
};

/* cmp with a destination that is its own sources, and lrp likewise. */
static const v9x_u32 ps_aliasing[] = {
    PS(2, 0),
    DEF(0, FHALF, FM3Q, F2, FQ),
    DCL(T, 0), DCL(T, 1),
    OP(ADD, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(C, 0, XYZW),
    OP(CMP, 4), DST(R, 0, 0xf), SRC(R, 0, YZWX), SRC(R, 0, XYZW), SRC(T, 1, XYZW),
    OP(LRP, 4), DST(R, 0, 0xf), SRC(R, 0, WWWW), SRC(R, 0, XYZW), SRC(R, 0, WZYX),
    OP(CRS, 3), DST(R, 0, 0x7), SRC(R, 0, XYZW), SRC(T, 1, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* The matrix forms, with constant rows and with temporary rows. */
static const v9x_u32 ps_matrices[] = {
    PS(2, 0),
    DEF(4, FHALF, FM3Q, F2, FQ),
    DEF(5, FM3Q, F1, FHALF, F3),
    DEF(6, F0_3, FM0_4, F0_9, FM1),
    DEF(7, F1H, FHALF, FMQ, F0_6),
    DCL(T, 0), DCL(T, 1),
    OP(M4X4, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(C, 4, XYZW),
    OP(M4X3, 3), DST(R, 1, 0x7), SRC(T, 1, XYZW), SRC(C, 4, XYZW),
    OP(MOV, 2), DST(R, 1, 0x8), SRC(C, 7, WWWW),
    OP(M3X4, 3), DST(R, 2, 0xf), SRC(T, 0, XYZW), SRC(C, 4, XYZW),
    OP(M3X3, 3), DST(R, 3, 0x7), SRC(T, 1, XYZW), SRC(C, 5, XYZW),
    OP(MOV, 2), DST(R, 3, 0x8), SRC(T, 0, XXXX),
    OP(M3X2, 3), DST(R, 4, 0x3), SRC(T, 0, XYZW), SRC(C, 6, XYZW),
    OP(MOV, 2), DST(R, 4, 0xc), SRC(T, 1, XXXX),
    OP(M3X3, 3), DST(R, 5, 0x7), SRC(T, 1, XYZW), SRC(R, 1, XYZW),
    OP(MOV, 2), DST(R, 5, 0x8), SRC(C, 4, XXXX),
    OP(ADD, 3), DST(R, 6, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(ADD, 3), DST(R, 6, 0xf), SRC(R, 6, XYZW), SRC(R, 2, XYZW),
    OP(ADD, 3), DST(R, 6, 0xf), SRC(R, 6, XYZW), SRC(R, 3, XYZW),
    OP(ADD, 3), DST(R, 6, 0xf), SRC(R, 6, XYZW), SRC(R, 4, XYZW),
    OP(ADD, 3), DST(R, 6, 0xf), SRC(R, 6, XYZW), SRC(R, 5, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 6, XYZW),
    END
};

/* rcp rsq exp log pow nrm on values that vary by pixel. */
static const v9x_u32 ps_transcendental[] = {
    PS(2, 0),
    DEF(0, FHALF, F2, FM3, F1H),
    DCL(T, 0), DCL(T, 1),
    OP(MAD, 4), DST(R, 6, 0xf), SRC(T, 0, XYZW), SRC(C, 0, XXXX), SRC(C, 0, YYYY),
    OP(RCP, 2), DST(R, 0, 0x1), SRC(R, 6, XXXX),
    OP(RSQ, 2), DST(R, 0, 0x2), SRC(R, 6, YYYY) | NEGATE,
    OP(EXP, 2), DST(R, 0, 0x4), SRC(T, 1, ZZZZ),
    OP(LOG, 2), DST(R, 0, 0x8), SRC(R, 6, WWWW) | NEGATE,
    OP(POW, 3), DST(R, 1, 0x1), SRC(R, 6, XXXX), SRC(T, 1, YYYY),
    OP(POW, 3), DST(R, 1, 0x2), SRC(R, 6, YYYY) | NEGATE, SRC(C, 0, ZZZZ),
    OP(EXP, 2), DST(R, 1, 0xc) | SAT, SRC(T, 0, WWWW),
    OP(NRM, 2), DST(R, 2, 0xf), SRC(T, 0, XYZW),
    OP(NRM, 2), DST(R, 3, 0xf), SRC(R, 6, YZWX),
    OP(MUL, 3), DST(R, 4, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(ADD, 3), DST(R, 4, 0xf), SRC(R, 4, XYZW), SRC(R, 2, XYZW),
    OP(ADD, 3), DST(R, 4, 0xf), SRC(R, 4, XYZW), SRC(R, 3, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 4, XYZW),
    END
};

/* The documented special cases (ddi9-on-win9x.md section 6): rcp 0 is
 * +infinity, rsq takes |x|, log 0 is -FLT_MAX, log takes |x|. */
static const v9x_u32 ps_special_rcp_log[] = {
    PS(2, 0),
    DEF(0, F0, FM4, F2, F8),
    DEF(1, FM8, F3, FHALF, FM1),
    OP(RCP, 2), DST(R, 0, 0x1), SRC(C, 0, XXXX),
    OP(RSQ, 2), DST(R, 0, 0x2), SRC(C, 0, YYYY),
    OP(LOG, 2), DST(R, 0, 0x4), SRC(C, 0, XXXX),
    OP(LOG, 2), DST(R, 0, 0x8), SRC(C, 1, XXXX),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* pow: 0^2 = 0, 0^0 = 1, |-8|^3 = 512, 0^-1 = +infinity. */
static const v9x_u32 ps_special_pow[] = {
    PS(2, 0),
    DEF(0, F0, FM4, F2, F8),
    DEF(1, FM8, F3, FHALF, FM1),
    OP(POW, 3), DST(R, 0, 0x1), SRC(C, 0, XXXX), SRC(C, 0, ZZZZ),
    OP(POW, 3), DST(R, 0, 0x2), SRC(C, 0, XXXX), SRC(C, 0, XXXX),
    OP(POW, 3), DST(R, 0, 0x4), SRC(C, 1, XXXX), SRC(C, 1, YYYY),
    OP(POW, 3), DST(R, 0, 0x8), SRC(C, 0, XXXX), SRC(C, 1, WWWW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* nrm of a zero vector: xyz 0 and w FLT_MAX times w, not NaN. */
static const v9x_u32 ps_special_nrm[] = {
    PS(2, 0),
    DEF(2, F0, F0, F0, FHALF),
    OP(NRM, 2), DST(R, 0, 0xf), SRC(C, 2, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* sincos's 2.x form: x the cosine, y the sine; z and w untouched. */
static const v9x_u32 ps_sincos[] = {
    PS(2, 0),
    SC1,
    SC2,
    DEF(2, FPI, FHALF, FMQ, F0_6),
    DCL(T, 0),
    OP(MUL, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(C, 2, XXXX),
    OP(MOV, 2), DST(R, 1, 0xf), SRC(C, 2, XYZW),
    OP(SINCOS, 4), DST(R, 1, 0x3), SRC(R, 0, XXXX), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
    OP(MOV, 2), DST(R, 2, 0xf), SRC(C, 2, WZYX),
    OP(SINCOS, 4), DST(R, 2, 0x2) | SAT, SRC(R, 0, ZZZZ), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
    OP(SINCOS, 4), DST(R, 2, 0x1), SRC(R, 0, YYYY) | NEGATE, SRC(C, 0, XYZW), SRC(C, 1, XYZW),
    OP(MAD, 4), DST(R, 3, 0xf), SRC(R, 1, XYZW), SRC(C, 2, YYYY), SRC(R, 2, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 3, XYZW),
    END
};

/* texld, texldp and texldb on 2D samplers. */
static const v9x_u32 ps_texture_2d[] = {
    PS(2, 0),
    DEF(0, FHALF, F2, FM3, F1H),
    DCL(T, 0), DCL(T, 1),
    DCL(S, 0), DCL(S, 1),
    OP(TEX, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 0, XYZW),
    OP(MAD, 4), DST(R, 5, 0xf), SRC(T, 1, XYZW), SRC(C, 0, XXXX), SRC(C, 0, YYYY),
    OPC(TEX, 3, 1), DST(R, 1, 0xf), SRC(R, 5, XYZW), SRC(S, 0, XYZW),
    OP(ADD, 3), DST(R, 6, 0xf), SRC(T, 1, XYZW), SRC(C, 0, WWWW),
    OPC(TEX, 3, 2), DST(R, 2, 0xf), SRC(R, 6, XYZW), SRC(S, 1, XYZW),
    OP(TEX, 3), DST(R, 3, 0xf) | SAT, SRC(R, 0, XYZW), SRC(S, 1, XYZW),
    OP(ADD, 3), DST(R, 4, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(MAD, 4), DST(R, 4, 0xf), SRC(R, 2, XYZW), SRC(C, 0, XXXX), SRC(R, 4, XYZW),
    OP(ADD, 3), DST(R, 4, 0xf), SRC(R, 4, XYZW), SRC(R, 3, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 4, XYZW),
    END
};

/* The same on a cube sampler beside a 2D one: directions of every sign,
 * projected (w kept positive, so the face does not change) and biased. */
static const v9x_u32 ps_texture_cube[] = {
    PS(2, 0),
    DEF(0, FHALF, F2, FM3, F1H),
    DCL(T, 0), DCL(T, 1),
    DCL_C(2), DCL(S, 3),
    OP(TEX, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 2, XYZW),
    OP(MAD, 4), DST(R, 5, 0xf), SRC(T, 1, XYZW), SRC(C, 0, XXXX), SRC(C, 0, YYYY),
    OP(SUB, 3), DST(R, 5, 0x7), SRC(T, 1, YZWX), SRC(T, 0, XYZW),
    OPC(TEX, 3, 1), DST(R, 1, 0xf), SRC(R, 5, XYZW), SRC(S, 2, XYZW),
    OP(MUL, 3), DST(R, 6, 0xf), SRC(R, 5, WZYX), SRC(C, 0, XXXX) | NEGATE,
    OPC(TEX, 3, 2), DST(R, 2, 0xf), SRC(R, 6, XYZW), SRC(S, 2, XYZW),
    OP(TEX, 3), DST(R, 3, 0xf), SRC(R, 0, XYZW), SRC(S, 3, XYZW),
    OP(ADD, 3), DST(R, 4, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(MAD, 4), DST(R, 4, 0xf), SRC(R, 2, XYZW), SRC(C, 0, XXXX), SRC(R, 4, XYZW),
    OP(SUB, 3), DST(R, 4, 0xf), SRC(R, 4, XYZW), SRC(R, 3, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 4, XYZW),
    END
};

/* texkill on an input and on a temporary: any of x, y, z below 0, w not
 * tested (r0.w is always below 0 here). Over the eight pixels t1 kills
 * the first five, r0 the sixth (its y, t0.y - 0.1), and two are kept. */
static const v9x_u32 ps_kill[] = {
    PS(2, 0),
    DEF(0, FQ, 0xbdcccccdul, F0_3, FM8),
    DCL(T, 0), DCL(T, 1),
    OP(TEXKILL, 1), DST(T, 1, 0xf),
    OP(ADD, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(C, 0, XYZW),
    OP(TEXKILL, 1), DST(R, 0, 0xf),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* oDepth, written once by mov, saturated. */
static const v9x_u32 ps_depth[] = {
    PS(2, 0),
    DEF(0, F1H, FHALF, F0, F0),
    DCL(T, 0),
    OP(MAD, 4), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(C, 0, XXXX), SRC(C, 0, YYYY),
    OP(MOV, 2), DST(OD, 0, 0xf) | SAT, SRC(R, 0, ZZZZ),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* The register limits: r11, t7, v1, c31, s15. */
static const v9x_u32 ps_limits[] = {
    PS(2, 0),
    DEF(31, F0_3, FM0_4, F0_9, FHALF),
    DCL(T, 7), DCL(V, 1), DCL(S, 15),
    OP(TEX, 3), DST(R, 11, 0xf), SRC(T, 7, XYZW), SRC(S, 15, XYZW),
    OP(ADD, 3), DST(R, 0, 0xf), SRC(R, 11, XYZW), SRC(C, 31, XYZW),
    OP(MAD, 4), DST(R, 1, 0xf), SRC(R, 0, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 2, 0xf), SRC(R, 1, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 3, 0xf), SRC(R, 2, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 4, 0xf), SRC(R, 3, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 5, 0xf), SRC(R, 4, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 6, 0xf), SRC(R, 5, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 7, 0xf), SRC(R, 6, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 8, 0xf), SRC(R, 7, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 9, 0xf), SRC(R, 8, XYZW), SRC(C, 31, YZWX), SRC(V, 1, XYZW),
    OP(MAD, 4), DST(R, 10, 0xf), SRC(R, 9, XYZW), SRC(C, 31, YZWX), SRC(R, 11, XYZW),
    OP(ADD, 3), DST(R, 11, 0xf), SRC(R, 10, XYZW), SRC(R, 0, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 11, XYZW),
    END
};

/* For the alpha test: a lookup for the colour, t0.w (0.0045 + 0.0775 p
 * at pixel p) for the alpha, so a reference of 0.25 splits the pixels. */
static const v9x_u32 ps_alpha[] = {
    PS(2, 0),
    DEF(0, FHALF, F3Q, F1H, F1),
    DCL(T, 0), DCL(S, 0),
    OP(TEX, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 0, XYZW),
    OP(MUL, 3), DST(R, 1, 0x7), SRC(R, 0, XYZW), SRC(C, 0, XYZW),
    OP(MOV, 2), DST(R, 1, 0x8), SRC(T, 0, WWWW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 1, XYZW),
    END
};

/* Pixel shader 1.4 (step 4e). 1.x tokens carry no length; SMOD sets a
 * source modifier, DSHIFT a destination shift. */
#define SMOD(m)   ((v9x_u32)(m) << 24)
#define DSHIFT(s) ((v9x_u32)(s) << 24)
#define XYWW      0xf4ul

/* Arithmetic and every 1.x modifier: shifts _x8 _d8 _d4 _x4 _d2, _sat,
 * sources _x2 _bx2 1- _bias and negation, constants past [-1, 1], cnd
 * per component, dp3 into alpha. */
static const v9x_u32 ps14_arithmetic[] = {
    PS(1, 4),
    OP(81, 0), DST(C, 0, 0xf), F2, FM3, FHALF, FQ,
    OP(81, 0), DST(C, 1, 0xf), FQ, F3Q, FMH, F1,
    OP(64, 0), DST(R, 1, 0x7), SRC(T, 0, XYZW),
    OP(64, 0), DST(R, 2, 0x7), SRC(T, 1, XYZW),
    OP(2, 0), DST(R, 3, 0xf) | DSHIFT(3), SRC(R, 1, XYZW) | SMOD(7),
        SRC(R, 2, XYZW) | SMOD(4),
    OP(5, 0), DST(R, 4, 0xf) | DSHIFT(13), SRC(R, 3, XYZW),
        SRC(R, 1, XYZW) | SMOD(6),
    OP(4, 0), DST(R, 5, 0xf) | DSHIFT(14), SRC(R, 2, XYZW) | SMOD(2),
        SRC(R, 1, XYZW) | NEGATE, SRC(C, 1, XYZW),
    OP(80, 0), DST(R, 1, 0xf), SRC(R, 2, XYZW), SRC(R, 4, XYZW),
        SRC(R, 5, XYZW),
    OP(3, 0), DST(R, 0, 0xf) | DSHIFT(2), SRC(R, 4, XYZW), SRC(C, 0, XYZW),
    OP(2, 0), DST(R, 0, 0xf) | DSHIFT(15), SRC(R, 0, XYZW),
        SRC(R, 1, XYZW),
    OP(8, 0), DST(R, 0, 0x8) | SAT, SRC(R, 5, XYZW), SRC(C, 1, XYZW),
    END
};

/* texld from t, with _dw.xyw, and dependent on r after the phase with
 * _dz; the phase zeroes the alpha of r0 and r4. */
static const v9x_u32 ps14_texture[] = {
    PS(1, 4),
    OP(66, 0), DST(R, 0, 0xf), SRC(T, 0, XYZW),
    OP(66, 0), DST(R, 1, 0xf), SRC(T, 1, XYZW),
    OP(64, 0), DST(R, 2, 0x7), SRC(T, 2, XYZW),
    OP(66, 0), DST(R, 4, 0xf), SRC(T, 3, XYWW) | SMOD(10),
    0x0000fffdul,
    OP(66, 0), DST(R, 3, 0xf), SRC(R, 2, XYZW) | SMOD(9),
    OP(5, 0), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(4, 0), DST(R, 0, 0xf), SRC(R, 3, XYZW), SRC(R, 4, XYZW),
        SRC(R, 0, XYZW),
    END
};

/* bem from a looked-up normal (_bx2) and t1, then the dependent lookup
 * on stage 1 at its result. */
static const v9x_u32 ps14_bem[] = {
    PS(1, 4),
    OP(66, 0), DST(R, 0, 0xf), SRC(T, 0, XYZW),
    OP(64, 0), DST(R, 2, 0x7), SRC(T, 1, XYZW),
    OP(89, 0), DST(R, 1, 0x3), SRC(R, 0, XYZW) | SMOD(4), SRC(R, 2, XYZW),
    0x0000fffdul,
    OP(66, 0), DST(R, 1, 0xf), SRC(R, 1, XYZW),
    OP(5, 0), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    END
};

/* _dz over a z of 0 (both coordinates 1), and results past the hold:
 * _x8 of 2 and -2 held to 8 and -8, then multiplied by the texel. */
static const v9x_u32 ps14_hold[] = {
    PS(1, 4),
    OP(81, 0), DST(C, 0, 0xf), F0, F0, F0, F0,
    OP(81, 0), DST(C, 1, 0xf), F1, F1, FM1, FM1,
    OP(64, 0), DST(R, 2, 0x7), SRC(T, 2, XYZW),
    OP(1, 0), DST(R, 2, 0x4), SRC(C, 0, XYZW),
    0x0000fffdul,
    OP(66, 0), DST(R, 1, 0xf), SRC(R, 2, XYZW) | SMOD(9),
    OP(2, 0), DST(R, 3, 0xf) | DSHIFT(3), SRC(C, 1, XYZW),
        SRC(C, 1, XYZW),
    OP(5, 0), DST(R, 0, 0xf), SRC(R, 1, XYZW), SRC(R, 3, XYZW),
    END
};

/* A co-issued pair: the alpha half reads r0 and r1 as they were before
 * the colour half writes them, and the colour half reads r0's alpha
 * before the alpha half does. */
#define COISSUE 0x40000000ul
static const v9x_u32 ps14_coissue[] = {
    PS(1, 4),
    OP(81, 0), DST(C, 0, 0xf), FQ, FHALF, F3Q, F1,
    OP(64, 0), DST(R, 0, 0x7), SRC(T, 0, XYZW),
    OP(64, 0), DST(R, 1, 0x7), SRC(T, 1, XYZW),
    OP(64, 0), DST(R, 3, 0xf), SRC(T, 2, XYZW),
    OP(1, 0), DST(R, 0, 0x8), SRC(R, 3, XYZW),
    OP(4, 0), DST(R, 0, 0x7), SRC(R, 0, WWWW), SRC(R, 1, XYZW),
        SRC(R, 0, XYZW),
    OP(2, 0) | COISSUE, DST(R, 0, 0x8), SRC(R, 0, XXXX), SRC(C, 0, XYZW),
    END
};

/* A cube stage (2), texkill on t1, texdepth from r5 after the phase. */
static const v9x_u32 ps14_depth[] = {
    PS(1, 4),
    OP(66, 0), DST(R, 2, 0xf), SRC(T, 2, XYZW),
    OP(64, 0), DST(R, 5, 0x7), SRC(T, 3, XYZW),
    OP(65, 0), DST(T, 1, 0xf),
    0x0000fffdul,
    OP(87, 0), DST(R, 5, 0xf),
    OP(1, 0), DST(R, 0, 0xf), SRC(R, 2, XYZW),
    END
};

/* Pixel shader 3.0, straight-line (the PS 3.0 step's first slice): inputs
 * v0-v9 declared by semantic (DCL_IN). */

/* Inputs out of semantic order in the registers: v0 TEXCOORD3, v1 COLOR1,
 * v2 TEXCOORD0, v5 COLOR0. */
static const v9x_u32 ps30_inputs[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 3, 0),
    DCL_IN(U_COLOR, 1, 1),
    DCL_IN(U_TEXCOORD, 0, 2),
    DCL_IN(U_COLOR, 0, 5),
    DEF(0, FHALF, FQ, F3Q, F1),
    OP(MAD, 4), DST(R, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XYZW),
        SRC(V, 1, XYZW),
    OP(ADD, 3), DST(R, 0, 0x3), SRC(R, 0, XYZW), SRC(V, 2, XYZW),
    OP(MUL, 3), DST(R, 1, 0xf), SRC(R, 0, XYZW), SRC(V, 5, WZYX),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 1, XYZW),
    END
};

/* A lookup through an input that is not v0 (v3 TEXCOORD5), a cmp, and
 * oDepth from an input. */
static const v9x_u32 ps30_texture[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 5, 3),
    DCL_IN(U_TEXCOORD, 1, 0),
    DCL(S, 2),
    OP(TEX, 3), DST(R, 1, 0xf), SRC(V, 3, XYZW), SRC(S, 2, XYZW),
    OP(CMP, 4), DST(R, 2, 0xf), SRC(V, 0, XYZW), SRC(R, 1, XYZW),
        SRC(V, 3, YZWX),
    OP(MOV, 2), DST(OD, 0, 0x1), SRC(V, 0, ZZZZ),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 2, XYZW),
    END
};

/* Pixel shader 3.0 flow control (slice 5b). Files: I 7 (i#), B 14 (b#),
 * AL 15, LB 18 (labels), P 19 (p0). D3DSPC compares: GT 1, EQ 2, GE 3,
 * LT 4, NE 5, LE 6. */
#define I3  7u
#define B3  14u
#define AL3 15u
#define LB3 18u
#define P3  19u
#define PRED3   0x10000000ul
#define NOTP    (13ul << 24)
#define DEFI(n, x, y, z, w) OP(48, 5), DST(I3, n, 0xf), x, y, z, w
#define DEFB(n, v) OP(47, 2), DST(B3, n, 0x1), v
#define IFC(cmp) OPC(41, 2, cmp)
#define ELSE3   OP(42, 0)
#define ENDIF3  OP(43, 0)
#define REP3(n) OP(38, 1), SRC(I3, n, XYZW)
#define ENDREP3 OP(39, 0)
#define BREAK3  OP(44, 0)
#define BREAKC(cmp) OPC(45, 2, cmp)

/* if/else nested and divergent: v0 crosses zero inside the quads. */
static const v9x_u32 ps30_if[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DEF(0, FHALF, F0, F1, FM1),
    OP(MOV, 2), DST(R, 0, 0xf), SRC(C, 0, YYYY),
    IFC(1), SRC(V, 0, XXXX), SRC(C, 0, YYYY),
        OP(MOV, 2), DST(R, 0, 0xf), SRC(V, 1, XYZW),
        IFC(4), SRC(V, 0, YYYY), SRC(C, 0, XXXX),
            OP(ADD, 3), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(C, 0, ZZZZ),
        ENDIF3,
    ELSE3,
        OP(MOV, 2), DST(R, 0, 0xf), SRC(V, 1, XYZW) | NEGATE,
    ENDIF3,
    /* Each compare on equal operands: GE LE EQ hold, GT LT NE do not. */
    OP(MOV, 2), DST(R, 1, 0xf), SRC(C, 0, YYYY),
    IFC(1), SRC(V, 1, XXXX), SRC(V, 1, XXXX),
        OP(ADD, 3), DST(R, 1, 0x1), SRC(R, 1, XXXX), SRC(C, 0, ZZZZ),
    ENDIF3,
    IFC(3), SRC(V, 1, XXXX), SRC(V, 1, XXXX),
        OP(ADD, 3), DST(R, 1, 0x1), SRC(R, 1, XXXX), SRC(C, 0, XXXX),
    ENDIF3,
    IFC(4), SRC(V, 1, YYYY), SRC(V, 1, YYYY),
        OP(ADD, 3), DST(R, 1, 0x2), SRC(R, 1, YYYY), SRC(C, 0, ZZZZ),
    ENDIF3,
    IFC(6), SRC(V, 1, YYYY), SRC(V, 1, YYYY),
        OP(ADD, 3), DST(R, 1, 0x2), SRC(R, 1, YYYY), SRC(C, 0, XXXX),
    ENDIF3,
    IFC(2), SRC(V, 1, ZZZZ), SRC(V, 1, ZZZZ),
        OP(ADD, 3), DST(R, 1, 0x4), SRC(R, 1, ZZZZ), SRC(C, 0, XXXX),
    ENDIF3,
    IFC(5), SRC(V, 1, ZZZZ), SRC(V, 1, ZZZZ),
        OP(ADD, 3), DST(R, 1, 0x4), SRC(R, 1, ZZZZ), SRC(C, 0, ZZZZ),
    ENDIF3,
    OP(ADD, 3), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* rep loops: a breakc, a break inside an if, an inner rep. */
static const v9x_u32 ps30_loop[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DEFI(0, 6ul, 0ul, 1ul, 0ul),
    DEFI(1, 3ul, 0ul, 1ul, 0ul),
    DEF(0, F0, FQ, F1, F2),
    OP(MOV, 2), DST(R, 0, 0xf), SRC(C, 0, XXXX),
    REP3(0),
        OP(ADD, 3), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(V, 0, XYZW),
        BREAKC(1), SRC(R, 0, XXXX), SRC(C, 0, YYYY),
        OP(ADD, 3), DST(R, 0, 0x8), SRC(R, 0, WWWW), SRC(C, 0, ZZZZ),
        IFC(4), SRC(R, 0, YYYY), SRC(V, 1, XXXX),
            BREAK3,
        ENDIF3,
        REP3(1),
            OP(ADD, 3), DST(R, 0, 0x4), SRC(R, 0, ZZZZ), SRC(C, 0, YYYY),
        ENDREP3,
    ENDREP3,
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* setp, predicated writes (!p0 too), if p0, callnz on p0 and on b0, call. */
static const v9x_u32 ps30_pred[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DEF(0, F0, FHALF, F1, FM1),
    DEF(1, FQ, FQ, FQ, FQ),
    OPC(94, 3, 1), DST(P3, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XXXX),
    OP(MOV, 2), DST(R, 0, 0xf), SRC(V, 1, XYZW),
    OP(ADD, 4) | PRED3, DST(R, 0, 0xf), SRC(P3, 0, XYZW),
        SRC(R, 0, XYZW), SRC(C, 0, ZZZZ),
    OP(MUL, 4) | PRED3, DST(R, 0, 0x2), SRC(P3, 0, XXXX) | NOTP,
        SRC(R, 0, XYZW), SRC(C, 0, WWWW),
    OP(40, 1), SRC(P3, 0, YYYY),
        OP(ADD, 3), DST(R, 0, 0x8), SRC(R, 0, WWWW), SRC(C, 1, XXXX),
    ENDIF3,
    OP(26, 2), SRC(LB3, 0, XYZW), SRC(P3, 0, ZZZZ),
    OP(26, 2), SRC(LB3, 1, XYZW), SRC(B3, 0, XXXX),
    OP(25, 1), SRC(LB3, 1, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    OP(28, 0),
    OP(30, 1), SRC(LB3, 0, XYZW),
        OP(MUL, 3), DST(R, 0, 0x7), SRC(R, 0, XYZW), SRC(C, 0, YYYY),
    OP(28, 0),
    OP(30, 1), SRC(LB3, 1, XYZW),
        OP(ADD, 3), DST(R, 0, 0x1), SRC(R, 0, XXXX), SRC(C, 1, YYYY),
    OP(28, 0),
    END
};

/* The application's i# and b#: rep i2 (4 turns), rep i3 (-2, so none),
 * if b1 (false), if b2 (defb true over the application's false). */
static const v9x_u32 ps30_consts[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DEFB(2, 1ul),
    DEF(0, F0, F1, FHALF, F0),
    OP(MOV, 2), DST(R, 0, 0xf), SRC(C, 0, XXXX),
    REP3(2),
        OP(ADD, 3), DST(R, 0, 0x1), SRC(R, 0, XXXX), SRC(C, 0, YYYY),
    ENDREP3,
    REP3(3),
        OP(ADD, 3), DST(R, 0, 0x2), SRC(R, 0, YYYY), SRC(C, 0, YYYY),
    ENDREP3,
    OP(40, 1), SRC(B3, 1, XXXX),
        OP(MOV, 2), DST(R, 0, 0x4), SRC(C, 0, YYYY),
    ELSE3,
        OP(MOV, 2), DST(R, 0, 0x4), SRC(C, 0, ZZZZ),
    ENDIF3,
    OP(40, 1), SRC(B3, 2, XXXX),
        OP(ADD, 3), DST(R, 0, 0x8), SRC(V, 0, XXXX), SRC(C, 0, YYYY),
    ENDIF3,
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* Refused: a predicated texld. */
/* Slice 5c: vPos and vFace, the misc file (17), declared with no usage.
 * vPos read whole (z and w are 0), scaled, its fraction (0 at D3D9's
 * whole-number centres), and through cmp; vFace through cmp and if. */
#define MISC3 17u
#define XYXY  0x44ul
#define YXZW  0xe1ul
#define DCL_VPOS  OP(31, 2), DCL_REG, DST(MISC3, 0, 0x3)
#define DCL_VFACE OP(31, 2), DCL_REG, DST(MISC3, 1, 0x1)
static const v9x_u32 ps30_vpos[] = {
    PS(3, 0),
    DCL_VPOS,
    DEF(0, 0x3c800000ul, 0x3d000000ul, F1, FM1),    /* 1/64, 1/32 */
    OP(MUL, 3), DST(R, 0, 0x3), SRC(MISC3, 0, XYZW), SRC(C, 0, XYZW),
    OP(MOV, 2), DST(R, 0, 0xc), SRC(MISC3, 0, XYZW),
    OP(FRC, 2), DST(R, 1, 0x3), SRC(MISC3, 0, XYZW),
    OP(ADD, 3), DST(R, 1, 0x4), SRC(MISC3, 0, XXXX), SRC(C, 0, WWWW),
    OP(CMP, 4), DST(R, 1, 0x8), SRC(R, 1, ZZZZ), SRC(C, 0, ZZZZ),
        SRC(C, 0, WWWW),
    OP(ADD, 3), DST(OC, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    END
};
static const v9x_u32 ps30_vface[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_VFACE,
    DEF(0, FHALF, F0, F1, FM1),
    OP(CMP, 4), DST(R, 0, 0xf), SRC(MISC3, 1, XXXX), SRC(V, 0, XYZW),
        SRC(C, 0, XXXX),
    IFC(1), SRC(MISC3, 1, XXXX), SRC(C, 0, YYYY),
        OP(ADD, 3), DST(R, 0, 0x2), SRC(R, 0, YYYY), SRC(C, 0, ZZZZ),
    ELSE3,
        OP(MUL, 3), DST(R, 0, 0x4), SRC(MISC3, 1, XXXX), SRC(V, 0, ZZZZ),
    ENDIF3,
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_vpos_vface[] = {
    PS(3, 0),
    DCL_VFACE,
    DCL_IN(U_TEXCOORD, 2, 0),
    DCL_VPOS,
    DEF(0, 0x3c800000ul, FHALF, F1, FM1),
    OP(MAD, 4), DST(R, 0, 0xf), SRC(MISC3, 0, XYXY), SRC(C, 0, XXXX),
        SRC(V, 0, XYZW),
    OP(MUL, 3), DST(R, 0, 0x8), SRC(R, 0, WWWW), SRC(MISC3, 1, XXXX),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* Slice 5d: dsx and dsy of inputs, swizzled and of a temporary with a
 * modifier and a partial mask; texldl on a 2D and a cube sampler (the
 * level from w), with a sampler swizzle; texldd with gradients from
 * dsx/dsy and from constants. */
#define DSX    91u
#define DSY    92u
#define TEXLDD 93u
#define TEXLDL 95u
static const v9x_u32 ps30_dsxy[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DEF(0, FHALF, F2, F1, FM1),
    OP(DSX, 2), DST(R, 0, 0xf), SRC(V, 0, XYZW),
    OP(DSY, 2), DST(R, 1, 0xf), SRC(V, 1, YZWX),
    OP(MUL, 3), DST(R, 2, 0xf), SRC(V, 0, XYZW), SRC(V, 1, WZYX),
    OP(DSX, 2), DST(R, 3, 0x3), SRC(R, 2, XYZW) | NEGATE,
    OP(DSY, 2), DST(R, 3, 0xc), SRC(R, 2, ZZZZ),
    OP(ADD, 3), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(MAD, 4), DST(OC, 0, 0xf), SRC(R, 3, XYZW), SRC(C, 0, YYYY),
        SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_texldl[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DCL(S, 0),
    DCL_C(1),
    OP(TEXLDL, 3), DST(R, 0, 0xf), SRC(V, 0, XYZW), SRC(S, 0, XYZW),
    OP(TEXLDL, 3), DST(R, 1, 0xf), SRC(V, 1, XYZW), SRC(S, 1, YZWX),
    OP(ADD, 3), DST(OC, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    END
};
static const v9x_u32 ps30_texldd[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DCL(S, 2),
    DEF(0, FQ, FMQ, F0, F0),
    DEF(1, FHALF, F1H, F0, F0),
    OP(DSX, 2), DST(R, 2, 0xf), SRC(V, 0, XYZW),
    OP(DSY, 2), DST(R, 3, 0xf), SRC(V, 0, XYZW),
    OP(TEXLDD, 5), DST(R, 0, 0xf), SRC(V, 1, XYZW), SRC(S, 2, XYZW),
        SRC(R, 2, XYZW), SRC(R, 3, XYZW),
    OP(TEXLDD, 5), DST(R, 1, 0xf), SRC(V, 0, YXZW), SRC(S, 2, WZYX),
        SRC(C, 0, XYZW), SRC(C, 1, XYZW),
    OP(ADD, 3), DST(OC, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    END
};
/* texldd on a cube: its gradients would need the cube's own
 * transform (refused in this slice). */
/* Slice 5f5: a volume sampler beside a 2D one, texld plain, biased and
 * projected (w kept positive); then ps_3_0's texldl on it, the level
 * after the three coordinates; texldd on a volume refused, its
 * gradients being three a direction. */
static const v9x_u32 ps_texture_volume[] = {
    PS(2, 0),
    DEF(0, FHALF, F2, FM3, F1H),
    DCL(T, 0), DCL(T, 1),
    DCL_V(2), DCL(S, 3),
    OP(TEX, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 2, XYZW),
    OPC(TEX, 3, 2), DST(R, 1, 0xf), SRC(T, 1, XYZW), SRC(S, 2, XYZW),
    OP(MAD, 4), DST(R, 5, 0xf), SRC(T, 1, XYZW), SRC(C, 0, XXXX), SRC(C, 0, YYYY),
    OPC(TEX, 3, 1), DST(R, 2, 0xf), SRC(R, 5, XYZW), SRC(S, 2, XYZW),
    OP(TEX, 3), DST(R, 3, 0xf), SRC(R, 0, XYZW), SRC(S, 3, XYZW),
    OP(ADD, 3), DST(R, 4, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    OP(MAD, 4), DST(R, 4, 0xf), SRC(R, 2, XYZW), SRC(C, 0, XXXX), SRC(R, 4, XYZW),
    OP(SUB, 3), DST(R, 4, 0xf), SRC(R, 4, XYZW), SRC(R, 3, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 4, XYZW),
    END
};
static const v9x_u32 ps30_texldl_volume[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_V(0),
    OP(TEXLDL, 3), DST(R, 0, 0xf), SRC(V, 0, XYZW), SRC(S, 0, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_texldd_volume[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_V(0),
    DEF(0, FQ, FMQ, F0, F0),
    OP(TEXLDD, 5), DST(R, 0, 0xf), SRC(V, 0, XYZW), SRC(S, 0, XYZW),
        SRC(C, 0, XYZW), SRC(C, 0, YXZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_texldd_cube[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_C(0),
    DEF(0, FQ, FMQ, F0, F0),
    OP(TEXLDD, 5), DST(R, 0, 0xf), SRC(V, 0, XYZW), SRC(S, 0, XYZW),
        SRC(C, 0, XYZW), SRC(C, 0, YXZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* v#[aL] (slice 5d), inside the declared run v0-v2 (TEXCOORD0-2): a
 * loop of three from 0; a rep inside it, which leaves aL alone, reading
 * v0[aL] swizzled; an inner loop of two from 1 with its own aL; then the
 * outer aL again after it. Outside a loop it is refused. */
#define REL    0x00002000ul
static const v9x_u32 ps30_rel[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL_IN(U_TEXCOORD, 1, 1),
    DCL_IN(U_TEXCOORD, 2, 2),
    DEFI(0, 3ul, 0ul, 1ul, 0ul),
    DEFI(1, 2ul, 1ul, 1ul, 0ul),
    DEFI(2, 2ul, 0ul, 0ul, 0ul),
    DEF(0, F0, FHALF, F2, F1),
    OP(MOV, 2), DST(R, 0, 0xf), SRC(C, 0, XXXX),
    OP(27, 2), SRC(AL3, 0, XYZW), SRC(I3, 0, XYZW),
        OP(ADD, 4), DST(R, 0, 0xf), SRC(R, 0, XYZW),
            SRC(V, 0, XYZW) | REL, SRC(AL3, 0, XXXX),
        REP3(2),
            OP(MAD, 5), DST(R, 0, 0xf), SRC(V, 0, YZWX) | REL,
                SRC(AL3, 0, XXXX), SRC(C, 0, YYYY), SRC(R, 0, XYZW),
        ENDREP3,
        OP(27, 2), SRC(AL3, 0, XYZW), SRC(I3, 1, XYZW),
            OP(ADD, 4), DST(R, 0, 0x3), SRC(R, 0, XYZW),
                SRC(V, 0, WZYX) | REL, SRC(AL3, 0, XXXX),
        OP(29, 0),
        OP(MAD, 5), DST(R, 0, 0xc), SRC(V, 0, XYZW) | REL,
            SRC(AL3, 0, XXXX), SRC(C, 0, ZZZZ), SRC(R, 0, XYZW),
    OP(29, 0),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};
static const v9x_u32 ps30_rel_outside[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    OP(MOV, 3), DST(OC, 0, 0xf), SRC(V, 0, XYZW) | REL, SRC(AL3, 0, XXXX),
    END
};
static const v9x_u32 ps30_pred_tex[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DCL(S, 0),
    OPC(94, 3, 1), DST(P3, 0, 0xf), SRC(V, 0, XYZW), SRC(V, 0, YYYY),
    OP(TEX, 4) | PRED3, DST(R, 0, 0xf), SRC(P3, 0, XYZW), SRC(V, 0, XYZW),
        SRC(S, 0, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* Refused in this slice: an input semantic the vertex does not carry
 * (NORMAL), r12, c32. */
static const v9x_u32 ps30_normal[] = {
    PS(3, 0),
    DCL_IN(U_NORMAL, 0, 0),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(V, 0, XYZW),
    END
};
/* Slice 5e: c32-c223 and r12-r31. High constants by several
 * instructions, one defined, an m4x4's rows c200-c203, inside a rep (the
 * windows forgotten at its edges), beside low ones; more distinct high
 * constants than there are windows; the temporaries r11-r31 each
 * written from the last and read back. c224 and r32 never reach the
 * lowering: v9x_sm_parse refuses them. */
#define DP4OP 9u
static const v9x_u32 ps30_high_consts[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DEFI(0, 3ul, 0ul, 0ul, 0ul),
    DEF(150, F2, FHALF, FM1, FQ),
    OP(MUL, 3), DST(R, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 32, XYZW),
    OP(MAD, 4), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(C, 223, WZYX),
        SRC(C, 100, XYZW),
    OP(ADD, 3), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(C, 150, XYZW),
    OP(DP4OP, 3), DST(R, 1, 0x1), SRC(R, 0, XYZW), SRC(C, 5, XYZW),
    OP(M4X4, 3), DST(R, 2, 0xf), SRC(V, 0, XYZW), SRC(C, 200, XYZW),
    OP(ADD, 3), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 2, XYZW),
    REP3(0),
        OP(MAD, 4), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(C, 64, XXXX),
            SRC(C, 33, XYZW),
    ENDREP3,
    OP(MAD, 4), DST(OC, 0, 0xf), SRC(R, 1, XXXX), SRC(C, 31, XYZW),
        SRC(R, 0, XYZW),
    END
};
#define ADDC(n) OP(ADD, 3), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(C, n, XYZW)
static const v9x_u32 ps30_many_consts[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    OP(MOV, 2), DST(R, 0, 0xf), SRC(V, 0, XYZW),
    ADDC(40), ADDC(41), ADDC(42), ADDC(43), ADDC(44), ADDC(45), ADDC(46),
    ADDC(47), ADDC(48), ADDC(49), ADDC(50), ADDC(51), ADDC(52), ADDC(53),
    ADDC(54), ADDC(55), ADDC(56), ADDC(57), ADDC(58), ADDC(59), ADDC(60),
    ADDC(61), ADDC(62), ADDC(63), ADDC(64), ADDC(65), ADDC(66), ADDC(67),
    ADDC(40), ADDC(67), ADDC(1), ADDC(222),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};
#define NEXTR(n) OP(MAD, 4), DST(R, n, 0xf), SRC(R, (n) - 1u, YZWX), \
                 SRC(C, 0, XXXX), SRC(V, 0, XYZW)
static const v9x_u32 ps30_high_temps[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    DEF(0, FHALF, F0, F1, FM1),
    OP(MOV, 2), DST(R, 11, 0xf), SRC(V, 0, XYZW),
    NEXTR(12), NEXTR(13), NEXTR(14), NEXTR(15), NEXTR(16), NEXTR(17),
    NEXTR(18), NEXTR(19), NEXTR(20), NEXTR(21), NEXTR(22), NEXTR(23),
    NEXTR(24), NEXTR(25), NEXTR(26), NEXTR(27), NEXTR(28), NEXTR(29),
    NEXTR(30), NEXTR(31),
    OP(ADD, 3), DST(R, 31, 0x3), SRC(R, 31, XYZW), SRC(R, 12, WZYX),
    OP(MAD, 4), DST(OC, 0, 0xf), SRC(R, 20, XYZW), SRC(C, 0, XXXX),
        SRC(R, 31, XYZW),
    END
};
/* r12 alone, so the VGPR count follows the highest temporary. */
static const v9x_u32 ps30_r12[] = {
    PS(3, 0),
    DCL_IN(U_TEXCOORD, 0, 0),
    OP(MOV, 2), DST(R, 12, 0xf), SRC(V, 0, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 12, XYZW),
    END
};

/* Pixel shader 1.1-1.3 (step 4e): t N is the texture register stage N
 * writes, read and written by arithmetic like a temporary. */

/* texreg2ar, texreg2gb, texreg2rgb from looked-up registers; _bias, _x2
 * shift, a constant. */
static const v9x_u32 ps13_reg2[] = {
    PS(1, 3),
    OP(81, 0), DST(C, 0, 0xf), F3Q, FHALF, FQ, F1,
    OP(66, 0), DST(T, 0, 0xf),
    OP(69, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
    OP(70, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
    OP(82, 0), DST(T, 3, 0xf), SRC(T, 1, XYZW),
    OP(5, 0), DST(R, 1, 0xf) | DSHIFT(1), SRC(T, 2, XYZW),
        SRC(T, 3, XYZW),
    OP(4, 0), DST(R, 0, 0xf), SRC(R, 1, XYZW), SRC(C, 0, XYZW),
        SRC(T, 0, XYZW) | SMOD(2),
    END
};

/* texm3x2pad and texm3x2tex on _bx2 of a lookup; texkill of set 3. */
static const v9x_u32 ps11_m3x2[] = {
    PS(1, 1),
    OP(66, 0), DST(T, 0, 0xf),
    OP(71, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW) | SMOD(4),
    OP(72, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW) | SMOD(4),
    OP(65, 0), DST(T, 3, 0xf),
    OP(5, 0), DST(R, 0, 0xf), SRC(T, 2, XYZW), SRC(V, 0, XYZW),
    END
};

/* texm3x2depth (1.3), texcoord. */
static const v9x_u32 ps13_depth[] = {
    PS(1, 3),
    OP(66, 0), DST(T, 0, 0xf),
    OP(71, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
    OP(84, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
    OP(64, 0), DST(T, 3, 0xf),
    OP(2, 0), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(T, 3, XYZW),
    END
};

/* texdp3, texdp3tex, cmp (1.2) co-issued with a mov into alpha. */
static const v9x_u32 ps12_dp3[] = {
    PS(1, 2),
    OP(66, 0), DST(T, 0, 0xf),
    OP(85, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW) | SMOD(4),
    OP(83, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
    OP(64, 0), DST(T, 3, 0xf),
    OP(88, 0), DST(R, 0, 0x7), SRC(T, 3, XYZW) | SMOD(2),
        SRC(T, 1, XYZW), SRC(T, 2, XYZW),
    OP(1, 0) | COISSUE, DST(R, 0, 0x8), SRC(T, 2, XYZW),
    END
};

/* texm3x3 (1.2): the three rows written, w 1; dp4 (1.2). */
static const v9x_u32 ps12_m3x3[] = {
    PS(1, 2),
    OP(66, 0), DST(T, 0, 0xf),
    OP(73, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW) | SMOD(4),
    OP(73, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW) | SMOD(4),
    OP(86, 0), DST(T, 3, 0xf), SRC(T, 0, XYZW) | SMOD(4),
    OP(1, 0), DST(R, 0, 0x7), SRC(T, 3, XYZW),
    OP(9, 0), DST(R, 0, 0x8), SRC(T, 3, XYZW), SRC(T, 0, XYZW),
    END
};

/* texm3x3tex, texm3x3spec (eye c0), texm3x3vspec: stage 3 a cube. */
#define M3X3_PADS                                                         \
    OP(66, 0), DST(T, 0, 0xf),                                            \
    OP(73, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW) | SMOD(4),                 \
    OP(73, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW) | SMOD(4)
static const v9x_u32 ps11_m3x3tex[] = {
    PS(1, 1),
    M3X3_PADS,
    OP(74, 0), DST(T, 3, 0xf), SRC(T, 0, XYZW) | SMOD(4),
    OP(1, 0), DST(R, 0, 0xf), SRC(T, 3, XYZW),
    END
};
static const v9x_u32 ps11_m3x3spec[] = {
    PS(1, 1),
    OP(81, 0), DST(C, 0, 0xf), FQ, FMH, F1, F0,
    M3X3_PADS,
    OP(76, 0), DST(T, 3, 0xf), SRC(T, 0, XYZW) | SMOD(4), SRC(C, 0, XYZW),
    OP(1, 0), DST(R, 0, 0xf), SRC(T, 3, XYZW),
    END
};
static const v9x_u32 ps11_m3x3vspec[] = {
    PS(1, 1),
    M3X3_PADS,
    OP(77, 0), DST(T, 3, 0xf), SRC(T, 0, XYZW) | SMOD(4),
    OP(1, 0), DST(R, 0, 0xf), SRC(T, 3, XYZW),
    END
};

/* texbem and texbeml (stage 1 projected), on a looked-up register. */
static const v9x_u32 ps11_bem[] = {
    PS(1, 1),
    OP(66, 0), DST(T, 0, 0xf),
    OP(68, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
    OP(67, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
    OP(2, 0), DST(R, 0, 0xf), SRC(T, 1, XYZW), SRC(T, 2, XYZW),
    END
};

/* texcoord, then arithmetic into texture registers: lrp_sat t0.rgb with a
 * co-issued mov t0.a, then cnd on r0.a and a 1-c source, _x4 and _d2. */
static const v9x_u32 ps11_texreg_arith[] = {
    PS(1, 1),
    OP(81, 0), DST(C, 0, 0xf), FQ, F3Q, FHALF, FQ,
    OP(81, 0), DST(C, 1, 0xf), F1, FQ, F0, F3Q,
    OP(64, 0), DST(T, 0, 0xf),
    OP(64, 0), DST(T, 1, 0xf),
    OP(18, 0), DST(T, 0, 0x7) | SAT, SRC(T, 1, XYZW), SRC(T, 0, XYZW),
        SRC(C, 0, XYZW),
    OP(1, 0) | COISSUE, DST(T, 0, 0x8), SRC(C, 1, XYZW),
    OP(1, 0), DST(R, 0, 0x8) | DSHIFT(2), SRC(T, 1, ZZZZ),
    OP(80, 0), DST(R, 0, 0x7), SRC(R, 0, WWWW), SRC(T, 0, XYZW),
        SRC(C, 1, XYZW),
    OP(5, 0), DST(R, 1, 0xf) | DSHIFT(15), SRC(T, 0, XYZW),
        SRC(C, 1, XYZW) | SMOD(6),
    OP(2, 0), DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW),
    END
};

/* Refused at 1.1-1.3: a texm3x3 lookup on a 2D stage, texbem on a cube
 * stage, 1.4's _x2 source modifier, dp4 at 1.1 (r2 the parser
 * refuses). */
static const v9x_u32 ps11_bem_cube[] = {
    PS(1, 1),
    OP(66, 0), DST(T, 0, 0xf),
    OP(67, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
    OP(1, 0), DST(R, 0, 0xf), SRC(T, 1, XYZW),
    END
};
static const v9x_u32 ps13_x2_source[] = {
    PS(1, 3),
    OP(64, 0), DST(T, 0, 0xf),
    OP(1, 0), DST(R, 0, 0xf), SRC(T, 0, XYZW) | SMOD(7),
    END
};
static const v9x_u32 ps11_dp4[] = {
    PS(1, 1),
    OP(64, 0), DST(T, 0, 0xf),
    OP(9, 0), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(T, 0, XYZW),
    END
};

/* A ps_3_0 that is only a def into oC0: taken now (the PS 3.0 step).
 * Refused below: 2.x (flow control), a second render target, a volume
 * sampler. */
static const v9x_u32 ps_version_3[] = {
    PS(3, 0),
    DEF(0, F1, F2, F3, F4),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(C, 0, XYZW),
    END
};
static const v9x_u32 ps_version_2x[] = {
    PS(2, 1),
    DEF(0, F1, F2, F3, F4),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(C, 0, XYZW),
    END
};
static const v9x_u32 ps_version_10[] = {
    PS(1, 0),
    DEF(0, F1, FHALF, FQ, F0),
    OP(MOV, 2), DST(R, 0, 0xf), SRC(C, 0, XYZW),
    END
};
static const v9x_u32 ps_second_target[] = {
    PS(2, 0),
    DEF(0, F1, F2, F3, F4),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(C, 0, XYZW),
    OP(MOV, 2), DST(OC, 1, 0xf), SRC(C, 0, XYZW),
    END
};
static const v9x_u32 ps_unknown_sampler[] = {
    PS(2, 0),
    DCL(T, 0),
    OP(31, 2), DCL_UNKNOWN, DST(S, 0, 0xf),
    OP(TEX, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 0, XYZW),
    OP(MOV, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
    END
};

/* Shaders built here: n application constants added up (the SGPR budget),
 * or every sampler read and s0 again after (the descriptor window). */
static v9x_u32 built[4096];
static v9x_u32 built_count;

static void emit(v9x_u32 token)
{
    if (built_count < (v9x_u32)(sizeof(built) / sizeof(built[0]))) {
        built[built_count] = token;
    }
    ++built_count;
}

/*
 * A ps_3_0 of 512 instruction slots, ps_3_0's least maximum and what the
 * PS 3.0 caps claim: 511 mads chaining r0-r11 through constants spread
 * over c0-c223 (n x 37 mod 224, so the windows keep turning over), then
 * mov oC0, r0. The longest program the driver's table now takes
 * (d3d_ps9.h's PROGRAM_MAX) beside its dcl.
 */
static void build_long(void)
{
    v9x_u32 n;

    built_count = 0ul;
    emit(PS(3, 0));
    emit(OP(31, 2));
    emit(0x80000005ul);                 /* dcl_texcoord0 */
    emit(DST(V, 0, 0xf));
    for (n = 0ul; n < 511ul; ++n) {
        emit(OP(MAD, 4));
        emit(DST(R, n % 12ul, 0xf));
        emit(SRC(R, (n + 1ul) % 12ul, YZWX));
        emit(SRC(C, (n * 37ul) % 224ul, XYZW));
        emit(SRC(V, 0, XYZW));
    }
    emit(OP(MOV, 2));
    emit(DST(OC, 0, 0xf));
    emit(SRC(R, 0, XYZW));
    emit(END);
}

static void build_constant_sum(v9x_u32 n)
{
    v9x_u32 k;

    built_count = 0ul;
    emit(PS(2, 0));
    emit(OP(MOV, 2));
    emit(DST(R, 0, 0xf));
    emit(SRC(C, 0, XYZW));
    for (k = 1ul; k < n; ++k) {
        emit(OP(ADD, 3));
        emit(DST(R, 0, 0xf));
        emit(SRC(R, 0, XYZW));
        emit(SRC(C, k, (k & 1ul) != 0ul ? YZWX : XYZW));
    }
    emit(OP(MOV, 2));
    emit(DST(OC, 0, 0xf));
    emit(SRC(R, 0, XYZW));
    emit(END);
}

static void build_all_samplers(void)
{
    v9x_u32 n;

    built_count = 0ul;
    emit(PS(2, 0));
    emit(OP(81, 5));
    emit(DST(C, 0, 0xf));
    emit(FQ);
    emit(FHALF);
    emit(F2);
    emit(FM1);
    emit(OP(31, 2));
    emit(DCL_REG);
    emit(DST(T, 0, 0xf));
    for (n = 0ul; n < V9X_VI_PS20_SAMPLERS; ++n) {
        emit(OP(31, 2));
        emit(n == 9ul ? DCL_CUBE : DCL_2D);
        emit(DST(S, n, 0xf));
    }
    emit(OP(TEX, 3));
    emit(DST(R, 0, 0xf));
    emit(SRC(T, 0, XYZW));
    emit(SRC(S, 0, XYZW));
    for (n = 1ul; n <= V9X_VI_PS20_SAMPLERS; ++n) {
        emit(OP(TEX, 3));
        emit(DST(R, 1, 0xf));
        emit(SRC(T, 0, (n & 1ul) != 0ul ? YZWX : XYZW));
        emit(SRC(S, n % V9X_VI_PS20_SAMPLERS, XYZW));
        emit(OP(MAD, 4));
        emit(DST(R, 0, 0xf));
        emit(SRC(R, 1, XYZW));
        emit(SRC(C, 0, XXXX));
        emit(SRC(R, 0, XYZW));
    }
    /* Seven windows fit beside c0; after the loop s13 and s15 are still
     * loaded, so these two read windows already holding them. */
    for (n = 13ul; n <= 15ul; n += 2ul) {
        emit(OP(TEX, 3));
        emit(DST(R, 1, 0xf));
        emit(SRC(T, 0, WZYX));
        emit(SRC(S, n, XYZW));
        emit(OP(ADD, 3));
        emit(DST(R, 0, 0xf));
        emit(SRC(R, 0, XYZW));
        emit(SRC(R, 1, XYZW));
    }
    emit(OP(MOV, 2));
    emit(DST(OC, 0, 0xf));
    emit(SRC(R, 0, XYZW));
    emit(END);
}

/* src as a token, for the builders. */
static void emit_inst(v9x_u32 op, v9x_u32 dst, v9x_u32 a, v9x_u32 b,
                      v9x_u32 c, v9x_u32 sources)
{
    emit(OP(op, 1ul + sources));
    emit(dst);
    emit(a);
    if (sources > 1ul) {
        emit(b);
    }
    if (sources > 2ul) {
        emit(c);
    }
}

static void build_everything(void)
{
    v9x_u32 n;

    built_count = 0ul;
    emit(PS(2, 0));
    emit(OP(31, 2));
    emit(DCL_REG);
    emit(DST(T, 0, 0xf));
    for (n = 0ul; n < V9X_VI_PS20_SAMPLERS; ++n) {
        emit(OP(31, 2));
        emit(n == 4ul ? DCL_CUBE : DCL_2D);
        emit(DST(S, n, 0xf));
    }
    emit_inst(MOV, DST(R, 0, 0xf), SRC(C, 0, XYZW), 0ul, 0ul, 1ul);
    for (n = 1ul; n < 32ul; ++n) {
        emit_inst(ADD, DST(R, 0, 0xf), SRC(R, 0, XYZW),
                  SRC(C, n, (n & 1ul) != 0ul ? WZYX : XYZW), 0ul, 2ul);
    }
    emit_inst(M4X4, DST(R, 1, 0xf), SRC(C, 27, YZWX), SRC(C, 28, XYZW), 0ul,
              2ul);
    emit_inst(MAD, DST(R, 2, 0xf), SRC(C, 0, XYZW), SRC(C, 13, YZWX),
              SRC(C, 26, WZYX) | NEGATE, 3ul);
    for (n = 0ul; n < V9X_VI_PS20_SAMPLERS; ++n) {
        emit_inst(TEX, DST(R, 3, 0xf), SRC(T, 0, (n & 1ul) != 0ul ? YZWX
                                                                   : XYZW),
                  SRC(S, n, XYZW), 0ul, 2ul);
        emit_inst(MAD, DST(R, 0, 0xf), SRC(R, 3, XYZW),
                  SRC(C, (n * 7ul) % 32ul, XXXX), SRC(R, 0, XYZW), 3ul);
    }
    emit_inst(ADD, DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 1, XYZW), 0ul,
              2ul);
    emit_inst(ADD, DST(R, 0, 0xf), SRC(R, 0, XYZW), SRC(R, 2, XYZW), 0ul,
              2ul);
    emit_inst(MOV, DST(OC, 0, 0xf), SRC(R, 0, XYZW), 0ul, 0ul, 1ul);
    emit(END);
}

/*
 * Step 6's pixel half (docs\plans\ati-gcn-hardware-vertex-processing.md):
 * fixed-function stages as v9x_d3d_ps_fixed writes them, through the
 * translator the GCN engine runs them with, held to the reference as an
 * application's 1.1 is. D3DTA: DIFFUSE 0, CURRENT 1, TEXTURE 2, TFACTOR 3,
 * SPECULAR 4. D3DTOP: DISABLE 1, SELECTARG1 2, MODULATE 4, MODULATE2X 5,
 * ADD 7, DOTPRODUCT3 24, MULTIPLYADD 25.
 */
static void ff_stage(V9X_D3D_STATE_STAGE *s, v9x_u32 cop, v9x_u32 c1,
                     v9x_u32 c2, v9x_u32 aop, v9x_u32 a1, v9x_u32 a2)
{
    s->color_op = cop;
    s->color_arg1 = c1;
    s->color_arg2 = c2;
    s->alpha_op = aop;
    s->alpha_arg1 = a1;
    s->alpha_arg2 = a2;
    s->color_arg0 = 1ul;
    s->alpha_arg0 = 1ul;
}

static void ff_check(const char *name, const V9X_D3D_STATE_STAGE *stages,
                     int specular)
{
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    v9x_u32 dwords = v9x_d3d_ps_fixed(stages, V9X_D3D_PS_FIXED_STAGES,
                                      specular, tokens);

    CHECK(dwords != 0ul);
    if (dwords != 0ul) {
        check(name, tokens, dwords, TOLERANCE, 0ul);
    }
}

static void test_ff_stages(void)
{
    V9X_D3D_STATE_STAGE st[V9X_D3D_PS_FIXED_STAGES];

    memset(st, 0, sizeof(st));
    /* Stage 3, where the program has one, disabled throughout. */
    ff_stage(&st[V9X_D3D_PS_FIXED_STAGES - 1u], 1ul, 2ul, 1ul, 1ul, 2ul,
             1ul);
    /* The common case: texture times diffuse, specular added. */
    ff_stage(&st[0], 4ul, 2ul, 0ul, 4ul, 2ul, 0ul);
    ff_stage(&st[1], 1ul, 2ul, 1ul, 1ul, 2ul, 1ul);
    ff_stage(&st[2], 1ul, 2ul, 1ul, 1ul, 2ul, 1ul);
    ff_check("ff modulate, specular", st, 1);

    /* Three stages: a light map added, the factor doubling it. */
    ff_stage(&st[1], 7ul, 2ul, 1ul, 2ul, 1ul, 1ul);
    ff_stage(&st[2], 5ul, 3ul, 1ul, 2ul, 2ul, 1ul);
    ff_check("ff three stages, tfactor", st, 0);

    /* DOTPRODUCT3, then MULTIPLYADD over CURRENT. */
    ff_stage(&st[0], 24ul, 2ul, 0ul, 2ul, 0ul, 0ul);
    ff_stage(&st[1], 25ul, 2ul, 0ul, 25ul, 2ul, 0ul);
    ff_stage(&st[2], 1ul, 2ul, 1ul, 1ul, 2ul, 1ul);
    ff_check("ff dot3, multiplyadd", st, 0);

    /* Stage 0 disabled: the diffuse colour, specular added. */
    ff_stage(&st[0], 1ul, 2ul, 0ul, 1ul, 2ul, 0ul);
    ff_check("ff disabled, specular", st, 1);
}

/* v9x_vi_ps20_constants: a def wins, then the application's, then 0. */
static void test_constants(void)
{
    static const v9x_u32 tokens[] = {
        PS(2, 0),
        DEF(3, F1, F2, F3, F4),
        OP(MOV, 2), DST(OC, 0, 0xf), SRC(C, 3, XYZW),
        END
    };
    v9x_u32 table[V9X_VI_PS20_CONST_DWORDS];
    float few[4][4];
    v9x_u32 k;
    v9x_u32 c;

    if (!parse("constants", tokens, (v9x_u32)(sizeof(tokens) / sizeof(tokens[0])))) {
        return;
    }
    for (k = 0ul; k < 4ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            few[k][c] = (float)(k * 4ul + c) + 0.5f;
        }
    }
    for (k = 0ul; k < V9X_VI_PS20_CONST_DWORDS; ++k) {
        table[k] = GARBAGE;
    }
    v9x_vi_ps20_constants(&program, (const float (*)[4])few, 4ul, table);
    CHECK(table[V9X_VI_PS20_CONST + 0ul] == as_bits(0.5f));
    CHECK(table[V9X_VI_PS20_CONST + 9ul] == as_bits(9.5f));
    CHECK(table[V9X_VI_PS20_CONST + 12ul] == F1);
    CHECK(table[V9X_VI_PS20_CONST + 15ul] == F4);
    CHECK(table[V9X_VI_PS20_CONST + 16ul] == 0ul);
    CHECK(table[V9X_VI_PS20_CONST + 127ul] == 0ul);
    CHECK(table[V9X_VI_PS20_FOG] == GARBAGE);
}

unsigned int v9x_run_vi_ps20_tests(void)
{
    v9x_u32 k;
    v9x_u32 c;

    failures = 0u;
    checked = 0ul;
    largest = 0ul;
    most_sgprs = 0ul;
    fog_on = 0ul;
    for (k = 0ul; k < V9X_VI_PS20_CONSTANTS30; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            app_c[k][c] = 0.11f * (float)(k % 7ul) - 0.07f * (float)c - 0.2f +
                          0.013f * (float)(k / 7ul);
        }
    }

    CHECK_PS("arithmetic", ps_arithmetic, TOLERANCE, 0ul);
    CHECK_PS("dots", ps_dots, TOLERANCE, 0ul);
    CHECK_PS("2.0 with r12 to r31", ps_temps_past_12, TOLERANCE, 0ul);
    CHECK_PS("aliasing", ps_aliasing, TOLERANCE, 0ul);
    CHECK_PS("matrices", ps_matrices, TOLERANCE, 0ul);
    CHECK_PS("transcendental", ps_transcendental, LOOSE, 0ul);
    CHECK_PS("rcp 0, rsq and log of |x|, log 0", ps_special_rcp_log, LOOSE,
             0ul);
    CHECK_PS("pow of 0 and of |x|", ps_special_pow, LOOSE, 0ul);
    CHECK_PS("nrm of a zero vector", ps_special_nrm, TOLERANCE, 0ul);
    CHECK_PS("sincos", ps_sincos, LOOSE, 0ul);
    CHECK_PS("texld 2D", ps_texture_2d, TOLERANCE, 0ul);
    CHECK_PS("texld cube", ps_texture_cube, TOLERANCE, 0ul);
    CHECK_PS("texkill", ps_kill, TOLERANCE, 1ul);
    CHECK(last_info.kills != 0ul);
    CHECK_PS("oDepth", ps_depth, TOLERANCE, 0ul);
    CHECK(last_info.depth != 0ul);

    /* Pixel shader 1.4 (step 4e), held to +-8. */
    CHECK_PS("ps_1_4 arithmetic", ps14_arithmetic, TOLERANCE, 0ul);
    CHECK_PS("ps_1_4 texture", ps14_texture, TOLERANCE, 0ul);
    stages14.bump[1][0] = 0.5f;
    stages14.bump[1][1] = 0.25f;
    stages14.bump[1][2] = -0.5f;
    stages14.bump[1][3] = 1.0f;
    CHECK_PS("ps_1_4 bem", ps14_bem, TOLERANCE, 0ul);
    CHECK_PS("ps_1_4 _dz of 0, hold", ps14_hold, TOLERANCE, 0ul);
    CHECK_PS("ps_1_4 co-issued pair", ps14_coissue, TOLERANCE, 0ul);
    stages14.cube = 0x4ul;
    CHECK_PS("ps_1_4 cube, texkill, texdepth", ps14_depth, TOLERANCE, 1ul);
    CHECK(last_info.depth != 0ul && last_info.cube == 0x4ul);
    memset(&stages14, 0, sizeof(stages14));

    /* 1.1-1.3. */
    CHECK_PS("ps_1_3 texreg2ar, gb, rgb", ps13_reg2, TOLERANCE, 0ul);
    CHECK_PS("ps_1_1 texm3x2tex, texkill", ps11_m3x2, TOLERANCE, 0ul);
    CHECK(last_info.kills != 0ul);
    CHECK_PS("ps_1_3 texm3x2depth", ps13_depth, TOLERANCE, 0ul);
    CHECK(last_info.depth != 0ul);
    CHECK_PS("ps_1_2 texdp3, texdp3tex, cmp pair", ps12_dp3, TOLERANCE, 0ul);
    CHECK_PS("ps_1_2 texm3x3, dp4", ps12_m3x3, TOLERANCE, 0ul);
    CHECK_PS("ps_1_1 texcoord, arithmetic into t", ps11_texreg_arith,
             TOLERANCE, 0ul);
    stages14.bump[1][0] = 0.5f;
    stages14.bump[1][1] = 0.25f;
    stages14.bump[1][2] = -0.5f;
    stages14.bump[1][3] = 1.0f;
    stages14.bump[2][0] = -0.25f;
    stages14.bump[2][1] = 0.75f;
    stages14.bump[2][2] = 0.5f;
    stages14.bump[2][3] = 0.125f;
    stages14.luminance[1][0] = 0.5f;
    stages14.luminance[1][1] = 0.25f;
    stages14.projected = 0x2ul;
    CHECK_PS("ps_1_1 texbeml projected, texbem", ps11_bem, TOLERANCE, 0ul);
    memset(&stages14, 0, sizeof(stages14));
    stages14.cube = 0x8ul;
    CHECK_PS("ps_1_1 texm3x3tex", ps11_m3x3tex, TOLERANCE, 0ul);
    CHECK_PS("ps_1_1 texm3x3spec", ps11_m3x3spec, TOLERANCE, 0ul);
    CHECK_PS("ps_1_1 texm3x3vspec", ps11_m3x3vspec, TOLERANCE, 0ul);
    CHECK(last_info.cube == 0x8ul);
    memset(&stages14, 0, sizeof(stages14));

    /* 3.0, straight-line. */
    CHECK_PS("ps_3_0 inputs by semantic", ps30_inputs, TOLERANCE, 0ul);
    CHECK(last_info.params == ((1ul << 0) | (1ul << 1) | (1ul << 2) |
                               (1ul << 5)));
    CHECK_PS("ps_3_0 texld through v3, cmp, oDepth", ps30_texture, TOLERANCE,
             0ul);
    CHECK(last_info.depth != 0ul && last_info.samplers == 0x4ul);
    CHECK_PS("ps_3_0 def to oC0", ps_version_3, TOLERANCE, 0ul);
    CHECK_PS("ps_3_0 if, else, nested", ps30_if, TOLERANCE, 0ul);
    CHECK_PS("ps_3_0 rep, breakc, break in if, inner rep", ps30_loop,
             TOLERANCE, 0ul);
    app_b[0] = 1ul;
    CHECK_PS("ps_3_0 setp, predicates, if p0, call, callnz", ps30_pred,
             TOLERANCE, 0ul);
    app_i[2][0] = 4;
    app_i[3][0] = -2;
    app_b[1] = 0ul;
    app_b[2] = 0ul;
    CHECK_PS("ps_3_0 application i# and b#, defb", ps30_consts, TOLERANCE,
             0ul);
    memset(app_i, 0, sizeof(app_i));
    memset(app_b, 0, sizeof(app_b));

    /* fxc's ps_3_0 for V9XD9's Sm3Flow row (sm3_flow_hlsl.fx): rep i0
     * with a break in an if, if/else on an input, if b0 around a nested
     * rep, as the row sets them (i0 8, b0 true), then b0 false. */
    app_i[0][0] = 8;
    app_i[0][2] = 1;
    app_b[0] = 1ul;
    CHECK_PS("fxc ps_3_0 Sm3Flow, b0 true", d9_sm3_flow_ps, TOLERANCE, 0ul);
    app_b[0] = 0ul;
    CHECK_PS("fxc ps_3_0 Sm3Flow, b0 false", d9_sm3_flow_ps, TOLERANCE, 0ul);
    memset(app_i, 0, sizeof(app_i));
    memset(app_b, 0, sizeof(app_b));
    CHECK_PS("fxc ps_3_0 Sm3Outputs", d9_sm3_outputs_ps, TOLERANCE, 0ul);
    CHECK(last_info.position == 0ul && last_info.face == 0ul);

    /* vPos and vFace (slice 5c): each asks the SPI for its inputs. */
    CHECK_PS("ps_3_0 vPos whole, scaled, fraction, cmp", ps30_vpos,
             TOLERANCE, 0ul);
    CHECK(last_info.position != 0ul && last_info.face == 0ul &&
          last_info.params == 0ul);
    CHECK_PS("ps_3_0 vFace through cmp and if", ps30_vface, TOLERANCE, 0ul);
    CHECK(last_info.position == 0ul && last_info.face != 0ul);
    CHECK_PS("ps_3_0 vPos, vFace and an input", ps30_vpos_vface, TOLERANCE,
             0ul);
    CHECK(last_info.position != 0ul && last_info.face != 0ul);
    {
        /* fxc's ps_3_0 for V9XD9's Sm3VposVface, c0 the target's size. */
        float kept[2];

        kept[0] = app_c[0][0];
        kept[1] = app_c[0][1];
        app_c[0][0] = 64.0f;
        app_c[0][1] = 64.0f;
        CHECK_PS("fxc ps_3_0 Sm3VposVface", d9_sm3_vpos_ps, TOLERANCE, 0ul);
        CHECK(last_info.position != 0ul && last_info.face != 0ul);
        app_c[0][0] = kept[0];
        app_c[0][1] = kept[1];
    }
    (void)d9_sm3_vpos_vs;

    /* dsx/dsy, texldl, texldd (slice 5d). */
    CHECK_PS("ps_3_0 dsx dsy: inputs, swizzle, negated temp, masks",
             ps30_dsxy, TOLERANCE, 0ul);
    CHECK_PS("ps_3_0 texldl: 2D, cube, sampler swizzle", ps30_texldl,
             TOLERANCE, 0ul);
    CHECK_PS("ps_3_0 texldd: dsx/dsy and constant gradients", ps30_texldd,
             TOLERANCE, 0ul);
    REFUSED("ps_3_0 texldd on a cube", ps30_texldd_cube,
            V9X_STATUS_UNSUPPORTED);
    CHECK_PS("texld volume: plain, projected, biased, beside a 2D",
             ps_texture_volume, TOLERANCE, 0ul);
    CHECK(last_info.volume == 0x4ul && last_info.cube == 0ul);
    CHECK_PS("ps_3_0 texldl on a volume", ps30_texldl_volume, TOLERANCE,
             0ul);
    CHECK(last_info.volume == 0x1ul);
    REFUSED("ps_3_0 texldd on a volume", ps30_texldd_volume,
            V9X_STATUS_UNSUPPORTED);
    CHECK_PS("ps_3_0 v0[aL]: loop, rep inside, inner loop, outer again",
             ps30_rel, TOLERANCE, 0ul);
    CHECK(last_info.params == ((1ul << 2) | (1ul << 3) | (1ul << 4)));
    CHECK(count_words(V9X_VI_VOP1_MOVRELS_B32, 0ul) > 0ul &&
          count_words(0ul, GPR_IDX_ON_M0_SRC0) == 0ul);
    /* The same on GFX9: GPR index mode in v_movrels' place, each on
     * closed by an off, and the model refuses a v_movrels there. */
    gfx9_on = 1ul;
    CHECK_PS("ps_3_0 v0[aL] on GFX9: GPR index mode", ps30_rel, TOLERANCE,
             0ul);
    CHECK(count_words(V9X_VI_VOP1_MOVRELS_B32, 0ul) == 0ul &&
          count_words(0ul, GPR_IDX_ON_M0_SRC0) > 0ul &&
          count_words(0ul, GPR_IDX_ON_M0_SRC0) ==
              count_words(0ul, GPR_IDX_OFF));
    CHECK_PS("ps_3_0 texldl on a volume, GFX9", ps30_texldl_volume,
             TOLERANCE, 0ul);
    gfx9_on = 0ul;
    {
        /* fxc's ps_3_0 for V9XD9's Sm3LodDeriv: c0 the target's size,
         * i0 the loop's count of four from 0. */
        float kept = app_c[0][0];

        app_c[0][0] = 64.0f;
        app_i[0][0] = 4;
        app_i[0][2] = 1;
        CHECK_PS("fxc ps_3_0 Sm3LodDeriv", d9_sm3_lod_ps, TOLERANCE, 0ul);
        app_c[0][0] = kept;
        memset(app_i, 0, sizeof(app_i));
    }
    (void)d9_sm3_lod_vs;
    /* The vertex shaders are the card rows'; nothing here runs them. */
    (void)d9_sm3_outputs_vs;
    (void)d9_sm3_flow_vs;

    CHECK_PS("r11 t7 v1 c31 s15", ps_limits, TOLERANCE, 0ul);
    CHECK(last_info.samplers == 0x8000ul && last_info.windowed == 0ul);

    /* Every sampler, s9 a cube, then s0 again: more descriptors than
     * SGPRs, so each lookup loads its sampler's into the window. */
    build_all_samplers();
    check("sixteen samplers", built, built_count, TOLERANCE, 0ul);
    CHECK(last_info.samplers == 0xfffful && last_info.cube == 0x200ul &&
          last_info.windowed != 0ul);

    /* Fog after the shader. */
    fog_on = 1ul;
    fog_rgb[0] = 0.25f;
    fog_rgb[1] = 0.5f;
    fog_rgb[2] = 0.75f;
    CHECK_PS("arithmetic with fog", ps_arithmetic, TOLERANCE, 0ul);
    CHECK_PS("texld cube with fog", ps_texture_cube, TOLERANCE, 0ul);

    /* Fog and the alpha test together: LT, after fog, on the colour's
     * alpha (fog does not change it). */
    alpha_on = 1ul;
    alpha_func = V9X_VI_VOPC_CMPX_LT_F32;
    alpha_ref = 0.25f;
    CHECK_PS("fog, alpha LT", ps_alpha, TOLERANCE, 0ul);
    fog_on = 0ul;

    /* The alpha test alone, GE. */
    alpha_func = V9X_VI_VOPC_CMPX_GE_F32;
    CHECK_PS("alpha GE", ps_alpha, TOLERANCE, 0ul);
    CHECK(last_info.kills != 0ul);
    alpha_on = 0ul;

    /* Sampler 1 with no texture: (0, 0, 0, 1), and only s0's
     * descriptors loaded. */
    unbound_on = 0x2ul;
    CHECK_PS("texld 2D, s1 unbound", ps_texture_2d, TOLERANCE, 0ul);
    CHECK(last_info.samplers == 0x3ul);
    unbound_on = 0ul;

    /* The SGPR budget: 88 from s8, four for each constant read. 22 are
     * preloaded; from 23 the constants go through reloaded windows. */
    build_constant_sum(22ul);
    check("22 constants", built, built_count, TOLERANCE, 0ul);
    CHECK(last_info.sgprs == 96ul && last_info.const_windowed == 0ul);
    build_constant_sum(23ul);
    check("23 constants", built, built_count, TOLERANCE, 0ul);
    CHECK(last_info.const_windowed != 0ul && last_info.sgprs <= 96ul);
    build_constant_sum(32ul);
    check("32 constants", built, built_count, TOLERANCE, 0ul);
    CHECK(last_info.const_windowed != 0ul);

    /* Every limit at once, with fog: all 32 constants, then an m4x4 and a
     * mad reading five and three constants each (some long evicted),
     * then every sampler with a constant read between lookups. */
    fog_on = 1ul;
    build_everything();
    check("32 constants, 16 samplers, fog", built, built_count, TOLERANCE,
          0ul);
    CHECK(last_info.const_windowed != 0ul && last_info.windowed != 0ul &&
          last_info.sgprs <= 96ul && last_info.samplers == 0xfffful);
    fog_on = 0ul;

    /* 512 slots (the 512-slot storage before the PS 3.0 claim). How
     * long it lowers to is what an engine's code buffer must hold. */
    build_long();
    check("ps_3_0 of 512 slots over c0-c223", built, built_count, LOOSE,
          0ul);
    printf("INFO vi_ps20: 512 slots lower to %lu words\n",
           (unsigned long)last_info.words);
    CHECK(last_info.words <= V9X_VI_PS20_WORDS_MAX);

    /* fxc's ps_3_0 for V9XD9's Sm3Long (sm3_constants.fx): about 234
     * slots reading every one of c0-c223, past the table's old 160 and
     * an engine entry's 2048 words. */
    CHECK_PS("fxc ps_3_0 Sm3Long: c0-c223, 234 slots", d9_sm3_long_ps,
             LOOSE, 0ul);
    printf("INFO vi_ps20: Sm3Long lowers to %lu words\n",
           (unsigned long)last_info.words);
    (void)d9_sm3_long_vs;
    {
        /* V9XD9's generated 512-slot program for Sm3Long, its c1-c223 as
         * the row sets them: past an engine entry's 2048 words. */
        static v9x_u32 long512[D9_SM3_LONG512_DWORDS];
        static float kept[V9X_VI_PS20_CONSTANTS30][4];
        v9x_u32 count = d9_sm3_long512(long512);
        v9x_u32 k;

        memcpy(kept, app_c, sizeof(kept));
        for (k = 1ul; k < V9X_VI_PS20_CONSTANTS30; ++k) {
            d9_sm3_long512_constant(k, app_c[k]);
        }
        CHECK(count == D9_SM3_LONG512_DWORDS);
        check("V9XD9's generated ps_3_0 Sm3Long: 512 slots", long512,
              count, LOOSE, 0ul);
        CHECK(last_info.words > 2048ul &&
              last_info.words <= V9X_VI_PS20_WORDS_MAX);
        printf("INFO vi_ps20: Sm3Long's 512 slots lower to %lu words\n",
               (unsigned long)last_info.words);
        memcpy(app_c, kept, sizeof(kept));
        (void)d9_sm3_long512_want;
    }

    REFUSED("ps_2_x", ps_version_2x, V9X_STATUS_UNSUPPORTED);
    REFUSED("ps_1_0", ps_version_10, V9X_STATUS_UNSUPPORTED);
    REFUSED("ps_3_0 NORMAL input", ps30_normal, V9X_STATUS_UNSUPPORTED);
    /* c32-c223 and r12-r31 (slice 5e). */
    CHECK_PS("ps_3_0 c32-c223: def, m4x4 rows, in a rep, beside c0-c31",
             ps30_high_consts, TOLERANCE, 0ul);
    CHECK(last_info.table_dwords == V9X_VI_PS20_TABLE30_DWORDS &&
          last_info.const_windowed != 0ul);
    CHECK_PS("ps_3_0 more high constants than windows", ps30_many_consts,
             TOLERANCE, 0ul);
    CHECK_PS("ps_3_0 r11-r31 each from the last", ps30_high_temps,
             TOLERANCE, 0ul);
    CHECK(last_info.vgprs == V9X_VI_PS20_VGPRS30 &&
          last_info.table_dwords == V9X_VI_PS20_TABLE_DWORDS);
    CHECK_PS("ps_3_0 r12 alone", ps30_r12, TOLERANCE, 0ul);
    CHECK(last_info.vgprs == V9X_VI_PS20_VGPRS + 4ul);
    /* fxc's ps_3_0 for V9XD9's Sm3Constants (sm3_high_constants.fx):
     * every fifth of c0-c220 and c223, its literals in c1 and c2. */
    CHECK_PS("fxc ps_3_0 Sm3Constants", d9_sm3_constants_ps, TOLERANCE,
             0ul);
    CHECK(last_info.table_dwords == V9X_VI_PS20_TABLE30_DWORDS);
    (void)d9_sm3_constants_vs;
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Temps: r11-r31", d9_sm3_temps_ps,
             TOLERANCE, 0ul);
    CHECK(last_info.vgprs == V9X_VI_PS20_VGPRS30);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Constants smallest: mov oC0, c40",
             d9_sm3_c40_ps, TOLERANCE, 0ul);
    CHECK(last_info.table_dwords == V9X_VI_PS20_TABLE30_DWORDS);
    /* Sm3LodDeriv's probes (the 4570's red, 2026-12-11). */
    CHECK_PS("V9XD9's hand ps_3_0 Sm3DerivVpos probe", d9_sm3_deriv_vpos_ps,
             TOLERANCE, 0ul);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3DerivInput probe",
             d9_sm3_deriv_input_ps, TOLERANCE, 0ul);
    /* Sm3Limits: the claimed depths, 24 dynamic ifs and 4 loops of 13
     * (28561 iterations). */
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Limits: 24 nested ifs, true",
             d9_sm3_nest24_ps, TOLERANCE, 0ul);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Limits: 24 nested ifs, last false",
             d9_sm3_nest24_false_ps, TOLERANCE, 0ul);
    CHECK_PS("V9XD9's hand ps_3_0 Sm3Limits: 4 nested loops of 13",
             d9_sm3_loop4_ps, TOLERANCE, 0ul);
    REFUSED("ps_3_0 v0[aL] outside a loop", ps30_rel_outside,
            V9X_STATUS_UNSUPPORTED);
    REFUSED("ps_3_0 predicated texld", ps30_pred_tex, V9X_STATUS_UNSUPPORTED);
    REFUSED("ps_1_1 texm3x3tex on a 2D stage", ps11_m3x3tex,
            V9X_STATUS_UNSUPPORTED);
    REFUSED("ps_1_3 _x2 source", ps13_x2_source, V9X_STATUS_UNSUPPORTED);
    REFUSED("ps_1_1 dp4", ps11_dp4, V9X_STATUS_UNSUPPORTED);
    stages14.cube = 0x2ul;
    REFUSED("ps_1_1 texbem on a cube stage", ps11_bem_cube,
            V9X_STATUS_UNSUPPORTED);
    stages14.cube = 0ul;
    REFUSED("oC1", ps_second_target, V9X_STATUS_UNSUPPORTED);
    /* A volume sampler is drawn since slice 5f5 (ps_texture_volume). */
    REFUSED("an unknown sampler type", ps_unknown_sampler,
            V9X_STATUS_UNSUPPORTED);
    test_constants();
    test_ff_stages();

    CHECK(derivatives_checked != 0ul);
    v9x_report_svga_ps();
    printf("INFO vi_ps20: %lu programs held to the interpreter, the largest "
           "%lu words, at most %lu SGPRs, %lu lookups' derivatives\n",
           (unsigned long)checked, (unsigned long)largest,
           (unsigned long)most_sgprs, (unsigned long)derivatives_checked);
    return failures;
}
