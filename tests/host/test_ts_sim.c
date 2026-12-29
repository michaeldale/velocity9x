/*
 * The TeraScale shader core model (ts_sim.c): the shaders the driver ships
 * give the pixels read back from an HD 5450, the instructions the pixel
 * shader translator will use do their arithmetic, and each thing the model
 * must refuse is refused, for its own reason. Step 1 of
 * docs\plans\ati-terascale-ps11.md.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ts_sim.h"
#include "velocity9x/eg_shader.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

static struct v9x_ts_sim sim;
static v9x_u32 code[1024];

/* A run that must end well; says why when it does not. */
static int runs(v9x_u32 count)
{
    if (v9x_ts_sim_run(&sim, code, count)) {
        return 1;
    }
    printf("     model stopped at dword %lu: %s\n",
           (unsigned long)sim.error_at, sim.error);
    return 0;
}

/* A run that must be refused, for this reason. */
static int refuses(v9x_u32 count, const char *why)
{
    if (v9x_ts_sim_run(&sim, code, count)) {
        printf("     model ran it; wanted: %s\n", why);
        return 0;
    }
    if (strcmp(sim.error, why) != 0) {
        printf("     refused for: %s; wanted: %s\n", sim.error, why);
        return 0;
    }
    return 1;
}

static int near_to(float got, double want)
{
    return fabs((double)got - want) < 1.0e-5;
}

/* ---- The shipped shaders ------------------------------------------ */

/* The colour as the target stores it: x in the low byte, rounded. */
static v9x_u32 pixel_of(const float colour[4])
{
    v9x_u32 pixel = 0ul;
    v9x_u32 chan;
    double value;

    for (chan = 0ul; chan < 4ul; ++chan) {
        value = colour[chan];
        value = value < 0.0 ? 0.0 : value > 1.0 ? 1.0 : value;
        pixel |= (v9x_u32)floor(value * 255.0 + 0.5) << (chan * 8ul);
    }
    return pixel;
}

/* The texture is one texel, a dword as the probe's 8_8_8_8 source. */
static v9x_u32 texel;
static v9x_u32 sampled_unit;
static v9x_u32 sampled_normalised;
static float sampled_at[4];

static void sample_texel(void *user, v9x_u32 unit, v9x_u32 normalised,
                         const float coords[4], float rgba[4])
{
    v9x_u32 chan;

    (void)user;
    sampled_unit = unit;
    sampled_normalised = normalised;
    memcpy(sampled_at, coords, sizeof(sampled_at));
    for (chan = 0ul; chan < 4ul; ++chan) {
        rgba[chan] = (float)((texel >> (chan * 8ul)) & 0xfful) / 255.0f;
    }
}

/* The vertex shader in code on one vertex, its parameters kept as the
 * pixel's inputs: a vertex whose values are the pixel's own stands in for
 * the interpolator, which the model does not have. */
static float params[4][4];

static void run_vs(v9x_u32 count, v9x_u32 gprs, const v9x_u32 *vertex,
                   v9x_u32 bytes, v9x_u32 exports)
{
    v9x_ts_sim_reset(&sim, V9X_TS_SIM_VERTEX, gprs);
    sim.vertex = (const v9x_u8 *)vertex;
    sim.vertex_bytes = bytes;
    CHECK(runs(count));
    CHECK(sim.pos_exported == 1ul);
    CHECK(memcmp(sim.pos, vertex, sizeof(sim.pos)) == 0);
    CHECK(sim.params_exported == (1ul << exports) - 1ul);
    memcpy(params, sim.param, sizeof(params));
}

static void begin_ps(v9x_u32 gprs, v9x_u32 inputs)
{
    v9x_ts_sim_reset(&sim, V9X_TS_SIM_PIXEL, gprs);
    memcpy(sim.param_in, params, sizeof(params));
    sim.params_in = inputs;
    sim.sample = sample_texel;
}

static v9x_u32 bits_of(float value)
{
    v9x_u32 bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* V9XEG3D's source texture (evergreen_3d_win32.c, v9x_pattern). */
static v9x_u32 pattern(v9x_u32 index)
{
    return 0x01020304ul + index * 0x9e3779b9ul;
}

/* Four pixels of a V9XEG3D run's first row, x and the dword read back. */
struct measured {
    v9x_u32 x;
    v9x_u32 pixel;
};

/* docs\probe\m-bxmfa8-cedar-3d-phase3-2026-10-27: /gouraud run p2 and
 * /modulate run m1 on the HD 5450. */
static const struct measured gouraud_p2[4] = {
    { 0ul, 0xff408002ul }, { 31ul, 0xff40807eul }, { 32ul, 0xff408081ul },
    { 63ul, 0xff4080fdul }
};
static const struct measured modulate_m1[4] = {
    { 0ul, 0x01010300ul }, { 31ul, 0x295cc035ul }, { 32ul, 0xc7783a12ul },
    { 63ul, 0xf054f78aul }
};
/* docs\probe\m-bxmfa8-cedar-d3d-streams-2026-10-27: /d3dfog p1 and
 * /d3dfogtex p2. */
static const struct measured fog_p1[4] = {
    { 0ul, 0x808a552bul }, { 31ul, 0x80ff8000ul }, { 32ul, 0x80402010ul },
    { 63ul, 0x80402010ul }
};
static const struct measured fog_p2[4] = {
    { 0ul, 0x01614223ul }, { 31ul, 0x29ff8000ul }, { 32ul, 0xc7f13a24ul },
    { 63ul, 0xf0a8f78bul }
};

/* A pixel read back against the model's, each channel within one step of
 * 255: how the card rounds a colour it stores was not measured. */
static int same_pixel(v9x_u32 want)
{
    v9x_u32 got = pixel_of(sim.colour);
    v9x_u32 shift;
    long difference;

    for (shift = 0ul; shift < 32ul; shift += 8ul) {
        difference = (long)((got >> shift) & 0xfful) -
                     (long)((want >> shift) & 0xfful);
        if (difference > 1l || difference < -1l) {
            printf("     got %08lx, the card gave %08lx\n",
                   (unsigned long)got, (unsigned long)want);
            return 0;
        }
    }
    return 1;
}

static void test_measured_draws(void)
{
    v9x_u32 vertex[10];
    v9x_u32 run;
    v9x_u32 n;
    v9x_u32 x;

    /* Position 1.5, 2.5, 0.5, 1; red the ramp at the pixel's centre. */
    vertex[0] = bits_of(1.5f);
    vertex[1] = bits_of(2.5f);
    vertex[2] = bits_of(0.5f);
    vertex[3] = bits_of(1.0f);
    for (n = 0ul; n < 4ul; ++n) {
        x = gouraud_p2[n].x;
        vertex[4] = bits_of(((float)x + 0.5f) / 64.0f);
        vertex[5] = bits_of(0.5f);
        vertex[6] = bits_of(0.25f);
        vertex[7] = bits_of(1.0f);
        run_vs(v9x_eg_shader_gouraud_vs(code), 2ul, vertex, 32ul, 1ul);
        begin_ps(1ul, 1ul);
        CHECK(runs(v9x_eg_shader_gouraud_ps(code)));
        CHECK(same_pixel(gouraud_p2[n].pixel));

        vertex[5] = bits_of(1.0f);
        vertex[6] = bits_of(0.5f);
        vertex[8] = bits_of((float)x + 0.5f);
        vertex[9] = bits_of(0.5f);
        texel = pattern(x);
        run_vs(v9x_eg_shader_modulate_vs(code), 3ul, vertex, 40ul, 2ul);
        begin_ps(2ul, 2ul);
        CHECK(runs(v9x_eg_shader_modulate_ps(code)));
        CHECK(same_pixel(modulate_m1[n].pixel));
        CHECK(sampled_normalised == 0ul && sampled_unit == 0ul &&
              near_to(sampled_at[0], x + 0.5) && near_to(sampled_at[1], 0.5));

        /* The fog bands' specular dwords (the factor in alpha), without a
         * texture and with one. */
        for (run = 0ul; run < 2ul; ++run) {
            vertex[4] = run == 0ul ? 0x80402010ul : 0xfffffffful;
            vertex[5] = x < 16ul ? 0xaa102030ul : x < 32ul ? 0ul
                                                           : 0xff000000ul;
            vertex[6] = bits_of(((float)x + 0.5f) / 64.0f);
            vertex[7] = bits_of(0.0625f);
            run_vs(v9x_eg_shader_d3d_vs_lit(run, code), 4ul, vertex, 32ul,
                   V9X_EG_D3D_INTERPOLANTS(run));
            begin_ps(3ul, V9X_EG_D3D_INTERPOLANTS(run));
            CHECK(runs(v9x_eg_shader_d3d_ps_lit(
                run != 0ul ? V9X_EG_D3D_OP_MODULATE : V9X_EG_D3D_OP_NONE,
                1ul, 1ul, 0x00ff8000ul, code)));
            CHECK(same_pixel(run == 0ul ? fog_p1[n].pixel
                                        : fog_p2[n].pixel));
        }
    }

    /* The blit: the texel itself, at an unnormalised coordinate. */
    vertex[0] = bits_of(8.0f);
    vertex[1] = bits_of(3.0f);
    vertex[2] = bits_of(5.5f);
    vertex[3] = bits_of(6.5f);
    v9x_ts_sim_reset(&sim, V9X_TS_SIM_VERTEX, 2ul);
    sim.vertex = (const v9x_u8 *)vertex;
    sim.vertex_bytes = 16ul;
    CHECK(runs(v9x_eg_shader_blit_vs(code)));
    CHECK(near_to(sim.pos[0], 8.0) && near_to(sim.pos[1], 3.0) &&
          near_to(sim.pos[2], 0.0) && near_to(sim.pos[3], 1.0));
    memcpy(params, sim.param, sizeof(params));
    texel = 0x89abcdeful;
    begin_ps(1ul, 1ul);
    CHECK(runs(v9x_eg_shader_blit_ps(code)));
    CHECK(pixel_of(sim.colour) == texel);
    CHECK(near_to(sampled_at[0], 5.5) && near_to(sampled_at[1], 6.5));
}

/* Every form of the Direct3D pixel shaders the HAL builds, against its
 * arithmetic (the fog and specular formula is the one V9XEG3D judged the
 * card by). */
static void check_built(const struct v9x_eg_d3d_ps *ps)
{
    static const float diffuse[4] = { 0.25f, 0.5f, 0.75f, 0.625f };
    static const float specular[4] = { 0.5f, 0.0625f, 0.375f, 0.25f };
    v9x_u32 textured = ps->op != V9X_EG_D3D_OP_NONE;
    double want[4];
    double fog;
    double t;
    v9x_u32 chan;

    memset(params, 0, sizeof(params));
    memcpy(params[0], diffuse, sizeof(diffuse));
    params[1][0] = 0.5f;
    params[1][1] = 0.25f;
    memcpy(params[textured != 0ul ? 2 : 1], specular, sizeof(specular));
    begin_ps(V9X_EG_D3D_PS_GPRS(ps->color_key),
             V9X_EG_D3D_INTERPOLANTS(textured));
    CHECK(runs(v9x_eg_shader_d3d_ps_built(ps, code)));
    CHECK(sim.killed == 0ul);
    for (chan = 0ul; chan < 4ul; ++chan) {
        t = ((texel >> (chan * 8ul)) & 0xfful) / 255.0;
        want[chan] = ps->op == V9X_EG_D3D_OP_NONE ||
                     (ps->op >= V9X_EG_D3D_OP_INPUT && chan < 3ul)
                     ? diffuse[chan] :
                     ps->op == V9X_EG_D3D_OP_REPLACE ||
                     ((ps->op == V9X_EG_D3D_OP_MODULATE_RGB ||
                       ps->op == V9X_EG_D3D_OP_INPUT) && chan == 3ul)
                     ? t : t * diffuse[chan];
        if (chan < 3ul && ps->specular != 0ul) {
            want[chan] += specular[chan];
            want[chan] = want[chan] > 1.0 ? 1.0 : want[chan];
        }
        if (chan < 3ul && ps->fog != 0ul) {
            fog = ((ps->fog_color >> (chan * 8ul)) & 0xfful) / 255.0;
            want[chan] = fog + specular[3] * (want[chan] - fog);
        }
        CHECK(near_to(sim.colour[chan], want[chan]));
    }
}

static void test_built_shaders(void)
{
    struct v9x_eg_d3d_ps ps;
    v9x_u32 form;
    v9x_u32 n;

    texel = 0x40c08020ul;
    memset(&ps, 0, sizeof(ps));
    ps.fog_color = 0x00305070ul;
    ps.key_tolerance = v9x_eg_unorm_float_bits(1ul, 510ul);
    for (form = 0ul; form < 48ul; ++form) {
        ps.op = form % 6ul;
        ps.specular = (form / 6ul) & 1ul;
        ps.fog = (form / 12ul) & 1ul;
        ps.color_key = (form / 24ul) & 1ul;
        /* One step from the texel in one channel: outside half a step. */
        ps.key[0] = v9x_eg_unorm_float_bits(0x20ul, 255ul);
        ps.key[1] = v9x_eg_unorm_float_bits(0x80ul, 255ul);
        ps.key[2] = v9x_eg_unorm_float_bits(0xc1ul, 255ul);
        check_built(&ps);
        if (ps.color_key == 0ul || ps.op == V9X_EG_D3D_OP_NONE) {
            continue;
        }
        ps.key[2] = v9x_eg_unorm_float_bits(0xc0ul, 255ul);
        begin_ps(4ul, 3ul);
        CHECK(runs(v9x_eg_shader_d3d_ps_built(&ps, code)));
        CHECK(sim.killed == 1ul);
        for (n = 0ul; n < 3ul; ++n) {
            ps.key[n] = v9x_eg_unorm_float_bits(
                ((texel >> (n * 8ul)) & 0xfful) - 1ul, 255ul);
            begin_ps(4ul, 3ul);
            CHECK(runs(v9x_eg_shader_d3d_ps_built(&ps, code)));
            CHECK(sim.killed == 0ul);
            ps.key[n] = v9x_eg_unorm_float_bits(
                (texel >> (n * 8ul)) & 0xfful, 255ul);
        }
    }

    /* The three fixed pixel shaders. */
    for (n = 0ul; n < 3ul; ++n) {
        begin_ps(2ul, 2ul);
        CHECK(runs(v9x_eg_shader_d3d_ps(n, code)));
        CHECK(near_to(sim.colour[3],
                      n == V9X_EG_D3D_OP_NONE ? 0.625 :
                      n == V9X_EG_D3D_OP_REPLACE ? 64.0 / 255.0 :
                      0.625 * 64.0 / 255.0));
        CHECK(n == V9X_EG_D3D_OP_NONE || sampled_normalised == 3ul);
    }
}

/* ---- Programs of one ALU clause ------------------------------------ */

/* A pixel shader under construction: the ALU clause from dword 8, then
 * the colour export of R(result). */
#define BODY 8ul
static v9x_u32 body;
static float constants[64][4];

static void build(void)
{
    memset(code, 0, sizeof(code));
    body = BODY;
}

static struct v9x_eg_alu alu;

static void op(v9x_u32 inst, v9x_u32 dst, v9x_u32 chan)
{
    memset(&alu, 0, sizeof(alu));
    alu.inst = inst;
    alu.dst_gpr = dst;
    alu.dst_chan = chan;
    alu.write = 1ul;
}

static void src(v9x_u32 n, v9x_u32 sel, v9x_u32 chan)
{
    alu.src[n].sel = sel;
    alu.src[n].chan = chan;
}

static void emit(v9x_u32 last)
{
    alu.last = last;
    CHECK(v9x_eg_alu_encode(&alu, code + body) == 2ul);
    body += 2ul;
}

/* R(dst) = constant c, all four channels, a group of moves. */
static void load(v9x_u32 dst, v9x_u32 c)
{
    v9x_u32 chan;

    for (chan = 0ul; chan < 4ul; ++chan) {
        op(V9X_EG_ALU_MOV, dst, chan);
        src(0ul, V9X_EG_ALU_SRC_KCACHE0 + c, chan);
        emit(chan == 3ul);
    }
}

/* Close the program and set up its run; the caller runs it. */
static v9x_u32 finish(v9x_u32 result)
{
    (void)v9x_eg_cf_alu_constants(BODY / 2ul, (body - BODY) / 2ul, 2ul, 1ul,
                                  2ul, code);
    (void)v9x_eg_cf_export(V9X_EG_EXPORT_PIXEL, 0ul, result, 1ul, 1ul, 1ul,
                           code + 2);
    begin_ps(8ul, 1ul);
    sim.constants[2] = constants[0];
    sim.constant_count[2] = 64ul;
    return body;
}

static void set(v9x_u32 c, float x, float y, float z, float w)
{
    /* finish() locks buffer 2 from its second line of 16. */
    constants[16ul + c][0] = x;
    constants[16ul + c][1] = y;
    constants[16ul + c][2] = z;
    constants[16ul + c][3] = w;
}

static int gives(double x, double y, double z, double w)
{
    if (near_to(sim.colour[0], x) && near_to(sim.colour[1], y) &&
        near_to(sim.colour[2], z) && near_to(sim.colour[3], w)) {
        return 1;
    }
    printf("     got %f %f %f %f\n", sim.colour[0], sim.colour[1],
           sim.colour[2], sim.colour[3]);
    return 0;
}

static void test_arithmetic(void)
{
    v9x_u32 chan;

    set(0ul, 0.5f, -0.25f, 0.0f, 2.0f);
    set(1ul, 0.75f, 0.5f, -1.0f, 0.25f);
    set(2ul, 0.125f, 1.0f, 0.5f, -0.5f);
    set(31ul, 7.0f, 8.0f, 9.0f, 10.0f);

    /* R3 = R0 * R1 + R2; w clamped, y with its third source negated. */
    build();
    load(1ul, 0ul);
    load(2ul, 1ul);
    load(3ul, 2ul);
    for (chan = 0ul; chan < 4ul; ++chan) {
        op(V9X_EG_ALU_MULADD, 4ul, chan);
        src(0ul, 1ul, chan);
        src(1ul, 2ul, chan);
        src(2ul, 3ul, chan);
        alu.src[2].neg = chan == 1ul;
        alu.clamp = chan == 3ul;
        emit(chan == 3ul);
    }
    CHECK(runs(finish(4ul)));
    CHECK(gives(0.5, -1.125, 0.5, 0.0));
    CHECK(sim.groups == 4ul);

    /* The three selects, each on 0.5, -0.25, 0 and 2. */
    for (chan = 0ul; chan < 3ul; ++chan) {
        v9x_u32 n;

        build();
        load(1ul, 0ul);
        for (n = 0ul; n < 4ul; ++n) {
            op(chan == 0ul ? V9X_EG_ALU_CNDGT :
               chan == 1ul ? V9X_EG_ALU_CNDGE : V9X_EG_ALU_CNDE, 2ul, n);
            src(0ul, 1ul, n);
            src(1ul, V9X_EG_ALU_SRC_1, 0ul);
            src(2ul, V9X_EG_ALU_SRC_HALF, 0ul);
            emit(n == 3ul);
        }
        CHECK(runs(finish(2ul)));
        CHECK(chan == 0ul ? gives(1.0, 0.5, 0.5, 1.0) :
              chan == 1ul ? gives(1.0, 0.5, 1.0, 1.0) :
                            gives(0.5, 0.5, 1.0, 0.5));
    }

    /* DOT4 of xyz (w by zero): 0.375 - 0.125 + 0; doubled, replicated;
     * then a scale of a half and of four. */
    build();
    load(1ul, 0ul);
    load(2ul, 1ul);
    for (chan = 0ul; chan < 4ul; ++chan) {
        op(V9X_EG_ALU_DOT4, 3ul, chan);
        src(0ul, 1ul, chan);
        src(1ul, chan == 3ul ? V9X_EG_ALU_SRC_0 : 2ul, chan);
        alu.omod = V9X_EG_ALU_OMOD_MUL2;
        alu.clamp = 1ul;
        emit(chan == 3ul);
    }
    for (chan = 0ul; chan < 2ul; ++chan) {
        op(V9X_EG_ALU_MOV, 3ul, chan);
        src(0ul, 3ul, chan);
        alu.omod = chan == 0ul ? V9X_EG_ALU_OMOD_DIV2 : V9X_EG_ALU_OMOD_MUL4;
        emit(chan == 1ul);
    }
    CHECK(runs(finish(3ul)));
    CHECK(gives(0.25, 2.0, 0.5, 0.5));

    /* The last constant of the second locked line; a literal in w; the
     * reciprocal of |-0.25| in the scalar slot, beside two vector ones. */
    build();
    load(1ul, 0ul);
    op(V9X_EG_ALU_MOV, 2ul, 0ul);
    src(0ul, V9X_EG_ALU_SRC_KCACHE0 + 31ul, 3ul);
    emit(0ul);
    op(V9X_EG_ALU_MOV, 2ul, 3ul);
    src(0ul, V9X_EG_ALU_SRC_LITERAL, 1ul);
    emit(0ul);
    op(V9X_EG_ALU_RECIP_IEEE, 2ul, 1ul);
    src(0ul, 1ul, 1ul);
    alu.src[0].abs = 1ul;
    emit(1ul);
    code[body++] = 0ul;
    code[body++] = bits_of(0.375f);
    op(V9X_EG_ALU_MOV, 2ul, 2ul);
    src(0ul, V9X_EG_ALU_SRC_0, 0ul);
    emit(1ul);
    CHECK(runs(finish(2ul)));
    CHECK(gives(10.0, 4.0, 0.0, 0.375));
}

/* One cube direction through CUBE on zzxy and yxzz. */
static void check_cube(float x, float y, float z, double t, double s,
                       double major, double face)
{
    static const v9x_u32 first[4] = { 2ul, 2ul, 0ul, 1ul };
    static const v9x_u32 second[4] = { 1ul, 0ul, 2ul, 2ul };
    v9x_u32 chan;

    set(0ul, x, y, z, 0.0f);
    build();
    load(1ul, 0ul);
    for (chan = 0ul; chan < 4ul; ++chan) {
        op(V9X_EG_ALU_CUBE, 2ul, chan);
        src(0ul, 1ul, first[chan]);
        src(1ul, 1ul, second[chan]);
        emit(chan == 3ul);
    }
    CHECK(runs(finish(2ul)));
    CHECK(gives(t, s, major, face));
}

static void test_cube(void)
{
    check_cube(1.0f, 0.25f, 0.5f, -0.25, -0.5, 2.0, 0.0);
    check_cube(-1.0f, 0.25f, 0.5f, -0.25, 0.5, -2.0, 1.0);
    check_cube(0.25f, 1.0f, 0.5f, 0.5, 0.25, 2.0, 2.0);
    check_cube(0.25f, -1.0f, 0.5f, -0.5, 0.25, -2.0, 3.0);
    check_cube(0.25f, 0.5f, 1.0f, -0.5, 0.25, 2.0, 4.0);
    check_cube(0.25f, 0.5f, -1.0f, -0.5, -0.25, -2.0, 5.0);
}

/* Two textures in one clause, unit 3's coordinate from a swizzle. */
static void test_units(void)
{
    v9x_u32 at;

    build();
    set(0ul, 0.5f, -0.25f, 0.0f, 2.0f);
    load(1ul, 0ul);
    (void)finish(3ul);
    memcpy(code + 4, code + 2, 2u * sizeof(code[0]));
    at = (body + 3ul) & ~3ul;
    (void)v9x_eg_cf_clause(V9X_EG_CF_TC, at / 2ul, 2ul, code + 2);
    at += v9x_eg_tex_sample_unit(0ul, 1ul, V9X_EG_SWIZZLE_XYZW, 3ul, 2ul,
                                 code + at);
    at += v9x_eg_tex_sample_unit(3ul, 1ul,
                                 V9X_EG_SEL_Y | (V9X_EG_SEL_X << 3) |
                                 (V9X_EG_SEL_W << 6) | (V9X_EG_SEL_1 << 9),
                                 7ul, 3ul, code + at);
    texel = 0x11223344ul;
    CHECK(runs(at));
    CHECK(pixel_of(sim.colour) == texel);
    CHECK(sampled_unit == 3ul && sampled_normalised == 7ul);
    CHECK(near_to(sampled_at[0], -0.25) && near_to(sampled_at[1], 0.5) &&
          near_to(sampled_at[2], 2.0) && near_to(sampled_at[3], 1.0));

    /* The second reading what the first returns. */
    code[at - 4ul] = (code[at - 4ul] & ~0x007f0000ul) | (2ul << 16);
    (void)finish(3ul);
    (void)v9x_eg_cf_clause(V9X_EG_CF_TC, (at - 8ul) / 2ul, 2ul, code + 2);
    CHECK(refuses(at, "fetch depends on its own clause"));
}

/* ---- What must be refused ------------------------------------------ */

/* R4 = MULADD on three registers, one channel: the ground for the port
 * tests. */
static void three_reads(v9x_u32 chan, v9x_u32 a, v9x_u32 b, v9x_u32 c,
                        v9x_u32 read_chan, v9x_u32 last)
{
    op(V9X_EG_ALU_MULADD, 4ul, chan);
    src(0ul, a, read_chan);
    src(1ul, b, read_chan);
    src(2ul, c, read_chan);
    emit(last);
}

static void test_refuses_ports(void)
{
    v9x_u32 n;

    /* Two slots that read R1.x and R2.x both in cycle 0. */
    build();
    load(1ul, 0ul);
    load(2ul, 1ul);
    load(3ul, 2ul);
    load(4ul, 0ul);
    three_reads(0ul, 1ul, 2ul, 3ul, 0ul, 0ul);
    three_reads(1ul, 2ul, 1ul, 3ul, 0ul, 1ul);
    n = finish(4ul);
    CHECK(refuses(n, "register read port conflict"));
    /* The same reads with the second slot's order changed (VEC_102). */
    code[n - 1ul] |= 3ul << 18;
    (void)finish(4ul);
    CHECK(runs(n));

    /* Halves of three constants in one group: there are two ports. */
    build();
    for (n = 0ul; n < 3ul; ++n) {
        op(V9X_EG_ALU_MOV, 1ul, n);
        src(0ul, V9X_EG_ALU_SRC_KCACHE0 + n, 0ul);
        emit(n == 2ul);
    }
    n = finish(1ul);
    CHECK(refuses(n, "constant read port conflict"));

    /* The scalar slot: a register in a cycle its constant needs. */
    build();
    load(1ul, 0ul);
    op(V9X_EG_ALU_MOV, 2ul, 0ul);
    src(0ul, 1ul, 0ul);
    emit(0ul);
    op(V9X_EG_ALU_MULADD, 3ul, 0ul);
    src(0ul, V9X_EG_ALU_SRC_HALF, 0ul);
    src(1ul, 1ul, 1ul);
    src(2ul, 1ul, 2ul);
    emit(1ul);
    n = finish(1ul);
    CHECK(refuses(n, "register read port conflict"));
}

static void test_refuses_groups(void)
{
    v9x_u32 n;

    set(0ul, 0.5f, -0.25f, 0.0f, 2.0f);
    build();
    load(1ul, 0ul);
    n = finish(1ul);
    CHECK(runs(n));

    /* The last slot's LAST bit gone. */
    code[n - 2ul] &= 0x7ffffffful;
    (void)finish(1ul);
    CHECK(refuses(n, "group has no last slot"));
    code[n - 2ul] |= 0x80000000ul;

    /* z and w exchanged. */
    code[n - 1ul] = (code[n - 1ul] & 0x9ffffffful) | (2ul << 29);
    code[n - 3ul] = (code[n - 3ul] & 0x9ffffffful) | (3ul << 29);
    (void)finish(1ul);
    CHECK(refuses(n, "slots out of order"));

    /* Three instructions for x: one vector, one scalar, one too many. */
    build();
    for (n = 0ul; n < 3ul; ++n) {
        op(V9X_EG_ALU_MOV, 1ul + n, 0ul);
        src(0ul, V9X_EG_ALU_SRC_1, 0ul);
        emit(n == 2ul);
    }
    CHECK(refuses(finish(1ul), "two instructions in one slot"));

    build();
    for (n = 0ul; n < 2ul; ++n) {
        op(V9X_EG_ALU_MOV, 1ul, 0ul);
        src(0ul, V9X_EG_ALU_SRC_1, 0ul);
        emit(n == 1ul);
    }
    CHECK(refuses(finish(1ul), "channel written twice"));

    /* DOT4 in three slots. */
    build();
    load(1ul, 0ul);
    for (n = 0ul; n < 3ul; ++n) {
        op(V9X_EG_ALU_DOT4, 2ul, n);
        src(0ul, 1ul, n);
        src(1ul, 1ul, n);
        emit(n == 2ul);
    }
    CHECK(refuses(finish(1ul), "four-slot instruction not in all four"));

    /* One output unit does all four slots, so one scale. */
    build();
    load(1ul, 0ul);
    for (n = 0ul; n < 4ul; ++n) {
        op(V9X_EG_ALU_CUBE, 2ul, n);
        src(0ul, 1ul, n < 2ul ? 2ul : n - 2ul);
        src(1ul, 1ul, n == 0ul ? 1ul : n == 1ul ? 0ul : 2ul);
        alu.omod = n == 2ul ? V9X_EG_ALU_OMOD_DIV2 : V9X_EG_ALU_OMOD_NONE;
        emit(n == 3ul);
    }
    CHECK(refuses(finish(2ul), "four-slot modifiers differ"));

    /* Two kills in one group, and one kill, which is allowed. */
    for (n = 2ul; n > 0ul; --n) {
        v9x_u32 k;

        build();
        load(1ul, 0ul);
        for (k = 0ul; k < n; ++k) {
            op(V9X_EG_ALU_KILLGT, 0ul, k);
            src(0ul, V9X_EG_ALU_SRC_0, 0ul);
            src(1ul, 1ul, k);
            alu.write = 0ul;
            emit(k + 1ul == n);
        }
        if (n == 2ul) {
            CHECK(refuses(finish(1ul), "two kills in one group"));
        } else {
            CHECK(runs(finish(1ul)));
            CHECK(sim.killed == 0ul);
        }
    }

    /* A literal in the clause's last slot with no room after it. */
    build();
    load(1ul, 0ul);
    op(V9X_EG_ALU_MOV, 1ul, 0ul);
    src(0ul, V9X_EG_ALU_SRC_LITERAL, 0ul);
    emit(1ul);
    CHECK(refuses(finish(1ul), "literals past the clause"));

    /* An instruction and a source it does not know: NOP's neighbour 1Bh,
     * and the previous group's result. */
    build();
    op(0x1bul, 1ul, 0ul);
    emit(1ul);
    CHECK(refuses(finish(1ul), "ALU instruction not modelled"));
    build();
    op(V9X_EG_ALU_MOV, 1ul, 0ul);
    src(0ul, 254ul, 0ul);
    emit(1ul);
    CHECK(refuses(finish(1ul), "ALU source not modelled"));
}

static void test_refuses_registers(void)
{
    v9x_u32 n;

    /* Never written; the barycentrics read as a value; past the eight
     * finish() allocates; a constant past the locked lines. */
    build();
    op(V9X_EG_ALU_MOV, 1ul, 0ul);
    src(0ul, 5ul, 0ul);
    emit(1ul);
    CHECK(refuses(finish(1ul), "register read before it is written"));
    build();
    op(V9X_EG_ALU_MOV, 1ul, 0ul);
    src(0ul, 0ul, 1ul);
    emit(1ul);
    CHECK(refuses(finish(1ul), "barycentric read as a value"));
    build();
    load(8ul, 0ul);
    CHECK(refuses(finish(1ul), "register past the allocation"));
    build();
    load(1ul, 32ul);
    CHECK(refuses(finish(1ul), "constant outside the locked lines"));
    build();
    load(1ul, 31ul);
    n = finish(1ul);
    sim.constant_count[2] = 47ul;
    CHECK(refuses(n, "constant past its buffer"));

    /* A channel the program never made is not exported. */
    build();
    op(V9X_EG_ALU_MOV, 1ul, 0ul);
    src(0ul, V9X_EG_ALU_SRC_1, 0ul);
    emit(1ul);
    CHECK(refuses(finish(1ul), "register read before it is written"));

    /* INTERP after the barycentrics are overwritten: the colour's XY
     * group first. */
    begin_ps(1ul, 1ul);
    n = v9x_eg_shader_gouraud_ps(code);
    {
        v9x_u32 group[8];

        memcpy(group, code + 4, sizeof(group));
        memcpy(code + 4, code + 12, sizeof(group));
        memcpy(code + 12, group, sizeof(group));
    }
    CHECK(refuses(n, "INTERP without barycentrics"));
    begin_ps(1ul, 0ul);
    CHECK(refuses(v9x_eg_shader_gouraud_ps(code), "INTERP parameter"));
}

static void test_refuses_flow(void)
{
    v9x_u32 n;

    build();
    load(1ul, 0ul);
    n = finish(1ul);

    /* The export not its type's last, then none, as a Trinity shader cut
     * short was; no barrier before it; no end at all. */
    code[3] = (code[3] & ~(0xfful << 22)) | (V9X_EG_CF_EXPORT << 22);
    CHECK(refuses(n, "no last export"));
    (void)finish(1ul);
    code[3] &= 0x7ffffffful;
    CHECK(refuses(n, "no barrier after a clause"));
    (void)finish(1ul);
    code[3] &= ~0x00200000ul;
    CHECK(refuses(n, "no end of program"));

    /* A clause past the program, and one over the control flow, which
     * leaves that no end. */
    (void)finish(1ul);
    CHECK(refuses(n - 2ul, "clause outside the program"));
    (void)finish(1ul);
    code[0] = (code[0] & ~0x003ffffful) | 1ul;
    CHECK(refuses(n, "no end of program"));

    /* A constant lock by loop index. */
    (void)finish(1ul);
    code[0] |= 0xc0000000ul;
    CHECK(refuses(n, "constant lock not modelled"));

    /* The texture clause 8 bytes off its boundary, then 17 long. */
    memset(code, 0, sizeof(code));
    begin_ps(1ul, 1ul);
    n = v9x_eg_shader_blit_ps(code);
    memmove(code + 18, code + 16, 4u * sizeof(code[0]));
    code[2] += 1ul;
    CHECK(refuses(n + 2ul, "fetch clause not on 16 bytes"));
    memset(code, 0, sizeof(code));
    begin_ps(1ul, 1ul);
    (void)v9x_eg_shader_blit_ps(code);
    code[3] |= 16ul << 10;
    CHECK(refuses(200ul, "fetch clause too long"));

    /* The unit's resource and sampler apart; a vertex fetch past the
     * vertex. */
    begin_ps(1ul, 1ul);
    n = v9x_eg_shader_blit_ps(code);
    code[16] |= 1ul << 8;
    CHECK(refuses(n, "resource and sampler differ"));
    n = v9x_eg_shader_blit_vs(code);
    v9x_ts_sim_reset(&sim, V9X_TS_SIM_VERTEX, 2ul);
    sim.vertex = (const v9x_u8 *)constants;
    sim.vertex_bytes = 12ul;
    CHECK(refuses(n, "vertex fetch past its bytes"));
    /* The blit's second fetch, once its first brings only 8 bytes. */
    n = v9x_eg_shader_blit_vs(code);
    sim.vertex_bytes = 16ul;
    code[8] = (code[8] & 0x03fffffful) | (7ul << 26);
    CHECK(refuses(n, "mini-fetch past its mega-fetch"));
}

unsigned int v9x_run_ts_sim_tests(void)
{
    failures = 0u;
    test_measured_draws();
    test_built_shaders();
    test_arithmetic();
    test_cube();
    test_units();
    test_refuses_ports();
    test_refuses_groups();
    test_refuses_registers();
    test_refuses_flow();
    return failures;
}
