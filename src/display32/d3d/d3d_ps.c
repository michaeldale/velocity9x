/*
 * The Direct3D core's pixel shader state: d3d_ps.h. Pure.
 */
#include "d3d_ps.h"

/* D3DTEXF_POINT and D3DTADDRESS_WRAP, a stage's defaults (d3d8types.h). */
#define V9X_D3D_PS_FILTER_POINT 1u
#define V9X_D3D_PS_ADDRESS_WRAP 1u
/* TEXCOORDINDEX's set is its low half; the high half is the generation
 * mode, which only a T&L pipeline acts on. */
#define V9X_D3D_PS_SET_MASK     0x0000fffful

static float v9x_d3d_ps_float(v9x_u32 bits)
{
    union {
        v9x_u32 bits;
        float value;
    } convert;

    convert.bits = bits;
    return convert.value;
}

void v9x_d3d_ps_stage_reset(V9X_D3D_PS_STAGE *stage, v9x_u32 index)
{
    v9x_u32 i;

    stage->texture = 0ul;
    stage->min_filter = V9X_D3D_PS_FILTER_POINT;
    stage->mag_filter = V9X_D3D_PS_FILTER_POINT;
    stage->mip_filter = 0ul;
    stage->address_u = V9X_D3D_PS_ADDRESS_WRAP;
    stage->address_v = V9X_D3D_PS_ADDRESS_WRAP;
    for (i = 0ul; i < 4ul; ++i) {
        stage->bump[i] = 0.0f;
    }
    stage->lscale = 0.0f;
    stage->loffset = 0.0f;
    stage->texcoord = index;
    stage->transform = 0ul;
    stage->lod_bias = 0ul;
    stage->border = 0ul;
    stage->max_aniso = 1ul;
}

/* D3DTEXF_NONE..LINEAR (d3d8types.h) and D3DTFP_NONE..LINEAR (d3dtypes.h):
 * the same three filters, numbered one apart. */
#define V9X_D3D_PS_TEXF_LINEAR 2ul
#define V9X_D3D_PS_TFP_LINEAR  3ul

v9x_u32 v9x_d3d_ps_mip_filter_dx7(v9x_u32 dx8)
{
    if (dx8 >= V9X_D3D_PS_TEXF_LINEAR) {
        return V9X_D3D_PS_TFP_LINEAR;
    }
    return dx8 + 1ul;
}

/* D3DFILTER_NEAREST and LINEAR (d3dtypes.h), what the core's draws carry. */
#define V9X_D3D_PS_FILTER_NEAREST 1ul
#define V9X_D3D_PS_FILTER_LINEAR  2ul

v9x_u32 v9x_d3d_ps_mag_filter(v9x_u32 dx8)
{
    return dx8 >= V9X_D3D_PS_TEXF_LINEAR ? V9X_D3D_PS_FILTER_LINEAR
                                         : V9X_D3D_PS_FILTER_NEAREST;
}

int v9x_d3d_ps_stage_state(V9X_D3D_PS_STAGE *stage, v9x_u32 state,
                           v9x_u32 value)
{
    switch (state) {
    case V9X_D3D_PS_TSS_TEXTUREMAP:
        stage->texture = value;
        return 1;
    case V9X_D3D_PS_TSS_BUMPENVMAT00:
    case V9X_D3D_PS_TSS_BUMPENVMAT01:
    case V9X_D3D_PS_TSS_BUMPENVMAT10:
    case V9X_D3D_PS_TSS_BUMPENVMAT11:
        stage->bump[state - V9X_D3D_PS_TSS_BUMPENVMAT00] =
            v9x_d3d_ps_float(value);
        return 1;
    case V9X_D3D_PS_TSS_BUMPENVLSCALE:
        stage->lscale = v9x_d3d_ps_float(value);
        return 1;
    case V9X_D3D_PS_TSS_BUMPENVLOFFSET:
        stage->loffset = v9x_d3d_ps_float(value);
        return 1;
    case V9X_D3D_PS_TSS_TEXCOORDINDEX:
        stage->texcoord = value;
        return 1;
    case V9X_D3D_PS_TSS_ADDRESS:
        /* DirectX 6's state sets both. */
        stage->address_u = value;
        stage->address_v = value;
        return 1;
    case V9X_D3D_PS_TSS_ADDRESSU:
        stage->address_u = value;
        return 1;
    case V9X_D3D_PS_TSS_ADDRESSV:
        stage->address_v = value;
        return 1;
    case V9X_D3D_PS_TSS_MAGFILTER:
        stage->mag_filter = value;
        return 1;
    case V9X_D3D_PS_TSS_MINFILTER:
        stage->min_filter = value;
        return 1;
    case V9X_D3D_PS_TSS_MIPFILTER:
        stage->mip_filter = value;
        return 1;
    case V9X_D3D_PS_TSS_TRANSFORMFLAGS:
        stage->transform = value;
        return 1;
    case V9X_D3D_PS_TSS_MIPMAPLODBIAS:
        stage->lod_bias = value;
        return 1;
    case V9X_D3D_PS_TSS_BORDERCOLOR:
        stage->border = value;
        return 1;
    case V9X_D3D_PS_TSS_MAXANISOTROPY:
        stage->max_aniso = value;
        return 1;
    default:
        return 0;
    }
}

void v9x_d3d_ps_set_constants(float c[8][4], v9x_u32 first, v9x_u32 count,
                              const v9x_u32 *bits)
{
    v9x_u32 reg;
    v9x_u32 i;

    for (reg = 0ul; reg < count; ++reg) {
        if (first + reg >= 8ul) {
            return;
        }
        for (i = 0ul; i < 4ul; ++i) {
            c[first + reg][i] = v9x_d3d_ps_float(bits[reg * 4ul + i]);
        }
    }
}

void v9x_d3d_ps_env(const float c[8][4],
                    const V9X_D3D_PS_STAGE stage[V9X_D3D_PS_STAGES],
                    v9x_u32 cube, V9X_PS11_ENV *env)
{
    v9x_u32 s;
    v9x_u32 i;

    for (s = 0ul; s < 8ul; ++s) {
        for (i = 0ul; i < 4ul; ++i) {
            env->c[s][i] = c[s][i];
        }
    }
    env->cube = cube;
    env->projected = 0ul;
    for (s = 0ul; s < V9X_D3D_PS_STAGES; ++s) {
        for (i = 0ul; i < 4ul; ++i) {
            env->bump[s][i] = stage[s].bump[i];
        }
        env->luminance[s][0] = stage[s].lscale;
        env->luminance[s][1] = stage[s].loffset;
        if ((stage[s].transform & V9X_D3D_PS_TTFF_PROJECTED) != 0ul) {
            env->projected |= 1ul << s;
        }
    }
}

/* Colour `which` of a vertex as r g b a in [0, 1], the range of a 1.x
 * shader's v# (registers page): a D3DCOLOR by its bytes, a declaration's
 * float colour clamped. 0 when the vertex has none. */
static int v9x_d3d_ps_color(const V9X_DP2_FVF *layout, v9x_u32 which,
                            const v9x_u8 *source, float *out)
{
    v9x_u32 k;
    float fog;

    if (!v9x_dp2_fvf_color(layout, which, source, out)) {
        return 0;
    }
    /* A separate fog value is the specular alpha, which the engine fogs
     * by after the shader (v9x_dp2_fvf_fog). */
    if (which != 0ul && v9x_dp2_fvf_fog(layout, source, &fog)) {
        out[3] = fog;
    }
    for (k = 0ul; k < 4ul; ++k) {
        out[k] = !(out[k] > 0.0f) ? 0.0f : (out[k] > 1.0f ? 1.0f : out[k]);
    }
    return 1;
}

static v9x_u32 v9x_d3d_ps_word(const v9x_u8 *at)
{
    return (v9x_u32)at[0] | ((v9x_u32)at[1] << 8) |
           ((v9x_u32)at[2] << 16) | ((v9x_u32)at[3] << 24);
}

void v9x_d3d_ps_wide_vertex(const V9X_DP2_FVF *layout,
                            const V9X_D3D_PS_STAGE stage[V9X_D3D_PS_STAGES],
                            const v9x_u8 *source,
                            float out[V9X_D3D_PS_WIDE_FLOATS])
{
    v9x_u32 s;
    v9x_u32 i;
    v9x_u32 set;

    /* XYZRHW leads every layout v9x_dp2_fvf_layout accepts. */
    for (i = 0ul; i < 4ul; ++i) {
        out[i] = v9x_d3d_ps_float(v9x_d3d_ps_word(source + 4ul * i));
    }
    if (!v9x_d3d_ps_color(layout, 0ul, source, out + 4)) {
        for (i = 4ul; i < 8ul; ++i) {
            out[i] = 1.0f;
        }
    }
    if (!v9x_d3d_ps_color(layout, 1ul, source, out + 8)) {
        float fog;

        for (i = 8ul; i < 11ul; ++i) {
            out[i] = 0.0f;
        }
        out[11] = 1.0f;
        if (v9x_dp2_fvf_fog(layout, source, &fog)) {
            out[11] = !(fog > 0.0f) ? 0.0f : (fog > 1.0f ? 1.0f : fog);
        }
    }
    for (s = 0ul; s < V9X_D3D_PS_STAGES; ++s) {
        float *t = out + 12ul + 4ul * s;

        t[0] = 0.0f;
        t[1] = 0.0f;
        t[2] = 0.0f;
        t[3] = 1.0f;
        set = stage[s].texcoord & V9X_D3D_PS_SET_MASK;
        if (set >= layout->tex_sets) {
            continue;
        }
        for (i = 0ul; i < layout->tex_floats[set] && i < 4ul; ++i) {
            t[i] = v9x_d3d_ps_float(
                v9x_d3d_ps_word(source + layout->tex[set] + 4ul * i));
        }
    }
}

v9x_u32 v9x_d3d_ps_create(V9X_D3D_PS_SHADER *table, v9x_u32 slots,
                          v9x_u32 *serial, const void *owner,
                          v9x_u32 handle, const v9x_u32 *tokens,
                          v9x_u32 dwords)
{
    V9X_D3D_PS_SHADER *slot = 0;
    v9x_u32 where;
    v9x_u32 status;
    v9x_u32 i;

    /* A live handle is replaced; otherwise the first free slot. */
    for (i = 0ul; i < slots; ++i) {
        if (table[i].owner == owner && table[i].handle == handle &&
            table[i].serial != 0ul) {
            slot = &table[i];
            break;
        }
    }
    for (i = 0ul; slot == 0 && i < slots; ++i) {
        if (table[i].serial == 0ul) {
            slot = &table[i];
        }
    }
    if (slot == 0) {
        return V9X_D3D_PS_FULL;
    }
    slot->serial = 0ul;
    status = v9x_ps11_parse(tokens, dwords, &slot->program, &where);
    if (status != V9X_PS11_OK) {
        return status;
    }
    slot->owner = owner;
    slot->handle = handle;
    if (++*serial == 0ul) {
        ++*serial;
    }
    slot->serial = *serial;
    return V9X_PS11_OK;
}

const V9X_D3D_PS_SHADER *v9x_d3d_ps_find(const V9X_D3D_PS_SHADER *table,
                                         v9x_u32 slots, const void *owner,
                                         v9x_u32 handle)
{
    v9x_u32 i;

    for (i = 0ul; i < slots; ++i) {
        if (table[i].serial != 0ul && table[i].owner == owner &&
            table[i].handle == handle) {
            return &table[i];
        }
    }
    return 0;
}

void v9x_d3d_ps_delete(V9X_D3D_PS_SHADER *table, v9x_u32 slots,
                       const void *owner, v9x_u32 handle)
{
    v9x_u32 i;

    for (i = 0ul; i < slots; ++i) {
        if (table[i].owner == owner && table[i].handle == handle) {
            table[i].serial = 0ul;
        }
    }
}

void v9x_d3d_ps_forget(V9X_D3D_PS_SHADER *table, v9x_u32 slots,
                       const void *owner)
{
    v9x_u32 i;

    for (i = 0ul; i < slots; ++i) {
        if (table[i].owner == owner) {
            table[i].serial = 0ul;
        }
    }
}

/* ps.1.1 tokens (docs\specifications\ddi8-on-win9x.md section 6): the
 * version and end tokens, an instruction's opcode and co-issue bit, and a
 * register token's file (30:28), shift (27:24), saturate (20), write mask
 * (19:16) or swizzle (23:16), and number. */
#define V9X_D3D_PSF_VERSION  0xffff0101ul
#define V9X_D3D_PSF_END      0x0000fffful
#define V9X_D3D_PSF_COISSUE  0x40000000ul
#define V9X_D3D_PSF_OP_MOV   1ul
#define V9X_D3D_PSF_OP_ADD   2ul
#define V9X_D3D_PSF_OP_MAD   4ul
#define V9X_D3D_PSF_OP_MUL   5ul
#define V9X_D3D_PSF_OP_DP3   8ul
#define V9X_D3D_PSF_OP_LRP   18ul
#define V9X_D3D_PSF_OP_TEX   66ul
#define V9X_D3D_PSF_OP_TEXBEM 67ul
#define V9X_D3D_PSF_OP_TEXBEML 68ul
#define V9X_D3D_PSF_REG      0x80000000ul
/* A source's modifier field (27:24): _bx2, 2x - 1. */
#define V9X_D3D_PSF_SIGNED   ((v9x_u32)V9X_PS11_SRC_SIGN << 24)
#define V9X_D3D_PSF_SATURATE 0x00100000ul
#define V9X_D3D_PSF_XYZW     (0xe4ul << 16)
#define V9X_D3D_PSF_WWWW     (0xfful << 16)
#define V9X_D3D_PSF_MASK_ALL 0xful
#define V9X_D3D_PSF_MASK_RGB 0x7ul
#define V9X_D3D_PSF_MASK_A   0x8ul

/* D3DTEXTUREOP and D3DTA (d3d8types.h); argument bits above the selector
 * are modifiers (COMPLEMENT, ALPHAREPLICATE), which are not translated. */
#define V9X_D3D_PSF_TOP_DISABLE    1ul
#define V9X_D3D_PSF_TOP_SELECT1    2ul
#define V9X_D3D_PSF_TOP_SELECT2    3ul
#define V9X_D3D_PSF_TOP_MODULATE   4ul
#define V9X_D3D_PSF_TOP_MODULATE2X 5ul
#define V9X_D3D_PSF_TOP_MODULATE4X 6ul
#define V9X_D3D_PSF_TOP_ADD        7ul
#define V9X_D3D_PSF_TOP_BLENDDIFFUSEALPHA 12ul
#define V9X_D3D_PSF_TOP_BLENDTEXTUREALPHA 13ul
#define V9X_D3D_PSF_TOP_BLENDFACTORALPHA 14ul
#define V9X_D3D_PSF_TOP_BLENDCURRENTALPHA 16ul
#define V9X_D3D_PSF_TOP_MODULATEALPHA_ADDCOLOR 18ul
#define V9X_D3D_PSF_TOP_BUMPENVMAP 22ul
#define V9X_D3D_PSF_TOP_BUMPENVMAPLUMINANCE 23ul
#define V9X_D3D_PSF_TOP_DOTPRODUCT3 24ul
#define V9X_D3D_PSF_TOP_MULTIPLYADD 25ul
#define V9X_D3D_PSF_TA_DIFFUSE     0ul
#define V9X_D3D_PSF_TA_CURRENT     1ul
#define V9X_D3D_PSF_TA_TEXTURE     2ul
#define V9X_D3D_PSF_TA_TFACTOR     3ul
#define V9X_D3D_PSF_TA_SPECULAR    4ul
#define V9X_D3D_PSF_TA_SELECTOR    0x0000000ful

/* The texture factor's constants (v9x_d3d_ps_fixed_env): as set, and
 * signed for DOTPRODUCT3. */
#define V9X_D3D_PSF_C_FACTOR        0ul
#define V9X_D3D_PSF_C_FACTOR_SIGNED 1ul
/* A missing texture's white (v9x_d3d_ps_fixed_white), by the program's
 * own def. */
#define V9X_D3D_PSF_C_WHITE         2ul
#define V9X_D3D_PSF_OP_DEF          81ul
#define V9X_D3D_PSF_FLOAT_ONE       0x3f800000ul

typedef struct v9x_d3d_psf {
    v9x_u32 *tokens;
    v9x_u32 count;
    int failed;
    v9x_u32 white;          /* stages with no texture */
} V9X_D3D_PSF;

static void v9x_d3d_psf_put(V9X_D3D_PSF *b, v9x_u32 word)
{
    if (b->count >= V9X_D3D_PS_FIXED_DWORDS) {
        b->failed = 1;
        return;
    }
    b->tokens[b->count++] = word;
}

static v9x_u32 v9x_d3d_psf_reg(v9x_u32 file, v9x_u32 reg)
{
    return V9X_D3D_PSF_REG | (file << 28) | reg;
}

/* An argument as a source register token for stage `stage`; 0 for one
 * that has no register here. A stage in `white` has no texture: its
 * TEXTURE reads c2, (1, 1, 1, 1), as fixed function reads a missing
 * texture (v9x_d3d_ps_fixed_white). */
static v9x_u32 v9x_d3d_psf_source(v9x_u32 white, v9x_u32 arg, v9x_u32 stage)
{
    if (arg == V9X_D3D_PSF_TA_TEXTURE && (white & (1ul << stage)) != 0ul) {
        return v9x_d3d_psf_reg(V9X_PS11_FILE_CONST, V9X_D3D_PSF_C_WHITE) |
               V9X_D3D_PSF_XYZW;
    }
    if ((arg & ~V9X_D3D_PSF_TA_SELECTOR) != 0ul) {
        return 0ul;
    }
    switch (arg) {
    case V9X_D3D_PSF_TA_DIFFUSE:
        return v9x_d3d_psf_reg(V9X_PS11_FILE_INPUT, 0ul) | V9X_D3D_PSF_XYZW;
    case V9X_D3D_PSF_TA_SPECULAR:
        return v9x_d3d_psf_reg(V9X_PS11_FILE_INPUT, 1ul) | V9X_D3D_PSF_XYZW;
    case V9X_D3D_PSF_TA_TEXTURE:
        return v9x_d3d_psf_reg(V9X_PS11_FILE_TEXTURE, stage) |
               V9X_D3D_PSF_XYZW;
    case V9X_D3D_PSF_TA_CURRENT:
        return stage == 0ul
                   ? v9x_d3d_psf_reg(V9X_PS11_FILE_INPUT, 0ul) |
                         V9X_D3D_PSF_XYZW
                   : v9x_d3d_psf_reg(V9X_PS11_FILE_TEMP, 0ul) |
                         V9X_D3D_PSF_XYZW;
    case V9X_D3D_PSF_TA_TFACTOR:
        return v9x_d3d_psf_reg(V9X_PS11_FILE_CONST, V9X_D3D_PSF_C_FACTOR) |
               V9X_D3D_PSF_XYZW;
    default:
        return 0ul;
    }
}

/* The same argument read signed, as DOTPRODUCT3 reads both of its: _bx2
 * on a register, and for the factor the constant that already holds it
 * signed, so no constant carries a modifier. */
static v9x_u32 v9x_d3d_psf_source_signed(v9x_u32 white, v9x_u32 arg,
                                         v9x_u32 stage)
{
    if (arg == V9X_D3D_PSF_TA_TFACTOR) {
        return v9x_d3d_psf_reg(V9X_PS11_FILE_CONST,
                               V9X_D3D_PSF_C_FACTOR_SIGNED) |
               V9X_D3D_PSF_XYZW;
    }
    return v9x_d3d_psf_source(white, arg, stage) | V9X_D3D_PSF_SIGNED;
}

/* A bump op of either form. */
static int v9x_d3d_psf_is_bump(v9x_u32 op)
{
    return op == V9X_D3D_PSF_TOP_BUMPENVMAP ||
           op == V9X_D3D_PSF_TOP_BUMPENVMAPLUMINANCE;
}

/* Whether an op has a translation, and whether it reads arg1 and arg2. */
static int v9x_d3d_psf_op_reads(v9x_u32 op, int *reads1, int *reads2)
{
    switch (op) {
    case V9X_D3D_PSF_TOP_SELECT1:
        *reads1 = 1;
        *reads2 = 0;
        return 1;
    case V9X_D3D_PSF_TOP_SELECT2:
        *reads1 = 0;
        *reads2 = 1;
        return 1;
    case V9X_D3D_PSF_TOP_MODULATE:
    case V9X_D3D_PSF_TOP_MODULATE2X:
    case V9X_D3D_PSF_TOP_MODULATE4X:
    case V9X_D3D_PSF_TOP_ADD:
    case V9X_D3D_PSF_TOP_BLENDDIFFUSEALPHA:
    case V9X_D3D_PSF_TOP_BLENDTEXTUREALPHA:
    case V9X_D3D_PSF_TOP_BLENDFACTORALPHA:
    case V9X_D3D_PSF_TOP_BLENDCURRENTALPHA:
    case V9X_D3D_PSF_TOP_MODULATEALPHA_ADDCOLOR:
    case V9X_D3D_PSF_TOP_DOTPRODUCT3:
    case V9X_D3D_PSF_TOP_MULTIPLYADD:
        *reads1 = 1;
        *reads2 = 1;
        return 1;
    default:
        return 0;
    }
}

/* Whether one combine (op, args) is translatable on `stage`, and whether
 * it samples the stage's texture. DOTPRODUCT3 is a colour op only: dp3
 * cannot write alpha alone in 1.1. MULTIPLYADD alone reads arg0. */
static int v9x_d3d_psf_check(v9x_u32 white, v9x_u32 op, v9x_u32 arg0,
                             v9x_u32 arg1, v9x_u32 arg2, v9x_u32 stage,
                             int is_alpha, int *samples)
{
    int reads0 = op == V9X_D3D_PSF_TOP_MULTIPLYADD;
    int reads1;
    int reads2;

    if (is_alpha && (op == V9X_D3D_PSF_TOP_DOTPRODUCT3 ||
                     op == V9X_D3D_PSF_TOP_MODULATEALPHA_ADDCOLOR)) {
        return 0;
    }
    if (!v9x_d3d_psf_op_reads(op, &reads1, &reads2) ||
        (reads0 && v9x_d3d_psf_source(white, arg0, stage) == 0ul) ||
        (reads1 && v9x_d3d_psf_source(white, arg1, stage) == 0ul) ||
        (reads2 && v9x_d3d_psf_source(white, arg2, stage) == 0ul)) {
        return 0;
    }
    /* BLENDTEXTUREALPHA weighs by its texel, whatever its arguments. */
    if (op == V9X_D3D_PSF_TOP_BLENDTEXTUREALPHA ||
        (reads0 && arg0 == V9X_D3D_PSF_TA_TEXTURE) ||
        (reads1 && arg1 == V9X_D3D_PSF_TA_TEXTURE) ||
        (reads2 && arg2 == V9X_D3D_PSF_TA_TEXTURE)) {
        *samples = 1;
    }
    return 1;
}

/* Whose alpha a BLEND...ALPHA op weighs its arguments by, as an argument;
 * 0 when op is not one of them. */
static int v9x_d3d_psf_weight(v9x_u32 op, v9x_u32 *arg)
{
    switch (op) {
    case V9X_D3D_PSF_TOP_BLENDDIFFUSEALPHA:
        *arg = V9X_D3D_PSF_TA_DIFFUSE;
        return 1;
    case V9X_D3D_PSF_TOP_BLENDTEXTUREALPHA:
        *arg = V9X_D3D_PSF_TA_TEXTURE;
        return 1;
    case V9X_D3D_PSF_TOP_BLENDFACTORALPHA:
        *arg = V9X_D3D_PSF_TA_TFACTOR;
        return 1;
    case V9X_D3D_PSF_TOP_BLENDCURRENTALPHA:
        *arg = V9X_D3D_PSF_TA_CURRENT;
        return 1;
    default:
        return 0;
    }
}

/* One combine into r0's `mask` channels, saturated as D3D's stages are.
 * arg0 is read by MULTIPLYADD only. */
static void v9x_d3d_psf_combine(V9X_D3D_PSF *b, v9x_u32 op, v9x_u32 arg0,
                                v9x_u32 arg1, v9x_u32 arg2, v9x_u32 stage,
                                v9x_u32 mask, int coissue)
{
    v9x_u32 white = b->white;
    v9x_u32 opcode = V9X_D3D_PSF_OP_MOV;
    v9x_u32 shift = 0ul;
    v9x_u32 weight = 0ul;
    v9x_u32 dst;

    if (op == V9X_D3D_PSF_TOP_ADD) {
        opcode = V9X_D3D_PSF_OP_ADD;
    } else if (op == V9X_D3D_PSF_TOP_MODULATE ||
               op == V9X_D3D_PSF_TOP_MODULATE2X ||
               op == V9X_D3D_PSF_TOP_MODULATE4X) {
        opcode = V9X_D3D_PSF_OP_MUL;
        shift = op - V9X_D3D_PSF_TOP_MODULATE;
    }
    dst = v9x_d3d_psf_reg(V9X_PS11_FILE_TEMP, 0ul) | (shift << 24) |
          V9X_D3D_PSF_SATURATE | (mask << 16);
    if (op == V9X_D3D_PSF_TOP_DOTPRODUCT3) {
        /* Both arguments signed; the sum of 2x - 1 products is the 4x
         * of the half-biased ones. */
        v9x_d3d_psf_put(b, V9X_D3D_PSF_OP_DP3);
        v9x_d3d_psf_put(b, dst);
        v9x_d3d_psf_put(b, v9x_d3d_psf_source_signed(white, arg1, stage));
        v9x_d3d_psf_put(b, v9x_d3d_psf_source_signed(white, arg2, stage));
        return;
    }
    if (v9x_d3d_psf_weight(op, &weight)) {
        /* lrp: the alpha the op names, replicated, weighs arg1 against
         * arg2 - Arg1 A + Arg2 (1 - A). */
        v9x_d3d_psf_put(b, V9X_D3D_PSF_OP_LRP |
                               (coissue ? V9X_D3D_PSF_COISSUE : 0ul));
        v9x_d3d_psf_put(b, dst);
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, weight, stage) |
                               V9X_D3D_PSF_WWWW);
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg1, stage));
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg2, stage));
        return;
    }
    if (op == V9X_D3D_PSF_TOP_MODULATEALPHA_ADDCOLOR) {
        /* mad: Arg1's alpha x Arg2 + Arg1. */
        v9x_d3d_psf_put(b, V9X_D3D_PSF_OP_MAD |
                               (coissue ? V9X_D3D_PSF_COISSUE : 0ul));
        v9x_d3d_psf_put(b, dst);
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg1, stage) |
                               V9X_D3D_PSF_WWWW);
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg2, stage));
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg1, stage));
        return;
    }
    if (op == V9X_D3D_PSF_TOP_MULTIPLYADD) {
        /* mad: Arg1 x Arg2 + Arg0. */
        v9x_d3d_psf_put(b, V9X_D3D_PSF_OP_MAD |
                               (coissue ? V9X_D3D_PSF_COISSUE : 0ul));
        v9x_d3d_psf_put(b, dst);
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg1, stage));
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg2, stage));
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg0, stage));
        return;
    }
    v9x_d3d_psf_put(b, opcode | (coissue ? V9X_D3D_PSF_COISSUE : 0ul));
    v9x_d3d_psf_put(b, dst);
    if (op == V9X_D3D_PSF_TOP_SELECT2) {
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg2, stage));
        return;
    }
    v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg1, stage));
    if (opcode != V9X_D3D_PSF_OP_MOV) {
        v9x_d3d_psf_put(b, v9x_d3d_psf_source(white, arg2, stage));
    }
}

/* Whether a combine leaves stage 1's input as it is: a select of CURRENT. */
static int v9x_d3d_psf_passes(v9x_u32 op, v9x_u32 arg1, v9x_u32 arg2)
{
    return (op == V9X_D3D_PSF_TOP_SELECT1 &&
            arg1 == V9X_D3D_PSF_TA_CURRENT) ||
           (op == V9X_D3D_PSF_TOP_SELECT2 && arg2 == V9X_D3D_PSF_TA_CURRENT);
}

/* One stage's colour and alpha into r0: one instruction when they are the
 * same combine, else the colour and a co-issued alpha. An alpha DISABLE
 * keeps the input's alpha: copied on stage 0, already in r0 on stage 1,
 * as is any combine that passes CURRENT there. */
static void v9x_d3d_psf_stage(V9X_D3D_PSF *b, const V9X_D3D_STATE_STAGE *s,
                              v9x_u32 stage)
{
    v9x_u32 aop = s->alpha_op;
    v9x_u32 a0 = s->alpha_arg0;
    v9x_u32 a1 = s->alpha_arg1;
    v9x_u32 a2 = s->alpha_arg2;
    int colour = 1;
    int alpha = 1;

    if (aop == V9X_D3D_PSF_TOP_DISABLE) {
        aop = V9X_D3D_PSF_TOP_SELECT1;
        a1 = V9X_D3D_PSF_TA_CURRENT;
    }
    if (stage != 0ul) {
        colour = !v9x_d3d_psf_passes(s->color_op, s->color_arg1,
                                     s->color_arg2);
        alpha = !v9x_d3d_psf_passes(aop, a1, a2);
    }
    if (colour && alpha && aop == s->color_op && a1 == s->color_arg1 &&
        a2 == s->color_arg2 &&
        (aop != V9X_D3D_PSF_TOP_MULTIPLYADD || a0 == s->color_arg0)) {
        v9x_d3d_psf_combine(b, aop, a0, a1, a2, stage, V9X_D3D_PSF_MASK_ALL,
                            0);
        return;
    }
    if (colour) {
        v9x_d3d_psf_combine(b, s->color_op, s->color_arg0, s->color_arg1,
                            s->color_arg2, stage, V9X_D3D_PSF_MASK_RGB, 0);
    }
    if (alpha) {
        v9x_d3d_psf_combine(b, aop, a0, a1, a2, stage, V9X_D3D_PSF_MASK_A,
                            colour);
    }
}

v9x_u32 v9x_d3d_ps_fixed(const V9X_D3D_STATE_STAGE *stages, v9x_u32 count,
                         int specular,
                         v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS])
{
    return v9x_d3d_ps_fixed_white(stages, count, specular, 0ul, tokens);
}

v9x_u32 v9x_d3d_ps_fixed_white(const V9X_D3D_STATE_STAGE *stages,
                               v9x_u32 count, int specular, v9x_u32 white,
                               v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS])
{
    V9X_D3D_PSF b;
    int enabled[V9X_D3D_PS_FIXED_STAGES];
    int bump[V9X_D3D_PS_FIXED_STAGES];
    int samples[V9X_D3D_PS_FIXED_STAGES];
    int reads_white = 0;
    v9x_u32 i;

    if (count > V9X_D3D_PS_FIXED_STAGES) {
        count = V9X_D3D_PS_FIXED_STAGES;
    }
    /* The cascade ends at the first disabled stage. A bump stage runs no
     * combine of its own, so nothing of it is checked; every other
     * combine that runs must translate before anything is written. */
    for (i = 0ul; i < V9X_D3D_PS_FIXED_STAGES; ++i) {
        const V9X_D3D_STATE_STAGE *s = &stages[i < count ? i : 0ul];

        enabled[i] = i < count && (i == 0ul || enabled[i - 1ul]) &&
                     s->color_op != V9X_D3D_PSF_TOP_DISABLE;
        bump[i] = enabled[i] && v9x_d3d_psf_is_bump(s->color_op);
        samples[i] = 0;
        if (!enabled[i] || bump[i]) {
            continue;
        }
        if (!v9x_d3d_psf_check(white, s->color_op, s->color_arg0,
                               s->color_arg1,
                               s->color_arg2, i, 0, &samples[i])) {
            return 0ul;
        }
        /* DOTPRODUCT3 as the alpha op is drawn only as the colour op's
         * twin on the same arguments: v9x_d3d_psf_stage writes the two as
         * one dp3 into all four channels, GL's DOT3_RGBA (docs\decisions\
         * 2026-12-11-doom3-step2-shader-draw-design.md, decision 5). The
         * colour's check covers it. */
        if (s->alpha_op == V9X_D3D_PSF_TOP_DOTPRODUCT3 &&
            s->color_op == V9X_D3D_PSF_TOP_DOTPRODUCT3 &&
            s->alpha_arg1 == s->color_arg1 &&
            s->alpha_arg2 == s->color_arg2) {
            continue;
        }
        if (s->alpha_op != V9X_D3D_PSF_TOP_DISABLE &&
            !v9x_d3d_psf_check(white, s->alpha_op, s->alpha_arg0,
                               s->alpha_arg1,
                               s->alpha_arg2, i, 1, &samples[i])) {
            return 0ul;
        }
    }
    /* A bump map is read only for the next stage's lookup to move; a bump
     * stage moving another bump stage is not drawn. */
    for (i = 0ul; i < V9X_D3D_PS_FIXED_STAGES; ++i) {
        if (!bump[i]) {
            continue;
        }
        if (i + 1ul < V9X_D3D_PS_FIXED_STAGES) {
            if (bump[i + 1ul]) {
                return 0ul;
            }
            samples[i] = samples[i + 1ul];
        }
    }
    /* A stage with no texture samples nothing: its TEXTURE is c2's white
     * (v9x_d3d_psf_source). Not a bump stage or the one it moves, whose
     * lookups are the point. */
    for (i = 0ul; i < V9X_D3D_PS_FIXED_STAGES; ++i) {
        if ((white & (1ul << i)) == 0ul || bump[i] ||
            (i != 0ul && bump[i - 1ul])) {
            white &= ~(1ul << i);
            continue;
        }
        if (samples[i]) {
            samples[i] = 0;
            reads_white = 1;
        }
    }

    b.tokens = tokens;
    b.count = 0ul;
    b.failed = 0;
    b.white = white;
    v9x_d3d_psf_put(&b, V9X_D3D_PSF_VERSION);
    if (reads_white) {
        v9x_d3d_psf_put(&b, V9X_D3D_PSF_OP_DEF);
        v9x_d3d_psf_put(&b, v9x_d3d_psf_reg(V9X_PS11_FILE_CONST,
                                            V9X_D3D_PSF_C_WHITE) |
                                (V9X_D3D_PSF_MASK_ALL << 16));
        v9x_d3d_psf_put(&b, V9X_D3D_PSF_FLOAT_ONE);
        v9x_d3d_psf_put(&b, V9X_D3D_PSF_FLOAT_ONE);
        v9x_d3d_psf_put(&b, V9X_D3D_PSF_FLOAT_ONE);
        v9x_d3d_psf_put(&b, V9X_D3D_PSF_FLOAT_ONE);
    }
    /* 1.1 samples before any arithmetic. */
    for (i = 0ul; i < V9X_D3D_PS_FIXED_STAGES; ++i) {
        if (!samples[i]) {
            continue;
        }
        if (i != 0ul && bump[i - 1ul]) {
            /* texbem tN, tN-1: stage N at its coordinates moved by the
             * bump matrix times the bump map's (du, dv). texbeml for
             * BUMPENVMAPLUMINANCE: the same, its colour then scaled by
             * the bump texel's third channel. */
            v9x_d3d_psf_put(&b, stages[i - 1ul].color_op ==
                                        V9X_D3D_PSF_TOP_BUMPENVMAPLUMINANCE
                                    ? V9X_D3D_PSF_OP_TEXBEML
                                    : V9X_D3D_PSF_OP_TEXBEM);
            v9x_d3d_psf_put(&b, v9x_d3d_psf_reg(V9X_PS11_FILE_TEXTURE, i) |
                                    (V9X_D3D_PSF_MASK_ALL << 16));
            v9x_d3d_psf_put(&b,
                            v9x_d3d_psf_reg(V9X_PS11_FILE_TEXTURE, i - 1ul) |
                                V9X_D3D_PSF_XYZW);
        } else {
            v9x_d3d_psf_put(&b, V9X_D3D_PSF_OP_TEX);
            v9x_d3d_psf_put(&b, v9x_d3d_psf_reg(V9X_PS11_FILE_TEXTURE, i) |
                                    (V9X_D3D_PSF_MASK_ALL << 16));
        }
    }
    if (enabled[0] && !bump[0]) {
        v9x_d3d_psf_stage(&b, &stages[0], 0ul);
    } else {
        /* A disabled stage 0 ends the cascade: the vertex colour. A bump
         * stage passes it on. */
        v9x_d3d_psf_combine(&b, V9X_D3D_PSF_TOP_SELECT1, 0ul,
                            V9X_D3D_PSF_TA_DIFFUSE, 0ul, 0ul,
                            V9X_D3D_PSF_MASK_ALL, 0);
    }
    /* Later stages work on r0; a bump stage there leaves it as it is. */
    for (i = 1ul; i < V9X_D3D_PS_FIXED_STAGES; ++i) {
        if (enabled[i] && !bump[i]) {
            v9x_d3d_psf_stage(&b, &stages[i], i);
        }
    }
    if (specular) {
        v9x_d3d_psf_combine(&b, V9X_D3D_PSF_TOP_ADD, 0ul,
                            V9X_D3D_PSF_TA_CURRENT, V9X_D3D_PSF_TA_SPECULAR,
                            1ul, V9X_D3D_PSF_MASK_RGB, 0);
    }
    v9x_d3d_psf_put(&b, V9X_D3D_PSF_END);
    return b.failed ? 0ul : b.count;
}

/* Whether a combine reads the texture factor: in an argument its op reads,
 * not one it only names. */
static int v9x_d3d_psf_reads_factor(v9x_u32 op, v9x_u32 arg1, v9x_u32 arg2)
{
    int reads1;
    int reads2;

    if (!v9x_d3d_psf_op_reads(op, &reads1, &reads2)) {
        return 0;
    }
    return (reads1 && arg1 == V9X_D3D_PSF_TA_TFACTOR) ||
           (reads2 && arg2 == V9X_D3D_PSF_TA_TFACTOR);
}

int v9x_d3d_ps_fixed_needs(const V9X_D3D_STATE_STAGE *stages, v9x_u32 count)
{
    v9x_u32 i;

    for (i = 0ul; i < count && i < V9X_D3D_PS_FIXED_STAGES; ++i) {
        if (stages[i].color_op == V9X_D3D_PSF_TOP_DISABLE) {
            return 0;
        }
        /* BLENDFACTORALPHA too: the units have no op for it
         * (v9x_d3d_state_stage_color), and Age of Mythology's sea is
         * drawn with it on stage 1 (2026-12-01). */
        if (stages[i].color_op == V9X_D3D_PSF_TOP_DOTPRODUCT3 ||
            stages[i].color_op == V9X_D3D_PSF_TOP_BLENDFACTORALPHA ||
            v9x_d3d_psf_is_bump(stages[i].color_op)) {
            return 1;
        }
        /* Nor any for these, which AquaMark 3 sets without asking (the
         * t630, 2026-12-26). */
        if (stages[i].color_op == V9X_D3D_PSF_TOP_BLENDDIFFUSEALPHA ||
            stages[i].color_op == V9X_D3D_PSF_TOP_BLENDCURRENTALPHA ||
            stages[i].color_op == V9X_D3D_PSF_TOP_MODULATEALPHA_ADDCOLOR) {
            return 1;
        }
        /* MULTIPLYADD in either: no unit has it, and it is claimed only
         * where this program draws it (GTA San Andreas's caps test). */
        if (stages[i].color_op == V9X_D3D_PSF_TOP_MULTIPLYADD ||
            stages[i].alpha_op == V9X_D3D_PSF_TOP_MULTIPLYADD) {
            return 1;
        }
        /* The units take no constant for the factor either. Madagascar's
         * footprints are the factor's colour cut out by the texture's
         * alpha; with no unit for that they were drawn with no texture,
         * white squares (GitHub issue 50). */
        if (v9x_d3d_psf_reads_factor(stages[i].color_op,
                                     stages[i].color_arg1,
                                     stages[i].color_arg2) ||
            v9x_d3d_psf_reads_factor(stages[i].alpha_op,
                                     stages[i].alpha_arg1,
                                     stages[i].alpha_arg2)) {
            return 1;
        }
    }
    return 0;
}

void v9x_d3d_ps_fixed_env(const V9X_PS11_PROGRAM *program,
                          const V9X_D3D_PS_STAGE stage[V9X_D3D_PS_STAGES],
                          v9x_u32 factor, V9X_PS11_ENV *env)
{
    v9x_u32 i;
    v9x_u32 k;

    /* D3DCOLOR is alpha, red, green, blue from the top byte down. */
    for (k = 0ul; k < 4ul; ++k) {
        v9x_u32 shift = k == 3ul ? 24ul : 16ul - 8ul * k;
        float value = (float)((factor >> shift) & 0xfful) / 255.0f;

        env->c[V9X_D3D_PSF_C_FACTOR][k] = value;
        env->c[V9X_D3D_PSF_C_FACTOR_SIGNED][k] = 2.0f * value - 1.0f;
    }

    for (i = 0ul; i < program->count; ++i) {
        const V9X_PS11_INST *inst = &program->inst[i];
        v9x_u32 to = inst->dst_reg;
        v9x_u32 from = inst->src[0].reg;

        if ((inst->op != V9X_PS11_TEXBEM &&
             inst->op != V9X_PS11_TEXBEML) || to >= V9X_D3D_PS_STAGES ||
            from >= V9X_D3D_PS_STAGES) {
            continue;
        }
        for (k = 0ul; k < 4ul; ++k) {
            env->bump[to][k] = stage[from].bump[k];
        }
        env->luminance[to][0] = stage[from].lscale;
        env->luminance[to][1] = stage[from].loffset;
    }
}
