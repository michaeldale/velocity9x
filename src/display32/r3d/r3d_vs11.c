/*
 * Direct3D 8 vertex shaders 1.x: parse and interpret
 * (include\velocity9x\r3d_vs11.h).
 */
#include "velocity9x/r3d_vs11.h"

#ifdef __WATCOMC__
static double v9x_vs11_sqrt(double value);
#pragma aux v9x_vs11_sqrt = "fsqrt" parm [8087] value [8087];
static double v9x_vs11_sin(double value);
#pragma aux v9x_vs11_sin = "fsin" parm [8087] value [8087];
static double v9x_vs11_cos(double value);
#pragma aux v9x_vs11_cos = "fcos" parm [8087] value [8087];
static double v9x_vs11_log2(double value);
#pragma aux v9x_vs11_log2 = "fld1" "fxch st(1)" "fyl2x" \
    parm [8087] value [8087];
static double v9x_vs11_exp2(double value);
#pragma aux v9x_vs11_exp2 = "fld st(0)" "frndint" "fsub st(1),st" \
    "fxch st(1)" "f2xm1" "fld1" "faddp st(1),st" "fscale" "fstp st(1)" \
    parm [8087] value [8087];
/* Float to long by fistp, rounding to nearest: the HAL links no runtime,
 * and a cast would call Watcom's __CHP helper. */
static long v9x_vs11_to_long(float value);
#pragma aux v9x_vs11_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
#include <math.h>
static long v9x_vs11_to_long(float value)
{
    return (long)floor((double)value + 0.5);
}
#define v9x_vs11_sqrt sqrt
#define v9x_vs11_sin sin
#define v9x_vs11_cos cos
static double v9x_vs11_log2(double value)
{
    return log(value) / log(2.0);
}
static double v9x_vs11_exp2(double value)
{
    return pow(2.0, value);
}
#endif

/* Token fields. */
#define V9X_VS11_TOKEN_END      0x0000fffful
#define V9X_VS11_TOKEN_COMMENT  0xfffeul
#define V9X_VS11_REG_NUMBER(t)  ((t) & 0x7fful)
#define V9X_VS11_REG_TYPE(t)    (((t) >> 28) & 7ul)
#define V9X_VS11_RELATIVE       0x00002000ul
#define V9X_VS11_DECL_END       0xfffffffful

static float v9x_vs11_inf(void)
{
    static const v9x_u32 bits = 0x7f800000ul;
    const float *f = (const float *)&bits;

    return *f;
}

/* floor for a float. Past 2^23 every float is a whole number. */
static float v9x_vs11_floor(float x)
{
    long i;
    float f;

    if (!(x > -8388608.0f && x < 8388608.0f)) {
        return x;
    }
    i = v9x_vs11_to_long(x);
    f = (float)i;
    if (f > x) {
        f -= 1.0f;
    }
    return f;
}

static float v9x_vs11_abs(float x)
{
    return x < 0.0f ? -x : x;
}

static float v9x_vs11_pow2(float x)
{
    if (x < -1000.0f) {
        return 0.0f;
    }
    if (x > 1000.0f) {
        return v9x_vs11_inf();
    }
    return (float)v9x_vs11_exp2((double)x);
}

/* log2 of x >= 0; 0 gives -inf. */
static float v9x_vs11_lg(float x)
{
    if (!(x > 0.0f)) {
        return -v9x_vs11_inf();
    }
    return (float)v9x_vs11_log2((double)x);
}

static void v9x_vs11_zero(void *object, v9x_u32 bytes)
{
    v9x_u8 *p = (v9x_u8 *)object;

    while (bytes-- != 0ul) {
        *p++ = 0u;
    }
}

v9x_u32 v9x_vs11_type_bytes(v9x_u32 type)
{
    switch (type) {
    case V9X_VS11_FLOAT1:
    case V9X_VS11_D3DCOLOR:
    case V9X_VS11_UBYTE4:
    case V9X_VS11_SHORT2:
    case V9X_VS11_UBYTE4N:
    case V9X_VS11_SHORT2N:
    case V9X_VS11_USHORT2N:
    case V9X_VS11_FLOAT16_2:
        return 4ul;
    case V9X_VS11_FLOAT2:
    case V9X_VS11_SHORT4:
    case V9X_VS11_SHORT4N:
    case V9X_VS11_USHORT4N:
    case V9X_VS11_FLOAT16_4:
        return 8ul;
    case V9X_VS11_FLOAT3:
        return 12ul;
    case V9X_VS11_FLOAT4:
        return 16ul;
    default:
        return 0ul;
    }
}

static float v9x_vs11_float_at(const v9x_u8 *p)
{
    v9x_u32 bits = (v9x_u32)p[0] | ((v9x_u32)p[1] << 8) |
                   ((v9x_u32)p[2] << 16) | ((v9x_u32)p[3] << 24);
    const float *f = (const float *)&bits;

    return *f;
}

static float v9x_vs11_short_at(const v9x_u8 *p)
{
    v9x_u32 u = (v9x_u32)p[0] | ((v9x_u32)p[1] << 8);
    long s = (long)u;

    if (s >= 0x8000l) {
        s -= 0x10000l;
    }
    return (float)s;
}

/* An IEEE half's value. */
static float v9x_vs11_half_at(const v9x_u8 *p)
{
    v9x_u32 h = (v9x_u32)p[0] | ((v9x_u32)p[1] << 8);
    v9x_u32 sign = (h >> 15) & 1ul;
    v9x_u32 e = (h >> 10) & 0x1ful;
    v9x_u32 m = h & 0x3fful;
    v9x_u32 bits;
    const float *f = (const float *)&bits;

    if (e == 0ul) {
        float x = (float)m * (1.0f / 16777216.0f);  /* m 2^-24 */

        return sign ? -x : x;
    }
    if (e == 31ul) {
        bits = (sign << 31) | 0x7f800000ul | (m << 13);
        return *f;
    }
    bits = (sign << 31) | ((e + 112ul) << 23) | (m << 13);
    return *f;
}

void v9x_vs11_fetch(v9x_u32 type, const v9x_u8 *bytes, float out[4])
{
    v9x_u32 i;

    out[0] = 0.0f;
    out[1] = 0.0f;
    out[2] = 0.0f;
    out[3] = 1.0f;
    switch (type) {
    case V9X_VS11_FLOAT1:
    case V9X_VS11_FLOAT2:
    case V9X_VS11_FLOAT3:
    case V9X_VS11_FLOAT4:
        for (i = 0ul; i <= type; ++i) {
            out[i] = v9x_vs11_float_at(bytes + i * 4ul);
        }
        break;
    case V9X_VS11_D3DCOLOR:
        out[0] = (float)bytes[2] / 255.0f;
        out[1] = (float)bytes[1] / 255.0f;
        out[2] = (float)bytes[0] / 255.0f;
        out[3] = (float)bytes[3] / 255.0f;
        break;
    case V9X_VS11_UBYTE4:
        for (i = 0ul; i < 4ul; ++i) {
            out[i] = (float)bytes[i];
        }
        break;
    case V9X_VS11_SHORT2:
        out[0] = v9x_vs11_short_at(bytes);
        out[1] = v9x_vs11_short_at(bytes + 2);
        break;
    case V9X_VS11_SHORT4:
        for (i = 0ul; i < 4ul; ++i) {
            out[i] = v9x_vs11_short_at(bytes + i * 2ul);
        }
        break;
    case V9X_VS11_UBYTE4N:
        for (i = 0ul; i < 4ul; ++i) {
            out[i] = (float)bytes[i] / 255.0f;
        }
        break;
    case V9X_VS11_SHORT2N:
    case V9X_VS11_SHORT4N:
        for (i = 0ul; i < (type == V9X_VS11_SHORT2N ? 2ul : 4ul); ++i) {
            float s = v9x_vs11_short_at(bytes + i * 2ul) / 32767.0f;

            out[i] = s < -1.0f ? -1.0f : s;
        }
        break;
    case V9X_VS11_USHORT2N:
    case V9X_VS11_USHORT4N:
        for (i = 0ul; i < (type == V9X_VS11_USHORT2N ? 2ul : 4ul); ++i) {
            out[i] = (float)((v9x_u32)bytes[i * 2ul] |
                             ((v9x_u32)bytes[i * 2ul + 1ul] << 8)) /
                     65535.0f;
        }
        break;
    case V9X_VS11_FLOAT16_2:
    case V9X_VS11_FLOAT16_4:
        for (i = 0ul; i < (type == V9X_VS11_FLOAT16_2 ? 2ul : 4ul); ++i) {
            out[i] = v9x_vs11_half_at(bytes + i * 2ul);
        }
        break;
    default:
        break;
    }
}

/* The declaration (D3DVSD tokens). */
static v9x_status v9x_vs11_parse_decl(const v9x_u32 *decl,
                                      v9x_u32 dwords,
                                      V9X_VS11_PROGRAM *p)
{
    v9x_u32 at = 0ul;
    v9x_u32 stream = 0xfffffffful;
    v9x_u32 offset = 0ul;

    while (at < dwords) {
        v9x_u32 t = decl[at];
        v9x_u32 kind = t >> 29;

        if (t == V9X_VS11_DECL_END) {
            break;
        }
        ++at;
        switch (kind) {
        case 0ul:   /* NOP */
            break;
        case 1ul:   /* STREAM */
            if ((t & 0x10000000ul) != 0ul) {
                return V9X_STATUS_UNSUPPORTED;   /* tessellator stream */
            }
            if (stream != 0xfffffffful) {
                p->stream_bytes[stream] = offset;
            }
            stream = t & 0xful;
            offset = 0ul;
            p->streams |= 1ul << stream;
            break;
        case 2ul:   /* STREAMDATA */
            if (stream == 0xfffffffful) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            if ((t & 0x10000000ul) != 0ul) {
                offset += ((t >> 16) & 0xful) * 4ul;    /* SKIP */
            } else {
                v9x_u32 type = (t >> 16) & 0xful;
                v9x_u32 reg = t & 0x1ful;
                v9x_u32 bytes = v9x_vs11_type_bytes(type);
                V9X_VS11_ELEMENT *e;

                if (bytes == 0ul || reg >= V9X_VS11_INPUTS ||
                    p->elements >= V9X_VS11_INPUTS) {
                    return V9X_STATUS_UNSUPPORTED;
                }
                e = &p->element[p->elements++];
                e->stream = stream;
                e->offset = offset;
                e->type = type;
                e->reg = reg;
                offset += bytes;
            }
            break;
        case 4ul: { /* CONSTMEM */
            v9x_u32 count = (t >> 25) & 0xful;
            v9x_u32 address = t & 0x7ful;
            v9x_u32 k;

            if (at + count * 4ul > dwords ||
                address + count > V9X_VS11_CONSTANTS) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            for (k = 0ul; k < count * 4ul; ++k) {
                const float *f = (const float *)&decl[at + k];

                p->value[address + k / 4ul][k % 4ul] = *f;
            }
            for (k = 0ul; k < count; ++k) {
                p->defined[(address + k) >> 5] |= 1ul << ((address + k) & 31ul);
            }
            at += count * 4ul;
            break;
        }
        case 5ul:   /* EXT: its DWORDs skipped */
            at += (t >> 24) & 0x1ful;
            break;
        default:    /* tessellator, reserved */
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    if (stream != 0xfffffffful) {
        p->stream_bytes[stream] = offset;
    }
    return V9X_STATUS_OK;
}

static v9x_u32 v9x_vs11_sources(v9x_u32 opcode)
{
    switch (opcode) {
    case V9X_VS11_NOP:
        return 0ul;
    case V9X_VS11_MOV:
    case V9X_VS11_RCP:
    case V9X_VS11_RSQ:
    case V9X_VS11_EXP:
    case V9X_VS11_LOG:
    case V9X_VS11_LIT:
    case V9X_VS11_FRC:
    case V9X_VS11_EXPP:
    case V9X_VS11_LOGP:
        return 1ul;
    case V9X_VS11_ADD:
    case V9X_VS11_SUB:
    case V9X_VS11_MUL:
    case V9X_VS11_DP3:
    case V9X_VS11_DP4:
    case V9X_VS11_MIN:
    case V9X_VS11_MAX:
    case V9X_VS11_SLT:
    case V9X_VS11_SGE:
    case V9X_VS11_DST:
    case V9X_VS11_M4X4:
    case V9X_VS11_M4X3:
    case V9X_VS11_M3X4:
    case V9X_VS11_M3X3:
    case V9X_VS11_M3X2:
        return 2ul;
    case V9X_VS11_MAD:
        return 3ul;
    default:
        return 0xfffffffful;
    }
}

/* Rows a macro reads from its second source. */
static v9x_u32 v9x_vs11_macro_rows(v9x_u32 opcode)
{
    switch (opcode) {
    case V9X_VS11_M4X4:
    case V9X_VS11_M3X4:
        return 4ul;
    case V9X_VS11_M4X3:
    case V9X_VS11_M3X3:
        return 3ul;
    case V9X_VS11_M3X2:
        return 2ul;
    default:
        return 1ul;
    }
}

static v9x_status v9x_vs11_dst(v9x_u32 t, V9X_VS11_OPERAND *op,
                               V9X_VS11_PROGRAM *p, v9x_u32 opcode)
{
    v9x_u32 n = V9X_VS11_REG_NUMBER(t);

    op->file = (v9x_u8)V9X_VS11_REG_TYPE(t);
    op->index = (v9x_u8)n;
    op->mask = (v9x_u8)((t >> 16) & 0xful);
    if ((t & 0x80000000ul) == 0ul || ((t >> 20) & 0xful) != 0ul ||
        op->mask == 0u) {
        return V9X_STATUS_UNSUPPORTED;  /* no result modifier at 1.x */
    }
    switch (op->file) {
    case V9X_VS11_FILE_TEMP:
        if (n >= V9X_VS11_TEMPS) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->temps_used |= 1ul << n;
        return V9X_STATUS_OK;
    case V9X_VS11_FILE_ADDR:
        /* a0.x, by mov alone. */
        if (n != 0ul || opcode != V9X_VS11_MOV || op->mask != 1u) {
            return V9X_STATUS_UNSUPPORTED;
        }
        return V9X_STATUS_OK;
    case V9X_VS11_FILE_RASTOUT:
        if (n > V9X_VS11_OUT_PTS) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->outputs |= 1ul << n;
        return V9X_STATUS_OK;
    case V9X_VS11_FILE_ATTROUT:
        if (n > 1ul) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->outputs |= V9X_VS11_WRITES_D0 << n;
        return V9X_STATUS_OK;
    case V9X_VS11_FILE_TEXOUT:
        if (n >= V9X_VS11_TEXCOORDS) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->outputs |= V9X_VS11_WRITES_T(n);
        return V9X_STATUS_OK;
    default:
        return V9X_STATUS_UNSUPPORTED;
    }
}

static v9x_status v9x_vs11_src(v9x_u32 t, V9X_VS11_OPERAND *op,
                               V9X_VS11_PROGRAM *p, v9x_u32 rows)
{
    v9x_u32 n = V9X_VS11_REG_NUMBER(t);
    v9x_u32 mod = (t >> 24) & 0xful;

    op->file = (v9x_u8)V9X_VS11_REG_TYPE(t);
    op->index = (v9x_u8)n;
    op->swizzle = (v9x_u8)((t >> 16) & 0xfful);
    op->relative = (v9x_u8)((t & V9X_VS11_RELATIVE) != 0ul);
    if ((t & 0x80000000ul) == 0ul || (mod != 0ul && mod != 1ul)) {
        return V9X_STATUS_UNSUPPORTED;  /* negate is 1.x's only modifier */
    }
    op->negate = (v9x_u8)mod;
    if (op->relative && op->file != V9X_VS11_FILE_CONST) {
        return V9X_STATUS_UNSUPPORTED;
    }
    switch (op->file) {
    case V9X_VS11_FILE_TEMP:
        if (n >= V9X_VS11_TEMPS) {
            return V9X_STATUS_UNSUPPORTED;
        }
        return V9X_STATUS_OK;
    case V9X_VS11_FILE_INPUT:
        if (n >= V9X_VS11_INPUTS) {
            return V9X_STATUS_UNSUPPORTED;
        }
        p->inputs_read |= 1ul << n;
        return V9X_STATUS_OK;
    case V9X_VS11_FILE_CONST:
        if (op->relative) {
            v9x_s32 low = (v9x_s32)n;
            v9x_s32 high = (v9x_s32)(n + rows - 1ul);

            if (n >= V9X_VS11_CONSTANTS) {
                return V9X_STATUS_UNSUPPORTED;
            }
            if (!p->relative || low < p->relative_low) {
                p->relative_low = low;
            }
            if (!p->relative || high > p->relative_high) {
                p->relative_high = high;
            }
            p->relative = 1ul;
            return V9X_STATUS_OK;
        }
        if (n + rows > V9X_VS11_CONSTANTS) {
            return V9X_STATUS_UNSUPPORTED;
        }
        if (n + rows > p->const_limit) {
            p->const_limit = n + rows;
        }
        return V9X_STATUS_OK;
    default:
        return V9X_STATUS_UNSUPPORTED;
    }
}

v9x_status v9x_vs11_parse(const v9x_u32 *decl, v9x_u32 decl_dwords,
                          const v9x_u32 *code, v9x_u32 code_dwords,
                          V9X_VS11_PROGRAM *program)
{
    v9x_status status;
    v9x_u32 at;
    int ended = 0;

    if (program == 0 || (decl == 0 && decl_dwords != 0ul) ||
        (code == 0 && code_dwords != 0ul)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_vs11_zero(program, (v9x_u32)sizeof(*program));
    status = v9x_vs11_parse_decl(decl, decl_dwords, program);
    if (status != V9X_STATUS_OK || code_dwords == 0ul) {
        return status;
    }
    if (code[0] != 0xfffe0100ul && code[0] != 0xfffe0101ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    program->version = code[0] & 0xfffful;
    program->constants = V9X_VS11_CONSTANTS;
    at = 1ul;
    while (at < code_dwords) {
        v9x_u32 t = code[at];
        v9x_u32 opcode = t & 0xfffful;
        v9x_u32 sources;
        v9x_u32 rows;
        V9X_VS11_INST *inst;
        v9x_u32 k;

        if (t == V9X_VS11_TOKEN_END) {
            ended = 1;
            break;
        }
        if (opcode == V9X_VS11_TOKEN_COMMENT) {
            at += 1ul + ((t >> 16) & 0x7ffful);
            continue;
        }
        sources = v9x_vs11_sources(opcode);
        if (sources == 0xfffffffful) {
            return V9X_STATUS_UNSUPPORTED;
        }
        if (at + 1ul + (opcode == V9X_VS11_NOP ? 0ul : 1ul + sources) >
            code_dwords) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
        ++at;
        if (opcode == V9X_VS11_NOP) {
            continue;
        }
        if (program->count >= V9X_VS11_INSTRUCTIONS) {
            return V9X_STATUS_UNSUPPORTED;
        }
        inst = &program->inst[program->count++];
        inst->opcode = opcode;
        inst->sources = sources;
        rows = v9x_vs11_macro_rows(opcode);
        program->instructions += rows;
        status = v9x_vs11_dst(code[at++], &inst->dst, program, opcode);
        if (status != V9X_STATUS_OK) {
            return status;
        }
        for (k = 0ul; k < sources; ++k) {
            status = v9x_vs11_src(code[at++], &inst->src[k], program,
                                  k == 1ul ? rows : 1ul);
            if (status != V9X_STATUS_OK) {
                return status;
            }
        }
        /* A macro's matrix is a constant or temporaries in a row; this
         * tree takes constants and temporaries. */
        if (rows > 1ul && inst->src[1].file != V9X_VS11_FILE_CONST &&
            (inst->src[1].file != V9X_VS11_FILE_TEMP ||
             inst->src[1].index + rows > V9X_VS11_TEMPS)) {
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    if (!ended) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return V9X_STATUS_OK;
}

/* The interpreter's registers. */
typedef struct v9x_vs11_state {
    const V9X_VS11_PROGRAM *p;
    const float (*c)[4];
    const float (*v)[4];
    float r[V9X_VS_TEMPS_MAX][4];
    long a0[4];
    float pos[4];
    float color[2][4];
    float texture[V9X_VS11_TEXCOORDS][4];
    float rast[3][4];
} V9X_VS11_STATE;

/* Source k's vec4, swizzled and negated; row added to its index (a
 * macro's later rows). */
static void v9x_vs11_read(const V9X_VS11_STATE *s, const V9X_VS11_OPERAND *op,
                          v9x_u32 row, float out[4])
{
    float raw[4];
    const float *from = raw;
    v9x_u32 i;

    raw[0] = 0.0f;
    raw[1] = 0.0f;
    raw[2] = 0.0f;
    raw[3] = 0.0f;
    switch (op->file) {
    case V9X_VS11_FILE_TEMP:
        from = s->r[(op->index + row) % V9X_VS_TEMPS_MAX];
        break;
    case V9X_VS11_FILE_INPUT:
        from = s->v[(op->index + row) % V9X_VS11_INPUTS];
        break;
    case V9X_VS11_FILE_CONST: {
        long index = (long)op->index + (long)row;

        if (op->relative) {
            index += s->a0[(op->relative - 1u) & 3u];
        }
        if (index >= 0l && index < (long)s->p->constants) {
            from = s->c[index];
        }
        break;
    }
    default:
        break;
    }
    for (i = 0ul; i < 4ul; ++i) {
        float x = from[(op->swizzle >> (2ul * i)) & 3ul];

        out[i] = op->negate ? -x : x;
    }
}

static void v9x_vs11_write(V9X_VS11_STATE *s, const V9X_VS11_INST *inst,
                           const float result[4])
{
    const V9X_VS11_OPERAND *op = &inst->dst;
    float value[4];
    v9x_u8 mask = op->mask;
    float *to;
    v9x_u32 i;

    for (i = 0ul; i < 4ul; ++i) {
        value[i] = result[i];
        if (inst->pred[3] != 0u) {      /* _sat; NaN to 0 */
            value[i] = value[i] > 0.0f ? value[i] : 0.0f;
            value[i] = value[i] < 1.0f ? value[i] : 1.0f;
        }
        /* vs_3_0's predicate, and its flow written out as one. */
        if (inst->pred[0] != 0u &&
            (s->r[(inst->pred[0] - 1u) % V9X_VS_TEMPS_MAX]
                 [(inst->pred[1] >> (2ul * i)) & 3ul] != 0.0f) ==
                (inst->pred[2] != 0u)) {
            mask = (v9x_u8)(mask & ~(1u << i));
        }
    }
    switch (op->file) {
    case V9X_VS11_FILE_TEMP:
        to = s->r[op->index % V9X_VS_TEMPS_MAX];
        break;
    case V9X_VS11_FILE_ADDR:
        for (i = 0ul; i < 4ul; ++i) {
            if ((mask >> i) & 1u) {
                s->a0[i] = v9x_vs11_to_long(v9x_vs11_floor(value[i]));
            }
        }
        return;
    case V9X_VS11_FILE_RASTOUT:
        to = op->index == V9X_VS11_OUT_POS ? s->pos : s->rast[op->index];
        break;
    case V9X_VS11_FILE_ATTROUT:
        to = s->color[op->index];
        break;
    case V9X_VS11_FILE_TEXOUT:
        to = s->texture[op->index];
        break;
    default:
        return;
    }
    for (i = 0ul; i < 4ul; ++i) {
        if ((mask >> i) & 1u) {
            to[i] = value[i];
        }
    }
}

static float v9x_vs11_dot(const float *a, const float *b, v9x_u32 n)
{
    float sum = 0.0f;
    v9x_u32 i;

    for (i = 0ul; i < n; ++i) {
        sum += a[i] * b[i];
    }
    return sum;
}

static void v9x_vs11_splat(float out[4], float x)
{
    out[0] = x;
    out[1] = x;
    out[2] = x;
    out[3] = x;
}

static void v9x_vs11_step(V9X_VS11_STATE *s, const V9X_VS11_INST *inst)
{
    float a[4];
    float b[4];
    float c[4];
    float r[4];
    v9x_u32 i;

    if (inst->sources >= 1ul) {
        v9x_vs11_read(s, &inst->src[0], 0ul, a);
    }
    if (inst->sources >= 2ul) {
        v9x_vs11_read(s, &inst->src[1], 0ul, b);
    }
    if (inst->sources >= 3ul) {
        v9x_vs11_read(s, &inst->src[2], 0ul, c);
    }
    switch (inst->opcode) {
    case V9X_VS11_MOV:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i];
        }
        break;
    case V9X_VS11_ADD:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] + b[i];
        }
        break;
    case V9X_VS11_SUB:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] - b[i];
        }
        break;
    case V9X_VS11_MUL:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] * b[i];
        }
        break;
    case V9X_VS11_MAD:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] * b[i] + c[i];
        }
        break;
    case V9X_VS11_MIN:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] < b[i] ? a[i] : b[i];
        }
        break;
    case V9X_VS11_MAX:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] >= b[i] ? a[i] : b[i];
        }
        break;
    case V9X_VS11_SLT:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] < b[i] ? 1.0f : 0.0f;
        }
        break;
    case V9X_VS11_SGE:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] >= b[i] ? 1.0f : 0.0f;
        }
        break;
    case V9X_VS11_DP3:
        v9x_vs11_splat(r, v9x_vs11_dot(a, b, 3ul));
        break;
    case V9X_VS11_DP4:
        v9x_vs11_splat(r, v9x_vs11_dot(a, b, 4ul));
        break;
    case V9X_VS11_RCP:
        v9x_vs11_splat(r, a[3] == 0.0f ? v9x_vs11_inf() : 1.0f / a[3]);
        break;
    case V9X_VS11_RSQ: {
        float x = v9x_vs11_abs(a[3]);

        v9x_vs11_splat(r, x == 0.0f ? v9x_vs11_inf()
                                    : (float)(1.0 / v9x_vs11_sqrt((double)x)));
        break;
    }
    case V9X_VS11_EXP:
        v9x_vs11_splat(r, v9x_vs11_pow2(a[3]));
        break;
    case V9X_VS11_LOG:
        v9x_vs11_splat(r, v9x_vs11_lg(v9x_vs11_abs(a[3])));
        break;
    case V9X_VS11_EXPP: {
        float f = v9x_vs11_floor(a[3]);

        r[0] = v9x_vs11_pow2(f);
        r[1] = a[3] - f;
        r[2] = v9x_vs11_pow2(a[3]);
        r[3] = 1.0f;
        break;
    }
    case V9X_VS11_LOGP: {
        float l = v9x_vs11_lg(v9x_vs11_abs(a[3]));
        float e = v9x_vs11_floor(l);

        r[0] = e;
        r[1] = v9x_vs11_abs(a[3]) * v9x_vs11_pow2(-e);
        r[2] = l;
        r[3] = 1.0f;
        break;
    }
    case V9X_VS11_FRC:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] - v9x_vs11_floor(a[i]);
        }
        break;
    case V9X_VS11_LIT: {
        float power = a[3];

        if (power < -128.0f) {
            power = -128.0f;
        }
        if (power > 128.0f) {
            power = 128.0f;
        }
        r[0] = 1.0f;
        r[1] = a[0] > 0.0f ? a[0] : 0.0f;
        r[2] = 0.0f;
        if (a[0] > 0.0f && a[1] > 0.0f) {
            r[2] = v9x_vs11_pow2(power * v9x_vs11_lg(a[1]));
        }
        r[3] = 1.0f;
        break;
    }
    case V9X_VS11_MOVA:     /* the write floors */
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] + 0.5f;
        }
        break;
    case V9X_VS11_ABS:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = v9x_vs11_abs(a[i]);
        }
        break;
    case V9X_VS11_SGN:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] < 0.0f ? -1.0f : a[i] > 0.0f ? 1.0f : 0.0f;
        }
        break;
    case V9X_VS11_LRP:
        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] * (b[i] - c[i]) + c[i];
        }
        break;
    case V9X_VS11_CRS:
        r[0] = a[1] * b[2] - a[2] * b[1];
        r[1] = a[2] * b[0] - a[0] * b[2];
        r[2] = a[0] * b[1] - a[1] * b[0];
        r[3] = 0.0f;
        break;
    case V9X_VS11_POW:
        v9x_vs11_splat(r, v9x_vs11_pow2(b[3] *
                                        v9x_vs11_lg(v9x_vs11_abs(a[3]))));
        break;
    case V9X_VS11_NRM: {
        float d = v9x_vs11_dot(a, a, 3ul);
        float f = d > 0.0f ? (float)(1.0 / v9x_vs11_sqrt((double)d)) : 0.0f;

        for (i = 0ul; i < 4ul; ++i) {
            r[i] = a[i] * f;
        }
        break;
    }
    case V9X_VS11_SINCOS:
        r[0] = (float)v9x_vs11_cos((double)a[3]);
        r[1] = (float)v9x_vs11_sin((double)a[3]);
        r[2] = 0.0f;
        r[3] = 0.0f;
        break;
    case V9X_VS11_DST:
        r[0] = 1.0f;
        r[1] = a[1] * b[1];
        r[2] = a[2];
        r[3] = b[3];
        break;
    case V9X_VS11_M4X4:
    case V9X_VS11_M4X3:
    case V9X_VS11_M3X4:
    case V9X_VS11_M3X3:
    case V9X_VS11_M3X2: {
        v9x_u32 rows = v9x_vs11_macro_rows(inst->opcode);
        v9x_u32 terms = inst->opcode == V9X_VS11_M4X4 ||
                        inst->opcode == V9X_VS11_M4X3 ? 4ul : 3ul;

        r[0] = 0.0f;
        r[1] = 0.0f;
        r[2] = 0.0f;
        r[3] = 0.0f;
        for (i = 0ul; i < rows; ++i) {
            v9x_vs11_read(s, &inst->src[1], i, b);
            r[i] = v9x_vs11_dot(a, b, terms);
        }
        break;
    }
    default:
        return;
    }
    v9x_vs11_write(s, inst, r);
}

void v9x_vs11_run(const V9X_VS11_PROGRAM *program, const float (*c)[4],
                  const float (*v)[4], V9X_VS11_OUTPUT *out)
{
    V9X_VS11_STATE s;
    v9x_u32 *words;
    v9x_u32 temps = V9X_VS11_TEMPS;
    v9x_u32 i;
    v9x_u32 k;

    /*
     * Zeroed a dword at a time, and of the temporaries only up to the
     * highest it writes, r0-r11 at least (a temporary read before it is
     * written reads 0): the CPU path runs this per vertex, and
     * vs_3_0's 48 made the whole state 1 KB (2026-12-22, 3DMark03's Wings
     * of Fury at 6% of its samples here).
     */
    for (i = 0ul; i < 32ul; ++i) {
        if (((program->temps_used >> i) & 1ul) != 0ul && i + 1ul > temps) {
            temps = i + 1ul;
        }
        if ((program->temps_used_hi >> i) & 1ul) {
            temps = 32ul + i + 1ul;
        }
    }
    if (temps > V9X_VS_TEMPS_MAX) {
        temps = V9X_VS_TEMPS_MAX;
    }
    words = (v9x_u32 *)&s;
    for (i = 0ul; i < (v9x_u32)sizeof(s) / 4ul; ++i) {
        if ((v9x_u8 *)&words[i] >= (v9x_u8 *)s.r[temps] &&
            (v9x_u8 *)&words[i] < (v9x_u8 *)s.a0) {
            continue;   /* temporaries the program never names */
        }
        words[i] = 0ul;
    }
    s.p = program;
    s.c = c;
    s.v = v;
    v9x_vs11_splat(s.color[0], V9X_VS11_DEFAULT_COLOR0);
    v9x_vs11_splat(s.color[1], V9X_VS11_DEFAULT_COLOR1);
    s.rast[V9X_VS11_OUT_FOG][0] = V9X_VS11_DEFAULT_FOG;
    for (i = 0ul; i < program->count; ++i) {
        v9x_vs11_step(&s, &program->inst[i]);
    }
    for (k = 0ul; k < 4ul; ++k) {
        out->position[k] = s.pos[k];
        out->color[0][k] = s.color[0][k];
        out->color[1][k] = s.color[1][k];
        for (i = 0ul; i < V9X_VS11_TEXCOORDS; ++i) {
            out->texture[i][k] = s.texture[i][k];
        }
    }
    out->fog = s.rast[V9X_VS11_OUT_FOG][0];
    out->point_size = s.rast[V9X_VS11_OUT_PTS][0];
}

/* Direct3D 9's halves (r3d_vs11.h). */
#define V9X_VS11_OP_DCL     31ul
#define V9X_VS11_OP_DEF     81ul
#define V9X_VS11_DECL9_END  0xfful      /* D3DDECL_END's stream */
#define V9X_VS11_DECL9_BYTES 8ul

v9x_status v9x_vs11_bind9(const v9x_u8 *elements, v9x_u32 element_count,
                          const v9x_u32 declared[V9X_VS11_INPUTS],
                          V9X_VS11_PROGRAM *program)
{
    v9x_u32 reg;
    v9x_u32 i;

    for (reg = 0ul; reg < V9X_VS11_INPUTS; ++reg) {
        if (declared[reg] == 0ul) {
            if ((program->inputs_read & (1ul << reg)) != 0ul) {
                return V9X_STATUS_UNSUPPORTED;
            }
            continue;
        }
        for (i = 0ul; i < element_count; ++i) {
            const v9x_u8 *e = elements + i * V9X_VS11_DECL9_BYTES;
            v9x_u32 stream = (v9x_u32)e[0] | ((v9x_u32)e[1] << 8);
            v9x_u32 offset = (v9x_u32)e[2] | ((v9x_u32)e[3] << 8);
            v9x_u32 bytes = v9x_vs11_type_bytes(e[4]);
            V9X_VS11_ELEMENT *out;

            if (stream == V9X_VS11_DECL9_END) {
                i = element_count;
                break;
            }
            if (1ul + ((v9x_u32)e[6] | ((v9x_u32)e[7] << 8)) !=
                declared[reg]) {
                continue;
            }
            if (stream >= V9X_VS11_STREAMS || (offset & 3ul) != 0ul ||
                bytes == 0ul || e[5] != 0u) {
                return V9X_STATUS_UNSUPPORTED;
            }
            out = &program->element[program->elements++];
            out->stream = stream;
            out->offset = offset;
            out->type = e[4];
            out->reg = reg;
            program->streams |= 1ul << stream;
            if (offset + bytes > program->stream_bytes[stream]) {
                program->stream_bytes[stream] = offset + bytes;
            }
            break;
        }
        /* Declared and in no stream: nothing to fetch, unless unread. */
        if (i >= element_count &&
            (program->inputs_read & (1ul << reg)) != 0ul) {
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    return program->elements != 0ul ? V9X_STATUS_OK
                                    : V9X_STATUS_UNSUPPORTED;
}

v9x_status v9x_vs11_parse9(const v9x_u8 *elements, v9x_u32 element_count,
                           const v9x_u32 *code, v9x_u32 code_dwords,
                           v9x_u32 *scratch, v9x_u32 scratch_dwords,
                           V9X_VS11_PROGRAM *program)
{
    /* Each v register's usage | index << 8, plus one; 0 not declared. */
    v9x_u32 declared[V9X_VS11_INPUTS];
    v9x_status status;
    v9x_u32 at = 1ul;
    v9x_u32 used = 0ul;
    v9x_u32 defs = 0ul;
    v9x_u32 reg;
    v9x_u32 i;

    if (program == 0 || elements == 0 || code == 0 || scratch == 0 ||
        code_dwords < 2ul || scratch_dwords < code_dwords) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (code[0] != 0xfffe0100ul && code[0] != 0xfffe0101ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    for (reg = 0ul; reg < V9X_VS11_INPUTS; ++reg) {
        declared[reg] = 0ul;
    }
    scratch[used++] = code[0];
    while (at < code_dwords && code[at] != V9X_VS11_TOKEN_END) {
        v9x_u32 t = code[at];
        v9x_u32 opcode = t & 0xfffful;

        if (opcode == V9X_VS11_TOKEN_COMMENT) {
            v9x_u32 skip = (t >> 16) & 0x7ffful;

            if (skip >= code_dwords - at) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            at += 1ul + skip;
        } else if (opcode == V9X_VS11_OP_DCL) {
            if (code_dwords - at < 3ul) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            reg = V9X_VS11_REG_NUMBER(code[at + 2ul]);
            if (V9X_VS11_REG_TYPE(code[at + 2ul]) != V9X_VS11_FILE_INPUT ||
                reg >= V9X_VS11_INPUTS || declared[reg] != 0ul) {
                return V9X_STATUS_UNSUPPORTED;
            }
            declared[reg] = 1ul + ((code[at + 1ul] & 0xful) |
                                   ((code[at + 1ul] >> 8) & 0xf00ul));
            at += 3ul;
        } else if (opcode == V9X_VS11_OP_DEF) {
            /* Copied out below: the parse clears the program. */
            if (code_dwords - at < 6ul) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            if (V9X_VS11_REG_TYPE(code[at + 1ul]) != V9X_VS11_FILE_CONST ||
                V9X_VS11_REG_NUMBER(code[at + 1ul]) >= V9X_VS11_CONSTANTS) {
                return V9X_STATUS_UNSUPPORTED;
            }
            ++defs;
            at += 6ul;
        } else {
            scratch[used++] = t;
            ++at;
            /* An instruction's operands have bit 31, no opcode has. */
            while (at < code_dwords && (code[at] & 0x80000000ul) != 0ul) {
                scratch[used++] = code[at++];
            }
        }
    }
    if (at >= code_dwords) {
        return V9X_STATUS_INVALID_ARGUMENT;     /* no end token */
    }
    scratch[used++] = V9X_VS11_TOKEN_END;
    status = v9x_vs11_parse(0, 0ul, scratch, used, program);
    if (status != V9X_STATUS_OK) {
        return status;
    }

    for (at = 1ul; defs != 0ul; ) {
        v9x_u32 opcode = code[at] & 0xfffful;

        if (opcode == V9X_VS11_TOKEN_COMMENT) {
            at += 1ul + ((code[at] >> 16) & 0x7ffful);
        } else if (opcode == V9X_VS11_OP_DCL) {
            at += 3ul;
        } else if (opcode == V9X_VS11_OP_DEF) {
            reg = V9X_VS11_REG_NUMBER(code[at + 1ul]);
            for (i = 0ul; i < 4ul; ++i) {
                const float *f = (const float *)&code[at + 2ul + i];

                program->value[reg][i] = *f;
            }
            program->defined[reg >> 5] |= 1ul << (reg & 31ul);
            --defs;
            at += 6ul;
        } else {
            ++at;
            while ((code[at] & 0x80000000ul) != 0ul) {
                ++at;
            }
        }
    }

    return v9x_vs11_bind9(elements, element_count, declared, program);
}

void v9x_vs11_set_constants(float constants[V9X_VS_CONSTANTS_MAX][4],
                            v9x_u32 first, v9x_u32 count,
                            const v9x_u32 *values)
{
    v9x_u32 *to;
    v9x_u32 i;

    if (first >= V9X_VS_CONSTANTS_MAX) {
        return;
    }
    if (count > V9X_VS_CONSTANTS_MAX - first) {
        count = V9X_VS_CONSTANTS_MAX - first;
    }
    to = (v9x_u32 *)constants[first];
    for (i = 0ul; i < count * 4ul; ++i) {
        to[i] = values[i];
    }
}
