/*
 * The shader reference interpreter (v9x_sm_run, include\velocity9x\
 * shader9.h) on hand-assembled shaders, each expected value worked by
 * hand from the instruction's Microsoft Learn page as tabled in
 * docs\specifications\ddi9-on-win9x.md section 6 (the page is named
 * beside each case).
 */
#include <stdio.h>
#include <string.h>
#include "velocity9x/shader9.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define PS(major, minor) (0xffff0000ul | ((major) << 8) | (minor))
#define VS(major, minor) (0xfffe0000ul | ((major) << 8) | (minor))
#define OP(op, length) ((v9x_u32)(op) | ((v9x_u32)(length) << 24))
#define OPC(op, length, cmp) (OP(op, length) | ((v9x_u32)(cmp) << 16))
#define END 0x0000fffful
#define FILEBITS(f) ((((v9x_u32)(f) & 7ul) << 28) | \
                     ((((v9x_u32)(f) >> 3) & 3ul) << 11))
#define DST(f, n, mask) (0x80000000ul | FILEBITS(f) | (n) | \
                         ((v9x_u32)(mask) << 16))
#define SRC(f, n, swz) (0x80000000ul | FILEBITS(f) | (n) | \
                        ((v9x_u32)(swz) << 16))
#define XYZW 0xe4ul
#define XXXX 0x00ul
#define YYYY 0x55ul
#define ZZZZ 0xaaul
#define WWWW 0xfful
#define NEGATE (1ul << 24)
#define NOTMOD (13ul << 24)
#define REL 0x00002000ul
#define PREDICATED 0x10000000ul
/* Floats in def tokens are written as their IEEE bits, the value in the
 * comment above each shader. */
/* Files. */
#define R 0u
#define V 1u
#define C 2u
#define T 3u
#define I 7u
#define OC 8u
#define OD 9u
#define S 10u
#define B 14u
#define AL 15u
#define MISC 17u
#define P 19u

static float fabs_t(float x)
{
    return x < 0.0f ? -x : x;
}

static int close_to(float got, float want)
{
    float scale = fabs_t(want) > 1.0f ? fabs_t(want) : 1.0f;

    return fabs_t(got - want) <= 1.0e-5f * scale;
}

static V9X_SM_INST room[96];
static V9X_SM_PROGRAM program;
static V9X_SM_CONSTANTS constants;
static V9X_SM_QUAD quad;
static V9X_SM_RESULT result;
static V9X_SM_TEXREQ requests[16];
static v9x_u32 request_count;
static float app_c[32][4];

/* The sampler answers (u, v, sampler, 1), so a read-back names what was
 * asked for, and keeps each request. */
static void sample(void *user, const V9X_SM_TEXREQ *req, float rgba[4])
{
    (void)user;
    if (request_count < 16ul) {
        requests[request_count] = *req;
    }
    ++request_count;
    rgba[0] = req->coord[0];
    rgba[1] = req->coord[1];
    rgba[2] = (float)req->sampler;
    rgba[3] = 1.0f;
}

static void reset(void)
{
    memset(&quad, 0, sizeof(quad));
    memset(&result, 0x55, sizeof(result));
    memset(requests, 0, sizeof(requests));
    request_count = 0ul;
    memset(app_c, 0, sizeof(app_c));
    memset(&constants, 0, sizeof(constants));
    constants.c = (const float (*)[4])app_c;
    constants.c_count = 32ul;
}

/* Parse then run; the parse must succeed. */
static v9x_u32 run(const v9x_u32 *tokens, v9x_u32 count)
{
    v9x_u32 where;

    memset(&program, 0, sizeof(program));
    program.inst = room;
    program.room = 96ul;
    if (v9x_sm_parse(tokens, count, &program, &where) != V9X_SM_OK) {
        printf("  parse refused at token %lu\n", (unsigned long)where);
        return 0xfffffffful;
    }
    return v9x_sm_run(&program, &constants, &quad, sample, 0, &result);
}

#define RUN(t) run((t), (v9x_u32)(sizeof(t) / sizeof((t)[0])))

static int oc_is(v9x_u32 lane, v9x_u32 target, float x, float y, float z,
                 float w)
{
    const float *o = result.oc[lane][target];

    return close_to(o[0], x) && close_to(o[1], y) && close_to(o[2], z) && close_to(o[3], w);
}

static void arithmetic_tests(void)
{
    /* ps_2_0 arithmetic (add, mul, mad pages): c0 = (1 2 3 4),
     * c1 = 0.5 everywhere.
     *   add r0, c0, c1      -> (1.5 2.5 3.5 4.5)
     *   mul r1, r0, c1      -> (0.75 1.25 1.75 2.25)
     *   mad r2, c0, c1, -c1 -> (0 0.5 1 1.5)
     *   mov oC0, r2; mov oC1, r1 */
    static const v9x_u32 tokens[] = {
        PS(2, 0),
        OP(81, 5), DST(C, 0, 0xf), 0x3f800000ul, 0x40000000ul, 0x40400000ul, 0x40800000ul,
        OP(81, 5), DST(C, 1, 0xf), 0x3f000000ul, 0x3f000000ul, 0x3f000000ul, 0x3f000000ul,
        OP(2, 3), DST(R, 0, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        OP(5, 3), DST(R, 1, 0xf), SRC(R, 0, XYZW), SRC(C, 1, XYZW),
        OP(4, 4), DST(R, 2, 0xf), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        SRC(C, 1, XYZW) | NEGATE,
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 2, XYZW),
        OP(1, 2), DST(OC, 1, 0xf), SRC(R, 1, XYZW),
        END
    };
    v9x_u32 lane;

    reset();
    CHECK(RUN(tokens) == V9X_SM_OK);
    for (lane = 0ul; lane < V9X_SM_LANES; ++lane) {
        CHECK(oc_is(lane, 0ul, 0.0f, 0.5f, 1.0f, 1.5f));
        CHECK(oc_is(lane, 1ul, 0.75f, 1.25f, 1.75f, 2.25f));
    }
    CHECK(result.killed == 0ul && result.depth_written == 0ul);
}

static void scalar_tests(void)
{
    /* c0 = (4, 0, -8, 0.25), c1 = (-1.25, 2.75, 0, 0).
     *   rcp r0.x, c0.x   -> 0.25            (rcp: 1/x)
     *   rcp r0.y, c0.y   -> +inf            (rcp: 0 gives infinity)
     *   rsq r0.z, c0.z   -> 1/sqrt(8)       (rsq: abs taken)
     *   log r0.w, c0.w   -> -2              (log: log2|x|)
     *   log r1.x, c0.y   -> -FLT_MAX        (log: 0 gives -FLT_MAX)
     *   exp r1.y, c0.z   -> 2^-8 = 1/256    (exp: 2^x)
     *   pow r1.z, c0.z, c0.w -> |-8|^0.25   (pow: abs(src0)^src1)
     *   frc r1.w, c1.x   -> -1.25 - floor(-1.25) = 0.75 (frc)
     *   cmp r2, c1, c0, -c0 -> (-4, 0, -8, 0.25)  (cmp: src0 >= 0)
     *   oC0 = r0, oC1 = r1, oC2 = r2 */
    static const v9x_u32 tokens[] = {
        PS(2, 0),
        OP(81, 5), DST(C, 0, 0xf), 0x40800000ul, 0x00000000ul, 0xc1000000ul, 0x3e800000ul,
        OP(81, 5), DST(C, 1, 0xf), 0xbfa00000ul, 0x40300000ul, 0x00000000ul, 0x00000000ul,
        OP(6, 2), DST(R, 0, 0x1), SRC(C, 0, XXXX),
        OP(6, 2), DST(R, 0, 0x2), SRC(C, 0, YYYY),
        OP(7, 2), DST(R, 0, 0x4), SRC(C, 0, ZZZZ),
        OP(15, 2), DST(R, 0, 0x8), SRC(C, 0, WWWW),
        OP(15, 2), DST(R, 1, 0x1), SRC(C, 0, YYYY),
        OP(14, 2), DST(R, 1, 0x2), SRC(C, 0, ZZZZ),
        OP(32, 3), DST(R, 1, 0x4), SRC(C, 0, ZZZZ), SRC(C, 0, WWWW),
        OP(19, 2), DST(R, 1, 0x8), SRC(C, 1, XXXX),
        OP(88, 4), DST(R, 2, 0xf), SRC(C, 1, XYZW), SRC(C, 0, XYZW),
        SRC(C, 0, XYZW) | NEGATE,
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        OP(1, 2), DST(OC, 1, 0xf), SRC(R, 1, XYZW),
        OP(1, 2), DST(OC, 2, 0xf), SRC(R, 2, XYZW),
        END
    };
    const float *o;

    reset();
    CHECK(RUN(tokens) == V9X_SM_OK);
    o = result.oc[0][0];
    CHECK(close_to(o[0], 0.25f) && o[1] > 3.4e38f && o[1] == o[1] * 2.0f);
    CHECK(close_to(o[2], 0.35355339f) && close_to(o[3], -2.0f));
    o = result.oc[0][1];
    /* -FLT_MAX, finite: half of it is above -1.8e38, half of -inf is not
     * (a literal past FLT_MAX would itself round to infinity). */
    CHECK(o[0] < -3.4e38f && o[0] * 0.5f > -1.8e38f);
    CHECK(close_to(o[1], 0.00390625f) && close_to(o[2], 1.68179283f) &&
          close_to(o[3], 0.75f));
    CHECK(oc_is(3ul, 2ul, -4.0f, 0.0f, -8.0f, 0.25f));
}

static void vector_tests(void)
{
    /* dp2add (dp2add page: s0.x*s1.x + s0.y*s1.y + s2.replicate),
     * crs (crs page: right-handed cross of xyz), nrm (nrm page: all four
     * scaled by 1/sqrt(x^2+y^2+z^2), FLT_MAX for a zero vector).
     * c0 = (4 0 -8 0.25), c1 = (-1.25 2.75 0 0), c2 = (1 0 0 0),
     * c3 = (0 1 0 0), c4 = (3 0 4 2), c5 = (0 0 0 1).
     *   dp2add r0.x, c0, c1, c0.w -> -5 + 0 + 0.25 = -4.75
     *   crs r1.xyz, c2, c3        -> (0 0 1)
     *   mov r1.w, r0.x            -> oC0 = (0 0 1 -4.75)
     *   nrm r2, c4                -> (0.6 0 0.8 0.4) = oC1
     *   nrm r3, c5                -> w = 1 * FLT_MAX = oC2.w */
    static const v9x_u32 tokens[] = {
        PS(2, 0),
        OP(81, 5), DST(C, 0, 0xf), 0x40800000ul, 0x00000000ul, 0xc1000000ul, 0x3e800000ul,
        OP(81, 5), DST(C, 1, 0xf), 0xbfa00000ul, 0x40300000ul, 0x00000000ul, 0x00000000ul,
        OP(81, 5), DST(C, 2, 0xf), 0x3f800000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
        OP(81, 5), DST(C, 3, 0xf), 0x00000000ul, 0x3f800000ul, 0x00000000ul, 0x00000000ul,
        OP(81, 5), DST(C, 4, 0xf), 0x40400000ul, 0x00000000ul, 0x40800000ul, 0x40000000ul,
        OP(81, 5), DST(C, 5, 0xf), 0x00000000ul, 0x00000000ul, 0x00000000ul, 0x3f800000ul,
        OP(90, 4), DST(R, 0, 0x1), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        SRC(C, 0, WWWW),
        OP(33, 3), DST(R, 1, 0x7), SRC(C, 2, XYZW), SRC(C, 3, XYZW),
        OP(1, 2), DST(R, 1, 0x8), SRC(R, 0, XXXX),
        OP(36, 2), DST(R, 2, 0xf), SRC(C, 4, XYZW),
        OP(36, 2), DST(R, 3, 0xf), SRC(C, 5, XYZW),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 1, XYZW),
        OP(1, 2), DST(OC, 1, 0xf), SRC(R, 2, XYZW),
        OP(1, 2), DST(OC, 2, 0xf), SRC(R, 3, XYZW),
        END
    };

    reset();
    CHECK(RUN(tokens) == V9X_SM_OK);
    CHECK(oc_is(1ul, 0ul, 0.0f, 0.0f, 1.0f, -4.75f));
    CHECK(oc_is(1ul, 1ul, 0.6f, 0.0f, 0.8f, 0.4f));
    CHECK(result.oc[1][2][3] > 3.4e38f && result.oc[1][2][0] == 0.0f);
}

static void sincos_tests(void)
{
    /* sincos page: 2.x writes .x = cos, .y = sin, with D3DSINCOSCONST1/2
     * as two constant sources; 3.0 has no constants. Angle pi/2. */
    static const v9x_u32 ps20[] = {
        PS(2, 0),
        OP(81, 5), DST(C, 0, 0xf), 0x3fc90fdbul, 0x00000000ul, 0x00000000ul,
        0x00000000ul,
        OP(81, 5), DST(C, 1, 0xf), 0xb5d00d01ul, 0xb7b60b61ul,
        0x3b2aaaabul, 0x39888889ul,
        OP(81, 5), DST(C, 2, 0xf), 0xbcaaaaabul, 0xbe000000ul,
        0x3f800000ul, 0x3f000000ul,
        OP(1, 2), DST(R, 0, 0xf), SRC(C, 1, XYZW),
        OP(37, 4), DST(R, 0, 0x3), SRC(C, 0, XXXX), SRC(C, 1, XYZW),
        SRC(C, 2, XYZW),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };
    static const v9x_u32 ps30[] = {
        PS(3, 0),
        OP(81, 5), DST(C, 0, 0xf), 0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
        OP(1, 2), DST(R, 0, 0xf), SRC(C, 0, XYZW),
        OP(37, 2), DST(R, 0, 0x3), SRC(C, 0, XXXX),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };

    reset();
    CHECK(RUN(ps20) == V9X_SM_OK);
    CHECK(close_to(result.oc[0][0][0], 0.0f) && close_to(result.oc[0][0][1], 1.0f));
    reset();
    CHECK(RUN(ps30) == V9X_SM_OK);
    CHECK(oc_is(2ul, 0ul, 1.0f, 0.0f, 0.0f, 0.0f));
}

static void quad_coords(void)
{
    /* t0 across the quad: u steps 0.25 a pixel in x, v 0.5 in y. */
    quad.t[0][0][0] = 0.0f;  quad.t[0][0][1] = 0.0f;
    quad.t[1][0][0] = 0.25f; quad.t[1][0][1] = 0.0f;
    quad.t[2][0][0] = 0.0f;  quad.t[2][0][1] = 0.5f;
    quad.t[3][0][0] = 0.25f; quad.t[3][0][1] = 0.5f;
}

static void texture_tests(void)
{
    /* texld page: a 2D sampler reads .xy; the level from the quad's
     * derivatives. dcl t0.xy; dcl_2d s2; texld r0, t0, s2. */
    static const v9x_u32 texld[] = {
        PS(2, 0),
        OP(31, 2), 0x80000000ul, DST(T, 0, 0x3),
        OP(31, 2), 0x90000000ul, DST(S, 2, 0xf),
        OP(66, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 2, XYZW),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };
    /* texldp page: every coordinate over w first; texldb: w added to the
     * level. */
    static const v9x_u32 texldp[] = {
        PS(2, 0),
        OP(31, 2), 0x80000000ul, DST(T, 0, 0xf),
        OP(31, 2), 0x90000000ul, DST(S, 0, 0xf),
        OPC(66, 3, 1), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 0, XYZW),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };
    static const v9x_u32 texldb[] = {
        PS(2, 0),
        OP(31, 2), 0x80000000ul, DST(T, 0, 0xf),
        OP(31, 2), 0x90000000ul, DST(S, 0, 0xf),
        OPC(66, 3, 2), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 0, XYZW),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };
    /* texldl page (ps_3_0): the level is src0.w. */
    static const v9x_u32 texldl[] = {
        PS(3, 0),
        OP(31, 2), 0x80000005ul, DST(V, 0, 0xf),
        OP(31, 2), 0x90000000ul, DST(S, 1, 0xf),
        OP(95, 3), DST(R, 0, 0xf), SRC(V, 0, XYZW), SRC(S, 1, XYZW),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };
    v9x_u32 lane;

    reset();
    quad_coords();
    CHECK(RUN(texld) == V9X_SM_OK);
    CHECK(request_count == 4ul);
    for (lane = 0ul; lane < 4ul; ++lane) {
        CHECK(requests[lane].sampler == 2ul && requests[lane].type == 2ul &&
              requests[lane].lod == V9X_SM_LOD_IMPLICIT);
        CHECK(close_to(requests[lane].ddx[0], 0.25f) &&
              close_to(requests[lane].ddx[1], 0.0f) &&
              close_to(requests[lane].ddy[0], 0.0f) &&
              close_to(requests[lane].ddy[1], 0.5f));
    }
    CHECK(oc_is(3ul, 0ul, 0.25f, 0.5f, 2.0f, 1.0f));

    reset();
    quad_coords();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad.t[lane][0][3] = 2.0f;
    }
    CHECK(RUN(texldp) == V9X_SM_OK);
    CHECK(oc_is(3ul, 0ul, 0.125f, 0.25f, 0.0f, 1.0f));
    CHECK(close_to(requests[0].ddx[0], 0.125f) && close_to(requests[0].ddy[1], 0.25f));

    reset();
    quad_coords();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad.t[lane][0][3] = -1.5f;
    }
    CHECK(RUN(texldb) == V9X_SM_OK);
    CHECK(requests[1].lod == V9X_SM_LOD_BIASED &&
          close_to(requests[1].value, -1.5f) && close_to(requests[1].coord[0], 0.25f));

    reset();
    quad.v[2][0][0] = 0.75f;
    quad.v[2][0][3] = 3.0f;
    CHECK(RUN(texldl) == V9X_SM_OK);
    CHECK(requests[2].lod == V9X_SM_LOD_EXPLICIT &&
          close_to(requests[2].value, 3.0f) && requests[2].sampler == 1ul);
    CHECK(oc_is(2ul, 0ul, 0.75f, 0.0f, 1.0f, 1.0f));
}

static void derivative_tests(void)
{
    /* dsx, dsy (ps_2_x): the change to the right and downwards, taken
     * across the quad (fine: each row and column its own). */
    static const v9x_u32 tokens[] = {
        PS(2, 1),
        OP(31, 2), 0x80000000ul, DST(T, 0, 0x3),
        OP(91, 2), DST(R, 0, 0xf), SRC(T, 0, XYZW),
        OP(92, 2), DST(R, 1, 0xf), SRC(T, 0, XYZW),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        OP(1, 2), DST(OC, 1, 0xf), SRC(R, 1, XYZW),
        END
    };
    v9x_u32 lane;

    reset();
    quad_coords();
    quad.t[3][0][0] = 0.5f;     /* the bottom row steps 0.5 */
    CHECK(RUN(tokens) == V9X_SM_OK);
    CHECK(close_to(result.oc[0][0][0], 0.25f) && close_to(result.oc[1][0][0], 0.25f));
    CHECK(close_to(result.oc[2][0][0], 0.5f) && close_to(result.oc[3][0][0], 0.5f));
    for (lane = 0ul; lane < 4ul; ++lane) {
        CHECK(close_to(result.oc[lane][1][1], 0.5f));
    }
    CHECK(close_to(result.oc[1][1][0], 0.25f) && close_to(result.oc[0][1][0], 0.0f));
}

static void kill_tests(void)
{
    /* texkill page: the pixel is discarded when any of x, y, z < 0; w
     * is not tested. */
    static const v9x_u32 tokens[] = {
        PS(2, 0),
        OP(31, 2), 0x80000000ul, DST(T, 0, 0xf),
        OP(65, 1), DST(T, 0, 0xf),
        OP(1, 2), DST(OC, 0, 0xf), SRC(T, 0, XYZW),
        END
    };

    reset();
    quad.t[1][0][3] = -1.0f;    /* w only: kept */
    quad.t[2][0][1] = -0.5f;    /* y: killed */
    CHECK(RUN(tokens) == V9X_SM_OK);
    CHECK(result.killed == 0x4ul);
}

static void flow_tests(void)
{
    /* rep page: i.x is the count. if b, else, endif. if_lt per lane:
     * the block runs where the comparison holds (the page's example).
     * i0 = (3 0 0 0), b0 true, c0 = (1 0 0.5 0).
     *   mov r0, c0.y; rep i0; add r0.x, r0.x, c0.x; endrep  -> r0.x = 3
     *   if b0; mov r0.y, c0.x; else; mov r0.y, -c0.x; endif -> r0.y = 1
     *   if_lt v0.x, c0.z; mov r0.z, c0.x; else; mov r0.z, c0.y; endif
     *     -> r0.z = 1 where v0.x < 0.5, else 0
     *   oC0 = r0 */
    static const v9x_u32 tokens[] = {
        PS(2, 1),
        OP(31, 2), 0x80000000ul, DST(V, 0, 0xf),
        OP(48, 5), DST(I, 0, 0xf), 3ul, 0ul, 0ul, 0ul,
        OP(47, 2), DST(B, 0, 0xf), 1ul,
        OP(81, 5), DST(C, 0, 0xf), 0x3f800000ul, 0x00000000ul, 0x3f000000ul, 0x00000000ul,
        OP(1, 2), DST(R, 0, 0xf), SRC(C, 0, YYYY),
        OP(38, 1), SRC(I, 0, XXXX),
        OP(2, 3), DST(R, 0, 0x1), SRC(R, 0, XXXX), SRC(C, 0, XXXX),
        OP(39, 0),
        OP(40, 1), SRC(B, 0, XXXX),
        OP(1, 2), DST(R, 0, 0x2), SRC(C, 0, XXXX),
        OP(42, 0),
        OP(1, 2), DST(R, 0, 0x2), SRC(C, 0, XXXX) | NEGATE,
        OP(43, 0),
        OPC(41, 2, 4), SRC(V, 0, XXXX), SRC(C, 0, ZZZZ),
        OP(1, 2), DST(R, 0, 0x4), SRC(C, 0, XXXX),
        OP(42, 0),
        OP(1, 2), DST(R, 0, 0x4), SRC(C, 0, YYYY),
        OP(43, 0),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };

    reset();
    quad.v[0][0][0] = 0.25f;
    quad.v[1][0][0] = 0.75f;
    quad.v[2][0][0] = 0.5f;     /* not less: else branch */
    quad.v[3][0][0] = -1.0f;
    CHECK(RUN(tokens) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 3.0f, 1.0f, 1.0f, 0.0f));
    CHECK(oc_is(1ul, 0ul, 3.0f, 1.0f, 0.0f, 0.0f));
    CHECK(oc_is(2ul, 0ul, 3.0f, 1.0f, 0.0f, 0.0f));
    CHECK(oc_is(3ul, 0ul, 3.0f, 1.0f, 1.0f, 0.0f));
}

static void loop_tests(void)
{
    /* loop page (ps_3_0): i.x the count, i.y aL's start, i.z its step.
     * i0 = (4 1 2 0), c_n = n in x for n = 0-7, so aL = 1 3 5 7 and the
     * sum of c[aL].x is 16. Then a second loop, i1 = (8 0 1 0), adds 1
     * a turn and breaks per lane once r1.x >= v0.x:
     *   loop aL, i1; breakc_ge r1.x, v0.x; add r1.x, r1.x, c1.x; endloop
     * leaves r1.x = ceil(v0.x) (at most 8). */
    static const v9x_u32 tokens[] = {
        PS(3, 0),
        OP(31, 2), 0x80000005ul, DST(V, 0, 0xf),
        OP(48, 5), DST(I, 0, 0xf), 4ul, 1ul, 2ul, 0ul,
        OP(48, 5), DST(I, 1, 0xf), 8ul, 0ul, 1ul, 0ul,
        OP(81, 5), DST(C, 8, 0xf), 0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
        OP(1, 2), DST(R, 0, 0xf), SRC(C, 8, XYZW),
        OP(1, 2), DST(R, 1, 0xf), SRC(C, 8, XYZW),
        OP(27, 2), SRC(AL, 0, XYZW), SRC(I, 0, XYZW),
        OP(2, 4), DST(R, 0, 0x1), SRC(R, 0, XXXX), SRC(C, 0, XXXX) | REL,
        SRC(AL, 0, XXXX),
        OP(29, 0),
        OP(27, 2), SRC(AL, 0, XYZW), SRC(I, 1, XYZW),
        OPC(45, 2, 3), SRC(R, 1, XXXX), SRC(V, 0, XXXX),
        OP(2, 3), DST(R, 1, 0x1), SRC(R, 1, XXXX), SRC(C, 1, XXXX),
        OP(29, 0),
        OP(1, 2), DST(R, 0, 0x2), SRC(R, 1, XXXX),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };
    v9x_u32 n;

    reset();
    for (n = 0ul; n < 8ul; ++n) {
        app_c[n][0] = (float)n;
    }
    quad.v[0][0][0] = 2.0f;
    quad.v[1][0][0] = 0.0f;
    quad.v[2][0][0] = 5.5f;
    quad.v[3][0][0] = 100.0f;
    CHECK(RUN(tokens) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 16.0f, 2.0f, 0.0f, 0.0f));
    CHECK(oc_is(1ul, 0ul, 16.0f, 0.0f, 0.0f, 0.0f));
    CHECK(oc_is(2ul, 0ul, 16.0f, 6.0f, 0.0f, 0.0f));
    CHECK(oc_is(3ul, 0ul, 16.0f, 8.0f, 0.0f, 0.0f));
}

static void predicate_tests(void)
{
    /* setp_comp page: per channel, into p0; a predicated write goes only
     * to channels whose predicate holds; !p0 negates.
     *   setp_gt p0, v0, c0   (c0 = 0.5)
     *   mov r0, c1.y         (c1 = (1 0 0 0))
     *   (p0) mov r0, c1.x    -> 1 where v0 > 0.5, per channel
     *   (!p0) mov r1, c1.x   -> 1 where not
     *   oC0 = r0, oC1 = r1 */
    static const v9x_u32 tokens[] = {
        PS(2, 1),
        OP(31, 2), 0x80000000ul, DST(V, 0, 0xf),
        OP(81, 5), DST(C, 0, 0xf), 0x3f000000ul, 0x3f000000ul, 0x3f000000ul, 0x3f000000ul,
        OP(81, 5), DST(C, 1, 0xf), 0x3f800000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
        OPC(94, 3, 1), DST(P, 0, 0xf), SRC(V, 0, XYZW), SRC(C, 0, XYZW),
        OP(1, 2), DST(R, 0, 0xf), SRC(C, 1, YYYY),
        OP(1, 2), DST(R, 1, 0xf), SRC(C, 1, YYYY),
        OP(1, 3) | PREDICATED, DST(R, 0, 0xf), SRC(P, 0, XYZW),
        SRC(C, 1, XXXX),
        OP(1, 3) | PREDICATED, DST(R, 1, 0xf), SRC(P, 0, XYZW) | NOTMOD,
        SRC(C, 1, XXXX),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        OP(1, 2), DST(OC, 1, 0xf), SRC(R, 1, XYZW),
        END
    };

    reset();
    quad.v[1][0][0] = 1.0f;
    quad.v[1][0][1] = 0.5f;
    quad.v[1][0][2] = 0.75f;
    quad.v[1][0][3] = -1.0f;
    CHECK(RUN(tokens) == V9X_SM_OK);
    CHECK(oc_is(1ul, 0ul, 1.0f, 0.0f, 1.0f, 0.0f));
    CHECK(oc_is(1ul, 1ul, 0.0f, 1.0f, 0.0f, 1.0f));
    CHECK(oc_is(0ul, 0ul, 0.0f, 0.0f, 0.0f, 0.0f));
}

static void misc_tests(void)
{
    /* oDepth (Output Depth Register page) replaces the depth; vPos holds
     * the pixel's x and y; vFace below 0 is a back face (ps_3_0
     * registers page). c0 = (0.25 0 0 0) from the application, c1 by def.
     *   dcl vPos.xy; dcl vFace
     *   mov oDepth, c0.x
     *   mov r0.xy, vPos
     *   mov r0.zw, c1.x
     *   if_lt vFace, c1.x; mov r0.z, c1.y; endif   (c1 = (0 1 0 0))
     *   oC0 = r0 */
    static const v9x_u32 tokens[] = {
        PS(3, 0),
        OP(31, 2), 0x80000000ul, DST(MISC, 0, 0x3),
        OP(31, 2), 0x80000000ul, DST(MISC, 1, 0x1),
        OP(81, 5), DST(C, 1, 0xf), 0x00000000ul, 0x3f800000ul, 0x00000000ul, 0x00000000ul,
        OP(1, 2), DST(OD, 0, 0x1), SRC(C, 0, XXXX),
        OP(1, 2), DST(R, 0, 0x3), SRC(MISC, 0, XYZW),
        OP(1, 2), DST(R, 0, 0xc), SRC(C, 1, XXXX),
        OPC(41, 2, 4), SRC(MISC, 1, XXXX), SRC(C, 1, XXXX),
        OP(1, 2), DST(R, 0, 0x4), SRC(C, 1, YYYY),
        OP(43, 0),
        OP(1, 2), DST(OC, 0, 0xf), SRC(R, 0, XYZW),
        END
    };

    reset();
    app_c[0][0] = 0.25f;
    app_c[1][1] = 7.0f;         /* replaced by the shader's def */
    quad.pos[3][0] = 11.0f;
    quad.pos[3][1] = 21.0f;
    quad.face = -1.0f;
    CHECK(RUN(tokens) == V9X_SM_OK);
    CHECK(result.depth_written == 0xful && close_to(result.depth[2], 0.25f));
    CHECK(oc_is(3ul, 0ul, 11.0f, 21.0f, 1.0f, 0.0f));
    quad.face = 1.0f;
    CHECK(v9x_sm_run(&program, &constants, &quad, sample, 0, &result) ==
          V9X_SM_OK);
    CHECK(oc_is(3ul, 0ul, 11.0f, 21.0f, 0.0f, 0.0f));
}

/*
 * Pixel shader 1.4 (DirectX 9 step 4e; docs\specifications\
 * ddi9-on-win9x.md section 6, from the Microsoft Learn pages named
 * there). 1.x tokens carry no length. Every case runs with
 * PixelShader1xMaxValue 8, the least a 1.4 device may claim.
 */
#define MOD(m)     ((v9x_u32)(m) << 24)
#define SHIFT(s)   ((v9x_u32)(s) << 24)
#define SAT14      0x00100000ul
#define XYWW       0xf4ul          /* .xyw: x y w w */

static V9X_SM_STAGES stages14;

static void reset14(void)
{
    reset();
    memset(&stages14, 0, sizeof(stages14));
    constants.stages = &stages14;
    constants.ps1x_max = 8.0f;
}

static void ps14_tests(void)
{
    /* texcrd page: the first three channels copied, the fourth left (a
     * .rgb mask); _dw.xyw gives x/w and y/w (modifiers page). t0 =
     * (0.5, 0.25, 0.75, 0.5) in every lane.
     *   texcrd r0.rgb, t0          -> (0.5 0.25 0.75)
     *   texcrd r1.rg, t0_dw.xyw    -> (1 0.5)
     *   mov r0.a, r1.g             -> a 0.5 */
    static const v9x_u32 texcrd[] = {
        PS(1, 4),
        OP(64, 0), DST(R, 0, 0x7), SRC(T, 0, XYZW),
        OP(64, 0), DST(R, 1, 0x3), SRC(T, 0, XYWW) | MOD(10),
        OP(1, 0), DST(R, 0, 0x8), SRC(R, 1, YYYY),
        END
    };
    /* texld page: stage N is the destination's number, coordinates the
     * source's; _dz in phase 2 divides by z, and gives 1 where z is 0
     * (modifiers page). phase page: temporaries' alpha does not persist
     * (0 here). t1 = (0.25, 0.5, 0, 1); the sampler answers (u, v,
     * stage, 1).
     *   texld r1, t1        -> (0.25 0.5 1 1)
     *   texcrd r2.rgb, t1   -> (0.25 0.5 0)
     *   phase               -> r1.a 0
     *   texld r3, r2_dz     -> stage 3 at (1, 1): (1 1 3 1)
     *   mul r0, r1, r3      -> (0.25 0.5 3 0) */
    static const v9x_u32 texld[] = {
        PS(1, 4),
        OP(66, 0), DST(R, 1, 0xf), SRC(T, 1, XYZW),
        OP(64, 0), DST(R, 2, 0x7), SRC(T, 1, XYZW),
        0x0000fffdul,
        OP(66, 0), DST(R, 3, 0xf), SRC(R, 2, XYZW) | MOD(9),
        OP(5, 0), DST(R, 0, 0xf), SRC(R, 1, XYZW), SRC(R, 3, XYZW),
        END
    };
    /* bem page: r = src0.r + M00 src1.r + M10 src1.g, g = src0.g + M01
     * src1.r + M11 src1.g, M stage 1's (the destination's number):
     * (0.5, 0.25, -0.5, 1). c0 = (0.1, 0.2), c1 = (0.4, 0.6).
     *   bem r1.rg, c0, c1   -> (0.1 + 0.2 - 0.3, 0.2 + 0.1 + 0.6)
     *   phase; mov r0, r1   -> (0 0.9 0 0) */
    static const v9x_u32 bem[] = {
        PS(1, 4),
        OP(81, 0), DST(C, 0, 0xf), 0x3dcccccdul, 0x3e4ccccdul, 0ul, 0ul,
        OP(81, 0), DST(C, 1, 0xf), 0x3ecccccdul, 0x3f19999aul, 0ul, 0ul,
        OP(89, 0), DST(R, 1, 0x3), SRC(C, 0, XYZW), SRC(C, 1, XYZW),
        0x0000fffdul,
        OP(1, 0), DST(R, 0, 0xf), SRC(R, 1, XYZW),
        END
    };
    /* texdepth page: depth r5.r / r5.g, 1 where r5.g is 0. t2 = (0.6,
     * 0.8) in lane 0, (0.6, 0) in lane 1.
     *   texcrd r5.rgb, t2; phase; texdepth r5; mov r0, t... (c0) */
    static const v9x_u32 texdepth[] = {
        PS(1, 4),
        OP(81, 0), DST(C, 0, 0xf), 0x3f800000ul, 0ul, 0ul, 0x3f800000ul,
        OP(64, 0), DST(R, 5, 0x7), SRC(T, 2, XYZW),
        0x0000fffdul,
        OP(87, 0), DST(R, 5, 0xf),
        OP(1, 0), DST(R, 0, 0xf), SRC(C, 0, XYZW),
        END
    };
    /* Modifiers (source modifiers page, destination modifiers page;
     * ddi8-on-win9x.md's 1.x rule: shifted, then saturated or held to
     * +-max): c0 = (2, -3, 0.5, 0.25) read as (1, -1, 0.5, 0.25), the
     * registers page's -1 to 1. t0 = (0.5, 0.25, 0.75, .5).
     *   texcrd r1.rgb, t0               -> (0.5 0.25 0.75 0)
     *   add_x8 r2, r1_x2, r1_bx2        -> (1 0 2 -1) x 8 = (8 0 8 -8)
     *   mul_d8 r3, r2, 1-r1             -> (4 0 2 -8) / 8
     *                                    = (0.5 0 0.25 -1)
     *   add r0, r3, c0                  -> (1.5 -1 0.75 -0.75) */
    static const v9x_u32 modifiers[] = {
        PS(1, 4),
        OP(81, 0), DST(C, 0, 0xf), 0x40000000ul, 0xc0400000ul, 0x3f000000ul,
            0x3e800000ul,
        OP(64, 0), DST(R, 1, 0x7), SRC(T, 0, XYZW),
        OP(2, 0), DST(R, 2, 0xf) | SHIFT(3), SRC(R, 1, XYZW) | MOD(7),
            SRC(R, 1, XYZW) | MOD(4),
        OP(5, 0), DST(R, 3, 0xf) | SHIFT(13), SRC(R, 2, XYZW),
            SRC(R, 1, XYZW) | MOD(6),
        OP(2, 0), DST(R, 0, 0xf), SRC(R, 3, XYZW), SRC(C, 0, XYZW),
        END
    };
    /* cnd page, 1.4: per component, src1 where src0 > 0.5 (strictly);
     * texkill page, 1.4: the register's first three components.
     *   texcrd r1.rgb, t0 ((0.5 0.25 0.75)); texcrd r2.rgb, t1
     *   cnd r0, r1, c0, c1 -> (c1 c1 c0); r0.a from c1
     *   texkill r2 (t1 = (0.25, -0.5, 0) in lane 2 only) */
    static const v9x_u32 cnd[] = {
        PS(1, 4),
        OP(81, 0), DST(C, 0, 0xf), 0x3f800000ul, 0x3f800000ul,
            0x3f800000ul, 0x3f800000ul,
        OP(81, 0), DST(C, 1, 0xf), 0ul, 0ul, 0ul, 0ul,
        OP(64, 0), DST(R, 1, 0x7), SRC(T, 0, XYZW),
        OP(64, 0), DST(R, 2, 0x7), SRC(T, 1, XYZW),
        OP(80, 0), DST(R, 0, 0xf), SRC(R, 1, XYZW), SRC(C, 0, XYZW),
            SRC(C, 1, XYZW),
        OP(65, 0), DST(R, 2, 0xf),
        END
    };
    v9x_u32 lane;

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad.t[lane][0][0] = 0.5f;
        quad.t[lane][0][1] = 0.25f;
        quad.t[lane][0][2] = 0.75f;
        quad.t[lane][0][3] = 0.5f;
    }
    CHECK(RUN(texcrd) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 0.5f, 0.25f, 0.75f, 0.5f));

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad.t[lane][1][0] = 0.25f;
        quad.t[lane][1][1] = 0.5f;
        quad.t[lane][1][2] = 0.0f;
        quad.t[lane][1][3] = 1.0f;
    }
    CHECK(RUN(texld) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 0.25f, 0.5f, 3.0f, 0.0f));
    CHECK(request_count == 8ul);
    CHECK(requests[0].sampler == 1ul && requests[0].type == 2ul &&
          close_to(requests[0].coord[0], 0.25f) &&
          close_to(requests[0].coord[1], 0.5f));
    CHECK(requests[4].sampler == 3ul &&
          close_to(requests[4].coord[0], 1.0f) &&
          close_to(requests[4].coord[1], 1.0f));

    reset14();
    stages14.bump[1][0] = 0.5f;
    stages14.bump[1][1] = 0.25f;
    stages14.bump[1][2] = -0.5f;
    stages14.bump[1][3] = 1.0f;
    CHECK(RUN(bem) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 0.0f, 0.9f, 0.0f, 0.0f));

    reset14();
    quad.t[0][2][0] = 0.6f;
    quad.t[0][2][1] = 0.8f;
    quad.t[1][2][0] = 0.6f;
    quad.t[1][2][1] = 0.0f;
    CHECK(RUN(texdepth) == V9X_SM_OK);
    CHECK(close_to(result.depth[0], 0.75f) && close_to(result.depth[1], 1.0f));
    CHECK((result.depth_written & 3ul) == 3ul);

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad.t[lane][0][0] = 0.5f;
        quad.t[lane][0][1] = 0.25f;
        quad.t[lane][0][2] = 0.75f;
        quad.t[lane][0][3] = 0.5f;
    }
    CHECK(RUN(modifiers) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 1.5f, -1.0f, 0.75f, -0.75f));

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad.t[lane][0][0] = 0.5f;
        quad.t[lane][0][1] = 0.25f;
        quad.t[lane][0][2] = 0.75f;
    }
    quad.t[2][1][0] = 0.25f;
    quad.t[2][1][1] = -0.5f;
    CHECK(RUN(cnd) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 0.0f, 0.0f, 1.0f, 0.0f));
    CHECK(result.killed == 0x4ul);
}

/*
 * Pixel shader 1.2 and 1.3 (step 4e): the 1.1 rules (ddi8-on-win9x.md
 * section 6) and the texture instructions the 1.2 and 1.3 pages add,
 * as ddi9-on-win9x.md section 6 tables them. Stage N is the
 * destination's number; tN after a lookup is the texture register.
 * The sampler answers (u, v, stage, 1); t0's lookup at (0.5, 0.25)
 * gives n = (0.5, 0.25, 0, 1) in every case.
 */
static void quad_tex(v9x_u32 lane, v9x_u32 set, float x, float y, float z,
                     float w)
{
    quad.t[lane][set][0] = x;
    quad.t[lane][set][1] = y;
    quad.t[lane][set][2] = z;
    quad.t[lane][set][3] = w;
}

static void ps13_tests(void)
{
    /* texreg2ar, texreg2gb, texreg2rgb pages: stage m at (tn.a, tn.r),
     * (tn.g, tn.b), (tn.r, tn.g[, tn.b]); a 2D stage takes two.
     *   tex t0               -> (0.5 0.25 0 1)
     *   texreg2ar t1, t0     -> stage 1 at (1, 0.5):   (1 0.5 1 1)
     *   texreg2gb t2, t0     -> stage 2 at (0.25, 0):  (0.25 0 2 1)
     *   texreg2rgb t3, t1    -> stage 3 at (1, 0.5):   (1 0.5 3 1)
     *   mul r0, t2, t3       -> (0.25 0 6 1) */
    static const v9x_u32 reg2[] = {
        PS(1, 3),
        OP(66, 0), DST(T, 0, 0xf),
        OP(69, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
        OP(70, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
        OP(82, 0), DST(T, 3, 0xf), SRC(T, 1, XYZW),
        OP(5, 0), DST(R, 0, 0xf), SRC(T, 2, XYZW), SRC(T, 3, XYZW),
        END
    };
    /* texm3x2pad, texm3x2tex pages: u = set 1 . n, v = set 2 . n, stage
     * 2 sampled. Set 1 (1, 2, 0) gives 1, set 2 (0, 4, 1) gives 1.
     *   -> stage 2 at (1, 1): (1 1 2 1) */
    static const v9x_u32 m3x2[] = {
        PS(1, 1),
        OP(66, 0), DST(T, 0, 0xf),
        OP(71, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
        OP(72, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
        OP(1, 0), DST(R, 0, 0xf), SRC(T, 2, XYZW),
        END
    };
    /* texm3x2depth page (1.3): z = set 1 . n, w = set 2 . n, depth z / w,
     * 1 where w is 0. Lane 0's set 2 (4, 0, 0) gives w 2, depth 0.5;
     * lane 1's (0, 0, 0) gives w 0, depth 1. */
    static const v9x_u32 m3x2depth[] = {
        PS(1, 3),
        OP(66, 0), DST(T, 0, 0xf),
        OP(71, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
        OP(84, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
        OP(1, 0), DST(R, 0, 0xf), SRC(T, 0, XYZW),
        END
    };
    /* texdp3 page (1.2): set 1 . n replicated to all four; texdp3tex
     * page: stage 2 at (set 2 . n, 0, 0). Set 1 (1, 2, 0) gives 1, set 2
     * (0, 2, 0) gives 0.5.
     *   mul r0, t1, t2   -> (1 1 1 1) (0.5 0 2 1) = (0.5 0 2 1) */
    static const v9x_u32 dp3[] = {
        PS(1, 2),
        OP(66, 0), DST(T, 0, 0xf),
        OP(85, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
        OP(83, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
        OP(5, 0), DST(R, 0, 0xf), SRC(T, 1, XYZW), SRC(T, 2, XYZW),
        END
    };
    /* texm3x3 page (1.2): (u', v', w', 1), no lookup. Sets 1-3 (1, 2,
     * 0), (0, 2, 0), (-1, 0, 0) give 1, 0.5, -0.5. */
    static const v9x_u32 m3x3[] = {
        PS(1, 2),
        OP(66, 0), DST(T, 0, 0xf),
        OP(73, 0), DST(T, 1, 0xf), SRC(T, 0, XYZW),
        OP(73, 0), DST(T, 2, 0xf), SRC(T, 0, XYZW),
        OP(86, 0), DST(T, 3, 0xf), SRC(T, 0, XYZW),
        OP(1, 0), DST(R, 0, 0xf), SRC(T, 3, XYZW),
        END
    };
    /* Registers page: c# ranges over -1 to 1 at every 1.x version, so
     * def c0 (2, -3, 0.5, 0) reads (1, -1, 0.5, 0) even where
     * PixelShader1xMaxValue is 8.
     *   mov_x2 r0, c0    -> (2 -2 1 0) */
    static const v9x_u32 range[] = {
        PS(1, 3),
        OP(81, 0), DST(C, 0, 0xf), 0x40000000ul, 0xc0400000ul,
            0x3f000000ul, 0ul,
        OP(1, 0), DST(R, 0, 0xf) | SHIFT(1), SRC(C, 0, XYZW),
        END
    };
    v9x_u32 lane;

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad_tex(lane, 0ul, 0.5f, 0.25f, 0.75f, 1.0f);
    }
    CHECK(RUN(reg2) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 0.25f, 0.0f, 6.0f, 1.0f));
    CHECK(request_count == 16ul);
    CHECK(requests[4].sampler == 1ul && requests[4].type == 2ul &&
          close_to(requests[4].coord[0], 1.0f) &&
          close_to(requests[4].coord[1], 0.5f));
    CHECK(requests[12].sampler == 3ul &&
          close_to(requests[12].coord[0], 1.0f) &&
          close_to(requests[12].coord[1], 0.5f));

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad_tex(lane, 0ul, 0.5f, 0.25f, 0.0f, 1.0f);
        quad_tex(lane, 1ul, 1.0f, 2.0f, 0.0f, 0.0f);
        quad_tex(lane, 2ul, 0.0f, 4.0f, 1.0f, 0.0f);
    }
    CHECK(RUN(m3x2) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 1.0f, 1.0f, 2.0f, 1.0f));
    CHECK(requests[4].sampler == 2ul && requests[4].type == 2ul);

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad_tex(lane, 0ul, 0.5f, 0.25f, 0.0f, 1.0f);
        quad_tex(lane, 1ul, 1.0f, 2.0f, 0.0f, 0.0f);
    }
    quad_tex(0ul, 2ul, 4.0f, 0.0f, 0.0f, 0.0f);
    CHECK(RUN(m3x2depth) == V9X_SM_OK);
    CHECK(close_to(result.depth[0], 0.5f) && close_to(result.depth[1], 1.0f));
    CHECK(result.depth_written == 0xful);
    CHECK(oc_is(0ul, 0ul, 0.5f, 0.25f, 0.0f, 1.0f));

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad_tex(lane, 0ul, 0.5f, 0.25f, 0.0f, 1.0f);
        quad_tex(lane, 1ul, 1.0f, 2.0f, 0.0f, 0.0f);
        quad_tex(lane, 2ul, 0.0f, 2.0f, 0.0f, 0.0f);
    }
    CHECK(RUN(dp3) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 0.5f, 0.0f, 2.0f, 1.0f));
    CHECK(request_count == 8ul && requests[4].sampler == 2ul &&
          close_to(requests[4].coord[1], 0.0f));

    reset14();
    for (lane = 0ul; lane < 4ul; ++lane) {
        quad_tex(lane, 0ul, 0.5f, 0.25f, 0.0f, 1.0f);
        quad_tex(lane, 1ul, 1.0f, 2.0f, 0.0f, 0.0f);
        quad_tex(lane, 2ul, 0.0f, 2.0f, 0.0f, 0.0f);
        quad_tex(lane, 3ul, -1.0f, 0.0f, 0.0f, 0.0f);
    }
    CHECK(RUN(m3x3) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 1.0f, 0.5f, -0.5f, 1.0f));
    CHECK(request_count == 4ul);

    reset14();
    CHECK(RUN(range) == V9X_SM_OK);
    CHECK(oc_is(0ul, 0ul, 2.0f, -2.0f, 1.0f, 0.0f));
}

static void refusal_tests(void)
{
    static const v9x_u32 vs20[] = {
        VS(2, 0), OP(1, 2), DST(R, 0, 0xf), SRC(C, 0, XYZW), END
    };
    /* texld with no sample function */
    static const v9x_u32 texld[] = {
        PS(2, 0),
        OP(31, 2), 0x90000000ul, DST(S, 0, 0xf),
        OP(66, 3), DST(R, 0, 0xf), SRC(T, 0, XYZW), SRC(S, 0, XYZW),
        END
    };
    reset();
    CHECK(RUN(vs20) == V9X_SM_UNSUPPORTED);
    CHECK(RUN(texld) == V9X_SM_OK);
    CHECK(v9x_sm_run(&program, &constants, &quad, 0, 0, &result) ==
          V9X_SM_INVALID);
}

unsigned int v9x_run_d3d_shader9_ref_tests(void)
{
    failures = 0u;
    arithmetic_tests();
    scalar_tests();
    vector_tests();
    sincos_tests();
    texture_tests();
    derivative_tests();
    kill_tests();
    flow_tests();
    loop_tests();
    predicate_tests();
    misc_tests();
    ps14_tests();
    ps13_tests();
    refusal_tests();
    return failures;
}
