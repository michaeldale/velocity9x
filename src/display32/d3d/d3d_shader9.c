/*
 * Shader tokens, versions 1.0 to 3.0, read into one instruction list
 * (include\velocity9x\shader9.h; the token format is
 * docs\specifications\ddi9-on-win9x.md section 6).
 */
#include "velocity9x/shader9.h"

/* A version as major << 8 | minor, the low half of the version token. */
#define V9X_SM_V(major, minor) (((v9x_u32)(major) << 8) | (minor))
#define V9X_SM_NEVER 0xffffu

/* Token fields (MinGW d3d9types.h 367-660). */
#define V9X_SM_OPCODE_MASK       0x0000fffful
#define V9X_SM_LENGTH_SHIFT      24
#define V9X_SM_LENGTH_MASK       0x0ful
#define V9X_SM_PREDICATED_BIT    0x10000000ul
#define V9X_SM_COISSUE_BIT       0x40000000ul
#define V9X_SM_CONTROL_SHIFT     16
#define V9X_SM_CONTROL_MASK      0xfful
#define V9X_SM_COMMENT_SHIFT     16
#define V9X_SM_COMMENT_MASK      0x7ffful
#define V9X_SM_PARAM_BIT         0x80000000ul
#define V9X_SM_REGNUM_MASK       0x000007fful
#define V9X_SM_REGTYPE_SHIFT     28
#define V9X_SM_REGTYPE_SHIFT2    8       /* 12:11 to the type's bits 4:3 */
#define V9X_SM_REGTYPE_MASK2     0x00001800ul
#define V9X_SM_RELATIVE_BIT      0x00002000ul
#define V9X_SM_WRITEMASK_SHIFT   16
#define V9X_SM_DSTMOD_SHIFT      20
#define V9X_SM_DSTSHIFT_SHIFT    24
#define V9X_SM_SWIZZLE_SHIFT     16
#define V9X_SM_SRCMOD_SHIFT      24
#define V9X_SM_DCL_USAGE_MASK    0x0000000ful
#define V9X_SM_DCL_INDEX_SHIFT   16
#define V9X_SM_DCL_TEXTYPE_SHIFT 27

/* Constant banks: CONST2-4 continue CONST from 2048 (um\d3dhal.h 1686). */
#define V9X_SM_FILE_CONST2       11u
#define V9X_SM_FILE_CONST4       13u
#define V9X_SM_CONST_BANK        2048u

/* Nesting the parser follows; deeper than this is refused. The deepest a
 * version allows is 24 dynamic plus 4 static (d3d9caps.h 286-290). */
#define V9X_SM_NEST_DEPTH        32u
#define V9X_SM_NEST_IF           1u
#define V9X_SM_NEST_ELSE         2u
#define V9X_SM_NEST_REP          3u
#define V9X_SM_NEST_LOOP         4u

/*
 * Which opcodes each version has and how many parameters they take:
 * Wine's dlls/wined3d/shader_sm1.c tables (ddi9-on-win9x.md section 6),
 * its parameter count split into a destination and sources. A range of
 * "any" in Wine is 1.0 to 3.0 here, the runtime's validation narrowing it.
 * Two departures: setp and breakp, which Wine takes from any version, are
 * taken from 2.x, where the predicate register first exists
 * (um\d3dhal.h 2459); and texm3x3diff is in no version, as Wine has it.
 * Opcodes whose shape changes with the version (tex, texcoord, sincos,
 * sgn), dcl and the def family are shaped in v9x_sm_shape.
 */
typedef struct v9x_sm_opinfo {
    v9x_u16 op;
    v9x_u8 dst;
    v9x_u8 src;
    v9x_u16 ps_min;
    v9x_u16 ps_max;
    v9x_u16 vs_min;
    v9x_u16 vs_max;
} V9X_SM_OPINFO;

#define ANY 0x0100u, 0x0300u
#define NONE V9X_SM_NEVER, 0u

static const V9X_SM_OPINFO v9x_sm_ops[] = {
    { V9X_SM_OP_NOP,          0u, 0u, ANY, ANY },
    { V9X_SM_OP_MOV,          1u, 1u, ANY, ANY },
    { V9X_SM_OP_ADD,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_SUB,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_MAD,          1u, 3u, ANY, ANY },
    { V9X_SM_OP_MUL,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_RCP,          1u, 1u, ANY, ANY },
    { V9X_SM_OP_RSQ,          1u, 1u, ANY, ANY },
    { V9X_SM_OP_DP3,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_DP4,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_MIN,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_MAX,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_SLT,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_SGE,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_EXP,          1u, 1u, ANY, ANY },
    { V9X_SM_OP_LOG,          1u, 1u, ANY, ANY },
    { V9X_SM_OP_LIT,          1u, 1u, NONE, ANY },
    { V9X_SM_OP_DST,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_LRP,          1u, 3u, ANY, ANY },
    { V9X_SM_OP_FRC,          1u, 1u, ANY, ANY },
    { V9X_SM_OP_M4X4,         1u, 2u, ANY, ANY },
    { V9X_SM_OP_M4X3,         1u, 2u, ANY, ANY },
    { V9X_SM_OP_M3X4,         1u, 2u, ANY, ANY },
    { V9X_SM_OP_M3X3,         1u, 2u, ANY, ANY },
    { V9X_SM_OP_M3X2,         1u, 2u, ANY, ANY },
    { V9X_SM_OP_CALL,         0u, 1u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_CALLNZ,       0u, 2u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_LOOP,         0u, 2u, 0x0300u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_RET,          0u, 0u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_ENDLOOP,      0u, 0u, 0x0300u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_LABEL,        0u, 1u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_DCL,          0u, 0u, ANY, ANY },
    { V9X_SM_OP_POW,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_CRS,          1u, 2u, ANY, ANY },
    { V9X_SM_OP_SGN,          1u, 1u, NONE, 0x0200u, 0x0300u },
    { V9X_SM_OP_ABS,          1u, 1u, ANY, ANY },
    { V9X_SM_OP_NRM,          1u, 1u, ANY, ANY },
    { V9X_SM_OP_SINCOS,       1u, 1u, 0x0200u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_REP,          0u, 1u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_ENDREP,       0u, 0u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_IF,           0u, 1u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_IFC,          0u, 2u, 0x0201u, 0x0300u, 0x0201u, 0x0300u },
    { V9X_SM_OP_ELSE,         0u, 0u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_ENDIF,        0u, 0u, 0x0201u, 0x0300u, 0x0200u, 0x0300u },
    { V9X_SM_OP_BREAK,        0u, 0u, 0x0201u, 0x0300u, 0x0201u, 0x0300u },
    { V9X_SM_OP_BREAKC,       0u, 2u, 0x0201u, 0x0300u, 0x0201u, 0x0300u },
    { V9X_SM_OP_MOVA,         1u, 1u, NONE, 0x0200u, 0x0300u },
    { V9X_SM_OP_DEFB,         1u, 0u, ANY, ANY },
    { V9X_SM_OP_DEFI,         1u, 0u, ANY, ANY },
    { V9X_SM_OP_TEXCOORD,     1u, 0u, 0x0100u, 0x0104u, NONE },
    { V9X_SM_OP_TEXKILL,      1u, 0u, 0x0100u, 0x0300u, NONE },
    { V9X_SM_OP_TEX,          1u, 0u, ANY, NONE },
    { V9X_SM_OP_TEXBEM,       1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXBEML,      1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXREG2AR,    1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXREG2GB,    1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXM3X2PAD,   1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXM3X2TEX,   1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXM3X3PAD,   1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXM3X3TEX,   1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXM3X3SPEC,  1u, 2u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_TEXM3X3VSPEC, 1u, 1u, 0x0100u, 0x0103u, NONE },
    { V9X_SM_OP_EXPP,         1u, 1u, ANY, ANY },
    { V9X_SM_OP_LOGP,         1u, 1u, ANY, ANY },
    { V9X_SM_OP_CND,          1u, 3u, 0x0100u, 0x0104u, NONE },
    { V9X_SM_OP_DEF,          1u, 0u, ANY, ANY },
    { V9X_SM_OP_TEXREG2RGB,   1u, 1u, 0x0102u, 0x0103u, NONE },
    { V9X_SM_OP_TEXDP3TEX,    1u, 1u, 0x0102u, 0x0103u, NONE },
    { V9X_SM_OP_TEXM3X2DEPTH, 1u, 1u, 0x0103u, 0x0103u, NONE },
    { V9X_SM_OP_TEXDP3,       1u, 1u, 0x0102u, 0x0103u, NONE },
    { V9X_SM_OP_TEXM3X3,      1u, 1u, 0x0102u, 0x0103u, NONE },
    { V9X_SM_OP_TEXDEPTH,     1u, 0u, 0x0104u, 0x0104u, NONE },
    { V9X_SM_OP_CMP,          1u, 3u, 0x0102u, 0x0300u, NONE },
    { V9X_SM_OP_BEM,          1u, 2u, 0x0104u, 0x0104u, NONE },
    { V9X_SM_OP_DP2ADD,       1u, 3u, 0x0200u, 0x0300u, NONE },
    { V9X_SM_OP_DSX,          1u, 1u, 0x0201u, 0x0300u, NONE },
    { V9X_SM_OP_DSY,          1u, 1u, 0x0201u, 0x0300u, NONE },
    { V9X_SM_OP_TEXLDD,       1u, 4u, 0x0201u, 0x0300u, NONE },
    { V9X_SM_OP_SETP,         1u, 2u, 0x0201u, 0x0300u, 0x0201u, 0x0300u },
    { V9X_SM_OP_TEXLDL,       1u, 2u, 0x0300u, 0x0300u, 0x0300u, 0x0300u },
    { V9X_SM_OP_BREAKP,       0u, 1u, 0x0201u, 0x0300u, 0x0201u, 0x0300u },
    { V9X_SM_OP_PHASE,        0u, 0u, 0x0104u, 0x0104u, NONE }
};

#undef ANY
#undef NONE

/* What the parser carries from token to token. */
typedef struct v9x_sm_cursor {
    const v9x_u32 *tokens;
    v9x_u32 dwords;
    v9x_u32 at;             /* next token */
    v9x_u32 pixel;
    v9x_u32 version;        /* V9X_SM_V */
} V9X_SM_CURSOR;

static const V9X_SM_OPINFO *v9x_sm_opinfo(v9x_u32 op)
{
    v9x_u32 i;

    for (i = 0ul; i < sizeof(v9x_sm_ops) / sizeof(v9x_sm_ops[0]); ++i) {
        if (v9x_sm_ops[i].op == op) {
            return &v9x_sm_ops[i];
        }
    }
    return 0;
}

/*
 * The opcode's destination and source counts at this version, or 0 when
 * the version does not have it. tex is texture-register-only to 1.3, takes
 * a source in 1.4 and a sampler from 2.0; texcoord (texcrd) takes a source
 * in 1.4; sincos and sgn take two constant sources in 2.x (Wine's rows).
 */
static int v9x_sm_shape(const V9X_SM_CURSOR *c, v9x_u32 op, v9x_u32 *dst,
                        v9x_u32 *src)
{
    const V9X_SM_OPINFO *info = v9x_sm_opinfo(op);
    v9x_u32 min;
    v9x_u32 max;

    if (info == 0) {
        return 0;
    }
    min = c->pixel ? info->ps_min : info->vs_min;
    max = c->pixel ? info->ps_max : info->vs_max;
    if (min == V9X_SM_NEVER || c->version < min || c->version > max) {
        return 0;
    }
    *dst = info->dst;
    *src = info->src;
    if (op == V9X_SM_OP_TEX) {
        *src = c->version < V9X_SM_V(1, 4) ? 0ul :
               (c->version == V9X_SM_V(1, 4) ? 1ul : 2ul);
    } else if (op == V9X_SM_OP_TEXCOORD) {
        *src = c->version == V9X_SM_V(1, 4) ? 1ul : 0ul;
    } else if (op == V9X_SM_OP_SINCOS || op == V9X_SM_OP_SGN) {
        *src = c->version < V9X_SM_V(3, 0) ? 3ul : 1ul;
    }
    return 1;
}

/*
 * How many registers of a file this version has: 0 when it has none.
 * Pixel and vertex limits from um\d3dhal.h 2341-2494, with the 2.0 pixel
 * integer and boolean constants recalled (the header lists them from 2.1).
 * Vertex shader constants are taken to 8192 at every version: 96 is 1.1's
 * minimum, not its maximum, and how many a device has is D3DCAPS9's
 * MaxVertexShaderConst, checked by the validator, not here. A 2.0 pixel
 * shader's temporaries are taken to 32 likewise: 12 is what every card has,
 * PS20Caps.NumTemps what this one offers, and the runtime passes on a shader
 * marked 2.0 that uses those (Portal's name r15).
 */
static v9x_u32 v9x_sm_limit(const V9X_SM_CURSOR *c, v9x_u32 file)
{
    v9x_u32 v = c->version;

    if (c->pixel) {
        switch (file) {
        case V9X_SM_FILE_TEMP:
            return v < V9X_SM_V(1, 4) ? 2ul : v == V9X_SM_V(1, 4) ? 6ul :
                   32ul;
        case V9X_SM_FILE_INPUT:
            return v < V9X_SM_V(3, 0) ? 2ul : 10ul;
        case V9X_SM_FILE_CONST:
            return v < V9X_SM_V(2, 0) ? 8ul : v < V9X_SM_V(3, 0) ? 32ul
                                                                 : 224ul;
        case V9X_SM_FILE_TEXTURE:
            return v < V9X_SM_V(1, 4) ? 4ul : v == V9X_SM_V(1, 4) ? 6ul :
                   v < V9X_SM_V(3, 0) ? 8ul : 0ul;
        case V9X_SM_FILE_CONSTINT:
        case V9X_SM_FILE_CONSTBOOL:
        case V9X_SM_FILE_SAMPLER:
            return v < V9X_SM_V(2, 0) ? 0ul : 16ul;
        case V9X_SM_FILE_COLOROUT:
            return v < V9X_SM_V(2, 0) ? 0ul : 4ul;
        case V9X_SM_FILE_DEPTHOUT:
            return v < V9X_SM_V(2, 0) ? 0ul : 1ul;
        case V9X_SM_FILE_LOOP:
            return v < V9X_SM_V(3, 0) ? 0ul : 1ul;
        case V9X_SM_FILE_MISCTYPE:
            return v < V9X_SM_V(3, 0) ? 0ul : 2ul;
        case V9X_SM_FILE_LABEL:
            return v < V9X_SM_V(2, 1) ? 0ul : 2048ul;
        case V9X_SM_FILE_PREDICATE:
            return v < V9X_SM_V(2, 1) ? 0ul : 1ul;
        default:
            return 0ul;
        }
    }
    switch (file) {
    case V9X_SM_FILE_TEMP:
        return v < V9X_SM_V(2, 1) ? 12ul : 32ul;
    case V9X_SM_FILE_INPUT:
        return 16ul;
    case V9X_SM_FILE_CONST:
        return 4u * V9X_SM_CONST_BANK;
    case V9X_SM_FILE_ADDR:
        return 1ul;
    case V9X_SM_FILE_RASTOUT:
        return v < V9X_SM_V(3, 0) ? 3ul : 0ul;
    case V9X_SM_FILE_ATTROUT:
        return v < V9X_SM_V(3, 0) ? 2ul : 0ul;
    case V9X_SM_FILE_OUTPUT:
        return v < V9X_SM_V(3, 0) ? 8ul : 12ul;
    case V9X_SM_FILE_CONSTINT:
    case V9X_SM_FILE_CONSTBOOL:
        return v < V9X_SM_V(2, 0) ? 0ul : 16ul;
    case V9X_SM_FILE_SAMPLER:
        return v < V9X_SM_V(3, 0) ? 0ul : 4ul;
    case V9X_SM_FILE_LOOP:
    case V9X_SM_FILE_LABEL:
        return v < V9X_SM_V(2, 0) ? 0ul :
               (file == V9X_SM_FILE_LOOP ? 1ul : 2048ul);
    case V9X_SM_FILE_PREDICATE:
        return v < V9X_SM_V(2, 1) ? 0ul : 1ul;
    default:
        return 0ul;
    }
}

/* Whether a file is an output, which is written and never read. */
static int v9x_sm_is_output(const V9X_SM_CURSOR *c, v9x_u32 file)
{
    if (c->pixel) {
        return file == V9X_SM_FILE_COLOROUT || file == V9X_SM_FILE_DEPTHOUT;
    }
    return file == V9X_SM_FILE_RASTOUT || file == V9X_SM_FILE_ATTROUT ||
           file == V9X_SM_FILE_OUTPUT;
}

/*
 * Whether an instruction other than dcl and the def family may write a
 * file: temporaries, outputs, the predicate (setp), a vertex shader's a0,
 * and a 1.x pixel shader's texture registers, which 2.0 makes inputs.
 */
static int v9x_sm_writable(const V9X_SM_CURSOR *c, v9x_u32 file)
{
    if (file == V9X_SM_FILE_TEMP || file == V9X_SM_FILE_PREDICATE ||
        v9x_sm_is_output(c, file)) {
        return 1;
    }
    if (file == V9X_SM_FILE_ADDR) {
        return c->pixel == 0ul || c->version < V9X_SM_V(2, 0);
    }
    return 0;
}

/* The register a parameter token names: its file, with the constant banks
 * folded into CONST, and its number. 0 for a file this version lacks or
 * a number past the file's limit. */
static int v9x_sm_register(const V9X_SM_CURSOR *c, v9x_u32 token,
                           V9X_SM_REG *reg)
{
    v9x_u32 file = ((token >> V9X_SM_REGTYPE_SHIFT) & 7ul) |
                   ((token & V9X_SM_REGTYPE_MASK2) >> V9X_SM_REGTYPE_SHIFT2);
    v9x_u32 index = token & V9X_SM_REGNUM_MASK;

    if (file >= V9X_SM_FILE_CONST2 && file <= V9X_SM_FILE_CONST4) {
        if (c->pixel) {
            return 0;
        }
        index += (file - V9X_SM_FILE_CONST2 + 1ul) * V9X_SM_CONST_BANK;
        file = V9X_SM_FILE_CONST;
    }
    if (index >= v9x_sm_limit(c, file)) {
        return 0;
    }
    reg->file = (v9x_u8)file;
    reg->index = (v9x_u16)index;
    return 1;
}

/* The next token, which must be a parameter (bit 31 set). */
static int v9x_sm_param(V9X_SM_CURSOR *c, v9x_u32 *token)
{
    if (c->at >= c->dwords) {
        return 0;
    }
    *token = c->tokens[c->at];
    if ((*token & V9X_SM_PARAM_BIT) == 0ul) {
        return 0;
    }
    ++c->at;
    return 1;
}

/*
 * A relative address. Before 2.0 a vertex shader's is always a0.x and has
 * no token; from 2.0 the next token names a0 or aL and the component its
 * swizzle selects. A pixel shader has one only at 3.0, on aL.
 */
static v9x_u32 v9x_sm_relative(V9X_SM_CURSOR *c, V9X_SM_REG *reg)
{
    V9X_SM_REG address;
    v9x_u32 token;

    if (c->pixel && c->version < V9X_SM_V(3, 0)) {
        return V9X_SM_INVALID;
    }
    reg->rel = 1u;
    if (c->version < V9X_SM_V(2, 0)) {
        reg->rel_file = (v9x_u8)V9X_SM_FILE_ADDR;
        reg->rel_component = 0u;
        return V9X_SM_OK;
    }
    if (!v9x_sm_param(c, &token)) {
        return V9X_SM_MALFORMED;
    }
    if (!v9x_sm_register(c, token, &address) ||
        (address.file != V9X_SM_FILE_ADDR &&
         address.file != V9X_SM_FILE_LOOP) ||
        (c->pixel && address.file != V9X_SM_FILE_LOOP)) {
        return V9X_SM_INVALID;
    }
    reg->rel_file = address.file;
    reg->rel_component =
        (v9x_u8)((token >> V9X_SM_SWIZZLE_SHIFT) & 3ul);
    return V9X_SM_OK;
}

/* A source operand: register, swizzle, modifier and any relative address.
 * Outputs are not read. */
static v9x_u32 v9x_sm_source(V9X_SM_CURSOR *c, V9X_SM_REG *reg)
{
    v9x_u32 token;
    v9x_u32 mod;

    if (!v9x_sm_param(c, &token)) {
        return V9X_SM_MALFORMED;
    }
    if (!v9x_sm_register(c, token, reg) ||
        v9x_sm_is_output(c, reg->file)) {
        return V9X_SM_INVALID;
    }
    mod = (token >> V9X_SM_SRCMOD_SHIFT) & 0xful;
    if (mod > V9X_SM_SRC_NOT) {
        return V9X_SM_INVALID;
    }
    reg->swizzle = (v9x_u8)((token >> V9X_SM_SWIZZLE_SHIFT) & 0xfful);
    reg->mod = (v9x_u8)mod;
    if ((token & V9X_SM_RELATIVE_BIT) != 0ul) {
        return v9x_sm_relative(c, reg);
    }
    return V9X_SM_OK;
}

/*
 * A destination operand: register, write mask, modifiers, the 1.x result
 * shift (from 2.0 the field must be 0), and a relative address, which only
 * a 3.0 vertex shader's outputs may have.
 */
static v9x_u32 v9x_sm_destination(V9X_SM_CURSOR *c, V9X_SM_REG *reg)
{
    v9x_u32 token;

    if (!v9x_sm_param(c, &token)) {
        return V9X_SM_MALFORMED;
    }
    if (!v9x_sm_register(c, token, reg)) {
        return V9X_SM_INVALID;
    }
    reg->mask = (v9x_u8)((token >> V9X_SM_WRITEMASK_SHIFT) & 0xful);
    reg->mod = (v9x_u8)((token >> V9X_SM_DSTMOD_SHIFT) & 0xful);
    reg->shift = (v9x_u8)((token >> V9X_SM_DSTSHIFT_SHIFT) & 0xful);
    if (reg->shift != 0u && c->version >= V9X_SM_V(2, 0)) {
        return V9X_SM_INVALID;
    }
    if ((token & V9X_SM_RELATIVE_BIT) != 0ul) {
        if (c->pixel || c->version < V9X_SM_V(3, 0) ||
            reg->file != V9X_SM_FILE_OUTPUT) {
            return V9X_SM_INVALID;
        }
        return v9x_sm_relative(c, reg);
    }
    return V9X_SM_OK;
}

/* dcl: a usage token (usage 3:0, index 19:16, a sampler's texture type
 * 30:27, MinGW d3d9types.h 478-495), then the register declared. */
static v9x_u32 v9x_sm_declaration(V9X_SM_CURSOR *c, V9X_SM_INST *inst)
{
    v9x_u32 usage;

    if (!v9x_sm_param(c, &usage)) {
        return V9X_SM_MALFORMED;
    }
    inst->imm[0] = usage & V9X_SM_DCL_USAGE_MASK;
    inst->imm[1] = (usage >> V9X_SM_DCL_INDEX_SHIFT) & 0xful;
    inst->imm[2] = (usage >> V9X_SM_DCL_TEXTYPE_SHIFT) & 0xful;
    inst->flags |= V9X_SM_INST_HAS_DST;
    return v9x_sm_destination(c, &inst->dst);
}

/* def, defi, defb: the constant register, then four values (one for
 * defb), raw bits that are not parameter tokens. */
static v9x_u32 v9x_sm_definition(V9X_SM_CURSOR *c, V9X_SM_INST *inst)
{
    v9x_u32 want = inst->op == V9X_SM_OP_DEF ? V9X_SM_FILE_CONST :
                   inst->op == V9X_SM_OP_DEFI ? V9X_SM_FILE_CONSTINT
                                              : V9X_SM_FILE_CONSTBOOL;
    v9x_u32 values = inst->op == V9X_SM_OP_DEFB ? 1ul : 4ul;
    v9x_u32 status;
    v9x_u32 i;

    inst->flags |= V9X_SM_INST_HAS_DST;
    status = v9x_sm_destination(c, &inst->dst);
    if (status != V9X_SM_OK) {
        return status;
    }
    if (inst->dst.file != want || inst->dst.rel != 0u) {
        return V9X_SM_INVALID;
    }
    if (c->dwords - c->at < values) {
        return V9X_SM_MALFORMED;
    }
    for (i = 0ul; i < values; ++i) {
        inst->imm[i] = c->tokens[c->at++];
    }
    return V9X_SM_OK;
}

/* An ordinary instruction: its destination, the predicate source when
 * predicated (after the destination, as Wine reads it), then its sources. */
static v9x_u32 v9x_sm_operands(V9X_SM_CURSOR *c, V9X_SM_INST *inst,
                               v9x_u32 dst, v9x_u32 src)
{
    v9x_u32 status;
    v9x_u32 i;

    if (dst != 0ul) {
        inst->flags |= V9X_SM_INST_HAS_DST;
        status = v9x_sm_destination(c, &inst->dst);
        if (status != V9X_SM_OK) {
            return status;
        }
        /* texkill's operand is encoded as a destination and only read; at
         * 2.0 it may name a t# input (Wine reads it as the destination). */
        if (inst->op != V9X_SM_OP_TEXKILL &&
            !v9x_sm_writable(c, inst->dst.file)) {
            return V9X_SM_INVALID;
        }
    }
    if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
        status = v9x_sm_source(c, &inst->pred);
        if (status != V9X_SM_OK) {
            return status;
        }
        if (inst->pred.file != V9X_SM_FILE_PREDICATE) {
            return V9X_SM_INVALID;
        }
    }
    for (i = 0ul; i < src; ++i) {
        status = v9x_sm_source(c, &inst->src[i]);
        if (status != V9X_SM_OK) {
            return status;
        }
    }
    inst->sources = (v9x_u8)src;
    return V9X_SM_OK;
}

/*
 * Flow control must nest: if, else and endif; rep and endrep; loop and
 * endloop; a break inside a rep or loop; ret and label at the outermost
 * level, where a subroutine starts and ends. stack holds what is open.
 */
static v9x_u32 v9x_sm_nest(v9x_u32 op, v9x_u8 *stack, v9x_u32 *depth)
{
    v9x_u32 i;

    switch (op) {
    case V9X_SM_OP_IF:
    case V9X_SM_OP_IFC:
    case V9X_SM_OP_REP:
    case V9X_SM_OP_LOOP:
        if (*depth >= V9X_SM_NEST_DEPTH) {
            return V9X_SM_INVALID;
        }
        stack[(*depth)++] = (v9x_u8)(op == V9X_SM_OP_REP ? V9X_SM_NEST_REP :
                                     op == V9X_SM_OP_LOOP ? V9X_SM_NEST_LOOP
                                                          : V9X_SM_NEST_IF);
        return V9X_SM_OK;

    case V9X_SM_OP_ELSE:
        if (*depth == 0ul || stack[*depth - 1ul] != V9X_SM_NEST_IF) {
            return V9X_SM_INVALID;
        }
        stack[*depth - 1ul] = (v9x_u8)V9X_SM_NEST_ELSE;
        return V9X_SM_OK;

    case V9X_SM_OP_ENDIF:
        if (*depth == 0ul || (stack[*depth - 1ul] != V9X_SM_NEST_IF &&
                              stack[*depth - 1ul] != V9X_SM_NEST_ELSE)) {
            return V9X_SM_INVALID;
        }
        --*depth;
        return V9X_SM_OK;

    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_ENDLOOP:
        if (*depth == 0ul ||
            stack[*depth - 1ul] != (op == V9X_SM_OP_ENDREP ? V9X_SM_NEST_REP
                                                           : V9X_SM_NEST_LOOP)) {
            return V9X_SM_INVALID;
        }
        --*depth;
        return V9X_SM_OK;

    case V9X_SM_OP_BREAK:
    case V9X_SM_OP_BREAKC:
    case V9X_SM_OP_BREAKP:
        for (i = 0ul; i < *depth; ++i) {
            if (stack[i] == V9X_SM_NEST_REP || stack[i] == V9X_SM_NEST_LOOP) {
                return V9X_SM_OK;
            }
        }
        return V9X_SM_INVALID;

    case V9X_SM_OP_RET:
    case V9X_SM_OP_LABEL:
        return *depth == 0ul ? V9X_SM_OK : V9X_SM_INVALID;

    default:
        return V9X_SM_OK;
    }
}

/* The version token: ps 1.0-1.4, 2.0, 2.x and 3.0; vs 1.0, 1.1, 2.0, 2.x
 * and 3.0 (MinGW d3d9types.h 646-647). */
static int v9x_sm_version(v9x_u32 token, V9X_SM_PROGRAM *program)
{
    v9x_u32 kind = token >> 16;
    v9x_u32 major = (token >> 8) & 0xfful;
    v9x_u32 minor = token & 0xfful;

    if (kind != 0xfffful && kind != 0xfffeul) {
        return 0;
    }
    program->pixel = kind == 0xfffful ? 1ul : 0ul;
    if (major == 1ul) {
        if (minor > (program->pixel ? 4ul : 1ul)) {
            return 0;
        }
    } else if (major == 2ul) {
        if (minor > 1ul) {
            return 0;
        }
    } else if (major != 3ul || minor != 0ul) {
        return 0;
    }
    program->version = token;
    program->major = major;
    program->minor = minor;
    return 1;
}

v9x_u32 v9x_sm_parse(const v9x_u32 *tokens, v9x_u32 dwords,
                     V9X_SM_PROGRAM *program, v9x_u32 *where)
{
    V9X_SM_CURSOR c;
    v9x_u8 stack[V9X_SM_NEST_DEPTH];
    v9x_u32 depth = 0ul;
    v9x_u32 status;

    program->count = 0ul;
    *where = 0ul;
    if (dwords == 0ul || !v9x_sm_version(tokens[0], program)) {
        return V9X_SM_VERSION;
    }
    c.tokens = tokens;
    c.dwords = dwords;
    c.at = 1ul;
    c.pixel = program->pixel;
    c.version = V9X_SM_V(program->major, program->minor);

    while (c.at < c.dwords) {
        v9x_u32 token = tokens[c.at];
        v9x_u32 op = token & V9X_SM_OPCODE_MASK;
        v9x_u32 start = c.at;
        v9x_u32 length = (token >> V9X_SM_LENGTH_SHIFT) & V9X_SM_LENGTH_MASK;
        v9x_u32 dst = 0ul;
        v9x_u32 src = 0ul;
        V9X_SM_INST *inst;

        *where = start;
        if (token == V9X_SM_OP_END) {
            return depth == 0ul ? V9X_SM_OK : V9X_SM_INVALID;
        }
        if (op == V9X_SM_OP_COMMENT) {
            v9x_u32 size = (token >> V9X_SM_COMMENT_SHIFT) &
                           V9X_SM_COMMENT_MASK;

            if (size > c.dwords - c.at - 1ul) {
                return V9X_SM_MALFORMED;
            }
            c.at += 1ul + size;
            continue;
        }
        /* An instruction token has bit 31 clear; a parameter in its place
         * means the stream has lost count. */
        if ((token & V9X_SM_PARAM_BIT) != 0ul) {
            return V9X_SM_MALFORMED;
        }
        if (!v9x_sm_shape(&c, op, &dst, &src)) {
            return V9X_SM_UNSUPPORTED;
        }
        if (program->count >= program->room) {
            return V9X_SM_FULL;
        }
        inst = &program->inst[program->count];
        inst->op = (v9x_u16)op;
        inst->control = (v9x_u8)((token >> V9X_SM_CONTROL_SHIFT) &
                                 V9X_SM_CONTROL_MASK);
        inst->flags = 0u;
        inst->sources = 0u;
        inst->pad[0] = inst->pad[1] = inst->pad[2] = 0u;
        {
            V9X_SM_REG zero = { 0 };

            inst->dst = zero;
            inst->pred = zero;
            inst->src[0] = inst->src[1] = inst->src[2] = inst->src[3] = zero;
        }
        inst->imm[0] = inst->imm[1] = inst->imm[2] = inst->imm[3] = 0ul;
        if ((token & V9X_SM_COISSUE_BIT) != 0ul) {
            if (!c.pixel || c.version >= V9X_SM_V(2, 0)) {
                return V9X_SM_INVALID;
            }
            inst->flags |= V9X_SM_INST_COISSUE;
        }
        if ((token & V9X_SM_PREDICATED_BIT) != 0ul) {
            if (c.version < V9X_SM_V(2, 1)) {
                return V9X_SM_INVALID;
            }
            inst->flags |= V9X_SM_INST_PREDICATED;
        }
        /* Before 2.0 the control field holds nothing this reads. */
        if (c.version < V9X_SM_V(2, 0)) {
            inst->control = 0u;
        }
        ++c.at;

        if (op == V9X_SM_OP_DCL) {
            status = v9x_sm_declaration(&c, inst);
        } else if (op == V9X_SM_OP_DEF || op == V9X_SM_OP_DEFI ||
                   op == V9X_SM_OP_DEFB) {
            status = v9x_sm_definition(&c, inst);
        } else {
            status = v9x_sm_operands(&c, inst, dst, src);
        }
        if (status != V9X_SM_OK) {
            return status;
        }
        /* From 2.0 the instruction says how many tokens follow it. */
        if (c.version >= V9X_SM_V(2, 0) && op != V9X_SM_OP_PHASE &&
            c.at - start - 1ul != length) {
            return V9X_SM_MALFORMED;
        }
        status = v9x_sm_nest(op, stack, &depth);
        if (status != V9X_SM_OK) {
            return status;
        }
        ++program->count;
    }
    /* No end token. */
    *where = c.at;
    return V9X_SM_MALFORMED;
}
