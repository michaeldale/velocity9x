/*
 * The Phase 5 stream decoder: an allowlist, not a parser.
 *
 * It exists to refuse, and it returns BOTH a numbered reason AND the dword
 * index it rejected, because Phase 4's record names ambiguous refusals as the
 * reason that phase cost eight boots. A reason without an index cannot
 * distinguish which of two BUF_INFO packets was wrong.
 *
 * v9x_i9xx_decode_phase4_stream is deliberately untouched. Two phases, two
 * decoders, two allowlists: sharing one would mean a Phase 4 stream could
 * satisfy a Phase 5 check or the reverse, and the phases exist precisely to be
 * distinguishable.
 */
#include "velocity9x/intel_gen3_3d.h"
#include "velocity9x/intel_gma.h"
#include "velocity9x/i9xx_vbuf.h"
#include "velocity9x/i9xx_dx9.h"

/*
 * The guard band and the measurement-only inset rectangle, read in the
 * flat builds only. The 16-bit driver decodes its own scenes and never a band;
 * there both are the constant zero, the checks fold to the old ones, and
 * its code segment, which has no room, does not grow.
 */
#if V9X_I9XX_TWO_UNITS
#define V9X_I9XX_DECODE_BAND(limits)  ((limits)->guard_band)
#define V9X_I9XX_DECODE_INSET(limits) ((limits)->draw_inset)
#define V9X_I9XX_DECODE_IN_BAND(bits, upper, lower) \
    v9x_i9xx_float_in_span((bits), (upper), (lower))
#else
#define V9X_I9XX_DECODE_BAND(limits)  0ul
#define V9X_I9XX_DECODE_INSET(limits) 0ul
#define V9X_I9XX_DECODE_IN_BAND(bits, upper, lower) \
    v9x_i9xx_float_in_range((bits), (upper))
#endif

#define V9X_I9XX_REJECT(reason_code, index_value) \
    do { \
        if (rejected_index != 0) { *rejected_index = (index_value); } \
        return (reason_code); \
    } while (0)

/*
 * Commands that must never appear in an UNTEXTURED stream. Texture state is
 * forbidden outright rather than merely unused: a triangle that somehow
 * carried a texture packet would be sampling memory we never validated.
 *
 * These opcodes were WRONG until 2026-09-16 - 0x7d1d0000 and 0x7d180000, which
 * are not commands. The major opcode 0x1d had been written into the sub-opcode
 * position, apparently by pattern-matching LOAD_STATE_IMMEDIATE_1's 0x7d04.
 * The real values are 0x7d000000 and 0x7d010000, established by the texture
 * audit from two independent emitters.
 *
 * WHAT THAT DID, stated precisely because the first version of this comment
 * overstated it: a real texture packet was still REJECTED, by the unknown-
 * opcode fallback at the end of the loop, as BAD_OPCODE. There was no
 * acceptance hole. What was wrong was the classification - a capture would
 * have said "unknown opcode at index n" where the truth is "a texture packet
 * in a stream that forbids them", which are different findings and send a
 * reader to different places.
 *
 * The comparison was also unmasked, and that half could not have matched even
 * with the right opcode: both packets carry a length in their low bits, three
 * per unit, so a real MAP_STATE is 0x7d000003. The convention it needed is two
 * branches below, where LOAD_STATE_IMMEDIATE_1 masks with 0xffff0000 for
 * exactly this reason.
 *
 * They now come from the header, where the texture builders also take them, so
 * the decoder and the thing it decodes cannot disagree.
 */

/*
 * Is this dword 0.0f, 0.5f or 1.0f?
 *
 * The three texture coordinates this build emits, and nothing else. Written as
 * a predicate over bit patterns because the transport carries bit patterns and
 * the driver's float helper takes integers - it has no way to say "a half".
 */
static v9x_u16 v9x_i9xx_normalized_half(v9x_u32 bits)
{
    if (bits == 0x00000000ul || bits == 0x3f000000ul ||
        bits == 0x3f800000ul) {
        return V9X_TRUE;
    }
    return V9X_FALSE;
}

/*
 * Is this the vertex colour the kind emits?
 *
 * The plain and depth kinds draw flat measured colours - three of them in a
 * depth scene, one per triangle - and the textured kinds carry a colour the
 * fragment program either ignores or multiplies by. Each is pinned, because a
 * vertex colour nobody chose is a picture nobody can read.
 */
/*
 * How many triangles a kind draws.
 *
 * The decoder cannot ask the scene table - it validates a stream, not a scene -
 * so the count is per kind and stated here. A stream whose vertex count does
 * not match is refused rather than read as far as it goes.
 */
/*
 * Where quadrant n starts, relative to the texture's base.
 *
 * The same arithmetic the paint builder uses: (n & 1) half-widths across and
 * (n >> 1) half-heights down. Restated here rather than shared, because the
 * builder's copy lives in I9XXCODE and this is the independent opinion on it -
 * sharing one function would make the check agree with itself.
 */
static v9x_u32 v9x_i9xx_decode_quadrant_offset(v9x_u32 quadrant)
{
    v9x_u32 offset = 0ul;

    if ((quadrant & 1ul) != 0ul) {
        offset += (v9x_u32)((v9x_u16)V9X_I9XX_TEXTURE_BLOCK * (v9x_u16)2u);
    }
    if ((quadrant & 2ul) != 0ul) {
        offset += (v9x_u32)((v9x_u16)V9X_I9XX_TEXTURE_BLOCK *
                            (v9x_u16)V9X_I9XX_TEXTURE_PITCH);
    }
    return offset;
}

static v9x_u32 v9x_i9xx_decode_triangles(v9x_u32 kind)
{
    if (v9x_i9xx_scene_kind_depth(kind) != V9X_FALSE ||
        kind == V9X_I9XX_SCENE_ALPHA_TEST) {
        return 3ul;
    }
    if (kind == V9X_I9XX_SCENE_BLEND) {
        return 2ul;
    }
    return 1ul;
}

static v9x_u16 v9x_i9xx_decode_vertex_color(v9x_u32 kind, v9x_u32 color)
{
    if (kind == V9X_I9XX_SCENE_TEXTURED) {
        return (color == V9X_I9XX_TEX_VERTEX_COLOR_BGRA)
                   ? V9X_TRUE : V9X_FALSE;
    }
    if (kind == V9X_I9XX_SCENE_MODULATED) {
        return (color == V9X_I9XX_TEX_MODULATE_COLOR_BGRA)
                   ? V9X_TRUE : V9X_FALSE;
    }
    if (v9x_i9xx_scene_kind_depth(kind) != V9X_FALSE) {
        if (color == V9X_I9XX_TRI_COLOR_BGRA ||
            color == V9X_I9XX_TRI_COLOR_B ||
            color == V9X_I9XX_TRI_COLOR_C) {
            return V9X_TRUE;
        }
        return V9X_FALSE;
    }
    if (kind == V9X_I9XX_SCENE_GOURAUD) {
        /*
         * Three colours on one triangle, so the allowlist is the set rather
         * than one value. Position is NOT pinned: which vertex carries which
         * primary is the question the scene asks, and a decoder that required
         * an order would be asserting the answer.
         */
        if (color == V9X_I9XX_GOURAUD_COLOR_A ||
            color == V9X_I9XX_GOURAUD_COLOR_B ||
            color == V9X_I9XX_GOURAUD_COLOR_C) {
            return V9X_TRUE;
        }
        return V9X_FALSE;
    }
    if (kind == V9X_I9XX_SCENE_ALPHA_TEST) {
        /* The same three colours with their top byte varied. Pinned including
         * the alpha, because the alpha IS the experiment: a stream carrying a
         * different one would test a reference nobody chose. */
        if (color == V9X_I9XX_ALPHA_COLOR_PASS ||
            color == V9X_I9XX_ALPHA_COLOR_FAIL ||
            color == V9X_I9XX_ALPHA_COLOR_PASS2) {
            return V9X_TRUE;
        }
        return V9X_FALSE;
    }
    if (kind == V9X_I9XX_SCENE_BLEND) {
        if (color == V9X_I9XX_BLEND_COLOR_UNDER ||
            color == V9X_I9XX_BLEND_COLOR_OVER) {
            return V9X_TRUE;
        }
        return V9X_FALSE;
    }
    return (color == V9X_I9XX_TRI_COLOR_BGRA) ? V9X_TRUE : V9X_FALSE;
}

void v9x_i9xx_decode_limits_clear(
    struct v9x_i9xx_decode_limits *limits)
{
    unsigned char *bytes =
        (unsigned char *)limits;
    v9x_u32 count = (v9x_u32)sizeof(struct v9x_i9xx_decode_limits);

    if (limits == 0) {
        return;
    }
    while (count-- != 0ul) {
        *bytes++ = 0u;
    }
}

#if V9X_I9XX_TWO_UNITS
/*
 * THE TWO-UNIT LICENCE (docs\plans\gen3-sgis-multitexture.md), 32-bit
 * decoder alone: see V9X_I9XX_TWO_UNITS. The 16-bit decoder is unchanged
 * and refuses a two-unit stream at its MAP_STATE length, as it always has.
 *
 * Each unit's map and sampler entry is held to what the engine declared
 * for it, as unit 0's is above; the program is checked for what it may
 * READ - which samplers, through which coordinate sets, which constants -
 * which is the part of a program that names memory or state. What it
 * computes from them is a colour, and an allowlist asserting colours
 * would be asserting the picture.
 */
#define V9X_I9XX_DECODE_S2(textured, limits) \
    (shader != 0 ? v9x_i9xx_decode_shader_s2(shader->sets) \
     : (unit1 != 0 ? V9X_I9XX_S2_TEXTURED_UNITS01 \
     : ((textured) != V9X_FALSE ? V9X_I9XX_S2_TEXTURED_UNIT0 \
                                : V9X_I9XX_S2_ALL_TEXCOORD_ABSENT)))
#define V9X_I9XX_DECODE_STRIDE(textured, limits) \
    (shader != 0 ? V9X_I9XX_SHADER_VERTEX_DWORDS + 4ul * shader->sets \
     : (unit1 != 0 ? V9X_I9XX_TWO_UNIT_VERTEX_DWORDS \
     : ((textured) != V9X_FALSE ? V9X_I9XX_TEXTURED_VERTEX_DWORDS \
                                : V9X_I9XX_VERTEX_DWORDS)))
/* A shader stream's vertex always carries the specular colour. */
#define V9X_I9XX_DECODE_SPECULAR(fog) ((fog) != 0ul || shader != 0)
/* Vertices from a buffer and the cull (i9xx_vbuf.h). */
#define V9X_I9XX_DECODE_CULL(limits) \
    ((limits)->cull != 0ul ? (limits)->cull : V9X_I9XX_S4_CULLMODE_NONE)
/* Whether the command is the form, inline or indirect, that the limits rule
 * out. The 16-bit form is the bare bit test: I9XXCODE has no room. */
#define V9X_I9XX_DECODE_WRONG_FORM(command, limits) \
    ((((command) & V9X_I9XX_PRIM3D_INDIRECT) != 0ul) != \
     ((limits)->vertex_count != 0ul))

/*
 * THE SHADER LICENCE (step 5d of docs\plans\gen3-ps11-pixel-shaders.md).
 * A shader vertex: position, diffuse, specular, then four floats a set
 * (v9x_i9xx_build_shader_run).
 */
#define V9X_I9XX_SHADER_VERTEX_DWORDS 6ul

/* The fragment program's limits, I915_MAX_ALU_INSN, _TEX_INSN and
 * _DECL_INSN (i9xx_fs.h), restated as numbers so this file needs no
 * header beyond its own. */
#define V9X_I9XX_DECODE_SHADER_ALU   64ul
#define V9X_I9XX_DECODE_SHADER_TEX   32ul
#define V9X_I9XX_DECODE_SHADER_DCL   27ul
/* Arithmetic opcodes a translated program may use (A0 bits 24-28): ADD
 * to FLR and SGE, SLT, the list both i915_reg.h headers give, less MOD
 * and TRC, which the encoder never emits. */
#define V9X_I9XX_DECODE_OP_ADD   0x01ul
#define V9X_I9XX_DECODE_OP_FLR   0x10ul
#define V9X_I9XX_DECODE_OP_SGE   0x13ul
#define V9X_I9XX_DECODE_OP_SLT   0x14ul
/* Texture opcodes TEXLD to TEXKILL, and the declaration. */
#define V9X_I9XX_DECODE_OP_TEXLD   0x15ul
#define V9X_I9XX_DECODE_OP_TEXKILL 0x18ul
#define V9X_I9XX_DECODE_OP_DCL     0x19ul
/* The cube sample type (D0 bits 22-23 = 1). */
#define V9X_I9XX_DECODE_SAMPLE_CUBE 0x00400000ul
#define V9X_I9XX_DECODE_SAMPLE_VOLUME 0x00800000ul
/* A texture instruction's T0 and T1 fields: opcode, destination type
 * and number, sampler; address type and number. */
#define V9X_I9XX_DECODE_T0_FIELDS  0x1f3fc00ful
#define V9X_I9XX_DECODE_T1_FIELDS  0x073e0000ul

static v9x_u32 v9x_i9xx_decode_shader_s2(v9x_u32 sets)
{
    v9x_u32 s2 = V9X_I9XX_S2_ALL_TEXCOORD_ABSENT;
    v9x_u32 set;

    for (set = 0ul; set < sets; ++set) {
        s2 = (s2 & ~(0xful << (4ul * set))) |
             (V9X_I9XX_TEXCOORDFMT_4D << (4ul * set));
    }
    return s2;
}

/* How many arithmetic sources an opcode reads; 0 for one not licensed. */
static v9x_u32 v9x_i9xx_decode_shader_operands(v9x_u32 op)
{
    if (op == 0x04ul || op == 0x05ul || op == 0x0dul) {
        return 3ul;                     /* MAD, DP2ADD, CMP */
    }
    if (op == 0x02ul || op == 0x08ul || op == 0x09ul || op == 0x0aul ||
        op == 0x0bul || op == 0x0cul || op == V9X_I9XX_DECODE_OP_FLR) {
        return 1ul;                     /* MOV, FRC, RCP, RSQ, EXP, LOG, FLR */
    }
    if (op == V9X_I9XX_DECODE_OP_ADD || op == 0x03ul || op == 0x06ul ||
        op == 0x07ul || op == 0x0eul || op == 0x0ful ||
        op == V9X_I9XX_DECODE_OP_SGE || op == V9X_I9XX_DECODE_OP_SLT) {
        return 2ul;                     /* ADD MUL DP3 DP4 MIN MAX SGE SLT */
    }
    return 0ul;
}

/* A register a shader may read: a temporary R0-R15 or U0-U3, a declared
 * T, or a loaded constant. */
static v9x_u16 v9x_i9xx_decode_shader_source(v9x_u32 type, v9x_u32 nr,
                                             v9x_u32 declared_t,
                                             v9x_u32 constants)
{
    if (type == V9X_I9XX_FS_REG_TYPE_R) {
        return nr < 16ul ? V9X_TRUE : V9X_FALSE;
    }
    if (type == 6ul) {                  /* U, unpreserved temporaries */
        return nr < 4ul ? V9X_TRUE : V9X_FALSE;
    }
    if (type == V9X_I9XX_FS_REG_TYPE_T) {
        return nr < 16ul && (declared_t & (1ul << nr)) != 0ul ? V9X_TRUE
                                                              : V9X_FALSE;
    }
    if (type == V9X_I9XX_FS_REG_TYPE_CONST) {
        return nr < constants ? V9X_TRUE : V9X_FALSE;
    }
    return V9X_FALSE;
}

/* A destination a shader may write: a temporary, oC, or oD. The 1.1
 * translator writes no depth; the PS 2.0 lowering does (oDepth, texdepth,
 * texm3x2depth; Gen3 PS 2.0 step G4a), and the depth it writes lands only
 * in the depth buffer these limits already declare. */
static v9x_u16 v9x_i9xx_decode_shader_dest(v9x_u32 type, v9x_u32 nr)
{
    if (type == V9X_I9XX_FS_REG_TYPE_R) {
        return nr < 16ul ? V9X_TRUE : V9X_FALSE;
    }
    if (type == 6ul) {
        return nr < 4ul ? V9X_TRUE : V9X_FALSE;
    }
    /* 5: OD (i9xx_fs.h's V9X_I9XX_FS_REG_TYPE_OD), as 6 above is U. */
    if (type == 5ul) {
        return nr == 0ul ? V9X_TRUE : V9X_FALSE;
    }
    return type == V9X_I9XX_FS_REG_TYPE_OC && nr == 0ul ? V9X_TRUE
                                                        : V9X_FALSE;
}

/*
 * A translated program (v9x_i9xx_ps11_build), read for what names memory
 * or state, as the two-unit licence reads its program: which T registers
 * and samplers it declares (sets 0 to sets - 1, T8, T9; the sampled
 * stages' samplers as CUBE or 2D, as declared), what texture instructions
 * read through (declared samplers, a declared T or a temporary), what
 * every source is, that it writes no depth and writes oC, and the
 * fragment program's instruction limits. What it computes is a colour.
 * Returns the offending dword, or `dwords` when licensed.
 */
static v9x_u32 v9x_i9xx_decode_shader_program(
    const v9x_u32 *program, v9x_u32 dwords,
    const struct v9x_i9xx_decode_shader *shader)
{
    v9x_u32 declared_t = 0ul;
    v9x_u32 declared_s = 0ul;
    v9x_u32 alu = 0ul;
    v9x_u32 tex = 0ul;
    v9x_u32 dcl = 0ul;
    v9x_u16 writes_output = V9X_FALSE;
    v9x_u32 at;

    if (dwords == 0ul || dwords % 3ul != 0ul ||
        dwords > 3ul * (V9X_I9XX_DECODE_SHADER_ALU +
                        V9X_I9XX_DECODE_SHADER_TEX +
                        V9X_I9XX_DECODE_SHADER_DCL)) {
        return 0ul;
    }
    for (at = 0ul; at < dwords; at += 3ul) {
        v9x_u32 d0 = program[at];
        v9x_u32 d1 = program[at + 1ul];
        v9x_u32 d2 = program[at + 2ul];
        v9x_u32 op = (d0 >> 24) & 0x1ful;
        v9x_u32 dest_type = (d0 >> V9X_I9XX_FS_TYPE_SHIFT) & 7ul;
        v9x_u32 dest_nr = (d0 >> V9X_I9XX_FS_NR_SHIFT) & 0x1ful;
        v9x_u32 operands;

        if (op == V9X_I9XX_DECODE_OP_DCL) {
            if (d1 != 0ul || d2 != 0ul) {
                return at + 1ul;
            }
            if (dest_type == V9X_I9XX_FS_REG_TYPE_T &&
                (dest_nr < shader->sets ||
                 dest_nr == V9X_I9XX_FS_T_DIFFUSE ||
                 dest_nr == V9X_I9XX_FS_T_SPECULAR) &&
                d0 == (V9X_I9XX_FS_D0_DCL |
                       (dest_type << V9X_I9XX_FS_TYPE_SHIFT) |
                       (dest_nr << V9X_I9XX_FS_NR_SHIFT) |
                       V9X_I9XX_FS_CHANNEL_ALL)) {
                declared_t |= 1ul << dest_nr;
            } else if (dest_type == V9X_I9XX_FS_REG_TYPE_S &&
                       dest_nr < V9X_I9XX_SHADER_STAGES &&
                       (shader->units & (1ul << dest_nr)) != 0ul &&
                       d0 == (V9X_I9XX_FS_D0_DCL |
                              (dest_type << V9X_I9XX_FS_TYPE_SHIFT) |
                              (dest_nr << V9X_I9XX_FS_NR_SHIFT) |
                              ((shader->cubes & (1ul << dest_nr)) != 0ul
                                   ? V9X_I9XX_DECODE_SAMPLE_CUBE
                                   : ((shader->volumes &
                                       (1ul << dest_nr)) != 0ul
                                          ? V9X_I9XX_DECODE_SAMPLE_VOLUME
                                          : 0ul)))) {
                declared_s |= 1ul << dest_nr;
            } else {
                return at;
            }
            ++dcl;
            continue;
        }
        if (op >= V9X_I9XX_DECODE_OP_TEXLD &&
            op <= V9X_I9XX_DECODE_OP_TEXKILL) {
            v9x_u32 sampler = d0 & 0xful;

            if ((d0 & ~V9X_I9XX_DECODE_T0_FIELDS) != 0ul ||
                v9x_i9xx_decode_shader_dest(dest_type, dest_nr) ==
                    V9X_FALSE) {
                return at;
            }
            /* TEXKILL samples nothing and names no sampler. */
            if (op == V9X_I9XX_DECODE_OP_TEXKILL
                    ? (sampler != 0ul ||
                       dest_type == V9X_I9XX_FS_REG_TYPE_OC)
                    : (declared_s & (1ul << sampler)) == 0ul) {
                return at;
            }
            if ((d1 & ~V9X_I9XX_DECODE_T1_FIELDS) != 0ul ||
                ((d1 >> 24) & 7ul) == V9X_I9XX_FS_REG_TYPE_CONST ||
                v9x_i9xx_decode_shader_source((d1 >> 24) & 7ul,
                                              (d1 >> 17) & 0x1ful,
                                              declared_t, 0ul) ==
                    V9X_FALSE) {
                return at + 1ul;
            }
            if (d2 != 0ul) {
                return at + 2ul;
            }
            if (dest_type == V9X_I9XX_FS_REG_TYPE_OC) {
                writes_output = V9X_TRUE;
            }
            ++tex;
            continue;
        }
        operands = v9x_i9xx_decode_shader_operands(op);
        if (operands == 0ul ||
            v9x_i9xx_decode_shader_dest(dest_type, dest_nr) == V9X_FALSE) {
            return at;
        }
        if (dest_type == V9X_I9XX_FS_REG_TYPE_OC) {
            writes_output = V9X_TRUE;
        }
        if (v9x_i9xx_decode_shader_source(
                (d0 >> V9X_I9XX_FS_A0_SRC0_TYPE_SHIFT) & 7ul,
                (d0 >> V9X_I9XX_FS_A0_SRC0_NR_SHIFT) & 0x1ful, declared_t,
                shader->constants) == V9X_FALSE) {
            return at;
        }
        if (operands >= 2ul &&
            v9x_i9xx_decode_shader_source(
                (d1 >> V9X_I9XX_FS_A1_SRC1_TYPE_SHIFT) & 7ul,
                (d1 >> V9X_I9XX_FS_A1_SRC1_NR_SHIFT) & 0x1ful, declared_t,
                shader->constants) == V9X_FALSE) {
            return at + 1ul;
        }
        if (operands >= 3ul &&
            v9x_i9xx_decode_shader_source(
                (d2 >> V9X_I9XX_FS_A2_SRC2_TYPE_SHIFT) & 7ul,
                (d2 >> V9X_I9XX_FS_A2_SRC2_NR_SHIFT) & 0x1ful, declared_t,
                shader->constants) == V9X_FALSE) {
            return at + 2ul;
        }
        /* An operand the instruction does not take must say nothing. */
        if ((operands < 2ul && ((d1 & 0x0000fffful) != 0ul || d2 != 0ul)) ||
            (operands < 3ul && (d2 & 0x00fffffful) != 0ul)) {
            return at + 1ul;
        }
        ++alu;
    }
    if (alu > V9X_I9XX_DECODE_SHADER_ALU ||
        tex > V9X_I9XX_DECODE_SHADER_TEX ||
        dcl > V9X_I9XX_DECODE_SHADER_DCL || writes_output == V9X_FALSE) {
        return 0ul;
    }
    return dwords;
}

/* How many stages a mask names. */
static v9x_u32 v9x_i9xx_decode_stage_count(v9x_u32 units)
{
    v9x_u32 count = 0ul;
    v9x_u32 stage;

    for (stage = 0ul; stage < V9X_I9XX_SHADER_STAGES; ++stage) {
        if ((units & (1ul << stage)) != 0ul) {
            ++count;
        }
    }
    return count;
}

/* The longest two-unit program the builder emits is 64 dwords; this is
 * room for it and no more than a program could need. */
#define V9X_I9XX_DECODE_PROGRAM_MAX 96ul

/* One unit's MAP_STATE entry - address, MS3, MS4 - against its shape. */
static v9x_u16 v9x_i9xx_decode_map_entry(const v9x_u32 *entry,
                                         v9x_u32 offset, v9x_u32 width,
                                         v9x_u32 height, v9x_u32 pitch,
                                         v9x_u32 format, v9x_u32 max_lod)
{
    if (width == 0ul || height == 0ul || pitch == 0ul ||
        max_lod > V9X_I9XX_MAX_LOD_LEVELS ||
        v9x_i9xx_map_format_known(format) == V9X_FALSE) {
        return V9X_FALSE;
    }
    return (entry[0] == offset &&
            entry[1] == (format |
                         ((height - 1ul) << V9X_I9XX_MS3_HEIGHT_SHIFT) |
                         ((width - 1ul) << V9X_I9XX_MS3_WIDTH_SHIFT)) &&
            entry[2] == ((((pitch >> 2) - 1ul) << V9X_I9XX_MS4_PITCH_SHIFT) |
                         V9X_I9XX_MS4_MAX_LOD(max_lod)))
               ? V9X_TRUE : V9X_FALSE;
}

/* One unit's SAMPLER_STATE entry - SS2, SS3, SS4 - naming map `index`,
 * as `dx9` changes it where that is declared (i9xx_dx9.h). */
static v9x_u16 v9x_i9xx_decode_sampler_entry(const v9x_u32 *entry,
                                             v9x_u32 min_linear,
                                             v9x_u32 mag_linear,
                                             v9x_u32 mip_filter,
                                             v9x_u32 wrap, v9x_u32 index,
                                             const struct
                                             v9x_i9xx_dx9_sampler *dx9)
{
    v9x_u32 mode;
    v9x_u32 plain[3];
    v9x_u32 words[3];

    if (!V9X_I9XX_MIPFILTER_KNOWN(mip_filter) ||
        !V9X_I9XX_ADDRESS_KNOWN(wrap)) {
        return V9X_FALSE;
    }
    mode = V9X_I9XX_ADDRESS_TEXCOORDMODE(wrap);
    plain[0] = v9x_i9xx_sampler_filter_word(min_linear, mag_linear) |
               V9X_I9XX_SS2_MIP(mip_filter);
    plain[1] = V9X_I9XX_SS3_NORMALIZED_COORDS |
               (mode << V9X_I9XX_SS3_TCX_SHIFT) |
               (mode << V9X_I9XX_SS3_TCY_SHIFT) |
               (mode << V9X_I9XX_SS3_TCZ_SHIFT) |
               (index << V9X_I9XX_SS3_MAP_INDEX_SHIFT);
    plain[2] = V9X_I9XX_SS4_BORDER_COLOR;
    if (dx9 != 0) {
        if (v9x_i9xx_dx9_sampler_known(dx9) == V9X_FALSE) {
            return V9X_FALSE;
        }
        v9x_i9xx_dx9_sampler_words(dx9, plain, words);
        plain[0] = words[0];
        plain[1] = words[1];
        plain[2] = words[2];
    }
    return entry[0] == plain[0] && entry[1] == plain[1] &&
           entry[2] == plain[2] ? V9X_TRUE : V9X_FALSE;
}

/* The DirectX 9 sampler declared for a unit, or null for the plain form. */
static const struct v9x_i9xx_dx9_sampler *v9x_i9xx_decode_dx9_sampler(
    const struct v9x_i9xx_decode_limits *limits, v9x_u32 unit)
{
    return limits->dx9_samplers != 0 &&
           limits->dx9_samplers[unit].set != 0ul
               ? &limits->dx9_samplers[unit] : 0;
}

/*
 * One source operand a two-unit program may read: a temporary R0..R4, a
 * declared coordinate or colour register, or a loaded constant.
 */
static v9x_u16 v9x_i9xx_decode_source(v9x_u32 type, v9x_u32 nr,
                                      v9x_u32 declared_t,
                                      v9x_u32 constants)
{
    if (type == V9X_I9XX_FS_REG_TYPE_R) {
        return nr <= 4ul ? V9X_TRUE : V9X_FALSE;
    }
    if (type == V9X_I9XX_FS_REG_TYPE_T) {
        return nr < 16ul && (declared_t & (1ul << nr)) != 0ul ? V9X_TRUE
                                                              : V9X_FALSE;
    }
    if (type == V9X_I9XX_FS_REG_TYPE_CONST) {
        return nr < 16ul && (constants & (1ul << nr)) != 0ul ? V9X_TRUE
                                                             : V9X_FALSE;
    }
    return V9X_FALSE;
}

/*
 * The program's instructions, three dwords each: declarations of T0, T1,
 * the diffuse colour and - in a fog stream - the fog colour, and of S0 and
 * S1; texlds into R0..R4 from S0 through T0 or S1 through T1, each sampler
 * declared first; ADD, MOV, MUL and MAD into R0..R4 or oC, every source
 * one v9x_i9xx_decode_source allows; and some instruction writing oC.
 * Returns the offending dword's position in `program`, or `dwords` when
 * the program is licensed.
 */
static v9x_u32 v9x_i9xx_decode_two_unit_program(const v9x_u32 *program,
                                                v9x_u32 dwords,
                                                v9x_u32 fog,
                                                v9x_u32 constants)
{
    v9x_u32 declared_t = 0ul;
    v9x_u32 declared_s = 0ul;
    v9x_u16 writes_output = V9X_FALSE;
    v9x_u32 at;

    if (dwords == 0ul || dwords > V9X_I9XX_DECODE_PROGRAM_MAX ||
        dwords % 3ul != 0ul) {
        return 0ul;
    }
    for (at = 0ul; at < dwords; at += 3ul) {
        v9x_u32 d0 = program[at];
        v9x_u32 d1 = program[at + 1ul];
        v9x_u32 d2 = program[at + 2ul];
        v9x_u32 opcode = d0 & 0x1f000000ul;
        v9x_u32 dest_type = (d0 >> V9X_I9XX_FS_TYPE_SHIFT) & 7ul;
        v9x_u32 dest_nr = (d0 >> V9X_I9XX_FS_NR_SHIFT) & 0x1ful;
        v9x_u32 operands = 0ul;

        if (opcode == V9X_I9XX_FS_D0_DCL) {
            if (d1 != 0ul || d2 != 0ul) {
                return at + 1ul;
            }
            if (dest_type == V9X_I9XX_FS_REG_TYPE_S &&
                dest_nr < V9X_I9XX_TEXTURE_UNITS_MAX &&
                d0 == (V9X_I9XX_FS_D0_DCL |
                       (dest_type << V9X_I9XX_FS_TYPE_SHIFT) |
                       (dest_nr << V9X_I9XX_FS_NR_SHIFT))) {
                declared_s |= 1ul << dest_nr;
                continue;
            }
            if (dest_type == V9X_I9XX_FS_REG_TYPE_T &&
                (dest_nr == V9X_I9XX_FS_T_TEX0 ||
                 dest_nr == V9X_I9XX_FS_T_TEX0 + 1ul ||
                 dest_nr == V9X_I9XX_FS_T_DIFFUSE ||
                 (dest_nr == V9X_I9XX_FS_T_SPECULAR && fog != 0ul)) &&
                d0 == (V9X_I9XX_FS_D0_DCL |
                       (dest_type << V9X_I9XX_FS_TYPE_SHIFT) |
                       (dest_nr << V9X_I9XX_FS_NR_SHIFT) |
                       V9X_I9XX_FS_CHANNEL_ALL)) {
                declared_t |= 1ul << dest_nr;
                continue;
            }
            return at;
        }
        if (opcode == V9X_I9XX_T0_TEXLD) {
            v9x_u32 sampler = d0 & 0xful;

            /* Sampler n through coordinate set n, into a temporary; the
             * sampler declared, which is what binds it to its map. */
            if (dest_type != V9X_I9XX_FS_REG_TYPE_R || dest_nr > 4ul ||
                sampler >= V9X_I9XX_TEXTURE_UNITS_MAX ||
                (declared_s & (1ul << sampler)) == 0ul ||
                (d0 & 0x00003ff0ul) != 0ul) {
                return at;
            }
            if (d1 != ((V9X_I9XX_FS_REG_TYPE_T <<
                        V9X_I9XX_T1_ADDR_TYPE_SHIFT) |
                       ((V9X_I9XX_FS_T_TEX0 + sampler) <<
                        V9X_I9XX_T1_ADDR_NR_SHIFT)) ||
                (declared_t & (1ul << (V9X_I9XX_FS_T_TEX0 + sampler))) ==
                    0ul ||
                d2 != 0ul) {
                return at + 1ul;
            }
            continue;
        }
        if (opcode == V9X_I9XX_FS_A0_MOV) {
            operands = 1ul;
        } else if (opcode == V9X_I9XX_FS_A0_MUL ||
                   opcode == V9X_I9XX_FS_A0_ADD) {
            operands = 2ul;
        } else if (opcode == V9X_I9XX_FS_A0_MAD) {
            operands = 3ul;
        } else {
            return at;
        }
        if (dest_type == V9X_I9XX_FS_REG_TYPE_OC && dest_nr == 0ul) {
            writes_output = V9X_TRUE;
        } else if (dest_type != V9X_I9XX_FS_REG_TYPE_R || dest_nr > 4ul) {
            return at;
        }
        if (v9x_i9xx_decode_source((d0 >> V9X_I9XX_FS_A0_SRC0_TYPE_SHIFT) &
                                       7ul,
                                   (d0 >> V9X_I9XX_FS_A0_SRC0_NR_SHIFT) &
                                       0x1ful,
                                   declared_t, constants) == V9X_FALSE) {
            return at;
        }
        if (operands >= 2ul &&
            v9x_i9xx_decode_source((d1 >> V9X_I9XX_FS_A1_SRC1_TYPE_SHIFT) &
                                       7ul,
                                   (d1 >> V9X_I9XX_FS_A1_SRC1_NR_SHIFT) &
                                       0x1ful,
                                   declared_t, constants) == V9X_FALSE) {
            return at + 1ul;
        }
        if (operands >= 3ul &&
            v9x_i9xx_decode_source((d2 >> V9X_I9XX_FS_A2_SRC2_TYPE_SHIFT) &
                                       7ul,
                                   (d2 >> V9X_I9XX_FS_A2_SRC2_NR_SHIFT) &
                                       0x1ful,
                                   declared_t, constants) == V9X_FALSE) {
            return at + 2ul;
        }
        /* An operand the instruction does not take must say nothing. */
        if ((operands < 2ul && ((d1 & 0x0000fffful) != 0ul || d2 != 0ul)) ||
            (operands < 3ul && (d2 & 0x00fffffful) != 0ul)) {
            return at + 1ul;
        }
    }
    return writes_output != V9X_FALSE ? dwords : 0ul;
}
#else
#define V9X_I9XX_DECODE_SPECULAR(fog) ((fog) != 0ul)
#define V9X_I9XX_DECODE_CULL(limits) V9X_I9XX_S4_CULLMODE_NONE
#define V9X_I9XX_DECODE_WRONG_FORM(command, limits) \
    (((command) & V9X_I9XX_PRIM3D_INDIRECT) != 0ul)
#define V9X_I9XX_DECODE_S2(textured, limits) \
    ((textured) != V9X_FALSE ? V9X_I9XX_S2_TEXTURED_UNIT0 \
                             : V9X_I9XX_S2_ALL_TEXCOORD_ABSENT)
#define V9X_I9XX_DECODE_STRIDE(textured, limits) \
    ((textured) != V9X_FALSE ? V9X_I9XX_TEXTURED_VERTEX_DWORDS \
                             : V9X_I9XX_VERTEX_DWORDS)
#endif /* V9X_I9XX_TWO_UNITS */

#if V9X_I9XX_TWO_UNITS
/* The whole decoder, with the second unit's declaration or the shader's,
 * or neither; the three public entries at the end of the file are it. */
static v9x_u16 v9x_i9xx_decode_body(
    const v9x_u32 *stream, v9x_u32 dword_count,
    const struct v9x_i9xx_decode_limits *limits,
    const struct v9x_i9xx_decode_unit1 *unit1,
    const struct v9x_i9xx_decode_shader *shader,
    v9x_u32 *rejected_index)
#else
v9x_u16 v9x_i9xx_decode_phase5_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    const struct v9x_i9xx_decode_limits *limits,
    v9x_u32 *rejected_index)
#endif
{
    v9x_u32 index = 0ul;
    v9x_u32 target_end;
    v9x_u32 target_offset;
    v9x_u32 target_bytes;
    v9x_u32 texture_offset;
    v9x_u32 texture_bytes;
    v9x_u32 depth_offset;
    v9x_u32 depth_bytes;
    v9x_u16 textured;
    v9x_u16 depthed;
    v9x_u16 saw_map_state = V9X_FALSE;
    v9x_u16 saw_sampler_state = V9X_FALSE;
    v9x_u16 saw_depth_buf_info = V9X_FALSE;
    v9x_u16 saw_texture_paint = V9X_FALSE;
    v9x_u16 saw_depth_clear = V9X_FALSE;
    v9x_u16 saw_iab_disable = V9X_FALSE;
#if V9X_I9XX_TWO_UNITS
    v9x_u16 saw_stencil_modes4 = V9X_FALSE;
    v9x_u16 saw_stencil_backface = V9X_FALSE;
    v9x_u16 saw_vertex_buffer = V9X_FALSE;
    v9x_u16 saw_blend_colour = V9X_FALSE;
    v9x_u16 saw_offset_scale = V9X_FALSE;
    v9x_u16 saw_offset_constant = V9X_FALSE;
#endif
    /* One bit per texture quadrant painted, so the four can be required to be
     * four DIFFERENT ones rather than four of anything. */
    v9x_u32 painted = 0ul;
    v9x_u32 width_bits = 0ul;
    v9x_u32 height_bits = 0ul;
#if V9X_I9XX_TWO_UNITS
    /* The guard band's negative bound; zero refuses a negative
     * coordinate, as before the band. */
    v9x_u32 band_bits = 0ul;
#endif
    v9x_u16 saw_buf_info_color = V9X_FALSE;
    v9x_u16 saw_dst_buf_vars = V9X_FALSE;
    v9x_u16 saw_draw_rect = V9X_FALSE;
    v9x_u16 saw_scissor_disable = V9X_FALSE;
    v9x_u16 saw_indirect_disable = V9X_FALSE;
    v9x_u16 saw_shader = V9X_FALSE;
    v9x_u16 saw_primitive = V9X_FALSE;
    /* Without the fill the target holds whatever it held, and "the triangle
     * drew" becomes indistinguishable from "that memory already looked like
     * this". Its absence is a refusal, not a warning. */
    v9x_u16 saw_fill = V9X_FALSE;
    /* Breadcrumb stores seen; a licensed stream must end with exactly one. */
    v9x_u32 saw_breadcrumb = 0ul;
    /* The fog constants packet: required before the program of a fog
     * stream, forbidden in any other. */
    v9x_u16 saw_fog_constants = V9X_FALSE;
    /* A fog vertex's secondary colour sits after the primary, so it adds
     * one dword and moves the coordinates along by one. */
    v9x_u32 fog_dwords;

    if (rejected_index != 0) { *rejected_index = 0ul; }
    if (stream == 0 || limits == 0) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    /* Fog is an application's request; a generated scene has none. */
    if (limits->fog != 0ul && limits->kind != V9X_I9XX_SCENE_RUNTIME) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, 0ul);
    }
    fog_dwords = limits->fog != 0ul ? 1ul : 0ul;
    target_offset = limits->target_offset;
    target_bytes = limits->target_bytes;
    texture_offset = limits->texture_offset;
    texture_bytes = limits->texture_bytes;
    depth_offset = limits->depth_offset;
    depth_bytes = limits->depth_bytes;
    /*
     * What the KIND requires, and what the ranges permit, checked against each
     * other before anything else. A modulated stream with no texture range, or
     * a plain stream carrying a depth range, is a caller that has got its own
     * arguments wrong - and the decoder refusing is cheaper than validating a
     * stream against limits nobody meant.
     */
    /*
     * WHICH SURFACES THIS STREAM USES.
     *
     * A scene is answered by its kind, and the consistency check below then
     * pins the caller's declaration to it - a textured scene handed no texture
     * range is a caller and a stream that disagree.
     *
     * A runtime stream has no such kind. The application binds a texture or a
     * depth buffer per draw, so the declaration IS the answer and there is
     * nothing to cross-check it against here. The check that matters for those
     * surfaces is the footprint arithmetic in the HAL, which refuses before
     * this decoder ever runs.
     */
    if (limits->kind == V9X_I9XX_SCENE_RUNTIME) {
        textured = (texture_bytes != 0ul) ? V9X_TRUE : V9X_FALSE;
        depthed = (depth_bytes != 0ul) ? V9X_TRUE : V9X_FALSE;
    } else {
        textured = v9x_i9xx_scene_kind_textured(limits->kind);
        depthed = v9x_i9xx_scene_kind_depth(limits->kind);
    }
    if (limits->kind != V9X_I9XX_SCENE_RUNTIME &&
        ((textured != V9X_FALSE) != (texture_bytes != 0ul) ||
         (depthed != V9X_FALSE) != (depth_bytes != 0ul))) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    if (dword_count == 0ul || target_bytes == 0ul ||
        target_offset > 0xfffffffful - target_bytes) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    /*
     * The target's shape has to be describable before anything is checked
     * against it. A zero width or height would make the DRAW_RECT comparison
     * underflow to 0xffff and accept a rectangle nobody asked for.
     */
    if (limits->target_width == 0ul || limits->target_height == 0ul ||
        limits->target_pitch == 0ul ||
        (limits->target_pitch & 3ul) != 0ul ||
        limits->target_pitch > V9X_I9XX_BUF_3D_PITCH_MASK) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    if (textured != V9X_FALSE &&
        texture_offset > 0xfffffffful - texture_bytes) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    if (depthed != V9X_FALSE &&
        (depth_offset == 0ul ||
         depth_offset > 0xfffffffful - depth_bytes)) {
        /* Address zero included: it is inside the aperture, it is not ours,
         * and it is exactly the value the removed Phase 5 binding carried. */
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
#if V9X_I9XX_TWO_UNITS
    /*
     * The guard band and the measurement-only inset rectangle
     * (docs\plans\intel-gen3-guard-band.md) are a runtime stream's alone,
     * bounded so the sums below cannot wrap, and the inset leaves a
     * rectangle at least one pixel each way.
     */
    if ((limits->guard_band != 0ul || limits->draw_inset != 0ul) &&
        (limits->kind != V9X_I9XX_SCENE_RUNTIME ||
         limits->guard_band > V9X_I9XX_GUARD_BAND_MAX ||
         limits->draw_inset + limits->draw_inset >= limits->target_width ||
         limits->draw_inset + limits->draw_inset >=
             limits->target_height)) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    if (limits->guard_band != 0ul &&
        v9x_i9xx_float_from_int(limits->guard_band, &band_bits) !=
            V9X_I9XX_FLOAT_OK) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    /* The vertex buffer and the cull (i9xx_vbuf.h): a runtime stream's
     * alone, a buffer S0 can name and 16-bit indices can cover, and a cull
     * that is one of the two directions. */
    if ((limits->vertex_count != 0ul || limits->cull != 0ul) &&
        (limits->kind != V9X_I9XX_SCENE_RUNTIME ||
         limits->vertex_count > V9X_I9XX_VBUF_VERTICES_MAX ||
         (limits->vertex_base & ~V9X_I9XX_S0_ADDRESS_MASK) != 0ul ||
         (limits->cull != 0ul &&
          limits->cull != V9X_I9XX_S4_CULLMODE_CW &&
          limits->cull != V9X_I9XX_S4_CULLMODE_CCW))) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    /*
     * Stencil, declared whole or not at all: S5 fields that test, a
     * MODES_4 of the two masks and nothing else, a runtime stream, a depth
     * range, and 24-bit depth - the stencil byte is the top of that cell,
     * and a 16-bit depth buffer has none to test against.
     */
    if ((limits->stencil_s5 != 0ul || limits->stencil_modes4 != 0ul) &&
        (limits->kind != V9X_I9XX_SCENE_RUNTIME ||
         depthed == V9X_FALSE ||
         (limits->target_format & V9X_I9XX_DEPTH_FRMT_24_FIXED_8_OTHER) ==
             0ul ||
         (limits->stencil_s5 & ~V9X_I9XX_S5_STENCIL_FIELDS) != 0ul ||
         (limits->stencil_s5 & V9X_I9XX_S5_STENCIL_TEST_ENABLE) == 0ul ||
         (limits->stencil_modes4 & ~V9X_I9XX_MODES4_STENCIL_ONLY) !=
             V9X_I9XX_3DSTATE_MODES_4 ||
         (limits->stencil_modes4 & V9X_I9XX_MODES4_ENABLE_TEST_MASK) ==
             0ul ||
         (limits->stencil_modes4 & V9X_I9XX_MODES4_ENABLE_WRITE_MASK) ==
             0ul)) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
#endif
#if V9X_I9XX_TWO_UNITS
    /* DirectX 9's states: a runtime stream's alone, every field one the
     * passes emit, and nothing for a blend or depth test it has not got. */
    if ((limits->dx9 != 0 || limits->dx9_samplers != 0) &&
        limits->kind != V9X_I9XX_SCENE_RUNTIME) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    if (limits->dx9 != 0 &&
        v9x_i9xx_dx9_state_known(limits->dx9, limits->blend_src,
                                 depth_bytes) == V9X_FALSE) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
#endif
    /*
     * The rectangle as FLOATS, for the runtime coordinate checks. Converted
     * through the same helper the builder uses, so the decoder's edge and the
     * builder's edge are the same number rather than two derivations of it.
     */
    if (v9x_i9xx_float_from_int(limits->target_width +
                                    V9X_I9XX_DECODE_BAND(limits),
                                &width_bits) != V9X_I9XX_FLOAT_OK ||
        v9x_i9xx_float_from_int(limits->target_height +
                                    V9X_I9XX_DECODE_BAND(limits),
                                &height_bits) != V9X_I9XX_FLOAT_OK) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, 0ul);
    }
    target_end = target_offset + target_bytes;
#if V9X_I9XX_TWO_UNITS
    /* Two units: a runtime stream sampling both, each with a range. */
    if (unit1 != 0 &&
        (limits->kind != V9X_I9XX_SCENE_RUNTIME ||
         textured == V9X_FALSE || unit1->bytes == 0ul ||
         unit1->offset > 0xfffffffful - unit1->bytes)) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, 0ul);
    }
    /*
     * A shader: a runtime stream whose maps are the shader's to declare,
     * so no texture range, cylinder or second unit in the limits beside
     * it, and no fog (a shader's fog is in its program). Each sampled
     * stage has a range, cubes are sampled stages, at most four sets and
     * the fragment program's 32 constants.
     */
    if (shader != 0) {
        v9x_u32 stage;

        if (unit1 != 0 || limits->kind != V9X_I9XX_SCENE_RUNTIME ||
            limits->fog != 0ul || texture_bytes != 0ul ||
            limits->texture_cylinder != 0ul ||
            (shader->units & ~((1ul << V9X_I9XX_SHADER_STAGES) - 1ul)) !=
                0ul ||
            ((shader->cubes | shader->volumes) & ~shader->units) != 0ul ||
            (shader->cubes & shader->volumes) != 0ul ||
            shader->sets > V9X_I9XX_SHADER_STAGES ||
            shader->constants > V9X_I9XX_SHADER_CONSTANTS_MAX) {
            V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, 0ul);
        }
        for (stage = 0ul; stage < V9X_I9XX_SHADER_STAGES; ++stage) {
            const struct v9x_i9xx_decode_unit1 *unit = &shader->maps[stage];

            if ((shader->units & (1ul << stage)) != 0ul &&
                (unit->bytes == 0ul ||
                 unit->offset > 0xfffffffful - unit->bytes)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, 0ul);
            }
        }
    }
#endif

    while (index < dword_count) {
        v9x_u32 command = stream[index];

        if (command == V9X_I9XX_3DSTATE_BUF_INFO) {
            v9x_u32 identity;
            v9x_u32 address;
            if (dword_count - index < 3ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            identity = stream[index + 1ul];
            address = stream[index + 2ul];
            if ((identity & (V9X_I9XX_BUF_3D_USE_FENCE |
                             V9X_I9XX_BUF_3D_TILED_SURFACE)) != 0ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TILED_FORBIDDEN, index + 1ul);
            }
            if ((identity & V9X_I9XX_BUF_3D_ID_DEPTH) ==
                    V9X_I9XX_BUF_3D_ID_DEPTH) {
                /*
                 * A REAL depth buffer, from 2026-09-16.
                 *
                 * The issue that closed the address-zero binding said in
                 * advance what this would become: "a check that its address
                 * is inside the reserve, not a relaxation back to accepting
                 * zero". Address zero is still refused - the preamble rejects
                 * a zero depth range outright, and an undepthed stream
                 * refuses the packet entirely.
                 *
                 * The encoding is MESA-SOURCED ONLY. xf86 has no depth buffer
                 * anywhere, so no second site can exist, and this check is
                 * the only thing standing between a mis-derived binding and a
                 * GPU reading a page that is not ours.
                 */
                if (depthed == V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_DEPTH_FORBIDDEN, index + 1ul);
                }
                /*
                 * The pitch: this build's constant for a scene, the
                 * application's surface for a runtime stream. Equality either
                 * way - the question is whether the stream binds the buffer
                 * the engine meant, and BUF_INFO discards the pitch's low two
                 * bits, so a pitch that did not survive the encoding would
                 * place every depth row but the first at the wrong address.
                 */
                if ((identity & V9X_I9XX_BUF_3D_PITCH_MASK) !=
                        ((limits->kind == V9X_I9XX_SCENE_RUNTIME
                              ? limits->depth_pitch
                              : V9X_I9XX_DEPTH_PITCH) &
                         V9X_I9XX_BUF_3D_PITCH_MASK)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_PITCH, index + 1ul);
                }
                if (address != depth_offset) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index + 2ul);
                }
                /*
                 * And the range must hold the buffer the pitch implies.
                 *
                 * A SCENE only: both operands are constants and the product is
                 * folded. A runtime stream's are variables, and a 32-bit
                 * multiply here calls __U4D's sibling __U4M in the default
                 * CODE segment, which a near call from I9XXCODE cannot reach.
                 * The runtime footprint is computed in v9x_d3d_i9xx.c, in
                 * 32-bit code, and refused there before this runs.
                 */
                if (limits->kind != V9X_I9XX_SCENE_RUNTIME &&
                    depth_bytes < (v9x_u32)(V9X_I9XX_DEPTH_HEIGHT *
                                            V9X_I9XX_DEPTH_PITCH)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index + 2ul);
                }
                saw_depth_buf_info = V9X_TRUE;
                index += 3ul;
                continue;
            }
            if ((identity & V9X_I9XX_BUF_3D_ID_COLOR_BACK) !=
                    V9X_I9XX_BUF_3D_ID_COLOR_BACK) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_OPCODE, index + 1ul);
            }
            if ((identity & V9X_I9XX_BUF_3D_PITCH_MASK) !=
                    (limits->target_pitch & V9X_I9XX_BUF_3D_PITCH_MASK)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_PITCH, index + 1ul);
            }
            /* The colour target must be exactly the reserve's target page, and
             * its last row must still be inside it. */
            if (address != target_offset ||
                address > target_end - target_bytes) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index + 2ul);
            }
            saw_buf_info_color = V9X_TRUE;
            index += 3ul;

        } else if (command == V9X_I9XX_3DSTATE_DST_BUF_VARS) {
            v9x_u32 format;
            if (dword_count - index < 2ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            format = stream[index + 1ul];
#if V9X_I9XX_TWO_UNITS
            /* The flat decoder holds a runtime stream to the format its
             * engine declared (v9x_i9xx_retarget_state); zero is 565 and
             * 16-bit depth, and a scene declares none. */
            if ((limits->target_format != 0ul &&
                 limits->kind != V9X_I9XX_SCENE_RUNTIME) ||
                format != ((limits->target_format != 0ul
                                ? limits->target_format
                                : (V9X_I9XX_COLR_BUF_RGB565 |
                                   V9X_I9XX_DEPTH_FRMT_16_FIXED)) |
                           V9X_I9XX_DSTORG_HORT_BIAS_HALF |
                           V9X_I9XX_DSTORG_VERT_BIAS_HALF)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_FORMAT, index + 1ul);
            }
#else
            if (format != (V9X_I9XX_COLR_BUF_RGB565 |
                           V9X_I9XX_DEPTH_FRMT_16_FIXED |
                           V9X_I9XX_DSTORG_HORT_BIAS_HALF |
                           V9X_I9XX_DSTORG_VERT_BIAS_HALF)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_FORMAT, index + 1ul);
            }
#endif
            saw_dst_buf_vars = V9X_TRUE;
            index += 2ul;

        } else if (command == V9X_I9XX_3DSTATE_DRAW_RECT) {
            if (dword_count - index < 5ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            /* The minimum corner is the origin, or the measurement-only
             * inset; the origin offset is always zero. */
            if (stream[index + 1ul] != 0ul ||
                stream[index + 2ul] != ((V9X_I9XX_DECODE_INSET(limits) << 16) |
                                        V9X_I9XX_DECODE_INSET(limits)) ||
                stream[index + 4ul] != 0ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_DRAW_RECT, index + 1ul);
            }
            /* Inclusive bounds: exactly one less than the extent, less the
             * inset. */
            if (stream[index + 3ul] !=
                    (((limits->target_height - 1ul -
                       V9X_I9XX_DECODE_INSET(limits)) << 16) |
                     (limits->target_width - 1ul -
                      V9X_I9XX_DECODE_INSET(limits)))) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_DRAW_RECT, index + 3ul);
            }
            saw_draw_rect = V9X_TRUE;
            index += 5ul;

        } else if (command == (V9X_I9XX_3DSTATE_SCISSOR_ENABLE |
                               V9X_I9XX_DISABLE_SCISSOR_RECT)) {
            saw_scissor_disable = V9X_TRUE;
            index += 1ul;

        } else if ((command & 0xffff0000ul) ==
                       V9X_I9XX_3DSTATE_SCISSOR_ENABLE) {
            /* Any other scissor-enable encoding, including the one that turns
             * it on, is refused: a scissor rectangle we did not set would clip
             * the triangle for a reason invisible in the capture. */
            V9X_I9XX_REJECT(V9X_I9XX_P5_SCISSOR_ENABLED, index);

        } else if (command == V9X_I9XX_3DSTATE_SCISSOR_RECT_0) {
            if (dword_count - index < 3ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            if (stream[index + 1ul] != 0ul || stream[index + 2ul] != 0ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_LENGTH, index + 1ul);
            }
            index += 3ul;

        } else if (command == V9X_I9XX_3DSTATE_LOAD_INDIRECT) {
            if (dword_count - index < 2ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            /* Only the disable form, with an empty enable mask, is allowed. */
            if (stream[index + 1ul] != 0ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_INDIRECT_FORBIDDEN, index + 1ul);
            }
            saw_indirect_disable = V9X_TRUE;
            index += 2ul;

        } else if ((command & 0xffff0000ul) == V9X_I9XX_3DSTATE_MAP_STATE ||
                   (command & 0xffff0000ul) ==
                       V9X_I9XX_3DSTATE_SAMPLER_STATE) {
            /*
             * MASKED, like every other length-bearing packet in this file.
             *
             * This compared the whole dword against the bare opcode, and both
             * packets carry a length in their low bits - three per unit - so
             * a real MAP_STATE is 0x7d000003 and never equalled 0x7d000000.
             * Both halves were wrong - the opcodes and the missing mask -
             * but a real texture packet still fell through to the
             * unknown-opcode fallback and was rejected as BAD_OPCODE. This
             * corrects the REASON, not an acceptance hole.
             *
             * The convention it needed is two branches below, where
             * LOAD_STATE_IMMEDIATE_1 masks with 0xffff0000 for exactly this
             * reason.
             */
#if V9X_I9XX_TWO_UNITS
            if (shader != 0) {
                /*
                 * The sampled stages' entries, in stage order, each held
                 * to its declaration; the masks the stage set; a cube's
                 * MS4 with all six face enables and nothing else changed,
                 * its sampler the clamp form; each sampler naming its own
                 * stage's map. Once each.
                 */
                v9x_u16 map = (command & 0xffff0000ul) ==
                                  V9X_I9XX_3DSTATE_MAP_STATE ? V9X_TRUE
                                                             : V9X_FALSE;
                v9x_u32 count = v9x_i9xx_decode_stage_count(shader->units);
                v9x_u32 entry = index + 2ul;
                v9x_u32 stage;

                if (count == 0ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_FORBIDDEN, index);
                }
                if (dword_count - index < 2ul + 3ul * count) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
                }
                if ((command & 0x0000fffful) != 3ul * count ||
                    stream[index + 1ul] != shader->units ||
                    (map != V9X_FALSE ? saw_map_state
                                      : saw_sampler_state) != V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_LENGTH, index);
                }
                for (stage = 0ul; stage < V9X_I9XX_SHADER_STAGES; ++stage) {
                    const struct v9x_i9xx_decode_unit1 *unit =
                        &shader->maps[stage];
                    const struct v9x_i9xx_dx9_sampler *dx9 =
                        v9x_i9xx_decode_dx9_sampler(limits, stage);
                    v9x_u32 cube = (shader->cubes & (1ul << stage)) != 0ul
                                       ? V9X_I9XX_MS4_CUBE_FACE_ENA_ALL
                                       : 0ul;
                    v9x_u32 depth = dx9 != 0 ? dx9->depth : 0ul;

                    if ((shader->units & (1ul << stage)) == 0ul) {
                        continue;
                    }
                    if (map != V9X_FALSE) {
                        v9x_u32 plain[3];

                        plain[0] = stream[entry];
                        plain[1] = stream[entry + 1ul];
                        plain[2] = stream[entry + 2ul] &
                                   ~(V9X_I9XX_MS4_CUBE_FACE_ENA_ALL |
                                     V9X_I9XX_MS4_VOLUME_DEPTH_MASK);
                        /* Only a volume has slices. */
                        if ((depth != 0ul &&
                             (shader->volumes & (1ul << stage)) == 0ul) ||
                            (stream[entry + 2ul] &
                             V9X_I9XX_MS4_CUBE_FACE_ENA_ALL) != cube ||
                            (stream[entry + 2ul] &
                             V9X_I9XX_MS4_VOLUME_DEPTH_MASK) != depth ||
                            v9x_i9xx_decode_map_entry(
                                plain, unit->offset, unit->width,
                                unit->height, unit->pitch, unit->format,
                                unit->max_lod) == V9X_FALSE) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                            entry);
                        }
                    } else if ((cube != 0ul &&
                                (unit->wrap != 0ul ||
                                 (dx9 != 0 &&
                                  (dx9->mode_u !=
                                       V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE ||
                                   dx9->mode_v !=
                                       V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE ||
                                   dx9->mode_w !=
                                       V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE)))) ||
                               v9x_i9xx_decode_sampler_entry(
                                   stream + entry, unit->min_linear,
                                   unit->mag_linear, unit->mip_filter,
                                   unit->wrap, stage, dx9) == V9X_FALSE) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, entry);
                    }
                    entry += 3ul;
                }
                if (map != V9X_FALSE) {
                    saw_map_state = V9X_TRUE;
                } else {
                    saw_sampler_state = V9X_TRUE;
                }
                index = entry;
                continue;
            }
#endif
            if (textured == V9X_FALSE) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_FORBIDDEN, index);
            }
#if V9X_I9XX_TWO_UNITS
            if (unit1 != 0) {
                /* Both units' entries, each held to its own declaration,
                 * sampler n naming map n; the mask both bits. */
                v9x_u16 map = (command & 0xffff0000ul) ==
                                  V9X_I9XX_3DSTATE_MAP_STATE ? V9X_TRUE
                                                             : V9X_FALSE;

                if (dword_count - index < 8ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
                }
                if ((command & 0x0000fffful) != 6ul ||
                    stream[index + 1ul] != 3ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_LENGTH, index);
                }
                if (map != V9X_FALSE &&
                    (v9x_i9xx_decode_map_entry(
                         stream + index + 2ul, texture_offset,
                         limits->texture_width, limits->texture_height,
                         limits->texture_pitch,
                         limits->texture_format != 0ul
                             ? limits->texture_format
                             : V9X_I9XX_MAPSURF_16BIT_RGB565,
                         limits->texture_max_lod) == V9X_FALSE ||
                     v9x_i9xx_decode_map_entry(
                         stream + index + 5ul, unit1->offset,
                         unit1->width, unit1->height,
                         unit1->pitch,
                         unit1->format != 0ul
                             ? unit1->format
                             : V9X_I9XX_MAPSURF_16BIT_RGB565,
                         unit1->max_lod) == V9X_FALSE)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index + 2ul);
                }
                if (map == V9X_FALSE &&
                    (v9x_i9xx_decode_sampler_entry(
                         stream + index + 2ul, limits->texture_min_linear,
                         limits->texture_mag_linear,
                         limits->texture_mip_filter, limits->texture_wrap,
                         0ul, v9x_i9xx_decode_dx9_sampler(limits, 0ul)) ==
                         V9X_FALSE ||
                     v9x_i9xx_decode_sampler_entry(
                         stream + index + 5ul, unit1->min_linear,
                         unit1->mag_linear,
                         unit1->mip_filter, unit1->wrap, 1ul,
                         v9x_i9xx_decode_dx9_sampler(limits, 1ul)) ==
                         V9X_FALSE)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index + 2ul);
                }
                if (map != V9X_FALSE) {
                    saw_map_state = V9X_TRUE;
                } else {
                    saw_sampler_state = V9X_TRUE;
                }
                index += 8ul;
                continue;
            }
#endif
            {
                /* The length is the payload less one, and the payload is the
                 * enable mask plus three dwords per unit. One unit. */
                v9x_u32 payload = (command & 0x0000fffful) + 1ul;

                if (dword_count - index < payload + 1ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
                }
                if (payload != 4ul) {
                    /* Exactly one unit. More would describe texture state
                     * this build never set and cannot account for. */
                    V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_LENGTH, index);
                }
                if (stream[index + 1ul] != 1ul) {
                    /* Unit 0 alone enabled. */
                    V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_LENGTH, index + 1ul);
                }
                if ((command & 0xffff0000ul) ==
                        V9X_I9XX_3DSTATE_MAP_STATE) {
                    /*
                     * The map ADDRESS, checked against the reserve rather
                     * than trusted. This is the dword that makes the GPU read
                     * memory of the driver's choosing, and a wrong one reads a
                     * page that is not ours - which on this part is the access
                     * that hangs it.
                     */
                    if (stream[index + 2ul] != texture_offset) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index + 2ul);
                    }
                    /*
                     * And the FOOTPRINT, which the address alone does not
                     * bound. This was missing until 2026-09-16: MS4 carries
                     * the pitch, and a pitch four times the real one leaves
                     * the address correct and every other check satisfied
                     * while the sampler reads 32 rows of 8192 bytes out of a
                     * 2048-byte allocation - 126 KiB past the end, into pages
                     * that are not ours. MS3's height does the same by the
                     * same route.
                     *
                     * Required to be EXACTLY this build's geometry rather
                     * than merely to fit. The paint builder refuses any other
                     * shape, so any other shape here is a map describing a
                     * texture that was never painted, whether or not it
                     * happens to land inside the allocation.
                     *
                     * This restates the encoding the builder produces, and is
                     * worth being clear about what that does and does not
                     * catch: a stream that is not the one this build emits,
                     * yes; a shared misreading of the databook by both, no.
                     * The same is true of the BUF_INFO pitch check above, and
                     * for the same reason - an allowlist can only refuse what
                     * it was told to expect.
                     */
                    {
                        /*
                         * The shape, from this build's constants for a scene
                         * and from the application's surface for a runtime
                         * stream. Equality either way: the question is whether
                         * the stream describes the map the engine meant, and
                         * "fits inside the allocation" is a different and
                         * weaker question that the HAL has already answered.
                         */
                        v9x_u32 map_width = V9X_I9XX_TEXTURE_WIDTH;
                        v9x_u32 map_height = V9X_I9XX_TEXTURE_HEIGHT;
                        v9x_u32 map_pitch = V9X_I9XX_TEXTURE_PITCH;
                        v9x_u32 map_format = V9X_I9XX_MAPSURF_16BIT_RGB565;
                        v9x_u32 map_max_lod = 0ul;

                        if (limits->kind == V9X_I9XX_SCENE_RUNTIME) {
                            /* The levels below the top the engine declared;
                             * the field's ceiling is refused here, and the
                             * builder bounds it by the top level too. */
                            map_max_lod = limits->texture_max_lod;
                            if (map_max_lod > V9X_I9XX_MAX_LOD_LEVELS) {
                                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                                index + 4ul);
                            }
                            map_width = limits->texture_width;
                            map_height = limits->texture_height;
                            map_pitch = limits->texture_pitch;
                            if (map_width == 0ul || map_height == 0ul ||
                                map_pitch == 0ul) {
                                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                                index + 3ul);
                            }
                            /*
                             * The format the engine read off the surface,
                             * one of the three the builder emits. A scene
                             * never gets here: its format is the constant
                             * above, so a scene stream carrying an alpha
                             * format is rejected as not the audited one.
                             */
                            if (limits->texture_format != 0ul) {
                                map_format = limits->texture_format;
                            }
                            if (v9x_i9xx_map_format_known(map_format) ==
                                    V9X_FALSE) {
                                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                                index + 3ul);
                            }
                        }
                        if (stream[index + 3ul] !=
                                (map_format |
                                 ((map_height - 1ul) <<
                                  V9X_I9XX_MS3_HEIGHT_SHIFT) |
                                 ((map_width - 1ul) <<
                                  V9X_I9XX_MS3_WIDTH_SHIFT))) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                            index + 3ul);
                        }
                        if (stream[index + 4ul] !=
                                ((((map_pitch >> 2) - 1ul) <<
                                  V9X_I9XX_MS4_PITCH_SHIFT) |
                                 V9X_I9XX_MS4_MAX_LOD(map_max_lod))) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                            index + 4ul);
                        }
                        /*
                         * And the declared range must hold that map.
                         *
                         * Done only for a SCENE, where both operands are
                         * constants and the product is folded. A runtime
                         * stream's operands are variables, and a 32-bit
                         * multiply here calls __U4M in the default CODE
                         * segment, which a near call from I9XXCODE cannot
                         * reach - E2052 at link time. The runtime footprint is
                         * computed instead in v9x_d3d_i9xx.c, in 32-bit code
                         * where the multiply is free and overflow-checked, and
                         * refused there before this decoder runs.
                         */
                        if (limits->kind != V9X_I9XX_SCENE_RUNTIME &&
                            texture_bytes <
                                (v9x_u32)(V9X_I9XX_TEXTURE_HEIGHT *
                                          V9X_I9XX_TEXTURE_PITCH)) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE,
                                            index + 2ul);
                        }
                    }
                    saw_map_state = V9X_TRUE;
                } else {
                    /*
                     * SS2, SS3 and SS4, each required to be the value the
                     * audit licensed.
                     *
                     * SS3 carries the MAP INDEX, and sampler n and map n are
                     * not implicitly paired - both reference emitters write
                     * the index. A sampler pointed at map 1, which this stream
                     * never declares, reads whatever map 1 held from an
                     * earlier client: a well-formed packet, one unit enabled,
                     * MAP_STATE's own address correct, and a fetch from
                     * somewhere nobody chose.
                     *
                     * SS2 is the filter and SS4 the border colour. Neither can
                     * read outside the map, but a sampler this build never
                     * configured is state from somewhere else, and a texel
                     * fetched under a filter nobody set would answer the
                     * addressing question wrongly and look like an answer.
                     */
                    {
                        /*
                         * The audited words for a scene; for a runtime
                         * stream, the words the engine declared - wrap
                         * and bilinear are each one field, and the decoder
                         * checks the engine emitted what it said rather
                         * than a third thing. A scene's limits leave both
                         * zero, so a generated stream is pinned to clamp
                         * and nearest as before.
                         */
                        v9x_u32 ss2 = V9X_I9XX_SS2_NEAREST_NO_MIP;
                        v9x_u32 mode = V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE;

#if V9X_I9XX_TWO_UNITS
                        if (v9x_i9xx_decode_dx9_sampler(limits, 0ul) != 0) {
                            /* DirectX 9's form, held whole as the two-unit
                             * and shader entries are. */
                            if (v9x_i9xx_decode_sampler_entry(
                                    stream + index + 2ul,
                                    limits->texture_min_linear,
                                    limits->texture_mag_linear,
                                    limits->texture_mip_filter,
                                    limits->texture_wrap, 0ul,
                                    v9x_i9xx_decode_dx9_sampler(
                                        limits, 0ul)) == V9X_FALSE) {
                                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                                index + 2ul);
                            }
                            saw_sampler_state = V9X_TRUE;
                            index += payload + 1ul;
                            continue;
                        }
#endif
                        if (limits->kind == V9X_I9XX_SCENE_RUNTIME) {
                            /* And the mip filter, from the same macro the
                             * builder ORs in; an undefined one is refused. */
                            if (!V9X_I9XX_MIPFILTER_KNOWN(
                                    limits->texture_mip_filter)) {
                                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                                index + 2ul);
                            }
                            ss2 = v9x_i9xx_sampler_filter_word(
                                      limits->texture_min_linear,
                                      limits->texture_mag_linear) |
                                  V9X_I9XX_SS2_MIP(
                                      limits->texture_mip_filter);
                            /* Clamp, wrap or mirror, translated by the same
                             * macro the builder uses; an undefined request
                             * is itself a refusal. */
                            if (!V9X_I9XX_ADDRESS_KNOWN(
                                    limits->texture_wrap)) {
                                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                                index + 3ul);
                            }
                            mode = V9X_I9XX_ADDRESS_TEXCOORDMODE(
                                limits->texture_wrap);
                        }
                        if (stream[index + 2ul] != ss2) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                            index + 2ul);
                        }
                        if (stream[index + 3ul] !=
                                (V9X_I9XX_SS3_NORMALIZED_COORDS |
                                 (mode << V9X_I9XX_SS3_TCX_SHIFT) |
                                 (mode << V9X_I9XX_SS3_TCY_SHIFT) |
                                 (mode << V9X_I9XX_SS3_TCZ_SHIFT) |
                                 (0ul << V9X_I9XX_SS3_MAP_INDEX_SHIFT))) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE,
                                            index + 3ul);
                        }
                    }
                    if (stream[index + 4ul] != V9X_I9XX_SS4_BORDER_COLOR) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index + 4ul);
                    }
                    saw_sampler_state = V9X_TRUE;
                }
                index += payload + 1ul;
            }

        } else if ((command & 0xffff0000ul) ==
                       V9X_I9XX_3DSTATE_LOAD_STATE_IMM1) {
            v9x_u32 payload = (command & 0x0000000ful) + 1ul;
            v9x_u32 s4;
            if (dword_count - index < payload + 1ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
#if V9X_I9XX_TWO_UNITS
            /*
             * S0 and S1, the vertex buffer (i9xx_vbuf.h): only as declared,
             * once, and with the pitch this stream's own vertex has. Equality
             * leaves S0's invalidate-disable bit no way through.
             */
            if (command == (V9X_I9XX_3DSTATE_LOAD_STATE_IMM1 |
                            V9X_I9XX_I1_LOAD_S0 | V9X_I9XX_I1_LOAD_S1 |
                            1ul)) {
                v9x_u32 pitch = V9X_I9XX_DECODE_STRIDE(textured, limits) +
                                fog_dwords;

                if (limits->vertex_count == 0ul ||
                    saw_vertex_buffer != V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_INDIRECT_FORBIDDEN, index);
                }
                if (stream[index + 1ul] != limits->vertex_base ||
                    limits->vertex_count * pitch * 4ul >
                        limits->vertex_bytes) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, index + 1ul);
                }
                if (stream[index + 2ul] !=
                        ((pitch << V9X_I9XX_S1_WIDTH_SHIFT) |
                         (pitch << V9X_I9XX_S1_PITCH_SHIFT))) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_FORMAT, index + 2ul);
                }
                saw_vertex_buffer = V9X_TRUE;
                index += payload + 1ul;
                continue;
            }
#endif
#if V9X_I9XX_TWO_UNITS
            /* S7 alone, the depth offset's constant, as declared. */
            if (command == V9X_I9XX_LOAD_S7_DWORD) {
                if (limits->dx9 == 0 || limits->dx9->offset_set == 0ul ||
                    stream[index + 1ul] != limits->dx9->offset_constant) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_DEPTH_FORBIDDEN, index);
                }
                saw_offset_constant = V9X_TRUE;
                index += 2ul;
                continue;
            }
#endif
            /* Phase 5 loads exactly S2..S6 in one packet; any other selection
             * is a stream this decoder was not written for. */
            if (command != (V9X_I9XX_3DSTATE_LOAD_STATE_IMM1 |
                            V9X_I9XX_I1_LOAD_S2 | V9X_I9XX_I1_LOAD_S3 |
                            V9X_I9XX_I1_LOAD_S4 | V9X_I9XX_I1_LOAD_S5 |
                            V9X_I9XX_I1_LOAD_S6 | 4ul)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_LENGTH, index);
            }
            /*
             * S2 says which coordinate sets the vertex carries, and it must
             * match the mode exactly in BOTH directions.
             *
             * An untextured stream declaring a coordinate set would make the
             * hardware read a seventh and eighth dword from a five-dword
             * vertex; a textured one declaring none would leave the sampler
             * reading coordinate zero at every fragment, which draws a single
             * flat texel over the whole triangle and looks like a plausible
             * picture.
             */
            if (stream[index + 1ul] != V9X_I9XX_DECODE_S2(textured, limits)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_FORBIDDEN, index + 1ul);
            }
            /*
             * S3, by equality with what the limits declare, which until
             * 2026-09-25 nothing checked at all: any S3 passed. It carries
             * PERSPECTIVE_DISABLE beside the wrap bits, and a stream that set
             * it would draw every texture affine with nothing saying why.
             *
             * Zero for every scene and every untextured stream; for a
             * textured runtime stream, the wrap-shortest bits of set 0 for
             * exactly the axes the engine asked for. An undefined request
             * bit in the limits is itself a refusal.
             */
            {
                v9x_u32 cylinder = limits->texture_cylinder;
                v9x_u32 s3 = 0ul;

                if ((cylinder & ~(V9X_I9XX_CYLINDER_U |
                                  V9X_I9XX_CYLINDER_V)) != 0ul ||
                    (cylinder != 0ul &&
                     (textured == V9X_FALSE ||
                      limits->kind != V9X_I9XX_SCENE_RUNTIME))) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index + 2ul);
                }
                if ((cylinder & V9X_I9XX_CYLINDER_U) != 0ul) {
                    s3 |= V9X_I9XX_S3_WRAP_SHORTEST_TCX0;
                }
                if ((cylinder & V9X_I9XX_CYLINDER_V) != 0ul) {
                    s3 |= V9X_I9XX_S3_WRAP_SHORTEST_TCY0;
                }
                if (stream[index + 2ul] != s3) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index + 2ul);
                }
            }
            s4 = stream[index + 3ul];
            if (s4 != (V9X_I9XX_S4_POINT_WIDTH_ONE |
                       V9X_I9XX_S4_LINE_WIDTH_ONE |
                       V9X_I9XX_DECODE_CULL(limits) |
                       V9X_I9XX_S4_VFMT_XYZW |
                       V9X_I9XX_S4_VFMT_COLOR |
                       (V9X_I9XX_DECODE_SPECULAR(fog_dwords)
                            ? V9X_I9XX_S4_VFMT_SPEC_FOG : 0ul))) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_FORMAT, index + 3ul);
            }
#if V9X_I9XX_TWO_UNITS
            /* S5 in the flat decoder: zero, or for an ARGB8888 target the
             * alpha writes disabled, so the X byte is never written -
             * unless the target keeps its alpha (A8R8G8B8, target_alpha),
             * where they stay on; with exactly the declared stencil fields,
             * DirectX 9 write disables and depth offset beside either. The
             * 16-bit decoder has never checked S5. */
            if (stream[index + 4ul] !=
                    (((limits->target_format & V9X_I9XX_COLR_BUF_MASK) ==
                              V9X_I9XX_COLR_BUF_ARGB8888 &&
                      limits->target_alpha == 0ul
                          ? V9X_I9XX_S5_WRITEDISABLE_ALPHA
                          : V9X_I9XX_S5_PHASE5) |
                     limits->stencil_s5 |
                     (limits->dx9 != 0
                          ? limits->dx9->write_disable |
                                (limits->dx9->offset_set != 0ul
                                     ? V9X_I9XX_S5_DEPTH_OFFSET_ENABLE
                                     : 0ul)
                          : 0ul))) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_FORMAT, index + 4ul);
            }
#endif
            /*
             * S6, pinned to the kind rather than merely screened for
             * forbidden bits.
             *
             * An undepthed stream must have both enables clear, as before. A
             * depth stream must have the test enable AND the LESS function,
             * and the write enable exactly when it is the writing kind -
             * equality, not a mask, because a stream that enabled writes in
             * the testing scene would modify the depth buffer unasked and the
             * next scene's clear would erase the evidence.
             */
            {
                v9x_u32 want_s6 = V9X_I9XX_S6_PHASE5;

                if (limits->kind == V9X_I9XX_SCENE_ALPHA_TEST) {
                    want_s6 |= V9X_I9XX_S6_ALPHA_TEST_ENABLE |
                               (V9X_I9XX_COMPAREFUNC_GREATER <<
                                    V9X_I9XX_S6_ALPHA_FUNC_SHIFT) |
                               (V9X_I9XX_ALPHA_REF <<
                                    V9X_I9XX_S6_ALPHA_REF_SHIFT);
                }
                /* A runtime stream's alpha test is the one its engine
                 * declared, field for field; a scene declares none. */
                if (limits->alpha_test != 0ul &&
                    (limits->kind != V9X_I9XX_SCENE_RUNTIME ||
                     (limits->alpha_test &
                      ~V9X_I9XX_S6_ALPHA_TEST_MASK) != 0ul ||
                     (limits->alpha_test &
                      V9X_I9XX_S6_ALPHA_TEST_ENABLE) == 0ul)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_DEPTH_FORBIDDEN, index + 5ul);
                }
                want_s6 |= limits->alpha_test;
                /* A runtime stream whose engine declared a factor pair:
                 * the declared codes, each one of the four, same equality. */
                if (limits->kind == V9X_I9XX_SCENE_RUNTIME &&
                    limits->blend_src != 0ul) {
                    if (v9x_i9xx_blend_factor_known(limits->blend_src) ==
                            V9X_FALSE ||
                        v9x_i9xx_blend_factor_known(limits->blend_dst) ==
                            V9X_FALSE) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_DEPTH_FORBIDDEN,
                                        index + 5ul);
                    }
                    want_s6 |= V9X_I9XX_S6_BLEND_ENABLE |
                               (V9X_I9XX_BLENDFUNC_ADD <<
                                    V9X_I9XX_S6_BLEND_FUNC_SHIFT) |
                               (limits->blend_src <<
                                    V9X_I9XX_S6_SRC_FACTOR_SHIFT) |
                               (limits->blend_dst <<
                                    V9X_I9XX_S6_DST_FACTOR_SHIFT);
#if V9X_I9XX_TWO_UNITS
                    if (limits->dx9 != 0) {
                        want_s6 |= limits->dx9->blend_func <<
                                   V9X_I9XX_S6_BLEND_FUNC_SHIFT;
                    }
#endif
                }
                if (limits->kind == V9X_I9XX_SCENE_BLEND) {
                    want_s6 |= V9X_I9XX_S6_BLEND_ENABLE |
                               (V9X_I9XX_BLENDFUNC_ADD <<
                                    V9X_I9XX_S6_BLEND_FUNC_SHIFT) |
                               (V9X_I9XX_BLENDFACT_SRC_ALPHA <<
                                    V9X_I9XX_S6_SRC_FACTOR_SHIFT) |
                               (V9X_I9XX_BLENDFACT_INV_SRC_ALPHA <<
                                    V9X_I9XX_S6_DST_FACTOR_SHIFT);
                }
                if (depthed != V9X_FALSE) {
                    /*
                     * A generated scene is pinned to the comparison its
                     * artefacts were audited with; a runtime stream carries
                     * the application's, which the engine declares here.
                     */
                    want_s6 |= V9X_I9XX_S6_DEPTH_TEST_ENABLE |
                               ((limits->kind == V9X_I9XX_SCENE_RUNTIME
                                     ? (limits->depth_compare & 7ul)
                                     : V9X_I9XX_COMPAREFUNC_LESS) <<
                                    V9X_I9XX_S6_DEPTH_FUNC_SHIFT);
                    /*
                     * Whether writes are enabled: the scene's kind, or for a
                     * runtime stream the caller's declaration, because an
                     * application sets ZWRITEENABLE per draw and there is no
                     * kind to read it from. Still an equality - a stream that
                     * enabled writes the engine did not intend would modify
                     * the application's depth buffer unasked.
                     */
                    if (limits->kind == V9X_I9XX_SCENE_RUNTIME
                            ? (limits->depth_writes != 0ul)
                            : (v9x_i9xx_scene_kind_depth_writes(limits->kind) !=
                                   V9X_FALSE)) {
                        want_s6 |= V9X_I9XX_S6_DEPTH_WRITE_ENABLE;
                    }
                }
                if (stream[index + 5ul] != want_s6) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_DEPTH_FORBIDDEN, index + 5ul);
                }
            }
            index += payload + 1ul;

        } else if ((command & 0xffff0000ul) ==
                       V9X_I9XX_3DSTATE_PIXEL_SHADER) {
            v9x_u32 payload = (command & 0x0000fffful) + 1ul;
            if (dword_count - index < payload + 1ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            /*
             * Each program is a constant, and only the one this mode's
             * program actually is may appear. Lengths rather than contents,
             * as before - but the two differ, so a textured stream carrying
             * the untextured program is caught here, and that program would
             * write the interpolated vertex colour and never sample at all.
             */
#if V9X_I9XX_TWO_UNITS
            if (shader != 0) {
                v9x_u32 bad;

                /* Its constants loaded first, and once. */
                if (shader->constants != 0ul &&
                    saw_fog_constants == V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
                }
                if (saw_shader != V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index);
                }
                bad = v9x_i9xx_decode_shader_program(stream + index + 1ul,
                                                     payload, shader);
                if (bad != payload) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index + 1ul + bad);
                }
                saw_shader = V9X_TRUE;
                index += payload + 1ul;
                continue;
            }
            if (unit1 != 0) {
                v9x_u32 bad;

                /* Its constants loaded first, as the fog programs' C0. */
                if (unit1->constants_mask != 0ul &&
                    saw_fog_constants == V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
                }
                bad = v9x_i9xx_decode_two_unit_program(
                    stream + index + 1ul, payload, fog_dwords,
                    unit1->constants_mask);
                if (bad != payload) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index + 1ul + bad);
                }
                saw_shader = V9X_TRUE;
                index += payload + 1ul;
                continue;
            }
#endif
            {
                v9x_u32 want;

                if (fog_dwords != 0ul) {
                    /* The fog form of the declared program, by length, and
                     * only after its C0 has been loaded: a fog program
                     * reading a constant nobody set blends toward black. */
                    if (saw_fog_constants == V9X_FALSE) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
                    }
                    want = v9x_i9xx_fog_program_extent(
                               textured != V9X_FALSE
                                   ? limits->texture_program
                                   : V9X_I9XX_FOGPROG_UNTEXTURED) - 1ul;
#if V9X_I9XX_TWO_UNITS
                    /* The specular form, one instruction longer; the
                     * 16-bit driver never emits it. */
                    if ((limits->fog & V9X_I9XX_FOG_SPECULAR) != 0ul) {
                        want += 3ul;
                    }
#endif
                } else if (limits->kind == V9X_I9XX_SCENE_RUNTIME &&
                    textured != V9X_FALSE) {
                    /* The program the engine declared, by length: zero is
                     * the original modulate, the two alpha-keeping forms are
                     * three dwords longer; an unknown declaration has extent
                     * zero and matches nothing. */
                    want = v9x_i9xx_texture_program_extent(
                               limits->texture_program) - 1ul;
                } else if (limits->kind == V9X_I9XX_SCENE_MODULATED) {
                    /*
                     * A runtime textured draw MODULATES: the texel by the
                     * interpolated vertex colour, which is what
                     * D3DTBLEND_MODULATE means and the only texture blend
                     * this engine publishes. The sampling program below
                     * writes the texel alone and is scene 1's, which measured
                     * addressing rather than blending - a runtime draw
                     * carrying it would ignore the vertex colour and look
                     * like a lighting bug.
                     */
                    want = v9x_i9xx_modulate_program_extent() - 1ul;
                } else if (textured != V9X_FALSE) {
                    want = v9x_i9xx_sampling_program_extent() - 1ul;
                } else {
                    want = v9x_i9xx_fragment_program_extent() - 1ul;
                }
                if (payload != want) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index);
                }
            }
            saw_shader = V9X_TRUE;
            index += payload + 1ul;

        } else if ((command & 0xffff0000ul) ==
                       V9X_I9XX_3DSTATE_PS_CONSTANTS) {
            /*
             * The fog colour: exactly C0, exactly once, in a fog stream, each
             * component a float in [0, 1] - by bit pattern, since positive
             * IEEE-754 magnitudes order as integers and anything above
             * 0x3f800000 is greater than one, infinite, a NaN or negative.
             */
#if V9X_I9XX_TWO_UNITS
            if (shader != 0) {
                /* C0 to constants - 1, once, before the program; the
                 * values are colours, bump terms and the fog colour, and
                 * name nothing. */
                v9x_u32 count = shader->constants;

                if (count == 0ul || saw_fog_constants != V9X_FALSE ||
                    saw_shader != V9X_FALSE ||
                    command != (V9X_I9XX_3DSTATE_PS_CONSTANTS |
                                (count * 4ul))) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index);
                }
                if (dword_count - index < 2ul + count * 4ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
                }
                if (stream[index + 1ul] !=
                        (count == 32ul ? 0xfffffffful : (1ul << count) - 1ul)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index + 1ul);
                }
                saw_fog_constants = V9X_TRUE;
                index += 2ul + count * 4ul;
                continue;
            }
            if (unit1 != 0) {
                /* Exactly the registers the program reads, once, each
                 * component in [0, 1]; C0 is the fog colour exactly when
                 * the stream fogs. */
                v9x_u32 mask = unit1->constants_mask;
                v9x_u32 count = 0ul;
                v9x_u32 reg;

                for (reg = 0ul; reg < 3ul; ++reg) {
                    if ((mask & (1ul << reg)) != 0ul) {
                        ++count;
                    }
                }
                if (mask == 0ul || (mask & ~7ul) != 0ul ||
                    ((mask & 1ul) != 0ul) != (fog_dwords != 0ul) ||
                    saw_fog_constants != V9X_FALSE ||
                    command != (V9X_I9XX_3DSTATE_PS_CONSTANTS |
                                (count * 4ul))) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index);
                }
                if (dword_count - index < 2ul + count * 4ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
                }
                if (stream[index + 1ul] != mask) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index + 1ul);
                }
                for (reg = 0ul; reg < count * 4ul; ++reg) {
                    if (stream[index + 2ul + reg] > 0x3f800000ul) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER,
                                        index + 2ul + reg);
                    }
                }
                saw_fog_constants = V9X_TRUE;
                index += 2ul + count * 4ul;
                continue;
            }
#endif
            if (fog_dwords == 0ul || saw_fog_constants != V9X_FALSE ||
                command != (V9X_I9XX_3DSTATE_PS_CONSTANTS |
                            (V9X_I9XX_FOG_CONSTANTS_DWORDS - 2ul))) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index);
            }
            if (dword_count - index < V9X_I9XX_FOG_CONSTANTS_DWORDS) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            if (stream[index + 1ul] != 1ul ||
                stream[index + 2ul] > 0x3f800000ul ||
                stream[index + 3ul] > 0x3f800000ul ||
                stream[index + 4ul] > 0x3f800000ul ||
                stream[index + 5ul] > 0x3f800000ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_SHADER, index + 1ul);
            }
            saw_fog_constants = V9X_TRUE;
            index += V9X_I9XX_FOG_CONSTANTS_DWORDS;

        } else if (command == (V9X_I9XX_3DSTATE_AA |
                               V9X_I9XX_AA_LINE_ECAAR_WIDTH_EN |
                               V9X_I9XX_AA_LINE_ECAAR_WIDTH_1_0 |
                               V9X_I9XX_AA_LINE_REGION_WIDTH_EN |
                               V9X_I9XX_AA_LINE_REGION_WID_1_0) ||
                   command == (V9X_I9XX_3DSTATE_COORD_SET_BIND |
                               V9X_I9XX_CSB_TCB_IDENTITY) ||
                   command == V9X_I9XX_3DSTATE_DEPTH_SUBRECT_DISABLE) {
            /* Single-dword invariant packets, accepted only in the exact form
             * i9xx_3d.c emits. Audit section 8. */
            index += 1ul;

        } else if (command == V9X_I9XX_3DSTATE_DFLT_DIFFUSE ||
                   command == V9X_I9XX_3DSTATE_DFLT_SPEC ||
                   command == V9X_I9XX_3DSTATE_DFLT_Z) {
            if (dword_count - index < 2ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            /* All three defaults are set to zero, as both drivers do. A
             * non-zero default diffuse in particular would be a second,
             * competing source of colour. */
            if (stream[index + 1ul] != 0ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_LENGTH, index + 1ul);
            }
            index += 2ul;

        } else if (command == V9X_I9XX_XY_COLOR_BLT &&
                   limits->breadcrumb_offset != 0ul &&
                   dword_count - index >= V9X_I9XX_BREADCRUMB_STREAM_DWORDS &&
                   stream[index + 4ul] == limits->breadcrumb_offset) {
            /*
             * The breadcrumb: the one fill of one 32-bit pixel at the one
             * destination the limits name, any colour; directly behind an
             * MI_FLUSH, so that what it marks complete is everything drawn;
             * carrying its own MI_FLUSH and MI_NOOP, which is the suffix
             * Phase 4 measured and what lands the fill where the CPU reads;
             * the only thing after it MI_NOOP padding, so nothing is drawn
             * after the mark. A second one, or one not of this exact shape,
             * is refused. Licence is requirement: see the end. (Review R4;
             * the fill form after intel84.)
             */
            v9x_u32 tail;

            if (saw_breadcrumb != 0ul ||
                index == 0ul ||
                (stream[index - 1ul] != V9X_I9XX_MI_FLUSH &&
                 stream[index - 1ul] != V9X_I9XX_MI_FLUSH_READ) ||
                stream[index + 1ul] !=
                    (V9X_I9XX_BLT_DEPTH_32 | V9X_I9XX_BLT_ROP_PATCOPY |
                     (v9x_u32)V9X_I9XX_BREADCRUMB_PITCH) ||
                stream[index + 2ul] != 0ul ||
                stream[index + 3ul] != ((1ul << 16) | 1ul) ||
                stream[index + 6ul] != V9X_I9XX_MI_FLUSH ||
                stream[index + 7ul] != V9X_I9XX_MI_NOOP) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_BREADCRUMB, index);
            }
            for (tail = index + V9X_I9XX_BREADCRUMB_STREAM_DWORDS;
                 tail < dword_count; ++tail) {
                if (stream[tail] != V9X_I9XX_MI_NOOP) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_BREADCRUMB, tail);
                }
            }
            saw_breadcrumb = 1ul;
            index += V9X_I9XX_BREADCRUMB_STREAM_DWORDS;

        } else if (command == V9X_I9XX_XY_COLOR_BLT) {
            /*
             * The GPU filling its own render target. The CPU does not
             * write this memory at all - that is a condition of the errata
             * gate opening, because 600 KiB of CPU writes immediately
             * before the GPU reads adjacent memory is the closest thing in
             * this design to erratum 12's own description of its trigger.
             *
             * The bounds arithmetic is delegated to the Phase 4 decoder
             * rather than reimplemented: it is the same packet, and a
             * second copy of that check is a second thing to get wrong.
             * Bounded by the TARGET here, not the scratch page.
             */
            if (dword_count - index < 6ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            if (v9x_i9xx_decode_phase4_stream(stream + index, 6ul,
                                              target_offset,
                                              target_bytes) ==
                    V9X_STATUS_OK) {
                /* And it must fill with the agreed background, or "the
                 * triangle drew" stops being distinguishable from "that
                 * memory already looked like this". */
                if (stream[index + 5ul] != V9X_I9XX_FILL_DWORD) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_FORMAT, index + 5ul);
                }
                saw_fill = V9X_TRUE;
            } else if (textured != V9X_FALSE &&
                       v9x_i9xx_decode_phase4_stream(stream + index, 6ul,
                                                     texture_offset,
                                                     texture_bytes) ==
                           V9X_STATUS_OK) {
                /*
                 * A quadrant paint, bounded by the texture range so a quadrant
                 * whose address arithmetic went wrong is refused here rather
                 * than overwriting a page that is not ours.
                 *
                 * And the four of them must TILE the texture, for the same
                 * reason the depth clear must cover its buffer: a paint that
                 * covered one quadrant would leave three holding whatever the
                 * page held, and under a nearest filter that is a picture -
                 * just not one of this build's making. Each is required to be
                 * one of the four expected rectangles, and the completeness
                 * check below requires all four.
                 *
                 * No colour check: the four quadrant colours are the
                 * experiment's variable, and a decoder asserting them would be
                 * asserting the answer.
                 */
                if (stream[index + 1ul] !=
                        (V9X_I9XX_BLT_DEPTH_32 | V9X_I9XX_BLT_ROP_PATCOPY |
                         V9X_I9XX_TEXTURE_PITCH)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_PITCH, index + 1ul);
                }
                if (stream[index + 3ul] !=
                        ((V9X_I9XX_TEXTURE_BLOCK << 16) |
                         (V9X_I9XX_TEXTURE_BLOCK / 2ul))) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index + 3ul);
                }
                {
                    v9x_u32 quadrant;
                    v9x_u16 known = V9X_FALSE;

                    for (quadrant = 0ul; quadrant < 4ul; ++quadrant) {
                        if (stream[index + 4ul] ==
                                texture_offset +
                                v9x_i9xx_decode_quadrant_offset(quadrant)) {
                            /* Each exactly once: two paints of one quadrant
                             * satisfy a count and leave another unpainted. */
                            if ((painted & (1ul << quadrant)) != 0ul) {
                                V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE,
                                                index + 4ul);
                            }
                            painted |= (1ul << quadrant);
                            known = V9X_TRUE;
                        }
                    }
                    if (known == V9X_FALSE) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index + 4ul);
                    }
                }
                saw_texture_paint = V9X_TRUE;
            } else if (depthed != V9X_FALSE &&
                       v9x_i9xx_decode_phase4_stream(stream + index, 6ul,
                                                     depth_offset,
                                                     depth_bytes) ==
                           V9X_STATUS_OK) {
                /*
                 * The depth CLEAR. It must clear to FAR, and it must clear the
                 * WHOLE buffer.
                 *
                 * Being inside the depth range is not enough, which is what
                 * this checked until 2026-09-16: a one-row blit is inside the
                 * range, carries the right value and sits before the draw, and
                 * leaves 255 of the 256 rows holding whatever the previous
                 * scene left. The triangles then test against memory nobody
                 * cleared - the exact condition the clear exists to remove,
                 * reached through a clear that is present and correct.
                 *
                 * So the rectangle, the pitch and the destination are each
                 * required to be the whole buffer rather than merely to fit
                 * in it. Exact rather than "at least", because a blit larger
                 * than the buffer would not fit and one at a different pitch
                 * walks a different grid over the same bytes.
                 */
                if (stream[index + 5ul] != V9X_I9XX_DEPTH_CLEAR_DWORD) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_FORMAT, index + 5ul);
                }
                if (stream[index + 1ul] !=
                        (V9X_I9XX_BLT_DEPTH_32 | V9X_I9XX_BLT_ROP_PATCOPY |
                         V9X_I9XX_DEPTH_PITCH)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_PITCH, index + 1ul);
                }
                /* The width counts DWORDS and the buffer is 16-bit, so a full
                 * row is the pitch over four. */
                if (stream[index + 3ul] !=
                        ((V9X_I9XX_DEPTH_HEIGHT << 16) |
                         (V9X_I9XX_DEPTH_PITCH / 4ul))) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index + 3ul);
                }
                if (stream[index + 4ul] != depth_offset) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index + 4ul);
                }
                saw_depth_clear = V9X_TRUE;
            } else {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TARGET_RANGE, index);
            }
            /*
             * The texture and the depth buffer are both painted by the GPU for
             * the same reason the target is: a CPU upload through the aperture
             * is the access the errata gate was opened on condition of
             * avoiding. So these blits are part of every textured or depth
             * stream, and the allowlist has to name them.
             */
            index += 6ul;

        } else if (command == V9X_I9XX_IAB_DISABLE_DWORD) {
            /*
             * The independent-alpha-blend DISABLE, and only that exact dword.
             *
             * Accepted in a blend stream and refused in every other, on the
             * same terms as the texture packets: a stream that carries it
             * without enabling blending is a stream doing something nobody
             * asked for, and one that enables blending without it leaves the
             * alpha channel blended by whatever the engine last had.
             *
             * The whole dword is compared rather than the opcode, because the
             * MODIFY bits are what make it a disable. A packet with only
             * IAB_MODIFY_ENABLE set would leave the factors untouched and
             * would pass an opcode check.
             */
            if (limits->kind != V9X_I9XX_SCENE_BLEND &&
                !(limits->kind == V9X_I9XX_SCENE_RUNTIME &&
                  limits->blend_src != 0ul)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index);
            }
            saw_iab_disable = V9X_TRUE;
            index += 1ul;

        } else if ((command & 0xff000000ul) == V9X_I9XX_3DSTATE_IAB) {
            /* Any OTHER form of the packet, including one that enables it. */
            V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index);

#if V9X_I9XX_TWO_UNITS
        } else if (command == V9X_I9XX_3DSTATE_STIPPLE) {
            /*
             * Polygon stipple, accepted only OFF and only in a runtime
             * stream: the HAL opens every batch with it so that no draw
             * inherits a stipple left in the engine (GitHub issue 7). ST1
             * zero is the disable with an empty pattern, the value both
             * reference drivers send; an enabled stipple would mask pixels
             * nobody asked to mask. HAL only, like the two-unit packets:
             * the 16-bit driver never emits it and its I9XXCODE has no
             * room for a case it would never take.
             */
            if (limits->kind != V9X_I9XX_SCENE_RUNTIME) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index);
            }
            if (dword_count - index < 2ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            if (stream[index + 1ul] != V9X_I9XX_STIPPLE_OFF) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_LENGTH, index + 1ul);
            }
            index += 2ul;

        } else if ((command & 0xff000000ul) == V9X_I9XX_3DSTATE_MODES_4) {
            /*
             * The stencil masks (docs\plans\stencil-buffers.md), only as
             * declared and only the exact dword: the same opcode with the
             * logic-op enable would change every colour write.
             */
            if (limits->stencil_modes4 == 0ul ||
                command != limits->stencil_modes4) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index);
            }
            saw_stencil_modes4 = V9X_TRUE;
            index += 1ul;

        } else if ((command & 0xff000000ul) ==
                   (V9X_I9XX_BACKFACE_STENCIL_OFF & 0xff000000ul)) {
            /* Two-sided stencil off, with its modify enable, beside a
             * declared stencil state; any other form would set back-face
             * operations nothing asked for. */
            if (limits->stencil_modes4 == 0ul ||
                command != V9X_I9XX_BACKFACE_STENCIL_OFF) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index);
            }
            saw_stencil_backface = V9X_TRUE;
            index += 1ul;

        } else if (command == V9X_I9XX_3DSTATE_CONST_BLEND ||
                   command == V9X_I9XX_3DSTATE_DEPTH_SCALE) {
            /* The constant blend colour and the depth offset's slope
             * factor (i9xx_dx9.h), only as declared. */
            int colour = command == V9X_I9XX_3DSTATE_CONST_BLEND;

            if (dword_count - index < 2ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            if (limits->dx9 == 0 ||
                (colour ? limits->dx9->blend_colour_set
                        : limits->dx9->offset_set) == 0ul ||
                stream[index + 1ul] != (colour ? limits->dx9->blend_colour
                                               : limits->dx9->offset_scale)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TEXTURE_STATE, index);
            }
            if (colour) {
                saw_blend_colour = V9X_TRUE;
            } else {
                saw_offset_scale = V9X_TRUE;
            }
            index += 2ul;
#endif

        } else if (command == V9X_I9XX_MI_NOOP ||
                   command == V9X_I9XX_MI_FLUSH ||
                   command == V9X_I9XX_MI_FLUSH_READ) {
            /* Only these two forms of the flush; every other option bit
             * (inhibit render-cache write, scene count, end scene) is
             * refused as before. */
            index += 1ul;

        } else if ((command & 0xff000000ul) ==
                       V9X_I9XX_3DPRIMITIVE_INLINE) {
            v9x_u32 payload = (command & 0x0003fffful) + 1ul;
            v9x_u32 vertex;
            v9x_u32 base;
            v9x_u32 stride;
            v9x_u32 vertices;
            if (V9X_I9XX_DECODE_WRONG_FORM(command, limits)) {
                /* Bit 23 set is the indirect form, which fetches vertices
                 * from a buffer: only a stream declaring one may, and that
                 * stream may do nothing else. */
                V9X_I9XX_REJECT(V9X_I9XX_P5_INDIRECT_FORBIDDEN, index);
            }
            if (((command >> 18) & 0x1ful) != V9X_I9XX_PRIM3D_TRILIST) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_OPCODE, index);
            }
            /*
             * The buffers this draw reads must already have been PREPARED.
             *
             * Checked here rather than at the end of the stream, and the
             * difference is not pedantic: a depth clear after the draw erases
             * the result it was meant to make meaningful, and a texture paint
             * after the draw samples whatever the page held from the last
             * boot. Both are present, complete, correctly addressed and
             * useless, and an end-of-stream presence check accepts both.
             *
             * The fill is already required this way for the same reason - it
             * is what makes "the triangle drew" distinguishable from "that
             * memory already looked like this".
             */
            /*
             * A scene must have FILLED before it draws, or "the triangle
             * drew" is indistinguishable from "that memory already looked
             * like this". A runtime stream must not: the surface belongs to
             * the application, which decides when it is cleared, and a driver
             * that filled it every draw would erase the frame it is drawing.
             */
            if (limits->kind != V9X_I9XX_SCENE_RUNTIME &&
                saw_fill == V9X_FALSE) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
            }
            /*
             * A SCENE must have painted its texture and cleared its depth
             * buffer before it draws, for the same reason it must have filled
             * the target: otherwise the result depends on what that memory
             * already held.
             *
             * A RUNTIME stream must not do either. Both surfaces belong to the
             * application - it uploads its own texels and clears its own depth
             * buffer when it decides to - and a driver that painted over a
             * texture or cleared a depth buffer on every draw would destroy
             * the frame it was asked to render.
             *
             * The depth BUF_INFO is still required in both, because that is
             * not a precondition about memory contents: it is the binding,
             * and a depth-enabled stream without it tests against whatever
             * buffer the engine last had.
             */
            if (limits->kind != V9X_I9XX_SCENE_RUNTIME) {
                if (textured != V9X_FALSE &&
                    (saw_texture_paint == V9X_FALSE || painted != 0x0ful)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
                }
                if (depthed != V9X_FALSE && saw_depth_clear == V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
                }
            }
            if (depthed != V9X_FALSE && saw_depth_buf_info == V9X_FALSE) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
            }
            /* A blend draw without the IAB disable would blend the alpha
             * channel with factors nobody set. */
            if ((limits->kind == V9X_I9XX_SCENE_BLEND ||
                 (limits->kind == V9X_I9XX_SCENE_RUNTIME &&
                  limits->blend_src != 0ul)) &&
                saw_iab_disable == V9X_FALSE) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
            }
#if V9X_I9XX_TWO_UNITS
            /* A stencil draw without its masks or the two-sided disable
             * would test and write with whatever the engine last held. */
            if (limits->stencil_s5 != 0ul &&
                (saw_stencil_modes4 == V9X_FALSE ||
                 saw_stencil_backface == V9X_FALSE)) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
            }
            /* The same for a constant colour or a depth offset. */
            if (limits->dx9 != 0 &&
                ((limits->dx9->blend_colour_set != 0ul &&
                  saw_blend_colour == V9X_FALSE) ||
                 (limits->dx9->offset_set != 0ul &&
                  (saw_offset_scale == V9X_FALSE ||
                   saw_offset_constant == V9X_FALSE)))) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
            }
#endif
            /*
             * The stride follows the mode, and so does the payload. A textured
             * vertex is seven dwords, not five: the same three vertices make a
             * 21-dword payload rather than 15, and a stream whose S2 declares
             * a coordinate set while its vertices are five dwords long would
             * have the hardware read two dwords of the NEXT vertex as this
             * one's coordinates.
             */
            stride = V9X_I9XX_DECODE_STRIDE(textured, limits) + fog_dwords;
#if V9X_I9XX_TWO_UNITS
            if (limits->vertex_count != 0ul) {
                /*
                 * Vertices from the buffer. Its load came first, or the chip
                 * would read wherever S0 last pointed; the count is whole
                 * triangles; and every vertex named is one the buffer has.
                 * Where those vertices are is the copy's to check
                 * (v9x_i9xx_copy_vertices): they are not in the stream.
                 */
                v9x_u32 form = command & 0xffff0000ul;
                v9x_u32 count = command & 0x0000fffful;
                v9x_u32 last = limits->vertex_count;

                if (saw_vertex_buffer == V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, index);
                }
                if (count == 0ul || count > V9X_I9XX_VBUF_COUNT_MAX ||
                    count % V9X_I9XX_VERTEX_COUNT != 0ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_COUNT, index);
                }
                if (form == (V9X_I9XX_3DPRIMITIVE_INLINE |
                             V9X_I9XX_PRIM3D_INDIRECT)) {
                    if (dword_count - index < 2ul) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
                    }
                    if (count > last ||
                        stream[index + 1ul] > last - count) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE,
                                        index + 1ul);
                    }
                    index += 2ul;
                } else if (form == (V9X_I9XX_3DPRIMITIVE_INLINE |
                                    V9X_I9XX_PRIM3D_INDIRECT |
                                    V9X_I9XX_PRIM3D_ELTS)) {
                    v9x_u32 end = index + 1ul + (count + 1ul) / 2ul;

                    if (dword_count - index < end - index) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
                    }
                    for (++index; index < end; ++index) {
                        if ((stream[index] & 0x0000fffful) >= last ||
                            (stream[index] >> 16) >= last) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE,
                                            index);
                        }
                    }
                    /* An odd count's last high half names nothing. */
                    if ((count & 1ul) != 0ul &&
                        (stream[end - 1ul] >> 16) != 0ul) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_COUNT, end - 1ul);
                    }
                } else {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_OPCODE, index);
                }
                saw_primitive = V9X_TRUE;
                continue;
            }
#endif
            /*
             * Vertices: three per triangle, and a depth scene draws three
             * triangles where every other kind draws one. Bounded by the
             * scene table's own maximum rather than fixed at three.
             */
            if (limits->kind == V9X_I9XX_SCENE_RUNTIME) {
                /*
                 * The count comes from the PAYLOAD, because nobody knows it in
                 * advance. Derived by division rather than trusted: a payload
                 * that is not a whole number of vertices is a stream whose
                 * last vertex is short, and the loop below would read past
                 * what was submitted.
                 */
                /*
                 * SIXTEEN-BIT arithmetic, and not as an optimisation.
                 *
                 * A 32-bit divide here is a __U4D call into the default CODE
                 * segment, which a near call out of I9XXCODE cannot reach -
                 * the linker refuses it with E2052, which is how this was
                 * found. The same constraint the triangle run and the texture
                 * quadrants already work under.
                 *
                 * The bound is what makes the narrowing safe rather than a
                 * hope: a payload that does not fit sixteen bits is refused
                 * before anything is divided, and the largest legal runtime
                 * payload is 1024 triangles of three seven-dword vertices,
                 * which is 21504.
                 */
                if (stride == 0ul || payload > 0xfffful) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_COUNT, index);
                }
                {
                    v9x_u16 payload16 = (v9x_u16)payload;
                    v9x_u16 stride16 = (v9x_u16)stride;
                    v9x_u16 count16;

                    if ((v9x_u16)(payload16 % stride16) != 0u) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_COUNT, index);
                    }
                    count16 = (v9x_u16)(payload16 / stride16);
                    if (count16 == 0u ||
                        (v9x_u16)(count16 %
                                  (v9x_u16)V9X_I9XX_VERTEX_COUNT) != 0u) {
                        /* A triangle list is three vertices at a time. */
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_COUNT, index);
                    }
                    if ((v9x_u32)(count16 /
                                  (v9x_u16)V9X_I9XX_VERTEX_COUNT) >
                            V9X_I9XX_RUNTIME_TRIANGLES_MAX) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_COUNT, index);
                    }
                    vertices = (v9x_u32)count16;
                }
            } else {
                vertices = (v9x_u32)((v9x_u16)V9X_I9XX_VERTEX_COUNT *
                                     (v9x_u16)v9x_i9xx_decode_triangles(
                                         limits->kind));
                if (payload !=
                        (v9x_u32)((v9x_u16)vertices * (v9x_u16)stride)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_COUNT, index);
                }
            }
            if (dword_count - index < payload + 1ul) {
                V9X_I9XX_REJECT(V9X_I9XX_P5_TRUNCATED, index);
            }
            /*
             * base advances by a stride rather than being computed as
             * vertex * V9X_I9XX_VERTEX_DWORDS. The stride is five, not a power
             * of two, so the multiply would be a call to Open Watcom's __U4M
             * helper - which lives in clibc.lib's _TEXT and cannot be reached
             * by a near call from this segment. The linker refuses it (E2052),
             * which is how this was found.
             */
            base = index + 1ul;
            for (vertex = 0ul; vertex < vertices; ++vertex) {
                v9x_u32 decoded = 0ul;
                /*
                 * Decode the coordinates back through the float transport and
                 * bounds-check the integers. This is the check that makes the
                 * capture's redundant "raw bits and decoded integers" pairing
                 * meaningful: if the two disagree, this refuses.
                 */
                /*
                 * A RUNTIME coordinate is a float and need not be a whole
                 * pixel - a triangle at x = 160.25 is ordinary geometry and
                 * the integer decode below refuses it outright. So the two
                 * kinds are checked differently, and neither check is the
                 * other's approximation:
                 *
                 *  - a scene's coordinates are whole pixels, and decoding
                 *    them back through the float transport is what makes the
                 *    capture's "raw bits and decoded integers" pairing mean
                 *    something. If the two disagree the transport is wrong.
                 *  - a runtime coordinate is checked as a MAGNITUDE against
                 *    the rectangle, by the same predicate the builder uses.
                 *    There is nothing to cross-check it against, because
                 *    nobody wrote it down in two forms.
                 */
                if (limits->kind == V9X_I9XX_SCENE_RUNTIME) {
                    if (V9X_I9XX_DECODE_IN_BAND(stream[base], width_bits,
                                                band_bits) == V9X_FALSE) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, base);
                    }
                } else if (v9x_i9xx_float_to_int(stream[base], &decoded) !=
                               V9X_I9XX_FLOAT_OK ||
                           decoded >= limits->target_width) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, base);
                }
                /*
                 * Y, against the DEPTH buffer's height in a depth stream and
                 * the target's otherwise.
                 *
                 * The depth buffer is 256 rows where the target is 480,
                 * because that is what the reserve had left. A vertex at
                 * y = 400 is inside the drawing rectangle and outside the
                 * depth allocation, and the hardware would address depth
                 * memory past the end of it - the first thing past the end
                 * being the guard page.
                 *
                 * The builder already refused this and the decoder did not,
                 * which is the whole point of the decoder existing: it is
                 * meant to be the second opinion, and a second opinion that
                 * only checks what the first one checks is not one.
                 */
                if (limits->kind == V9X_I9XX_SCENE_RUNTIME) {
                    if (V9X_I9XX_DECODE_IN_BAND(stream[base + 1ul],
                                                height_bits,
                                                band_bits) == V9X_FALSE) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, base + 1ul);
                    }
                } else if (v9x_i9xx_float_to_int(stream[base + 1ul],
                                                 &decoded) !=
                               V9X_I9XX_FLOAT_OK ||
                           decoded >= ((depthed != V9X_FALSE)
                                           ? V9X_I9XX_DEPTH_HEIGHT
                                           : limits->target_height)) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, base + 1ul);
                }
                /*
                 * Z. Zero in an undepthed stream - there is nothing for a
                 * depth to mean - and a fraction in [0, 1] in a depth one,
                 * where it is the whole point.
                 *
                 * The fraction is checked as a bit pattern, not decoded: the
                 * driver's float helper takes integers and cannot express a
                 * depth between the planes. What is required is that the
                 * pattern is a positive finite float no greater than 1.0f,
                 * which the ordering of IEEE-754 magnitudes makes a single
                 * comparison - anything above 0x3f800000 is either greater
                 * than one, infinite or a NaN, and a negative Z has the sign
                 * bit set and exceeds it too.
                 */
                if (depthed != V9X_FALSE ||
                    limits->kind == V9X_I9XX_SCENE_RUNTIME) {
                    if (v9x_i9xx_float_in_range(stream[base + 2ul],
                                                0x3f800000ul) == V9X_FALSE) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, base + 2ul);
                    }
                } else if (v9x_i9xx_float_to_int(stream[base + 2ul],
                                                 &decoded) !=
                               V9X_I9XX_FLOAT_OK || decoded != 0ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, base + 2ul);
                }
                /*
                 * RHW. Exactly one in a generated scene, because the tables
                 * this build emits carry one and a stream that does not is
                 * not the stream that was audited. Any legal reciprocal in a
                 * runtime stream, because that value is the application's -
                 * see v9x_i9xx_float_positive_finite for what makes one legal
                 * and why demanding 1.0f here refused real geometry.
                 *
                 * The two kinds are separated deliberately rather than
                 * relaxed together: widening the scene rule would weaken the
                 * one check that pins the diagnostic streams to their CRCs.
                 */
                if (limits->kind == V9X_I9XX_SCENE_RUNTIME) {
                    if (v9x_i9xx_float_positive_finite(stream[base + 3ul]) ==
                            V9X_FALSE) {
                        V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, base + 3ul);
                    }
                } else if (v9x_i9xx_float_to_int(stream[base + 3ul],
                                                 &decoded) !=
                               V9X_I9XX_FLOAT_OK || decoded != 1ul) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE, base + 3ul);
                }
                /* Uniform colour, which is what makes shading mode moot.
                 * The textured stream's colour is unread by the sampling
                 * program but must still be the one this build emits. */
                /* A runtime vertex's colour is the application's. Every
                 * 32-bit value is a legal colour, and asserting one would be
                 * asserting what may be drawn. */
                if (limits->kind != V9X_I9XX_SCENE_RUNTIME &&
                    v9x_i9xx_decode_vertex_color(limits->kind,
                                                 stream[base + 4ul]) ==
                        V9X_FALSE) {
                    V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_FORMAT, base + 4ul);
                }
#if V9X_I9XX_TWO_UNITS
                /* A shader vertex's sets, after both colours: any finite
                 * value, as a runtime coordinate. */
                if (shader != 0) {
                    v9x_u32 k;

                    for (k = 0ul; k < 4ul * shader->sets; ++k) {
                        if (v9x_i9xx_float_finite(
                                stream[base + V9X_I9XX_SHADER_VERTEX_DWORDS +
                                       k]) == V9X_FALSE) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE,
                                            base +
                                                V9X_I9XX_SHADER_VERTEX_DWORDS +
                                                k);
                        }
                    }
                }
#endif
                if (textured != V9X_FALSE) {
                    /*
                     * The coordinates, checked as bit patterns.
                     *
                     * Only 0, 1/2 and 1 are ever emitted - the triangle's
                     * corners in its own bounding box - and float_to_int
                     * cannot express a half, so this is the one place where
                     * an exact pattern is the check rather than a decode.
                     * Anything else is a coordinate nobody derived, and the
                     * clamp-to-edge sampler would turn it into a plausible
                     * texel instead of an error.
                     */
                    if (limits->kind == V9X_I9XX_SCENE_RUNTIME) {
                        /*
                         * An application's coordinates, so any finite value.
                         *
                         * The scene rule below - exactly 0, 1/2 or 1 - is
                         * right for a stream this build generated and wrong
                         * for one it did not: the sampler NORMALIZES, so two
                         * is the far edge of the second tile and a negative
                         * one is the tile to the left, and both are ordinary
                         * things for an application to ask for. What is still
                         * refused is an infinity or a NaN, which name no place
                         * on a texture and leave the interpolator walking a
                         * span nobody can predict.
                         */
                        /* Past the secondary colour in a fog stream. */
                        if (v9x_i9xx_float_finite(
                                stream[base + 5ul + fog_dwords]) ==
                                V9X_FALSE) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE,
                                            base + 5ul + fog_dwords);
                        }
                        if (v9x_i9xx_float_finite(
                                stream[base + 6ul + fog_dwords]) ==
                                V9X_FALSE) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE,
                                            base + 6ul + fog_dwords);
                        }
#if V9X_I9XX_TWO_UNITS
                        /* Set 1, after set 0. */
                        if (unit1 != 0 &&
                            (v9x_i9xx_float_finite(
                                 stream[base + 7ul + fog_dwords]) ==
                                 V9X_FALSE ||
                             v9x_i9xx_float_finite(
                                 stream[base + 8ul + fog_dwords]) ==
                                 V9X_FALSE)) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE,
                                            base + 7ul + fog_dwords);
                        }
#endif
                    } else {
                        if (v9x_i9xx_normalized_half(stream[base + 5ul]) ==
                                V9X_FALSE) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE,
                                            base + 5ul);
                        }
                        if (v9x_i9xx_normalized_half(stream[base + 6ul]) ==
                                V9X_FALSE) {
                            V9X_I9XX_REJECT(V9X_I9XX_P5_VERTEX_RANGE,
                                            base + 6ul);
                        }
                    }
                }
                base += stride;
            }
            saw_primitive = V9X_TRUE;
            index += payload + 1ul;

        } else {
            V9X_I9XX_REJECT(V9X_I9XX_P5_BAD_OPCODE, index);
        }
    }

    /*
     * Presence, not just absence of the forbidden. A stream missing its target
     * description would otherwise decode clean and draw into whatever the
     * engine last had configured.
     */
    if (saw_buf_info_color == V9X_FALSE || saw_dst_buf_vars == V9X_FALSE ||
        saw_draw_rect == V9X_FALSE || saw_scissor_disable == V9X_FALSE ||
        saw_indirect_disable == V9X_FALSE || saw_shader == V9X_FALSE ||
        saw_primitive == V9X_FALSE) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, dword_count);
    }
    if (limits->kind != V9X_I9XX_SCENE_RUNTIME && saw_fill == V9X_FALSE) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, dword_count);
    }
    /*
     * A textured stream must carry BOTH texture packets. S2 having declared a
     * coordinate set is not enough: without MAP_STATE the sampler reads
     * whatever map the engine last had, which is another client's memory or
     * none, and the draw would sample it without complaint.
     */
    if (textured != V9X_FALSE &&
        (saw_map_state == V9X_FALSE || saw_sampler_state == V9X_FALSE)) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, dword_count);
    }
#if V9X_I9XX_TWO_UNITS
    /* A shader sampling anything carries both packets for the same
     * reason; and its constants, when it declares any. */
    if (shader != 0 &&
        ((shader->units != 0ul &&
          (saw_map_state == V9X_FALSE || saw_sampler_state == V9X_FALSE)) ||
         (shader->constants != 0ul && saw_fog_constants == V9X_FALSE))) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, dword_count);
    }
#endif
    /*
     * And a depth stream must BIND one. Without the BUF_INFO the S6 enables
     * point the hardware at whatever depth buffer the engine last had, which
     * is another client's memory or none - and the draw would test against it
     * without complaint.
     */
    if (depthed != V9X_FALSE && saw_depth_buf_info == V9X_FALSE) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, dword_count);
    }
    /*
     * The CLEAR is a scene's obligation and not a runtime stream's, for the
     * reason given at the draw: the application owns the buffer and clears it
     * when it decides to, and a driver clearing it every draw would erase the
     * frame. The BINDING above is required in both, because that is not about
     * what the memory holds.
     */
    if (depthed != V9X_FALSE && limits->kind != V9X_I9XX_SCENE_RUNTIME &&
        saw_depth_clear == V9X_FALSE) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, dword_count);
    }
    /*
     * A textured stream must also PAINT its texture. Without the blits the
     * sampler reads a page holding whatever the last boot left, which under a
     * nearest filter is a picture - just not one of this build's making.
     */
    if (textured != V9X_FALSE && limits->kind != V9X_I9XX_SCENE_RUNTIME &&
        (saw_texture_paint == V9X_FALSE || painted != 0x0ful)) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, dword_count);
    }
    if (limits->kind == V9X_I9XX_SCENE_BLEND &&
        saw_iab_disable == V9X_FALSE) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_MISSING_PACKET, dword_count);
    }
    /* Licence is requirement: a submit that will wait for the store has to
     * have one to wait for. */
    if (limits->breadcrumb_offset != 0ul && saw_breadcrumb != 1ul) {
        V9X_I9XX_REJECT(V9X_I9XX_P5_BREADCRUMB, dword_count);
    }
    return V9X_I9XX_P5_OK;
}

#if V9X_I9XX_TWO_UNITS
v9x_u16 v9x_i9xx_decode_phase5_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    const struct v9x_i9xx_decode_limits *limits,
    v9x_u32 *rejected_index)
{
    return v9x_i9xx_decode_body(stream, dword_count, limits, 0, 0,
                                rejected_index);
}

v9x_u16 v9x_i9xx_decode_two_unit_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    const struct v9x_i9xx_decode_limits *limits,
    const struct v9x_i9xx_decode_unit1 *unit1,
    v9x_u32 *rejected_index)
{
    if (unit1 == 0) {
        if (rejected_index != 0) { *rejected_index = 0ul; }
        return V9X_I9XX_P5_TEXTURE_STATE;
    }
    return v9x_i9xx_decode_body(stream, dword_count, limits, unit1, 0,
                                rejected_index);
}

v9x_u16 v9x_i9xx_decode_shader_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    const struct v9x_i9xx_decode_limits *limits,
    const struct v9x_i9xx_decode_shader *shader,
    v9x_u32 *rejected_index)
{
    if (shader == 0) {
        if (rejected_index != 0) { *rejected_index = 0ul; }
        return V9X_I9XX_P5_SHADER;
    }
    return v9x_i9xx_decode_body(stream, dword_count, limits, 0, shader,
                                rejected_index);
}
#endif
