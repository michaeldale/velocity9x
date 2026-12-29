/*
 * AMD Evergreen shader words and the 3D bring-up's shaders. See
 * include\velocity9x\eg_shader.h for the contract and its sources.
 */
#include "velocity9x/eg_shader.h"
#include "velocity9x/ts_ps11.h"
#include "velocity9x/ts_vs.h"

/* Field positions, Mesa r600 eg_sq.h. */
#define EG_CF_COUNT_SHIFT           10
#define EG_CF_EOP                   0x00200000ul
#define EG_CF_INST_SHIFT            22
#define EG_CF_BARRIER               0x80000000ul
#define EG_CF_ALU_COUNT_SHIFT       18
#define EG_CF_ALU_INST_SHIFT        26
#define EG_EXPORT_TYPE_SHIFT        13
#define EG_EXPORT_GPR_SHIFT         15
#define EG_ALU_SRC0_CHAN_SHIFT      10
#define EG_ALU_SRC1_SEL_SHIFT       13
#define EG_ALU_SRC1_CHAN_SHIFT      23
#define EG_ALU_LAST                 0x80000000ul
#define EG_ALU_WRITE_MASK           0x00000010ul
#define EG_ALU_INST_SHIFT           7
#define EG_ALU_BANK_SWIZZLE_SHIFT   18
#define EG_ALU_DST_GPR_SHIFT        21
#define EG_ALU_DST_CHAN_SHIFT       29
#define EG_VTX_MEGA_COUNT_SHIFT     26
#define EG_VTX_SEL_X_SHIFT          9
#define EG_VTX_SEL_Y_SHIFT          12
#define EG_VTX_SEL_Z_SHIFT          15
#define EG_VTX_SEL_W_SHIFT          18
#define EG_VTX_FORMAT_SHIFT         22
#define EG_VTX_NUM_FORMAT_SHIFT     28
#define EG_VTX_FORMAT_COMP_SIGNED   0x40000000ul
#define EG_VTX_MEGA_FETCH           0x00080000ul
#define EG_TEX_SEL_X_SHIFT          9
#define EG_TEX_SEL_Y_SHIFT          12
#define EG_TEX_SEL_Z_SHIFT          15
#define EG_TEX_SEL_W_SHIFT          18
#define EG_TEX_SRC_SEL_X_SHIFT      20
#define EG_TEX_SRC_SEL_Y_SHIFT      23
#define EG_TEX_SRC_SEL_Z_SHIFT      26
#define EG_TEX_SRC_SEL_W_SHIFT      29

/* Linux's blit fetches with NUM_FORMAT_ALL 2 (scaled) and signed
 * components; for float formats neither changes the value. Its INTERP
 * slots use bank swizzle 5. Both are kept as the measured shaders have
 * them. */
#define EG_VTX_NUM_FORMAT_SCALED    2ul
#define EG_ALU_BANK_SWIZZLE_INTERP  5ul

v9x_u32 v9x_eg_cf_clause(v9x_u32 cf_inst, v9x_u32 addr, v9x_u32 count,
                         v9x_u32 *out)
{
    out[0] = addr;
    out[1] = EG_CF_BARRIER | (cf_inst << EG_CF_INST_SHIFT) |
             ((count - 1ul) << EG_CF_COUNT_SHIFT);
    return 2ul;
}

v9x_u32 v9x_eg_cf_alu(v9x_u32 addr, v9x_u32 count, v9x_u32 *out)
{
    out[0] = addr;
    out[1] = EG_CF_BARRIER | (V9X_EG_CF_ALU << EG_CF_ALU_INST_SHIFT) |
             ((count - 1ul) << EG_CF_ALU_COUNT_SHIFT);
    return 2ul;
}

v9x_u32 v9x_eg_cf_export(v9x_u32 type, v9x_u32 array_base, v9x_u32 gpr,
                         v9x_u32 done, v9x_u32 end_of_program,
                         v9x_u32 barrier, v9x_u32 *out)
{
    out[0] = array_base | (type << EG_EXPORT_TYPE_SHIFT) |
             (gpr << EG_EXPORT_GPR_SHIFT);
    out[1] = V9X_EG_SWIZZLE_XYZW |
             ((done != 0ul ? V9X_EG_CF_EXPORT_DONE : V9X_EG_CF_EXPORT) <<
              EG_CF_INST_SHIFT) |
             (end_of_program != 0ul ? EG_CF_EOP : 0ul) |
             (barrier != 0ul ? EG_CF_BARRIER : 0ul);
    return 2ul;
}

/* A fetch's MEGA_FETCH_COUNT is its byte count less one; the first fetch
 * of a vertex also sets MEGA_FETCH and counts the whole stride, as Linux's
 * blit does. A float fetch keeps the blit's scaled, signed form; a
 * normalised one (a D3DCOLOR's bytes to 0..1) is NUM_FORMAT_ALL 0 and
 * unsigned. */
static v9x_u32 v9x_eg_vtx_form(v9x_u32 dst_gpr, v9x_u32 offset,
                               v9x_u32 count_bytes, v9x_u32 mega,
                               v9x_u32 data_format, v9x_u32 normalised,
                               v9x_u32 sel_x, v9x_u32 sel_y, v9x_u32 sel_z,
                               v9x_u32 sel_w, v9x_u32 *out)
{
    out[0] = V9X_EG_VTX_FETCH |
             ((count_bytes - 1ul) << EG_VTX_MEGA_COUNT_SHIFT);
    out[1] = dst_gpr | (sel_x << EG_VTX_SEL_X_SHIFT) |
             (sel_y << EG_VTX_SEL_Y_SHIFT) | (sel_z << EG_VTX_SEL_Z_SHIFT) |
             (sel_w << EG_VTX_SEL_W_SHIFT) |
             (data_format << EG_VTX_FORMAT_SHIFT);
    if (normalised == 0ul) {
        out[1] |= (EG_VTX_NUM_FORMAT_SCALED << EG_VTX_NUM_FORMAT_SHIFT) |
                  EG_VTX_FORMAT_COMP_SIGNED;
    }
    out[2] = offset | (mega != 0ul ? EG_VTX_MEGA_FETCH : 0ul);
    out[3] = 0ul;
    return 4ul;
}

static v9x_u32 v9x_eg_vtx(v9x_u32 dst_gpr, v9x_u32 offset,
                          v9x_u32 count_bytes, v9x_u32 mega,
                          v9x_u32 data_format, v9x_u32 sel_x, v9x_u32 sel_y,
                          v9x_u32 sel_z, v9x_u32 sel_w, v9x_u32 *out)
{
    return v9x_eg_vtx_form(dst_gpr, offset, count_bytes, mega, data_format,
                           0ul, sel_x, sel_y, sel_z, sel_w, out);
}

v9x_u32 v9x_eg_vtx_fetch(v9x_u32 dst_gpr, v9x_u32 offset,
                         v9x_u32 fetch_bytes, v9x_u32 data_format,
                         v9x_u32 sel_x, v9x_u32 sel_y, v9x_u32 sel_z,
                         v9x_u32 sel_w, v9x_u32 *out)
{
    return v9x_eg_vtx(dst_gpr, offset, fetch_bytes, 0ul, data_format,
                      sel_x, sel_y, sel_z, sel_w, out);
}

v9x_u32 v9x_eg_alu_interp(v9x_u32 alu_inst, v9x_u32 slot, v9x_u32 param,
                          v9x_u32 dst_gpr, v9x_u32 write, v9x_u32 last,
                          v9x_u32 *out)
{
    out[0] = ((1ul - (slot & 1ul)) << EG_ALU_SRC0_CHAN_SHIFT) |
             ((V9X_EG_ALU_SRC_PARAM + param) << EG_ALU_SRC1_SEL_SHIFT) |
             (last != 0ul ? EG_ALU_LAST : 0ul);
    out[1] = (write != 0ul ? EG_ALU_WRITE_MASK : 0ul) |
             (alu_inst << EG_ALU_INST_SHIFT) |
             (EG_ALU_BANK_SWIZZLE_INTERP << EG_ALU_BANK_SWIZZLE_SHIFT) |
             (dst_gpr << EG_ALU_DST_GPR_SHIFT) |
             ((slot & 3ul) << EG_ALU_DST_CHAN_SHIFT);
    return 2ul;
}

/* Bank swizzle VEC_012 reads src0 in cycle 0 and src1 in cycle 1. A
 * group of four slots that each read R(a).c and R(b).c of their own
 * channel c reads one GPR per channel per cycle, within the read-port
 * limit. */
v9x_u32 v9x_eg_alu_op2(v9x_u32 alu_inst, v9x_u32 src0_gpr,
                       v9x_u32 src0_chan, v9x_u32 src1_gpr,
                       v9x_u32 src1_chan, v9x_u32 dst_gpr, v9x_u32 dst_chan,
                       v9x_u32 last, v9x_u32 *out)
{
    return v9x_eg_alu_op2_ex(alu_inst, src0_gpr, src0_chan, src1_gpr,
                             src1_chan, 0ul, dst_gpr, dst_chan, last, out);
}

/* ALU_WORD0's SRC1_NEG (bit 25); ALU_WORD1_OP2's CLAMP (bit 31) and
 * SRC0_ABS and SRC1_ABS (bits 0 and 1, eg_sq.h). */
#define EG_ALU_SRC1_NEG_BIT 0x02000000ul
#define EG_ALU_CLAMP_BIT    0x80000000ul
#define EG_ALU_SRC0_ABS_BIT 0x00000001ul
#define EG_ALU_SRC1_ABS_BIT 0x00000002ul

v9x_u32 v9x_eg_alu_op2_ex(v9x_u32 alu_inst, v9x_u32 src0_sel,
                          v9x_u32 src0_chan, v9x_u32 src1_sel,
                          v9x_u32 src1_chan, v9x_u32 flags, v9x_u32 dst_gpr,
                          v9x_u32 dst_chan, v9x_u32 last, v9x_u32 *out)
{
    out[0] = src0_sel | (src0_chan << EG_ALU_SRC0_CHAN_SHIFT) |
             (src1_sel << EG_ALU_SRC1_SEL_SHIFT) |
             (src1_chan << EG_ALU_SRC1_CHAN_SHIFT) |
             ((flags & V9X_EG_ALU_NEG_SRC1) != 0ul ? EG_ALU_SRC1_NEG_BIT
                                                   : 0ul) |
             (last != 0ul ? EG_ALU_LAST : 0ul);
    out[1] = ((flags & V9X_EG_ALU_NO_WRITE) != 0ul ? 0ul
                                                   : EG_ALU_WRITE_MASK) |
             (alu_inst << EG_ALU_INST_SHIFT) |
             (dst_gpr << EG_ALU_DST_GPR_SHIFT) |
             (dst_chan << EG_ALU_DST_CHAN_SHIFT) |
             ((flags & V9X_EG_ALU_CLAMP) != 0ul ? EG_ALU_CLAMP_BIT : 0ul) |
             ((flags & V9X_EG_ALU_ABS_SRC0) != 0ul ? EG_ALU_SRC0_ABS_BIT
                                                   : 0ul) |
             ((flags & V9X_EG_ALU_ABS_SRC1) != 0ul ? EG_ALU_SRC1_ABS_BIT
                                                   : 0ul);
    return 2ul;
}

v9x_u32 v9x_eg_tex_sample(v9x_u32 src_gpr, v9x_u32 dst_gpr, v9x_u32 *out)
{
    out[0] = V9X_EG_TEX_SAMPLE | (src_gpr << 16);
    out[1] = dst_gpr | (V9X_EG_SEL_X << EG_TEX_SEL_X_SHIFT) |
             (V9X_EG_SEL_Y << EG_TEX_SEL_Y_SHIFT) |
             (V9X_EG_SEL_Z << EG_TEX_SEL_Z_SHIFT) |
             (V9X_EG_SEL_W << EG_TEX_SEL_W_SHIFT);
    out[2] = (V9X_EG_SEL_X << EG_TEX_SRC_SEL_X_SHIFT) |
             (V9X_EG_SEL_Y << EG_TEX_SRC_SEL_Y_SHIFT) |
             (V9X_EG_SEL_0 << EG_TEX_SRC_SEL_Z_SHIFT) |
             (V9X_EG_SEL_1 << EG_TEX_SRC_SEL_W_SHIFT);
    out[3] = 0ul;
    return 4ul;
}

/* COORD_TYPE_X and _Y (TEX_WORD1 bits 28 and 29, eg_sq.h): 1 takes the
 * coordinate as normalised, 0 to 1 across the texture, as Direct3D's are;
 * the blit's are texels. */
#define EG_TEX_COORD_NORMALISED_XY 0x30000000ul

v9x_u32 v9x_eg_tex_sample_normalised(v9x_u32 src_gpr, v9x_u32 dst_gpr,
                                     v9x_u32 *out)
{
    v9x_u32 count = v9x_eg_tex_sample(src_gpr, dst_gpr, out);

    out[1] |= EG_TEX_COORD_NORMALISED_XY;
    return count;
}

/* ALU_WORD0's SRC0_NEG; ALU_WORD1_OP2's OMOD; ALU_WORD1_OP3's third
 * source and its five-bit opcode (eg_sq.h). */
#define EG_ALU_SRC0_NEG_BIT     0x00001000ul
#define EG_ALU_OMOD_SHIFT       5
#define EG_ALU_SRC2_CHAN_SHIFT  10
#define EG_ALU_SRC2_NEG_BIT     0x00001000ul
#define EG_ALU_OP3_INST_SHIFT   13

v9x_u32 v9x_eg_alu_encode(const struct v9x_eg_alu *alu, v9x_u32 *out)
{
    v9x_u32 word;

    word = (alu->bank_swizzle << EG_ALU_BANK_SWIZZLE_SHIFT) |
           (alu->dst_gpr << EG_ALU_DST_GPR_SHIFT) |
           (alu->dst_chan << EG_ALU_DST_CHAN_SHIFT) |
           (alu->clamp != 0ul ? EG_ALU_CLAMP_BIT : 0ul);
    if ((alu->inst & V9X_EG_ALU_OP3) != 0ul) {
        /* The bits these would need hold the third source. */
        if (alu->src[0].abs != 0ul || alu->src[1].abs != 0ul ||
            alu->src[2].abs != 0ul || alu->omod != V9X_EG_ALU_OMOD_NONE ||
            alu->write == 0ul) {
            return 0ul;
        }
        word |= alu->src[2].sel |
                (alu->src[2].chan << EG_ALU_SRC2_CHAN_SHIFT) |
                (alu->src[2].neg != 0ul ? EG_ALU_SRC2_NEG_BIT : 0ul) |
                ((alu->inst & ~V9X_EG_ALU_OP3) << EG_ALU_OP3_INST_SHIFT);
    } else {
        word |= (alu->src[0].abs != 0ul ? EG_ALU_SRC0_ABS_BIT : 0ul) |
                (alu->src[1].abs != 0ul ? EG_ALU_SRC1_ABS_BIT : 0ul) |
                (alu->write != 0ul ? EG_ALU_WRITE_MASK : 0ul) |
                (alu->omod << EG_ALU_OMOD_SHIFT) |
                (alu->inst << EG_ALU_INST_SHIFT);
    }
    out[0] = alu->src[0].sel | (alu->src[0].chan << EG_ALU_SRC0_CHAN_SHIFT) |
             (alu->src[0].neg != 0ul ? EG_ALU_SRC0_NEG_BIT : 0ul) |
             (alu->src[1].sel << EG_ALU_SRC1_SEL_SHIFT) |
             (alu->src[1].chan << EG_ALU_SRC1_CHAN_SHIFT) |
             (alu->src[1].neg != 0ul ? EG_ALU_SRC1_NEG_BIT : 0ul) |
             (alu->last != 0ul ? EG_ALU_LAST : 0ul);
    out[1] = word;
    return 2ul;
}

/* CF_ALU_WORD0's KCACHE_BANK0 and KCACHE_MODE0, CF_ALU_WORD1's
 * KCACHE_ADDR0. The mode's value is the number of lines locked. */
#define EG_CF_KCACHE_BANK0_SHIFT 22
#define EG_CF_KCACHE_MODE0_SHIFT 30
#define EG_CF_KCACHE_ADDR0_SHIFT 2

v9x_u32 v9x_eg_cf_alu_constants(v9x_u32 addr, v9x_u32 count, v9x_u32 buffer,
                                v9x_u32 line, v9x_u32 lines, v9x_u32 *out)
{
    v9x_u32 words = v9x_eg_cf_alu(addr, count, out);

    out[0] |= (buffer << EG_CF_KCACHE_BANK0_SHIFT) |
              (lines << EG_CF_KCACHE_MODE0_SHIFT);
    out[1] |= line << EG_CF_KCACHE_ADDR0_SHIFT;
    return words;
}

/* TEX_WORD0's RESOURCE_ID, TEX_WORD1's COORD_TYPE_X on, TEX_WORD2's
 * SAMPLER_ID. */
#define EG_TEX_RESOURCE_SHIFT   8
#define EG_TEX_COORD_TYPE_SHIFT 28
#define EG_TEX_SAMPLER_SHIFT    15

v9x_u32 v9x_eg_tex_sample_unit(v9x_u32 unit, v9x_u32 src_gpr,
                               v9x_u32 src_swizzle, v9x_u32 normalised,
                               v9x_u32 dst_gpr, v9x_u32 *out)
{
    v9x_u32 words = v9x_eg_tex_sample(src_gpr, dst_gpr, out);

    out[0] |= unit << EG_TEX_RESOURCE_SHIFT;
    out[1] |= normalised << EG_TEX_COORD_TYPE_SHIFT;
    out[2] = (unit << EG_TEX_SAMPLER_SHIFT) |
             (src_swizzle << EG_TEX_SRC_SEL_X_SHIFT);
    return words;
}

/* Pads to a 16-byte boundary: fetch clauses start on one. */
static v9x_u32 v9x_eg_pad(v9x_u32 *out, v9x_u32 at)
{
    while ((at & 3ul) != 0ul) {
        out[at++] = 0ul;
    }
    return at;
}

/* A VS of one fetch clause of two fetches (R1 then R0) at dword 8, then
 * POS0 from R1 and PARAM0 from R0. The fourth CF slot is left zero, as
 * Linux's blit leaves it, so the clause starts at dword 8. */
#define EG_VS_FETCH_DWORD 8ul

static v9x_u32 v9x_eg_vs_two_fetches(v9x_u32 stride, v9x_u32 second_offset,
                                     v9x_u32 second_bytes,
                                     v9x_u32 data_format, v9x_u32 sel_z,
                                     v9x_u32 sel_w, v9x_u32 *out)
{
    v9x_u32 at = 0ul;

    at += v9x_eg_cf_clause(V9X_EG_CF_VC, EG_VS_FETCH_DWORD / 2ul, 2ul,
                           out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_POS, V9X_EG_EXPORT_POS0, 1ul, 1ul,
                           0ul, 1ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, 0ul, 0ul, 1ul, 1ul, 0ul,
                           out + at);
    while (at < EG_VS_FETCH_DWORD) {
        out[at++] = 0ul;
    }
    at += v9x_eg_vtx(1ul, 0ul, stride, 1ul, data_format, V9X_EG_SEL_X,
                     V9X_EG_SEL_Y, sel_z, sel_w, out + at);
    at += v9x_eg_vtx(0ul, second_offset, second_bytes, 0ul, data_format,
                     V9X_EG_SEL_X, V9X_EG_SEL_Y, sel_z, sel_w, out + at);
    return at;
}

v9x_u32 v9x_eg_shader_blit_vs(v9x_u32 *out)
{
    /* Two floats each, z and w filled 0 and 1. */
    return v9x_eg_vs_two_fetches(16ul, 8ul, 8ul, V9X_EG_FMT_32_32_FLOAT,
                                 V9X_EG_SEL_0, V9X_EG_SEL_1, out);
}

v9x_u32 v9x_eg_shader_gouraud_vs(v9x_u32 *out)
{
    /* Position x, y, z, w then colour r, g, b, a: four floats each. */
    return v9x_eg_vs_two_fetches(32ul, 16ul, 16ul,
                                 V9X_EG_FMT_32_32_32_32_FLOAT, V9X_EG_SEL_Z,
                                 V9X_EG_SEL_W, out);
}

v9x_u32 v9x_eg_shader_blit_ps(v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 slot;

    at += v9x_eg_cf_alu(3ul, 4ul, out + at);
    at += v9x_eg_cf_clause(V9X_EG_CF_TC, 8ul, 1ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PIXEL, 0ul, 0ul, 1ul, 1ul, 1ul,
                           out + at);
    for (slot = 0ul; slot < 4ul; ++slot) {
        at += v9x_eg_alu_interp(V9X_EG_ALU_INTERP_XY, slot, 0ul, 0ul,
                                slot < 2ul, slot == 3ul, out + at);
    }
    at = v9x_eg_pad(out, at);
    at += v9x_eg_tex_sample(0ul, 0ul, out + at);
    return at;
}

/* All four channels of a parameter into R0: Z and W first, so the
 * barycentrics in R0.xy are read before the XY group overwrites them
 * (Mesa does the same). Eight slots. */
static v9x_u32 v9x_eg_interp_all(v9x_u32 param, v9x_u32 dst_gpr,
                                 v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 slot;

    for (slot = 0ul; slot < 4ul; ++slot) {
        at += v9x_eg_alu_interp(V9X_EG_ALU_INTERP_ZW, slot, param, dst_gpr,
                                slot >= 2ul, slot == 3ul, out + at);
    }
    for (slot = 0ul; slot < 4ul; ++slot) {
        at += v9x_eg_alu_interp(V9X_EG_ALU_INTERP_XY, slot, param, dst_gpr,
                                slot < 2ul, slot == 3ul, out + at);
    }
    return at;
}

static v9x_u32 v9x_eg_interp_colour(v9x_u32 param, v9x_u32 *out)
{
    return v9x_eg_interp_all(param, 0ul, out);
}

v9x_u32 v9x_eg_shader_gouraud_ps(v9x_u32 *out)
{
    v9x_u32 at = 0ul;

    at += v9x_eg_cf_alu(2ul, 8ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PIXEL, 0ul, 0ul, 1ul, 1ul, 1ul,
                           out + at);
    at += v9x_eg_interp_colour(0ul, out + at);
    return at;
}

/* The modulate VS: one fetch clause of three fetches at dword 8, then
 * POS0 from R1, PARAM0 (EXPORT) from R0 and PARAM1 (EXPORT_DONE) from
 * R2, the end of the program. */
v9x_u32 v9x_eg_shader_modulate_vs(v9x_u32 *out)
{
    v9x_u32 at = 0ul;

    at += v9x_eg_cf_clause(V9X_EG_CF_VC, EG_VS_FETCH_DWORD / 2ul, 3ul,
                           out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_POS, V9X_EG_EXPORT_POS0, 1ul, 1ul,
                           0ul, 1ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, 0ul, 0ul, 0ul, 0ul, 0ul,
                           out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, 1ul, 2ul, 1ul, 1ul, 0ul,
                           out + at);
    at += v9x_eg_vtx(1ul, 0ul, V9X_EG_MODULATE_STRIDE, 1ul,
                     V9X_EG_FMT_32_32_32_32_FLOAT, V9X_EG_SEL_X,
                     V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    at += v9x_eg_vtx(0ul, 16ul, 16ul, 0ul, V9X_EG_FMT_32_32_32_32_FLOAT,
                     V9X_EG_SEL_X, V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W,
                     out + at);
    at += v9x_eg_vtx(2ul, 32ul, 8ul, 0ul, V9X_EG_FMT_32_32_FLOAT,
                     V9X_EG_SEL_X, V9X_EG_SEL_Y, V9X_EG_SEL_0, V9X_EG_SEL_1,
                     out + at);
    return at;
}

/* The modulate PS's layout: four CF words, the interpolation clause (12
 * slots) at dword 8, the multiply (4 slots) at 32, the texture clause at
 * 40, on a 16-byte boundary. */
#define EG_MOD_INTERP_DWORD 8ul
#define EG_MOD_MUL_DWORD    32ul
#define EG_MOD_TEX_DWORD    40ul

v9x_u32 v9x_eg_shader_modulate_ps(v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 slot;

    at += v9x_eg_cf_alu(EG_MOD_INTERP_DWORD / 2ul, 12ul, out + at);
    at += v9x_eg_cf_clause(V9X_EG_CF_TC, EG_MOD_TEX_DWORD / 2ul, 1ul,
                           out + at);
    at += v9x_eg_cf_alu(EG_MOD_MUL_DWORD / 2ul, 4ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PIXEL, 0ul, 0ul, 1ul, 1ul, 1ul,
                           out + at);
    /* The coordinate into R1.xy first: the colour's XY group overwrites
     * the barycentrics in R0.xy, so it goes last. */
    for (slot = 0ul; slot < 4ul; ++slot) {
        at += v9x_eg_alu_interp(V9X_EG_ALU_INTERP_XY, slot, 1ul, 1ul,
                                slot < 2ul, slot == 3ul, out + at);
    }
    at += v9x_eg_interp_colour(0ul, out + at);
    for (slot = 0ul; slot < 4ul; ++slot) {
        at += v9x_eg_alu_op2(V9X_EG_ALU_MUL, 0ul, slot, 1ul, slot, 0ul,
                             slot, slot == 3ul, out + at);
    }
    at += v9x_eg_tex_sample(1ul, 1ul, out + at);
    return at;
}

/*
 * The Direct3D VS: the render core's TL vertex as it is (r3d.h,
 * V9X_R3D_VERTEX, 32 bytes): sx, sy, sz and rhw as four floats into R1,
 * exported as the position (PA_CL_VTE_CNTL then takes x, y and z as
 * already divided and w as 1/w); the D3DCOLOR at 16 as four normalised
 * bytes into R0, in memory order - B, G, R, A - which the colour buffer's
 * SWAP_STD writes back in the same order; textured, tu and tv at 24 into
 * R2, z and w filled 0 and 1. The specular dword at 20 is not fetched.
 */
#define EG_D3D_COLOUR_OFFSET 16ul
#define EG_D3D_UV_OFFSET     24ul

v9x_u32 v9x_eg_shader_d3d_vs(v9x_u32 textured, v9x_u32 *out)
{
    v9x_u32 at = 0ul;

    at += v9x_eg_cf_clause(V9X_EG_CF_VC, EG_VS_FETCH_DWORD / 2ul,
                           textured != 0ul ? 3ul : 2ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_POS, V9X_EG_EXPORT_POS0, 1ul, 1ul,
                           0ul, 1ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, 0ul, 0ul, textured == 0ul,
                           textured == 0ul, 0ul, out + at);
    if (textured != 0ul) {
        at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, 1ul, 2ul, 1ul, 1ul, 0ul,
                               out + at);
    }
    while (at < EG_VS_FETCH_DWORD) {
        out[at++] = 0ul;
    }
    at += v9x_eg_vtx(1ul, 0ul, V9X_EG_D3D_STRIDE, 1ul,
                     V9X_EG_FMT_32_32_32_32_FLOAT, V9X_EG_SEL_X,
                     V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    at += v9x_eg_vtx_form(0ul, EG_D3D_COLOUR_OFFSET, 4ul, 0ul,
                          V9X_EG_FMT_8_8_8_8, 1ul, V9X_EG_SEL_X,
                          V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    if (textured != 0ul) {
        at += v9x_eg_vtx(2ul, EG_D3D_UV_OFFSET, 8ul, 0ul,
                         V9X_EG_FMT_32_32_FLOAT, V9X_EG_SEL_X, V9X_EG_SEL_Y,
                         V9X_EG_SEL_0, V9X_EG_SEL_1, out + at);
    }
    return at;
}

/*
 * The Direct3D PS for one texture op: NONE exports the interpolated
 * colour (the Gouraud PS); REPLACE samples at the interpolated, normalised
 * coordinate and exports the texel; MODULATE is the modulate PS with
 * normalised coordinates, colour times texel in all four channels.
 */
#define EG_D3D_REPLACE_TEX_DWORD 16ul

v9x_u32 v9x_eg_shader_d3d_ps(v9x_u32 op, v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 slot;

    if (op == V9X_EG_D3D_OP_MODULATE) {
        at = v9x_eg_shader_modulate_ps(out);
        out[EG_MOD_TEX_DWORD + 1ul] |= EG_TEX_COORD_NORMALISED_XY;
        return at;
    }
    if (op != V9X_EG_D3D_OP_REPLACE) {
        return v9x_eg_shader_gouraud_ps(out);
    }
    at += v9x_eg_cf_alu(EG_VS_FETCH_DWORD / 2ul, 4ul, out + at);
    at += v9x_eg_cf_clause(V9X_EG_CF_TC, EG_D3D_REPLACE_TEX_DWORD / 2ul, 1ul,
                           out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PIXEL, 0ul, 0ul, 1ul, 1ul, 1ul,
                           out + at);
    while (at < EG_VS_FETCH_DWORD) {
        out[at++] = 0ul;
    }
    for (slot = 0ul; slot < 4ul; ++slot) {
        at += v9x_eg_alu_interp(V9X_EG_ALU_INTERP_XY, slot, 1ul, 1ul,
                                slot < 2ul, slot == 3ul, out + at);
    }
    at += v9x_eg_tex_sample_normalised(1ul, 0ul, out + at);
    return at;
}

v9x_u32 v9x_eg_shader_d3d_vs_lit(v9x_u32 textured, v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 fetch_at;

    /* Four CF words untextured, five textured: the fetch clause follows
     * on the next 16-byte boundary, at dword 8 or 12. */
    fetch_at = textured != 0ul ? 12ul : 8ul;
    at += v9x_eg_cf_clause(V9X_EG_CF_VC, fetch_at / 2ul,
                           textured != 0ul ? 4ul : 3ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_POS, V9X_EG_EXPORT_POS0, 1ul, 1ul,
                           0ul, 1ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, 0ul, 0ul, 0ul, 0ul, 0ul,
                           out + at);
    if (textured != 0ul) {
        at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, 1ul, 2ul, 0ul, 0ul, 0ul,
                               out + at);
    }
    at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, textured != 0ul ? 2ul : 1ul,
                           3ul, 1ul, 1ul, 0ul, out + at);
    at = v9x_eg_pad(out, at);
    at += v9x_eg_vtx(1ul, 0ul, V9X_EG_D3D_STRIDE, 1ul,
                     V9X_EG_FMT_32_32_32_32_FLOAT, V9X_EG_SEL_X,
                     V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    at += v9x_eg_vtx_form(0ul, EG_D3D_COLOUR_OFFSET, 4ul, 0ul,
                          V9X_EG_FMT_8_8_8_8, 1ul, V9X_EG_SEL_X,
                          V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    if (textured != 0ul) {
        at += v9x_eg_vtx(2ul, EG_D3D_UV_OFFSET, 8ul, 0ul,
                         V9X_EG_FMT_32_32_FLOAT, V9X_EG_SEL_X, V9X_EG_SEL_Y,
                         V9X_EG_SEL_0, V9X_EG_SEL_1, out + at);
    }
    at += v9x_eg_vtx_form(3ul, V9X_EG_D3D_SPECULAR_OFFSET, 4ul, 0ul,
                          V9X_EG_FMT_8_8_8_8, 1ul, V9X_EG_SEL_X,
                          V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    return at;
}

/* The vertex's one element size. */
#define EG_WIDE_ELEMENT_BYTES 16ul

/* A vertex of a position and params four-float parameters; the position
 * takes the register after theirs. */
static v9x_u32 v9x_eg_wide_form(v9x_u32 params, v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 fetch_at;
    v9x_u32 n;

    /* The clause, the position's export and each parameter's, then the
     * fetches on the next 16-byte boundary. */
    fetch_at = ((params + 2ul) * 2ul + 3ul) & ~3ul;
    at += v9x_eg_cf_clause(V9X_EG_CF_VC, fetch_at / 2ul, params + 1ul,
                           out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_POS, V9X_EG_EXPORT_POS0, params,
                           1ul, 0ul, 1ul, out + at);
    for (n = 0ul; n < params; ++n) {
        at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, n, n,
                               n + 1ul == params ? 1ul : 0ul,
                               n + 1ul == params ? 1ul : 0ul, 0ul,
                               out + at);
    }
    at = v9x_eg_pad(out, at);

    /* R0.x is the index every fetch reads, so the parameter that lands on
     * R0 comes last. */
    at += v9x_eg_vtx(params, 0ul, EG_WIDE_ELEMENT_BYTES, 1ul,
                     V9X_EG_FMT_32_32_32_32_FLOAT, V9X_EG_SEL_X,
                     V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    for (n = params; n != 0ul; --n) {
        at += v9x_eg_vtx(n - 1ul, n * EG_WIDE_ELEMENT_BYTES,
                         EG_WIDE_ELEMENT_BYTES, 1ul,
                         V9X_EG_FMT_32_32_32_32_FLOAT, V9X_EG_SEL_X,
                         V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    }
    return at;
}

v9x_u32 v9x_eg_shader_wide_vs(v9x_u32 *out)
{
    return v9x_eg_wide_form(V9X_EG_WIDE_PARAMS, out);
}

v9x_u32 v9x_eg_shader_wide9_vs(v9x_u32 *out)
{
    return v9x_eg_wide_form(V9X_EG_WIDE9_PARAMS, out);
}

#define EG_TWO_UV1_OFFSET    32ul
#define EG_TWO_POSITION_GPR  V9X_EG_TWO_PARAMS

v9x_u32 v9x_eg_shader_two_vs(v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 n;

    /* The clause, the position's export and four parameters': six, so the
     * fetches follow at once on a 16-byte boundary. */
    at += v9x_eg_cf_clause(V9X_EG_CF_VC, V9X_EG_TWO_PARAMS + 2ul,
                           V9X_EG_TWO_PARAMS + 1ul, out + at);
    at += v9x_eg_cf_export(V9X_EG_EXPORT_POS, V9X_EG_EXPORT_POS0,
                           EG_TWO_POSITION_GPR, 1ul, 0ul, 1ul, out + at);
    for (n = 0ul; n < V9X_EG_TWO_PARAMS; ++n) {
        at += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, n, n,
                               n + 1ul == V9X_EG_TWO_PARAMS ? 1ul : 0ul,
                               n + 1ul == V9X_EG_TWO_PARAMS ? 1ul : 0ul,
                               0ul, out + at);
    }

    /* The position's mega-fetch, then the others, R0's last: R0.x is the
     * index they read. */
    at += v9x_eg_vtx(EG_TWO_POSITION_GPR, 0ul, V9X_EG_TWO_STRIDE, 1ul,
                     V9X_EG_FMT_32_32_32_32_FLOAT, V9X_EG_SEL_X,
                     V9X_EG_SEL_Y, V9X_EG_SEL_Z, V9X_EG_SEL_W, out + at);
    at += v9x_eg_vtx(3ul, EG_TWO_UV1_OFFSET, 8ul, 0ul,
                     V9X_EG_FMT_32_32_FLOAT, V9X_EG_SEL_X, V9X_EG_SEL_Y,
                     V9X_EG_SEL_0, V9X_EG_SEL_1, out + at);
    at += v9x_eg_vtx(2ul, EG_D3D_UV_OFFSET, 8ul, 0ul,
                     V9X_EG_FMT_32_32_FLOAT, V9X_EG_SEL_X, V9X_EG_SEL_Y,
                     V9X_EG_SEL_0, V9X_EG_SEL_1, out + at);
    at += v9x_eg_vtx_form(1ul, V9X_EG_D3D_SPECULAR_OFFSET, 4ul, 0ul,
                          V9X_EG_FMT_8_8_8_8, 1ul, V9X_EG_SEL_Z,
                          V9X_EG_SEL_Y, V9X_EG_SEL_X, V9X_EG_SEL_W, out + at);
    at += v9x_eg_vtx_form(0ul, EG_D3D_COLOUR_OFFSET, 4ul, 0ul,
                          V9X_EG_FMT_8_8_8_8, 1ul, V9X_EG_SEL_Z,
                          V9X_EG_SEL_Y, V9X_EG_SEL_X, V9X_EG_SEL_W, out + at);
    return at;
}

/* The 24 significant bits of a single: the leading one and 23 more. */
#define EG_FLOAT_SIGNIFICAND_BITS 24ul
#define EG_FLOAT_EXPONENT_BIAS    127ul

v9x_u32 v9x_eg_unorm_float_bits(v9x_u32 value, v9x_u32 max)
{
    v9x_u32 scaled = value;
    v9x_u32 shift = 0ul;
    v9x_u32 quotient = 0ul;
    v9x_u32 bit;

    if (value == 0ul || max == 0ul) {
        return 0ul;
    }
    /* Scale into [max, 2 max): the quotient into [1, 2). */
    while (scaled < max) {
        scaled <<= 1;
        ++shift;
    }
    /* Long division, a bit at a time, so nothing overflows 32 bits; the
     * remainder then rounds the last bit, ties up. */
    for (bit = 0ul; bit < EG_FLOAT_SIGNIFICAND_BITS; ++bit) {
        quotient <<= 1;
        if (scaled >= max) {
            quotient |= 1ul;
            scaled -= max;
        }
        scaled <<= 1;
    }
    if (scaled >= max) {
        ++quotient;
    }
    if (quotient >> EG_FLOAT_SIGNIFICAND_BITS != 0ul) {
        quotient >>= 1;
        --shift;
    }
    return ((EG_FLOAT_EXPONENT_BIAS - shift) << 23) |
           (quotient & 0x007ffffful);
}

/* Three slots R(dst).c = R(src).c + L.c (or - L.c) for c in x, y, z, the
 * literal L in the group's trailing dwords: three, padded to four, as the
 * sequencer reads literals in pairs (Mesa's r600_asm.c). */
static v9x_u32 v9x_eg_literal_group(v9x_u32 src_gpr, v9x_u32 dst_gpr,
                                    v9x_u32 negate, const v9x_u32 *literal,
                                    v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 chan;

    for (chan = 0ul; chan < 3ul; ++chan) {
        at += v9x_eg_alu_op2_ex(V9X_EG_ALU_ADD, src_gpr, chan,
                                V9X_EG_ALU_SRC_LITERAL, chan,
                                negate != 0ul ? V9X_EG_ALU_NEG_SRC1 : 0ul,
                                dst_gpr, chan, chan == 2ul, out + at);
    }
    for (chan = 0ul; chan < 3ul; ++chan) {
        out[at++] = literal[chan];
    }
    out[at++] = 0ul;
    return at;
}

/*
 * The lit PS's layout: four CF words; the interpolation clause at dword
 * 8 (the coordinate into R1.xy when textured, specular into R2, then the
 * colour into R0 unless the op replaces it); the combine clause after it;
 * the texture clause last, on a 16-byte boundary.
 */
#define EG_LIT_ALU_DWORD 8ul

/* The key test's temporary: the GPR past the lit PS's three. */
#define EG_KEY_GPR 3ul

/*
 * The colour key test on the texel in R(texel): R3 = texel - key, R3.x =
 * max(|R3.x|, |R3.y|), R3.x = max(R3.x, |R3.z|), then KILLGT kills the
 * pixel where the tolerance exceeds that largest difference. The groups
 * read GPRs the group before wrote, as the fog's do (measured, V9XEG3D
 * /d3dfog).
 */
static v9x_u32 v9x_eg_key_test(v9x_u32 texel_gpr, const v9x_u32 *key,
                               v9x_u32 tolerance, v9x_u32 *out)
{
    v9x_u32 at = 0ul;

    at += v9x_eg_literal_group(texel_gpr, EG_KEY_GPR, 1ul, key, out + at);
    at += v9x_eg_alu_op2_ex(V9X_EG_ALU_MAX, EG_KEY_GPR, V9X_EG_SEL_X,
                            EG_KEY_GPR, V9X_EG_SEL_Y,
                            V9X_EG_ALU_ABS_SRC0 | V9X_EG_ALU_ABS_SRC1,
                            EG_KEY_GPR, V9X_EG_SEL_X, 1ul, out + at);
    at += v9x_eg_alu_op2_ex(V9X_EG_ALU_MAX, EG_KEY_GPR, V9X_EG_SEL_X,
                            EG_KEY_GPR, V9X_EG_SEL_Z, V9X_EG_ALU_ABS_SRC1,
                            EG_KEY_GPR, V9X_EG_SEL_X, 1ul, out + at);
    at += v9x_eg_alu_op2_ex(V9X_EG_ALU_KILLGT, V9X_EG_ALU_SRC_LITERAL,
                            V9X_EG_SEL_X, EG_KEY_GPR, V9X_EG_SEL_X,
                            V9X_EG_ALU_NO_WRITE, 0ul, V9X_EG_SEL_X, 1ul,
                            out + at);
    out[at++] = tolerance;
    out[at++] = 0ul;
    return at;
}

v9x_u32 v9x_eg_shader_d3d_ps_lit(v9x_u32 op, v9x_u32 specular, v9x_u32 fog,
                                 v9x_u32 fog_color, v9x_u32 *out)
{
    struct v9x_eg_d3d_ps ps;

    ps.op = op;
    ps.specular = specular;
    ps.fog = fog;
    ps.fog_color = fog_color;
    ps.color_key = 0ul;
    ps.key[0] = 0ul;
    ps.key[1] = 0ul;
    ps.key[2] = 0ul;
    ps.key_tolerance = 0ul;
    return v9x_eg_shader_d3d_ps_built(&ps, out);
}

v9x_u32 v9x_eg_shader_d3d_ps_built(const struct v9x_eg_d3d_ps *ps,
                                   v9x_u32 *out)
{
    v9x_u32 at = EG_LIT_ALU_DWORD;
    v9x_u32 cf = 0ul;
    v9x_u32 op = ps->op;
    v9x_u32 specular = ps->specular;
    v9x_u32 fog = ps->fog;
    v9x_u32 fog_color = ps->fog_color;
    v9x_u32 textured = op != V9X_EG_D3D_OP_NONE;
    v9x_u32 interp_slots;
    v9x_u32 combine_at;
    v9x_u32 combine_slots;
    v9x_u32 literal[3];
    v9x_u32 slot;

    if (textured) {
        for (slot = 0ul; slot < 4ul; ++slot) {
            at += v9x_eg_alu_interp(V9X_EG_ALU_INTERP_XY, slot, 1ul, 1ul,
                                    slot < 2ul, slot == 3ul, out + at);
        }
    }
    at += v9x_eg_interp_all(textured ? 2ul : 1ul, 2ul, out + at);
    if (op != V9X_EG_D3D_OP_REPLACE) {
        at += v9x_eg_interp_colour(0ul, out + at);
    }
    interp_slots = (at - EG_LIT_ALU_DWORD) / 2ul;

    combine_at = at;
    /* The key on the texel as sampled, before the op changes it. */
    if (ps->color_key != 0ul && textured) {
        at += v9x_eg_key_test(op == V9X_EG_D3D_OP_REPLACE ? 0ul : 1ul,
                              ps->key, ps->key_tolerance, out + at);
    }
    if (op == V9X_EG_D3D_OP_MODULATE) {
        for (slot = 0ul; slot < 4ul; ++slot) {
            at += v9x_eg_alu_op2(V9X_EG_ALU_MUL, 0ul, slot, 1ul, slot, 0ul,
                                 slot, slot == 3ul, out + at);
        }
    }
    /* MODULATE_RGB: B, G and R multiplied, then alpha the texel's, a
     * MAX of R1.w with itself standing in for a move. DX5 MODULATE on a
     * texture with alpha ignores the diffuse's alpha. */
    if (op == V9X_EG_D3D_OP_MODULATE_RGB) {
        for (slot = 0ul; slot < 3ul; ++slot) {
            at += v9x_eg_alu_op2(V9X_EG_ALU_MUL, 0ul, slot, 1ul, slot, 0ul,
                                 slot, slot == 2ul, out + at);
        }
        at += v9x_eg_alu_op2(V9X_EG_ALU_MAX, 1ul, 3ul, 1ul, 3ul, 0ul, 3ul,
                             1ul, out + at);
    }
    /* The decal stages: R0's colour stays the vertex's, and only alpha is
     * written, the texel's (the same MAX) or the product. */
    if (op == V9X_EG_D3D_OP_INPUT) {
        at += v9x_eg_alu_op2(V9X_EG_ALU_MAX, 1ul, 3ul, 1ul, 3ul, 0ul, 3ul,
                             1ul, out + at);
    }
    if (op == V9X_EG_D3D_OP_INPUT_MODULATE) {
        at += v9x_eg_alu_op2(V9X_EG_ALU_MUL, 0ul, 3ul, 1ul, 3ul, 0ul, 3ul,
                             1ul, out + at);
    }
    /* Specular adds to RGB and saturates; alpha is the op's. */
    if (specular != 0ul) {
        for (slot = 0ul; slot < 3ul; ++slot) {
            at += v9x_eg_alu_op2_ex(V9X_EG_ALU_ADD, 0ul, slot, 2ul, slot,
                                    V9X_EG_ALU_CLAMP, 0ul, slot, slot == 2ul,
                                    out + at);
        }
    }
    /* Fog: R1 = R0 - fog, R1 *= f (R2.w), R0 = R1 + fog. The colour's
     * channels are in memory order, so x is blue. */
    if (fog != 0ul) {
        literal[0] = v9x_eg_unorm_float_bits(fog_color & 0xfful, 255ul);
        literal[1] = v9x_eg_unorm_float_bits((fog_color >> 8) & 0xfful,
                                             255ul);
        literal[2] = v9x_eg_unorm_float_bits((fog_color >> 16) & 0xfful,
                                             255ul);
        at += v9x_eg_literal_group(0ul, 1ul, 1ul, literal, out + at);
        for (slot = 0ul; slot < 3ul; ++slot) {
            at += v9x_eg_alu_op2(V9X_EG_ALU_MUL, 1ul, slot, 2ul,
                                 V9X_EG_SEL_W, 1ul, slot, slot == 2ul,
                                 out + at);
        }
        at += v9x_eg_literal_group(1ul, 0ul, 0ul, literal, out + at);
    }
    combine_slots = (at - combine_at) / 2ul;
    at = v9x_eg_pad(out, at);

    cf += v9x_eg_cf_alu(EG_LIT_ALU_DWORD / 2ul, interp_slots, out + cf);
    if (textured) {
        cf += v9x_eg_cf_clause(V9X_EG_CF_TC, at / 2ul, 1ul, out + cf);
        at += v9x_eg_tex_sample_normalised(
            1ul, op == V9X_EG_D3D_OP_REPLACE ? 0ul : 1ul, out + at);
    }
    if (combine_slots != 0ul) {
        cf += v9x_eg_cf_alu(combine_at / 2ul, combine_slots, out + cf);
    }
    cf += v9x_eg_cf_export(V9X_EG_EXPORT_PIXEL, 0ul, 0ul, 1ul, 1ul, 1ul,
                           out + cf);
    while (cf < EG_LIT_ALU_DWORD) {
        out[cf++] = 0ul;
    }
    return at;
}

/* ---- Translated pixel shaders (ts_ps11.h) ---------------------------- */

/* V9X_TS_OP_* and V9X_TS_SRC_* in order. A GPR's source is its number and
 * a constant's its place in the locked line, added to these. */
static const v9x_u32 v9x_eg_ts_op[V9X_TS_OP_COUNT] = {
    V9X_EG_ALU_ADD, V9X_EG_ALU_MUL, V9X_EG_ALU_MAX, V9X_EG_ALU_MIN,
    V9X_EG_ALU_MOV, V9X_EG_ALU_DOT4, V9X_EG_ALU_CUBE, V9X_EG_ALU_RECIP_IEEE,
    V9X_EG_ALU_KILLGT, V9X_EG_ALU_MULADD, V9X_EG_ALU_CNDGT,
    V9X_EG_ALU_CNDGE, V9X_EG_ALU_FRACT, V9X_EG_ALU_RECIPSQRT_IEEE,
    V9X_EG_ALU_RECIPSQRT_CLAMPED, V9X_EG_ALU_EXP_IEEE,
    V9X_EG_ALU_LOG_CLAMPED, V9X_EG_ALU_SIN, V9X_EG_ALU_COS,
    V9X_EG_ALU_CNDE, V9X_EG_ALU_FLOOR, V9X_EG_ALU_SETE,
    V9X_EG_ALU_SETGT, V9X_EG_ALU_SETGE, V9X_EG_ALU_SETNE,
    V9X_EG_ALU_PRED_SETE, V9X_EG_ALU_PRED_SETGT, V9X_EG_ALU_PRED_SETGE,
    V9X_EG_ALU_PRED_SETNE, V9X_EG_ALU_FLT_TO_INT, V9X_EG_ALU_INT_TO_FLT,
    V9X_EG_ALU_LSHR_INT, V9X_EG_ALU_AND_INT
};
/* D3DDECLTYPE in order, as VTX_WORD1 wants it: DATA_FORMAT (evergreend.h's
 * FMT_*), NUM_FORMAT_ALL (0 a fraction of the most, 2 the number itself),
 * FORMAT_COMP_ALL (signed), and four selects: a channel, 4 zero, 5 one.
 * Direct3D fills what is missing with 0, and w with 1; a D3DCOLOR's red is
 * its third byte; UDEC3 and DEC3N have x in the low ten bits. */
#define EG_VTX_TYPE(format, num, comp, x, y, z, w) \
    (((v9x_u32)(x) << 9) | ((v9x_u32)(y) << 12) | ((v9x_u32)(z) << 15) | \
     ((v9x_u32)(w) << 18) | ((v9x_u32)(format) << 22) | \
     ((v9x_u32)(num) << 28) | ((v9x_u32)(comp) << 30))
static const v9x_u32 v9x_eg_vtx_type[17] = {
    EG_VTX_TYPE(0x0e, 0, 1, 0, 4, 4, 5),    /* FLOAT1 */
    EG_VTX_TYPE(0x1e, 0, 1, 0, 1, 4, 5),
    EG_VTX_TYPE(0x30, 0, 1, 0, 1, 2, 5),
    EG_VTX_TYPE(0x23, 0, 1, 0, 1, 2, 3),
    EG_VTX_TYPE(0x1a, 0, 0, 2, 1, 0, 3),    /* D3DCOLOR */
    EG_VTX_TYPE(0x1a, 2, 0, 0, 1, 2, 3),    /* UBYTE4 */
    EG_VTX_TYPE(0x0f, 2, 1, 0, 1, 4, 5),    /* SHORT2 */
    EG_VTX_TYPE(0x1f, 2, 1, 0, 1, 2, 3),    /* SHORT4 */
    EG_VTX_TYPE(0x1a, 0, 0, 0, 1, 2, 3),    /* UBYTE4N */
    EG_VTX_TYPE(0x0f, 0, 1, 0, 1, 4, 5),    /* SHORT2N */
    EG_VTX_TYPE(0x1f, 0, 1, 0, 1, 2, 3),    /* SHORT4N */
    EG_VTX_TYPE(0x0f, 0, 0, 0, 1, 4, 5),    /* USHORT2N */
    EG_VTX_TYPE(0x1f, 0, 0, 0, 1, 2, 3),    /* USHORT4N */
    EG_VTX_TYPE(0x19, 2, 0, 0, 1, 2, 5),    /* UDEC3 */
    EG_VTX_TYPE(0x19, 0, 1, 0, 1, 2, 5),    /* DEC3N */
    EG_VTX_TYPE(0x10, 0, 1, 0, 1, 4, 5),    /* FLOAT16_2 */
    EG_VTX_TYPE(0x20, 0, 1, 0, 1, 2, 3)     /* FLOAT16_4 */
};
/* VTX_WORD0's BUFFER_ID, SRC_GPR and SRC_SEL_X; MEGA_FETCH_COUNT 1Fh with
 * each fetch a mega fetch of its own, as r600_asm.c has it; FETCH_TYPE 2,
 * no index offset, for the constants. */
#define EG_VTX_BUFFER_SHIFT   8
#define EG_VTX_SRC_GPR_SHIFT  16
#define EG_VTX_SRC_SEL_SHIFT  24
#define EG_VTX_MEGA_COUNT     (0x1ful << 26)
#define EG_VTX_NO_OFFSET      (2ul << 5)
/* V9X_TS_FETCH_* and V9X_TS_CLAUSE_* from LOOP_START in order. */
static const v9x_u32 v9x_eg_ts_fetch_op[8] = {
    V9X_EG_TEX_SAMPLE, V9X_EG_TEX_SAMPLE_LB, V9X_EG_TEX_SAMPLE_L,
    V9X_EG_TEX_SAMPLE_G, V9X_EG_TEX_GET_GRADIENTS_H,
    V9X_EG_TEX_GET_GRADIENTS_V, V9X_EG_TEX_SET_GRADIENTS_H,
    V9X_EG_TEX_SET_GRADIENTS_V
};
static const v9x_u32 v9x_eg_ts_flow[7] = {
    V9X_EG_CF_LOOP_START_DX10, V9X_EG_CF_LOOP_END, V9X_EG_CF_LOOP_BREAK,
    V9X_EG_CF_JUMP, V9X_EG_CF_PUSH, V9X_EG_CF_ELSE, V9X_EG_CF_POP
};
/* ALU_WORD1_OP2: UPDATE_EXECUTE_MASK and UPDATE_PRED. */
#define EG_ALU_PREDICATE  0x0000000cul
/* TEX_WORD1's four destination selects: written nowhere. */
#define EG_TEX_DST_MASKED (0xffful << 9)
static const v9x_u32 v9x_eg_ts_src[6] = {
    0ul, V9X_EG_ALU_SRC_KCACHE0, V9X_EG_ALU_SRC_0, V9X_EG_ALU_SRC_1,
    V9X_EG_ALU_SRC_HALF, V9X_EG_ALU_SRC_LITERAL
};

/* The depth a pixel shader computes: ARRAY_BASE 61 (AMD's manual, page
 * 10-6), its x alone, the other three masked as Mesa does. */
#define EG_EXPORT_DEPTH    61ul
#define EG_EXPORT_SEL_MASK 0xffful
#define EG_EXPORT_X___     0xff8ul

/* An input's interpolation: a ZW group and an XY group. */
#define EG_TS_INTERP_SLOTS 8ul

/* One slot, and after its group's last the literal's pair of dwords. A
 * group has one literal value, in x. */
static v9x_u32 v9x_eg_ts_slot(const struct v9x_ts_slot *slot,
                              v9x_u32 *literals, v9x_u32 *out)
{
    struct v9x_eg_alu alu;
    v9x_u32 at;
    v9x_u32 s;

    alu.inst = v9x_eg_ts_op[slot->op];
    alu.dst_gpr = slot->dst;
    alu.dst_chan = slot->chan;
    alu.write = slot->write;
    alu.omod = slot->scale;     /* V9X_TS_SCALE_* are OMOD's values */
    alu.clamp = slot->clamp;
    alu.bank_swizzle = 0ul;
    alu.last = slot->last;
    for (s = 0ul; s < 3ul; ++s) {
        alu.src[s].sel = v9x_eg_ts_src[slot->src[s].kind] + slot->src[s].reg;
        alu.src[s].chan = slot->src[s].chan;
        alu.src[s].neg = slot->src[s].neg;
        alu.src[s].abs = slot->src[s].abs;
        if (slot->src[s].kind == V9X_TS_SRC_LITERAL) {
            *literals = 1ul;
        }
    }
    at = v9x_eg_alu_encode(&alu, out);
    if (slot->op >= V9X_TS_OP_PRED_SETE &&
        slot->op <= V9X_TS_OP_PRED_SETNE && at == 2ul) {
        out[1] |= EG_ALU_PREDICATE;
    }
    if (slot->last != 0u && *literals != 0ul) {
        out[at++] = slot->literal;
        out[at++] = 0ul;
        *literals = 0ul;
    }
    return at;
}

v9x_status v9x_eg_shader_from_ts(const struct v9x_ts_program *program,
                                 v9x_u32 *out, v9x_u32 capacity,
                                 v9x_u32 *words)
{
    const struct v9x_ts_clause *clause;
    const struct v9x_ts_fetch *fetch;
    v9x_u32 cf = 0ul;
    v9x_u32 at;
    v9x_u32 first;
    v9x_u32 literals = 0ul;
    v9x_u32 exports;
    v9x_u32 size;
    v9x_u32 c;
    v9x_u32 i;

    if (program == 0 || out == 0 || words == 0 ||
        (program->input_count == 0ul) != (program->vertex != 0ul)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* Control flow (a pixel shader's inputs, each clause, the exports),
     * then the clauses in order, fetches on a 16-byte boundary. */
    exports = program->vertex != 0ul ? 1ul + V9X_TS_INPUTS_MAX :
              program->depth != V9X_TS_NO_DEPTH ? 2ul : 1ul;
    first = ((program->clause_count + 1ul + exports) * 2ul + 3ul) & ~3ul;
    size = first + program->input_count * EG_TS_INTERP_SLOTS * 2ul;
    for (c = 0ul; c < program->clause_count; ++c) {
        clause = &program->clause[c];
        if (clause->type == V9X_TS_CLAUSE_TEXTURE ||
            clause->type == V9X_TS_CLAUSE_VERTEX) {
            size = ((size + 3ul) & ~3ul) + clause->count * 4ul;
        } else {
            size += clause->length * 2ul;
        }
    }
    if (size > capacity) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }

    /* R0.xy holds the barycentrics, so the input that lands on R0 goes
     * last. */
    at = first;
    for (i = program->input_count; i != 0ul; --i) {
        at += v9x_eg_interp_all(i - 1ul, i - 1ul, out + at);
    }
    if (program->vertex == 0ul) {
        cf += v9x_eg_cf_alu(first / 2ul, program->input_count *
                            EG_TS_INTERP_SLOTS, out + cf);
    }

    for (c = 0ul; c < program->clause_count; ++c) {
        clause = &program->clause[c];
        if (clause->type == V9X_TS_CLAUSE_VERTEX) {
            at = v9x_eg_pad(out, at);
            cf += v9x_eg_cf_clause(V9X_EG_CF_VC, at / 2ul, clause->count,
                                   out + cf);
            for (i = 0ul; i < clause->count; ++i) {
                fetch = &program->fetch[clause->first + i];
                out[at++] = V9X_EG_VTX_FETCH | EG_VTX_MEGA_COUNT |
                            (fetch->unit == V9X_TS_VS_CONST_BUFFER ?
                             EG_VTX_NO_OFFSET : 0ul) |
                            ((v9x_u32)fetch->unit << EG_VTX_BUFFER_SHIFT) |
                            ((v9x_u32)fetch->src << EG_VTX_SRC_GPR_SHIFT) |
                            ((v9x_u32)fetch->sel[0] << EG_VTX_SRC_SEL_SHIFT);
                out[at++] = fetch->dst | v9x_eg_vtx_type[fetch->type];
                out[at++] = fetch->offset | EG_VTX_MEGA_FETCH;
                out[at++] = 0ul;
            }
            continue;
        }
        if (clause->type >= V9X_TS_CLAUSE_LOOP_START) {
            /* Clause n is control flow instruction n + 1, after the
             * inputs. PUSH and POP name the next one, as Mesa has it. */
            out[cf] = clause->target != V9X_TS_NO_TARGET
                          ? clause->target + 1ul : cf / 2ul + 1ul;
            out[cf + 1ul] =
                (v9x_eg_ts_flow[clause->type - V9X_TS_CLAUSE_LOOP_START]
                 << EG_CF_INST_SHIFT) | clause->pops | EG_CF_BARRIER;
            cf += 2ul;
            continue;
        }
        if (clause->type == V9X_TS_CLAUSE_TEXTURE) {
            at = v9x_eg_pad(out, at);
            cf += v9x_eg_cf_clause(V9X_EG_CF_TC, at / 2ul, clause->count,
                                   out + cf);
            for (i = 0ul; i < clause->count; ++i) {
                fetch = &program->fetch[clause->first + i];
                /* V9X_TS_SEL_ZERO is V9X_EG_SEL_0. */
                at += v9x_eg_tex_sample_unit(
                    fetch->unit, fetch->src,
                    (v9x_u32)fetch->sel[0] | ((v9x_u32)fetch->sel[1] << 3) |
                        ((v9x_u32)fetch->sel[2] << 6) |
                        ((v9x_u32)fetch->sel[3] << 9),
                    fetch->normalised, fetch->dst, out + at);
                out[at - 4ul] ^= V9X_EG_TEX_SAMPLE ^
                                 v9x_eg_ts_fetch_op[fetch->op];
                if (fetch->op >= V9X_TS_FETCH_SET_H) {
                    out[at - 3ul] |= EG_TEX_DST_MASKED;
                }
            }
            continue;
        }
        if (clause->constants != 0u) {
            cf += v9x_eg_cf_alu_constants(at / 2ul, clause->length, 0ul,
                                          clause->line,
                                          clause->constants, out + cf);
        } else {
            cf += v9x_eg_cf_alu(at / 2ul, clause->length, out + cf);
        }
        for (i = 0ul; i < clause->count; ++i) {
            at += v9x_eg_ts_slot(&program->slot[clause->first + i],
                                 &literals, out + at);
        }
    }
    if (program->vertex != 0ul) {
        cf += v9x_eg_cf_export(V9X_EG_EXPORT_POS, V9X_EG_EXPORT_POS0,
                               program->pos, 1ul, 0ul, 1ul, out + cf);
        for (i = 0ul; i < V9X_TS_INPUTS_MAX; ++i) {
            v9x_u32 last = i + 1ul == V9X_TS_INPUTS_MAX ? 1ul : 0ul;

            cf += v9x_eg_cf_export(V9X_EG_EXPORT_PARAM, i, program->param[i],
                                   last, last, 0ul, out + cf);
            out[cf - 1ul] = (out[cf - 1ul] & ~EG_EXPORT_SEL_MASK) |
                            program->param_sel[i];
        }
        while (cf < first) {
            out[cf++] = 0ul;
        }
        *words = at;
        return V9X_STATUS_OK;
    }
    if (program->depth != V9X_TS_NO_DEPTH) {
        cf += v9x_eg_cf_export(V9X_EG_EXPORT_PIXEL, EG_EXPORT_DEPTH,
                               program->depth, 0ul, 0ul, 1ul, out + cf);
        out[cf - 1ul] = (out[cf - 1ul] & ~EG_EXPORT_SEL_MASK) |
                        EG_EXPORT_X___;
    }
    cf += v9x_eg_cf_export(V9X_EG_EXPORT_PIXEL, 0ul, program->colour, 1ul,
                           1ul, 1ul, out + cf);
    while (cf < first) {
        out[cf++] = 0ul;
    }
    *words = at;
    return V9X_STATUS_OK;
}
