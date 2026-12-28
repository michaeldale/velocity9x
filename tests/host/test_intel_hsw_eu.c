#include <stdio.h>

#include "velocity9x/intel_hsw_eu.h"

static unsigned int failures = 0u;

#define CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++failures; \
    } \
} while (0)

/*
 * Expected dwords below are worked by hand from HSW PRM Vol 7's field
 * positions, so these tests pin the encoder to the tables as read. They
 * cannot show the reading is right; a kernel running on the 4570 does.
 */

static void v9x_clear(struct v9x_hsw_eu_inst *inst)
{
    unsigned char *bytes = (unsigned char *)inst;
    unsigned int index;

    for (index = 0u; index < sizeof(*inst); ++index) {
        bytes[index] = 0u;
    }
}

static void v9x_grf(struct v9x_hsw_eu_operand *op, v9x_u8 nr, v9x_u8 type)
{
    op->file = V9X_HSW_EU_FILE_GRF;
    op->type = type;
    op->nr = nr;
    op->subnr = 0u;
    op->vstride = V9X_HSW_EU_VSTRIDE_8;
    op->width = V9X_HSW_EU_WIDTH_8;
    op->hstride = V9X_HSW_EU_HSTRIDE_1;
}

/* mov(8) g10<1>:F g2<8,8,1>:F */
static void test_mov(void)
{
    struct v9x_hsw_eu_inst inst;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[4];

    v9x_clear(&inst);
    inst.opcode = V9X_HSW_EU_OP_MOV;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    v9x_grf(&inst.dst, 10u, V9X_HSW_EU_TYPE_F);
    v9x_grf(&inst.src0, 2u, V9X_HSW_EU_TYPE_F);
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) == V9X_STATUS_OK);
    CHECK(out[0] == 0x00600001ul);
    /* Dst hstride 1 at 30:29, reg 10 at 28:21; src1 null ARF typed F
     * ("Non-present Operands"); src0 F/GRF; dst F/GRF. */
    CHECK(out[1] == 0x214073bdul);
    CHECK(out[2] == 0x008d0040ul);
    CHECK(out[3] == 0ul);

    CHECK(v9x_intel_hsw_eu_decode(out, &back) == V9X_STATUS_OK);
    CHECK(back.opcode == V9X_HSW_EU_OP_MOV && back.sources == 1u);
    CHECK(back.dst.nr == 10u && back.dst.type == V9X_HSW_EU_TYPE_F);
    CHECK(back.src0.nr == 2u && back.src0.vstride == V9X_HSW_EU_VSTRIDE_8);
    CHECK(back.src0.width == V9X_HSW_EU_WIDTH_8);
    CHECK(back.src1.file == V9X_HSW_EU_FILE_ARF &&
          back.src1.type == V9X_HSW_EU_TYPE_F);
}

/* add(8) g20<1>:F g3<8,8,1>:F 1.0F, saturated */
static void test_add_immediate(void)
{
    struct v9x_hsw_eu_inst inst;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[4];

    v9x_clear(&inst);
    inst.opcode = V9X_HSW_EU_OP_ADD;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.saturate = 1u;
    v9x_grf(&inst.dst, 20u, V9X_HSW_EU_TYPE_F);
    v9x_grf(&inst.src0, 3u, V9X_HSW_EU_TYPE_F);
    inst.src1.file = V9X_HSW_EU_FILE_IMM;
    inst.src1.type = V9X_HSW_EU_TYPE_F;
    inst.src1.imm = 0x3f800000ul;
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) == V9X_STATUS_OK);
    CHECK(out[0] == 0x80600040ul);
    CHECK((out[1] & 0x00007c00ul) == 0x00007c00ul); /* src1 F, IMM */
    CHECK(out[3] == 0x3f800000ul);
    CHECK(v9x_intel_hsw_eu_decode(out, &back) == V9X_STATUS_OK);
    CHECK(back.saturate == 1u && back.src1.file == V9X_HSW_EU_FILE_IMM);
    CHECK(back.src1.imm == 0x3f800000ul && back.src0.nr == 3u);

    /* Only the last source may be immediate. */
    inst.src0.file = V9X_HSW_EU_FILE_IMM;
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* send(8) null g112 RT write SIMD8_LO, last RT, BTI 0, mlen 5, EOT. */
static void test_send_rt_write(void)
{
    struct v9x_hsw_eu_inst inst;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[4];
    v9x_u32 function;
    v9x_u32 desc;

    CHECK(v9x_intel_hsw_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                       &function) == V9X_STATUS_OK);
    CHECK(function == 0x00031400ul);
    CHECK(v9x_intel_hsw_eu_send_desc(5u, 0u, 0u, function, &desc) ==
          V9X_STATUS_OK);
    CHECK(desc == 0x0a031400ul);

    v9x_clear(&inst);
    inst.opcode = V9X_HSW_EU_OP_SEND;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.sfid = V9X_HSW_SFID_DP_RC;
    inst.eot = 1u;
    inst.desc = desc;
    inst.dst.file = V9X_HSW_EU_FILE_ARF; /* null */
    inst.dst.type = V9X_HSW_EU_TYPE_UD;
    inst.dst.hstride = V9X_HSW_EU_HSTRIDE_1;
    v9x_grf(&inst.src0, 112u, V9X_HSW_EU_TYPE_UD);
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) == V9X_STATUS_OK);
    CHECK(out[0] == 0x05600031ul);
    CHECK(out[3] == 0x8a031400ul);
    CHECK(v9x_intel_hsw_eu_decode(out, &back) == V9X_STATUS_OK);
    CHECK(back.sfid == V9X_HSW_SFID_DP_RC && back.eot == 1u);
    CHECK(back.desc == desc && back.src0.nr == 112u);

    /* A 32-bit descriptor would overwrite EOT. */
    inst.desc = 0x80000000ul;
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* The render target write refuses the stateless binding table index. */
    CHECK(v9x_intel_hsw_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 255u,
                                       &function) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_eu_send_desc(0u, 0u, 0u, 0ul, &desc) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_eu_send_desc(1u, 17u, 0u, 0ul, &desc) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* Sampler: SIMD8 "sample" (type 0), sampler 1, BTI 2. */
    CHECK(v9x_intel_hsw_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8, 0u, 1u, 2u,
                                      &function) == V9X_STATUS_OK);
    CHECK(function == 0x00020102ul);
}

/* mad(8) g30.xyzw:F g4:F g5:F g6:F, Align16 3-source. */
static void test_mad(void)
{
    struct v9x_hsw_eu_inst inst;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[4];

    v9x_clear(&inst);
    inst.opcode = V9X_HSW_EU_OP_MAD;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.align16 = 1u;
    inst.dst.file = V9X_HSW_EU_FILE_GRF;
    inst.dst.nr = 30u;
    inst.dst.chan = 0xfu;
    inst.dst.type = V9X_HSW_EU_TYPE3_F;
    inst.src0.file = V9X_HSW_EU_FILE_GRF;
    inst.src0.nr = 4u;
    inst.src0.chan = V9X_HSW_EU_SWIZZLE_XYZW;
    inst.src0.type = V9X_HSW_EU_TYPE3_F;
    inst.src1.file = V9X_HSW_EU_FILE_GRF;
    inst.src1.nr = 5u;
    inst.src1.subnr = 16u;
    inst.src1.chan = V9X_HSW_EU_SWIZZLE_XYZW;
    inst.src2.file = V9X_HSW_EU_FILE_GRF;
    inst.src2.nr = 6u;
    inst.src2.chan = V9X_HSW_EU_SWIZZLE_XYZW;
    inst.src2.mod = V9X_HSW_EU_MOD_NEG;
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) == V9X_STATUS_OK);
    CHECK(out[0] == 0x0060015bul);
    /* dst reg 30 at 31:24, ChanEn xyzw at 20:17, src2 negate at 9:8. */
    CHECK(out[1] == 0x1e1e0200ul);
    /* src1 subnr 16 bytes = 4 dwords = 100b: low bits 00 in DW2 31:30,
     * high bit in DW3 0. */
    CHECK((out[2] >> 30) == 0ul && (out[3] & 1ul) == 1ul);
    CHECK(((out[2] >> 12) & 0xfful) == 4ul);
    CHECK(((out[3] >> 22) & 0xfful) == 6ul);
    CHECK(((out[3] >> 1) & 0xfful) == 5ul);
    CHECK(v9x_intel_hsw_eu_decode(out, &back) == V9X_STATUS_OK);
    CHECK(back.sources == 3u && back.dst.nr == 30u && back.dst.chan == 0xfu);
    CHECK(back.src1.subnr == 16u && back.src1.nr == 5u);
    CHECK(back.src2.mod == V9X_HSW_EU_MOD_NEG && back.src2.nr == 6u);
    CHECK(back.src0.chan == V9X_HSW_EU_SWIZZLE_XYZW);

    /* 3-source is Align16 only. */
    inst.align16 = 0u;
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* pln(8) g40<1>:F g4.0<0,1,0>:F g2<8,8,1>:F, Align1. */
static void test_pln_and_refusals(void)
{
    struct v9x_hsw_eu_inst inst;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[4];

    v9x_clear(&inst);
    inst.opcode = V9X_HSW_EU_OP_PLN;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    v9x_grf(&inst.dst, 40u, V9X_HSW_EU_TYPE_F);
    v9x_grf(&inst.src0, 4u, V9X_HSW_EU_TYPE_F);
    inst.src0.vstride = V9X_HSW_EU_VSTRIDE_0;
    inst.src0.width = V9X_HSW_EU_WIDTH_1;
    inst.src0.hstride = V9X_HSW_EU_HSTRIDE_0;
    v9x_grf(&inst.src1, 2u, V9X_HSW_EU_TYPE_F);
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) == V9X_STATUS_OK);
    CHECK(out[0] == 0x0060005aul);
    CHECK(out[2] == 0x00000080ul);
    CHECK(out[3] == 0x008d0040ul);
    CHECK(v9x_intel_hsw_eu_decode(out, &back) == V9X_STATUS_OK);
    CHECK(back.src0.vstride == 0u && back.src0.width == 0u);
    CHECK(back.src1.nr == 2u && back.src1.width == V9X_HSW_EU_WIDTH_8);

    inst.dst.nr = 128u;
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
    inst.dst.nr = 40u;
    inst.dst.file = 2u; /* reserved register file */
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
    inst.dst.file = V9X_HSW_EU_FILE_GRF;
    inst.align16 = 1u;
    inst.dst.subnr = 4u; /* Align16 addresses 16-byte halves only */
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
    inst.align16 = 0u;
    inst.dst.subnr = 0u;
    inst.opcode = 0x60u; /* reserved opcode */
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) == V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_intel_hsw_eu_encode(0, out) == V9X_STATUS_INVALID_ARGUMENT);
}

/* Phase D kernels: four movs or four plns into g112-g115, then the RT
 * write with EOT. Checked by decoding each instruction back. */
static void test_phase_d_kernels(void)
{
    static const v9x_u32 rgba[4] = {
        0x3f800000ul, 0x3e4ccccdul, 0x3f19999aul, 0x3f800000ul
    };
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[20];
    v9x_u32 used;
    v9x_u32 c;

    CHECK(v9x_intel_hsw_ps_kernel_constant(out, 20ul, rgba, &used) ==
          V9X_STATUS_OK && used == 20ul);
    for (c = 0ul; c < 4ul; ++c) {
        CHECK(v9x_intel_hsw_eu_decode(out + 4ul * c, &back) ==
              V9X_STATUS_OK);
        CHECK(back.opcode == V9X_HSW_EU_OP_MOV &&
              back.exec_size == V9X_HSW_EU_EXEC_8 &&
              back.dst.nr == 112ul + c &&
              back.dst.type == V9X_HSW_EU_TYPE_F &&
              back.src0.file == V9X_HSW_EU_FILE_IMM &&
              back.src0.imm == rgba[c]);
    }
    CHECK(out[3] == 0x3f800000ul && out[7] == 0x3e4ccccdul);
    /* The write: SFID 5, src0 g112, mlen 4, rlen 0, no header, SIMD8
     * single source low (100b), last RT, BTI 0, EOT. */
    CHECK(out[16] == 0x05600031ul);
    CHECK(out[19] == 0x88031400ul);
    CHECK(v9x_intel_hsw_eu_decode(out + 16, &back) == V9X_STATUS_OK &&
          back.src0.nr == 112u && back.eot == 1u &&
          back.dst.file == V9X_HSW_EU_FILE_ARF && back.dst.nr == 0u);
    CHECK(v9x_intel_hsw_ps_kernel_constant(out, 16ul, rgba, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);

    CHECK(v9x_intel_hsw_ps_kernel_interpolated(out, 20ul, 4u, &used) ==
          V9X_STATUS_OK && used == 20ul);
    for (c = 0ul; c < 4ul; ++c) {
        CHECK(v9x_intel_hsw_eu_decode(out + 4ul * c, &back) ==
              V9X_STATUS_OK);
        CHECK(back.opcode == V9X_HSW_EU_OP_PLN &&
              back.dst.nr == 112ul + c &&
              back.src0.nr == 4ul + c / 2ul &&
              back.src0.subnr == (c % 2ul) * 16ul &&
              back.src0.vstride == V9X_HSW_EU_VSTRIDE_0 &&
              back.src0.width == V9X_HSW_EU_WIDTH_1 &&
              back.src1.nr == 2u && back.src1.width == V9X_HSW_EU_WIDTH_8);
    }
    /* pln g112 g4.0<0;1,0> g2<8;8,1>: DW2 is src0 at register 4, byte 0,
     * region <0;1,0>; DW3 src1 at register 2, <8;8,1>. */
    CHECK(out[0] == 0x0060005aul && out[2] == 0x00000080ul &&
          out[3] == 0x008d0040ul);
    CHECK(out[6] == 0x00000090ul);
    CHECK(out[19] == 0x88031400ul);
    CHECK(v9x_intel_hsw_ps_kernel_interpolated(out, 20ul, 3u, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* Phase E generator: instruction counts per mode, the sample send, and
 * the fog's negated immediate. */
static void test_phase_e_generator(void)
{
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[256];
    v9x_u32 used;

    desc.stage0 = V9X_HSW_PS_MODULATE;
    desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    desc.color_key = 0ul;
    desc.kill_by_mask = 0u;
    desc.fog = 0u;
    desc.specular = 0u;
    desc.fog_rgb[0] = desc.fog_rgb[1] = desc.fog_rgb[2] = 0ul;
    /* 4 pln diffuse, 2 pln uv, sample, 4 mul, write. */
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 48ul);
    /* The sample: SFID 2, dst g32, src g28, mlen 2, rlen 4, SIMD8 (1 at
     * 18:17), type 0, sampler 0, BTI 1, no EOT. */
    CHECK(out[24] == 0x02600031ul && out[27] == 0x04420001ul);
    CHECK(v9x_intel_hsw_eu_decode(out + 24, &back) == V9X_STATUS_OK &&
          back.dst.nr == 32u && back.src0.nr == 28u && back.eot == 0u);
    /* The uv planes: attribute 2, registers g8 bytes 0 and 16. */
    CHECK(v9x_intel_hsw_eu_decode(out + 20, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_PLN && back.dst.nr == 29u &&
          back.src0.nr == 8u && back.src0.subnr == 16u);
    CHECK(v9x_intel_hsw_eu_decode(out + 28, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_MUL && back.saturate == 1u &&
          back.dst.nr == 112u && back.src0.nr == 32u && back.src1.nr == 20u);
    CHECK(out[47] == 0x88031400ul);

    desc.stage0 = V9X_HSW_PS_TEXTURE;
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 32ul);

    desc.stage0 = V9X_HSW_PS_DIFFUSE;
    desc.fog = 1u;
    desc.specular = 0u;
    desc.fog_rgb[0] = 0x3f000000ul; /* 0.5 */
    /* 4 pln, fog pln, 4 mov, 3 x (add, mul, add), write. */
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 76ul);
    CHECK(v9x_intel_hsw_eu_decode(out + 16, &back) == V9X_STATUS_OK &&
          back.dst.nr == 27u && back.src0.nr == 7u &&
          back.src0.subnr == 16u);
    CHECK(out[39] == 0xbf000000ul);
    CHECK(v9x_intel_hsw_eu_decode(out + 44, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_ADD && back.saturate == 1u &&
          back.src1.file == V9X_HSW_EU_FILE_IMM &&
          back.src1.imm == 0x3f000000ul);

    desc.stage0 = V9X_HSW_PS_MODULATE;
    desc.stage1 = V9X_HSW_PS_MODULATE_TEX1;
    desc.fog = 0u;
    desc.specular = 0u;
    /* 4 pln, 2 pln, sample, 2 pln, sample, 4 mul, 4 mul, write. */
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 76ul);
    /* Texture 1: BTI 2 and, since render interface step 4, its own
     * sampler, 1 at 11:8 - unit 1's filter and addressing are not unit
     * 0's. */
    CHECK(out[39] == 0x04420102ul);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 40ul, &desc, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
    desc.stage0 = (v9x_u8)(V9X_HSW_PS_STAGE0_LAST + 1u);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* Phase F2: modulate with the texture's alpha, and the specular add. */
static void test_phase_f2_generator(void)
{
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[256];
    v9x_u32 used;

    desc.stage0 = V9X_HSW_PS_MODULATE_TEXALPHA;
    desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    desc.color_key = 0ul;
    desc.kill_by_mask = 0u;
    desc.fog = 0u;
    desc.fog_rgb[0] = desc.fog_rgb[1] = desc.fog_rgb[2] = 0ul;
    desc.specular = 1u;
    /* 4 pln diffuse, 3 pln specular, 2 pln uv, sample, 3 mul + mov,
     * 3 add, write: 18 instructions. */
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 72ul);
    /* Specular R from attribute 1, component 0: g6 byte 0, into g24. */
    CHECK(v9x_intel_hsw_eu_decode(out + 16, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_PLN && back.dst.nr == 24u &&
          back.src0.nr == 6u && back.src0.subnr == 0u);
    /* Alpha: a mov from the texture's alpha, g35. */
    CHECK(v9x_intel_hsw_eu_decode(out + 52, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_MOV && back.dst.nr == 115u &&
          back.src0.nr == 35u);
    /* Then g112 += g24, saturated. */
    CHECK(v9x_intel_hsw_eu_decode(out + 56, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_ADD && back.saturate == 1u &&
          back.dst.nr == 112u && back.src0.nr == 112u &&
          back.src1.nr == 24u);
    desc.stage0 = (v9x_u8)(V9X_HSW_PS_STAGE0_LAST + 1u);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* The four floats' bits a kernel's key test reads, run as the EU would:
 * three adds, two sel.ge of magnitudes, cmp.g into f0.0. 1 when the pixel
 * is kept. */
static float v9x_key_reg[128];

static float v9x_key_operand(const struct v9x_hsw_eu_operand *op)
{
    union {
        v9x_u32 u;
        float f;
    } bits;
    float value;

    if (op->file == V9X_HSW_EU_FILE_IMM) {
        bits.u = op->imm;
        return bits.f;
    }
    value = v9x_key_reg[op->nr];
    if (op->mod == V9X_HSW_EU_MOD_ABS && value < 0.0f) {
        value = -value;
    }
    return value;
}

static int v9x_key_keeps(const v9x_u32 *kernel, float r, float g, float b)
{
    struct v9x_hsw_eu_inst inst;
    float x;
    float y;
    v9x_u32 i;
    int kept = -1;

    v9x_key_reg[32] = r;
    v9x_key_reg[33] = g;
    v9x_key_reg[34] = b;
    for (i = 0ul; i < 6ul; ++i) {
        CHECK(v9x_intel_hsw_eu_decode(kernel + 4ul * i, &inst) ==
              V9X_STATUS_OK);
        CHECK(inst.exec_size == V9X_HSW_EU_EXEC_8 && inst.pred_ctrl == 0u);
        x = v9x_key_operand(&inst.src0);
        y = v9x_key_operand(&inst.src1);
        if (inst.opcode == V9X_HSW_EU_OP_ADD) {
            v9x_key_reg[inst.dst.nr] = x + y;
        } else if (inst.opcode == V9X_HSW_EU_OP_SEL) {
            CHECK(inst.cond_mod == V9X_HSW_EU_COND_GE);
            v9x_key_reg[inst.dst.nr] = x >= y ? x : y;
        } else {
            CHECK(inst.opcode == V9X_HSW_EU_OP_CMP && i == 5ul);
            CHECK(inst.cond_mod == V9X_HSW_EU_COND_G);
            CHECK(inst.dst.file == V9X_HSW_EU_FILE_ARF);
            CHECK(inst.flag_reg == 0u && inst.flag_subreg == 0u);
            kept = x > y;
        }
    }
    return kept;
}

/* A source colour key (GitHub issue 91, Incoming): the test straight after
 * unit 0's sample, then the write killed - predicated on Haswell, by the
 * header's pixel mask on Ivy Bridge and Sandy Bridge. */
static void test_color_key_generator(void)
{
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_eu_inst back;
    v9x_u32 plain[256];
    v9x_u32 out[256];
    v9x_u32 used;
    v9x_u32 plain_used;
    v9x_u32 i;

    desc.stage0 = V9X_HSW_PS_TEXTURE;
    desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    desc.fog = 0u;
    desc.specular = 0u;
    desc.fog_rgb[0] = desc.fog_rgb[1] = desc.fog_rgb[2] = 0ul;
    desc.color_key = 0ul;
    desc.kill_by_mask = 0u;
    CHECK(v9x_intel_hsw_ps_kernel_build(plain, 256ul, &desc, &plain_used) ==
          V9X_STATUS_OK && plain_used == 32ul);

    /* 2 pln, sample, 6 of key test, 4 mov, the write. */
    desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, 0x07e0ul);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 56ul);
    for (i = 0ul; i < 12ul; ++i) {
        CHECK(out[i] == plain[i]);
    }
    for (i = 0ul; i < 16ul; ++i) {
        CHECK(out[36ul + i] == plain[12ul + i]);
    }
    /* The write is the plain one under (+f0.0). */
    CHECK(out[52] == (plain[28] | 0x00010000ul) && out[53] == plain[29] &&
          out[54] == plain[30] && out[55] == plain[31]);
    CHECK(v9x_key_keeps(out + 12, 0.0f, 1.0f, 0.0f) == 0);
    CHECK(v9x_key_keeps(out + 12, 0.0f, 62.0f / 63.0f, 0.0f) == 1);
    CHECK(v9x_key_keeps(out + 12, 1.0f / 31.0f, 1.0f, 0.0f) == 1);
    CHECK(v9x_key_keeps(out + 12, 0.0f, 1.0f, 1.0f / 31.0f) == 1);

    /* Black in 565, and each other layout's fields in their places. */
    desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, 0ul);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 56ul);
    CHECK(v9x_key_keeps(out + 12, 0.0f, 0.0f, 0.0f) == 0);
    CHECK(v9x_key_keeps(out + 12, 0.0f, 1.0f / 63.0f, 0.0f) == 1);
    desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_555,
                                    (3ul << 10) | (5ul << 5) | 7ul);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK);
    CHECK(v9x_key_keeps(out + 12, 3.0f / 31.0f, 5.0f / 31.0f,
                        7.0f / 31.0f) == 0);
    CHECK(v9x_key_keeps(out + 12, 3.0f / 31.0f, 6.0f / 31.0f,
                        7.0f / 31.0f) == 1);
    desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_444, 0x0357ul);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK);
    CHECK(v9x_key_keeps(out + 12, 3.0f / 15.0f, 5.0f / 15.0f,
                        7.0f / 15.0f) == 0);
    CHECK(v9x_key_keeps(out + 12, 4.0f / 15.0f, 5.0f / 15.0f,
                        7.0f / 15.0f) == 1);
    desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_888, 0x00102030ul);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK);
    CHECK(v9x_key_keeps(out + 12, 16.0f / 255.0f, 32.0f / 255.0f,
                        48.0f / 255.0f) == 0);
    CHECK(v9x_key_keeps(out + 12, 16.0f / 255.0f, 32.0f / 255.0f,
                        49.0f / 255.0f) == 1);

    /* Sixteen wide, as Haswell's kernels run (V9X_HSW_TUNED_HASWELL): the
     * three differences in register pairs of their own, clear of the
     * texel's g44-g51, and the plain 16-wide write under (+f0.0). */
    desc.color_key = 0ul;
    v9x_intel_hsw_ps_set_simd16(1);
    CHECK(v9x_intel_hsw_ps_kernel_build(plain, 256ul, &desc, &plain_used) ==
          V9X_STATUS_OK && plain_used == 32ul);
    desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, 0x07e0ul);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 56ul);
    v9x_intel_hsw_ps_set_simd16(0);
    for (i = 0ul; i < 3ul; ++i) {
        CHECK(v9x_intel_hsw_eu_decode(out + 12ul + 4ul * i, &back) ==
                  V9X_STATUS_OK &&
              back.opcode == V9X_HSW_EU_OP_ADD &&
              back.exec_size == V9X_HSW_EU_EXEC_16 &&
              back.dst.nr == 60ul + 2ul * i &&
              back.src0.nr == 44ul + 2ul * i);
    }
    CHECK(out[52] == (plain[28] | 0x00010000ul) && out[53] == plain[29] &&
          out[54] == plain[30] && out[55] == plain[31]);

    /* No such layout, and a key with no texture to test. */
    desc.color_key = V9X_HSW_PS_KEY(5ul, 0ul);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
    desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, 0ul);
    desc.stage0 = V9X_HSW_PS_DIFFUSE;
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* Ivy Bridge: and(1) g1.14:UW f0.0:UW g1.14:UW, g0-g1 to g110-g111,
     * and the write from g110, six registers with their header, not
     * predicated: mlen 6 at 28:25, header 19, the plain write's 31400h. */
    desc.stage0 = V9X_HSW_PS_TEXTURE;
    desc.kill_by_mask = 1u;
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 68ul);
    CHECK(v9x_intel_hsw_eu_decode(out + 52, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_AND && back.mask_disable == 1u &&
          back.exec_size == V9X_HSW_EU_EXEC_1 && back.dst.nr == 1u &&
          back.dst.subnr == 28u && back.src0.file == V9X_HSW_EU_FILE_ARF &&
          back.src0.nr == 0x30u && back.src1.nr == 1u &&
          back.src1.subnr == 28u);
    for (i = 0ul; i < 2ul; ++i) {
        CHECK(v9x_intel_hsw_eu_decode(out + 56ul + 4ul * i, &back) ==
                  V9X_STATUS_OK &&
              back.opcode == V9X_HSW_EU_OP_MOV && back.mask_disable == 1u &&
              back.dst.nr == 110u + i && back.src0.nr == i);
    }
    CHECK(v9x_intel_hsw_eu_decode(out + 64, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_SEND && back.eot == 1u &&
          back.pred_ctrl == 0u && back.src0.nr == 110u &&
          (out[67] & 0x7ffffffful) == 0x0c0b1400ul);

    /* Sandy Bridge: the mask, then g0-g1 and the colours to m1-m6. */
    CHECK(v9x_intel_snb_ps_kernel_build(plain, 256ul, &desc, &plain_used) ==
          V9X_STATUS_OK && plain_used == 92ul);
    CHECK(v9x_intel_hsw_eu_decode(plain + 60, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_AND);
    CHECK((plain[91] & 0x7ffffffful) == 0x0c099400ul);
}

/* INPUT, general colour op 5 (a decal, GitHub issue 50): each colour
 * component the diffuse's (g20-g22) moved as it is, the texture sampled
 * for its alpha alone: REPLACE moves the texel's alpha (g35), MODULATE
 * multiplies it by the diffuse's (g23). No colour component is a product
 * of the texel. */
static void test_input_generator(void)
{
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[256];
    v9x_u32 used;
    v9x_u32 i;
    unsigned int colour_moves = 0u;
    unsigned int colour_texel = 0u;
    unsigned int alpha_from_texel = 0u;

    desc.stage0 = V9X_HSW_PS_STAGE0_OPS(V9X_HSW_PS_OP_INPUT,
                                        V9X_HSW_PS_AOP_REPLACE);
    desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    desc.color_key = 0ul;
    desc.kill_by_mask = 0u;
    desc.fog = 0u;
    desc.fog_rgb[0] = desc.fog_rgb[1] = desc.fog_rgb[2] = 0ul;
    desc.specular = 0u;
    CHECK(desc.stage0 <= V9X_HSW_PS_STAGE0_LAST);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK);
    for (i = 0ul; i + 4ul <= used; i += 4ul) {
        if (v9x_intel_hsw_eu_decode(out + i, &back) != V9X_STATUS_OK) {
            continue;
        }
        if (back.dst.nr >= 112u && back.dst.nr <= 114u) {
            if (back.opcode == V9X_HSW_EU_OP_MOV &&
                back.src0.nr == (v9x_u8)(20u + (back.dst.nr - 112u))) {
                ++colour_moves;
            }
            if (back.src0.nr >= 32u && back.src0.nr <= 35u) {
                ++colour_texel;
            }
        }
        if (back.dst.nr == 115u && back.opcode == V9X_HSW_EU_OP_MOV &&
            back.src0.nr == 35u) {
            ++alpha_from_texel;
        }
    }
    CHECK(colour_moves == 3u);
    CHECK(colour_texel == 0u);
    CHECK(alpha_from_texel == 1u);

    /* The alpha modulated instead: one saturated mul of the texel's alpha
     * by the diffuse's. */
    desc.stage0 = V9X_HSW_PS_STAGE0_OPS(V9X_HSW_PS_OP_INPUT,
                                        V9X_HSW_PS_AOP_MODULATE);
    CHECK(desc.stage0 == V9X_HSW_PS_STAGE0_LAST);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK);
    alpha_from_texel = 0u;
    for (i = 0ul; i + 4ul <= used; i += 4ul) {
        if (v9x_intel_hsw_eu_decode(out + i, &back) == V9X_STATUS_OK &&
            back.dst.nr == 115u && back.opcode == V9X_HSW_EU_OP_MUL &&
            back.src0.nr == 35u && back.src1.nr == 23u &&
            back.saturate == 1u) {
            ++alpha_from_texel;
        }
    }
    CHECK(alpha_from_texel == 1u);

    /* As stage 1, over stage 0's result. */
    desc.stage0 = V9X_HSW_PS_TEXTURE;
    desc.stage1 = V9X_HSW_PS_STAGE1_OPS(V9X_HSW_PS_OP_INPUT,
                                        V9X_HSW_PS_AOP_INPUT);
    CHECK(desc.stage1 <= V9X_HSW_PS_STAGE1_LAST);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK);
}

/* MODULATE2X, general colour op 4: each colour component a mul, then that
 * added to itself with saturation (2 C Ct, clamped as D3D clamps); the
 * alpha as its own op says. */
static void test_modulate2x_generator(void)
{
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[256];
    v9x_u32 used;

    desc.stage0 = V9X_HSW_PS_STAGE0_OPS(V9X_HSW_PS_OP_MODULATE2X,
                                        V9X_HSW_PS_AOP_MODULATE);
    desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    desc.color_key = 0ul;
    desc.kill_by_mask = 0u;
    desc.fog = 0u;
    desc.fog_rgb[0] = desc.fog_rgb[1] = desc.fog_rgb[2] = 0ul;
    desc.specular = 0u;
    CHECK(desc.stage0 < V9X_HSW_PS_STAGE0_LAST);
    /* 4 pln, 2 pln, sample, 3 x (mul, add), mul, write: 15. */
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 60ul);
    /* Red: g112 = Ct (g32) x C (g20), unsaturated, then g112 + g112,
     * saturated. */
    CHECK(v9x_intel_hsw_eu_decode(out + 28, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_MUL && back.saturate == 0u &&
          back.dst.nr == 112u && back.src0.nr == 32u &&
          back.src1.nr == 20u);
    CHECK(v9x_intel_hsw_eu_decode(out + 32, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_ADD && back.saturate == 1u &&
          back.dst.nr == 112u && back.src0.nr == 112u &&
          back.src1.nr == 112u);
    /* Alpha: one saturated mul. */
    CHECK(v9x_intel_hsw_eu_decode(out + 52, &back) == V9X_STATUS_OK &&
          back.opcode == V9X_HSW_EU_OP_MUL && back.saturate == 1u &&
          back.dst.nr == 115u);

    /* Stage 1 doubling stage 0's result in place: g112 = Ct1 x g112. */
    desc.stage0 = V9X_HSW_PS_TEXTURE;
    desc.stage1 = V9X_HSW_PS_STAGE1_OPS(V9X_HSW_PS_OP_MODULATE2X,
                                        V9X_HSW_PS_AOP_INPUT);
    CHECK(desc.stage1 <= V9X_HSW_PS_STAGE1_LAST);
    CHECK(v9x_intel_hsw_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK);
}

/*
 * The URB write's function control (Vol 7 p316-323): WRITE_HWORD 0 in 2:0,
 * offset 13:3, interleaved 14, complete 15.
 */
static void test_urb_write_fc(void)
{
    v9x_u32 function = 0ul;

    CHECK(v9x_intel_hsw_eu_urb_write_fc(0ul, 1u, 1u, &function) ==
          V9X_STATUS_OK && function == 0x0000c000ul);
    CHECK(v9x_intel_hsw_eu_urb_write_fc(2ul, 1u, 0u, &function) ==
          V9X_STATUS_OK && function == 0x00004010ul);
    CHECK(v9x_intel_hsw_eu_urb_write_fc(0x7fful, 0u, 0u, &function) ==
          V9X_STATUS_OK && function == 0x00003ff8ul);
    CHECK(v9x_intel_hsw_eu_urb_write_fc(0x800ul, 0u, 0u, &function) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_eu_urb_write_fc(0ul, 2u, 0u, &function) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_eu_urb_write_fc(0ul, 0u, 0u, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* dph(8) g20.x:F g3.xyzw:F g1.xyzw<0>:F, Align16: a two-source opcode the
 * encoder now accepts, and which decodes back. */
static void test_dph(void)
{
    struct v9x_hsw_eu_inst inst;
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[4];

    v9x_clear(&inst);
    inst.opcode = V9X_HSW_EU_OP_DPH;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.align16 = 1u;
    v9x_grf(&inst.dst, 20u, V9X_HSW_EU_TYPE_F);
    inst.dst.chan = V9X_HSW_EU_MASK_X;
    v9x_grf(&inst.src0, 3u, V9X_HSW_EU_TYPE_F);
    inst.src0.vstride = V9X_HSW_EU_VSTRIDE_4;
    inst.src0.chan = V9X_HSW_EU_SWIZZLE_XYZW;
    v9x_grf(&inst.src1, 1u, V9X_HSW_EU_TYPE_F);
    inst.src1.vstride = V9X_HSW_EU_VSTRIDE_0;
    inst.src1.chan = V9X_HSW_EU_SWIZZLE_XYZW;
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) == V9X_STATUS_OK);
    CHECK(out[0] == 0x00600155ul);
    CHECK(v9x_intel_hsw_eu_decode(out, &back) == V9X_STATUS_OK);
    CHECK(back.opcode == V9X_HSW_EU_OP_DPH && back.sources == 2u);
    CHECK(back.dst.nr == 20u && back.dst.chan == V9X_HSW_EU_MASK_X);
    CHECK(back.src0.vstride == V9X_HSW_EU_VSTRIDE_4 &&
          back.src0.chan == V9X_HSW_EU_SWIZZLE_XYZW);
    CHECK(back.src1.nr == 1u && back.src1.vstride == V9X_HSW_EU_VSTRIDE_0);
}

/*
 * Step 3's vertex kernel, instruction by instruction against the register
 * map in intel_hsw_eu.h: header, VUE header slot, four DP4s, four copies,
 * one URB write. Twelve instructions.
 */
static void test_vs_kernel_position(void)
{
    struct v9x_hsw_eu_inst back;
    v9x_u32 out[64];
    v9x_u32 used = 0ul;
    unsigned int row;
    unsigned int index;

    CHECK(v9x_intel_hsw_vs_kernel_position(out, 64ul, &used) ==
          V9X_STATUS_OK);
    CHECK(used == 48ul);

    /* mov(8) g112<1>:UD g0<8,8,1>:UD, NoMask. */
    CHECK(v9x_intel_hsw_eu_decode(out, &back) == V9X_STATUS_OK);
    CHECK(back.opcode == V9X_HSW_EU_OP_MOV && back.align16 == 0u &&
          back.mask_disable == 1u && back.exec_size == V9X_HSW_EU_EXEC_8 &&
          back.dst.nr == 112u && back.dst.type == V9X_HSW_EU_TYPE_UD &&
          back.src0.nr == 0u);

    /* or(1) g112.5<1>:UD g0.5<0,1,0>:UD 0xff00:UD, NoMask. */
    CHECK(v9x_intel_hsw_eu_decode(out + 4, &back) == V9X_STATUS_OK);
    CHECK(back.opcode == V9X_HSW_EU_OP_OR && back.align16 == 0u &&
          back.mask_disable == 1u && back.exec_size == V9X_HSW_EU_EXEC_1 &&
          back.dst.nr == 112u && back.dst.subnr == 20u &&
          back.src0.nr == 0u && back.src0.subnr == 20u &&
          back.src0.vstride == V9X_HSW_EU_VSTRIDE_0 &&
          back.src1.file == V9X_HSW_EU_FILE_IMM && back.src1.imm == 0xff00ul);

    /* mov(8) g113<1>:F 0.0F: the VUE header slot for both vertices. */
    CHECK(v9x_intel_hsw_eu_decode(out + 8, &back) == V9X_STATUS_OK);
    CHECK(back.opcode == V9X_HSW_EU_OP_MOV && back.dst.nr == 113u &&
          back.src0.file == V9X_HSW_EU_FILE_IMM && back.src0.imm == 0ul);

    /* dp4(8) g114.<r>:F g3.xyzw<4>:F g(1 + r/2).((r%2)*16).xyzw<0>:F. */
    for (row = 0u; row < 4u; ++row) {
        CHECK(v9x_intel_hsw_eu_decode(out + 12 + 4 * row, &back) ==
              V9X_STATUS_OK);
        CHECK(back.opcode == V9X_HSW_EU_OP_DP4 && back.align16 == 1u &&
              back.exec_size == V9X_HSW_EU_EXEC_8);
        CHECK(back.dst.nr == 114u && back.dst.chan == (v9x_u8)(1u << row));
        CHECK(back.src0.nr == 3u && back.src0.vstride == V9X_HSW_EU_VSTRIDE_4 &&
              back.src0.chan == V9X_HSW_EU_SWIZZLE_XYZW);
        CHECK(back.src1.nr == (v9x_u8)(1u + row / 2u) &&
              back.src1.subnr == (v9x_u8)((row % 2u) * 16u) &&
              back.src1.vstride == V9X_HSW_EU_VSTRIDE_0 &&
              back.src1.chan == V9X_HSW_EU_SWIZZLE_XYZW);
    }

    /* mov(8) g(115 + i) g(4 + i): the four attributes, whole registers. */
    for (index = 0u; index < 4u; ++index) {
        CHECK(v9x_intel_hsw_eu_decode(out + 28 + 4 * index, &back) ==
              V9X_STATUS_OK);
        CHECK(back.opcode == V9X_HSW_EU_OP_MOV && back.align16 == 0u &&
              back.dst.nr == (v9x_u8)(115u + index) &&
              back.src0.nr == (v9x_u8)(4u + index) &&
              back.src0.vstride == V9X_HSW_EU_VSTRIDE_8);
    }

    /* send(8) null g112 URB write: mlen 7, header, complete, interleaved,
     * offset 0, EOT. */
    CHECK(v9x_intel_hsw_eu_decode(out + 44, &back) == V9X_STATUS_OK);
    CHECK(back.opcode == V9X_HSW_EU_OP_SEND && back.sfid == V9X_HSW_SFID_URB &&
          back.eot == 1u && back.src0.nr == 112u &&
          back.dst.file == V9X_HSW_EU_FILE_ARF);
    CHECK(back.desc == 0x0e08c000ul);

    /* Too little room is refused, not truncated. */
    CHECK(v9x_intel_hsw_vs_kernel_position(out, 47ul, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_vs_kernel_position(0, 64ul, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * Sandy Bridge: the MRF file and the Gen6 descriptors. Expected words by
 * hand: register file 10b, the sampler's SIMD8 (1) at 17:16, the render
 * cache's RT write (12) at 16:13 (intel_hsw_eu.h).
 */
static void test_snb_sends_and_kernel(void)
{
    struct v9x_hsw_eu_inst inst;
    struct v9x_hsw_ps_desc desc;
    v9x_u32 out[256];
    v9x_u32 hsw[256];
    v9x_u32 function;
    v9x_u32 used;
    v9x_u32 hsw_used;
    v9x_u32 index;

    CHECK(v9x_intel_snb_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8, 0u, 0u, 1u,
                                      &function) == V9X_STATUS_OK &&
          function == 0x00010001ul);
    CHECK(v9x_intel_snb_eu_sampler_fc(V9X_HSW_SAMPLER_SIMD8, 0x10u, 0u, 1u,
                                      &function) ==
          V9X_STATUS_INVALID_ARGUMENT);   /* four type bits on Gen6 */
    CHECK(v9x_intel_snb_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0u,
                                       &function) == V9X_STATUS_OK &&
          function == 0x00019400ul);
    CHECK(v9x_intel_snb_eu_rt_write_fc(1u, 0u, V9X_HSW_RT_SIMD8_LO, 0xffu,
                                       &function) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* mov(8) m1<1>:UD g28<8;8,1>:UD {NoMask} */
    v9x_clear(&inst);
    inst.opcode = V9X_HSW_EU_OP_MOV;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.mask_disable = 1u;
    v9x_grf(&inst.dst, 1u, V9X_HSW_EU_TYPE_UD);
    inst.dst.file = V9X_SNB_EU_FILE_MRF;
    v9x_grf(&inst.src0, 28u, V9X_HSW_EU_TYPE_UD);
    CHECK(v9x_intel_snb_eu_encode(&inst, out) == V9X_STATUS_OK);
    CHECK(out[0] == 0x00600201ul && out[1] == 0x20200022ul &&
          out[2] == 0x008d0380ul && out[3] == 0ul);
    /* Gen7 reserves the file. */
    CHECK(v9x_intel_hsw_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* 24 MRFs. */
    inst.dst.nr = 24u;
    CHECK(v9x_intel_snb_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* Write-only: not a MOV's source. */
    inst.dst.nr = 1u;
    inst.dst.file = V9X_HSW_EU_FILE_GRF;
    inst.src0.file = V9X_SNB_EU_FILE_MRF;
    inst.src0.nr = 1u;
    CHECK(v9x_intel_snb_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* Not a math destination on Gen6. */
    v9x_clear(&inst);
    inst.opcode = V9X_HSW_EU_OP_MATH;
    inst.exec_size = V9X_HSW_EU_EXEC_8;
    inst.cond_mod = V9X_HSW_EU_MATH_INV;
    v9x_grf(&inst.dst, 1u, V9X_HSW_EU_TYPE_F);
    inst.dst.file = V9X_SNB_EU_FILE_MRF;
    v9x_grf(&inst.src0, 2u, V9X_HSW_EU_TYPE_F);
    v9x_grf(&inst.src1, 2u, V9X_HSW_EU_TYPE_F);
    CHECK(v9x_intel_snb_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* Nor src1 of anything. */
    inst.opcode = V9X_HSW_EU_OP_MUL;
    inst.dst.file = V9X_HSW_EU_FILE_GRF;
    inst.src1.file = V9X_SNB_EU_FILE_MRF;
    CHECK(v9x_intel_snb_eu_encode(&inst, out) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* The MODULATE kernel: Gen7's, with the sends rebuilt. */
    desc.stage0 = V9X_HSW_PS_MODULATE;
    desc.stage1 = V9X_HSW_PS_STAGE1_NONE;
    desc.color_key = 0ul;
    desc.kill_by_mask = 0u;
    desc.fog = 0u;
    desc.specular = 0u;
    desc.fog_rgb[0] = desc.fog_rgb[1] = desc.fog_rgb[2] = 0ul;
    CHECK(v9x_intel_hsw_ps_kernel_build(hsw, 256ul, &desc, &hsw_used) ==
          V9X_STATUS_OK && hsw_used == 48ul);
    /* 6 pln, 2 mov, sample, 4 mul, 4 mov, write. */
    CHECK(v9x_intel_snb_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 72ul);
    for (index = 0ul; index < 24ul; ++index) {
        CHECK(out[index] == hsw[index]);   /* the planes, unchanged */
    }
    /* u, v to m1, m2. */
    CHECK(out[24] == 0x00600201ul && out[25] == 0x20200022ul &&
          out[26] == 0x008d0380ul);
    CHECK(out[28] == 0x00600201ul && out[29] == 0x20400022ul &&
          out[30] == 0x008d03a0ul);
    /* send(8) g32:UW m1:UD, SFID 2, mlen 2, rlen 4, SIMD8 at 17:16. */
    CHECK(out[32] == 0x02600031ul && out[33] == 0x24000c49ul &&
          out[34] == 0x008d0020ul && out[35] == 0x04410001ul);
    for (index = 0ul; index < 16ul; ++index) {
        CHECK(out[36ul + index] == hsw[28ul + index]);   /* the muls */
    }
    /* g112-g115 to m1-m4. */
    CHECK(out[53] == 0x20200022ul && out[54] == 0x008d0e00ul);
    CHECK(out[65] == 0x20800022ul && out[66] == 0x008d0e60ul);
    /* send(8) null m1:UD, SFID 5, mlen 4, RT write at 16:13, last RT,
     * SIMD8_LO, EOT. */
    CHECK(out[68] == 0x05600031ul && out[69] == 0x20000c40ul &&
          out[70] == 0x008d0020ul && out[71] == 0x88019400ul);

    /* Two stages: the second sample from m1 too, its own sampler, BTI 2. */
    desc.stage1 = V9X_HSW_PS_MODULATE_TEX1;
    /* Gen7's 76 dwords, two pairs of sample MOVs and the four write
     * MOVs: 108; the second sample at 52 (6 pln, 2 mov, sample, 2 pln,
     * 2 mov). */
    CHECK(v9x_intel_snb_ps_kernel_build(out, 256ul, &desc, &used) ==
          V9X_STATUS_OK && used == 108ul);
    CHECK(out[52] == 0x02600031ul && out[54] == 0x008d0020ul &&
          out[55] == 0x04410102ul);
    CHECK(v9x_intel_snb_ps_kernel_build(out, 70ul, &desc, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

unsigned int v9x_run_intel_hsw_eu_tests(void)
{
    failures = 0u;
    test_snb_sends_and_kernel();
    test_urb_write_fc();
    test_dph();
    test_vs_kernel_position();
    test_phase_f2_generator();
    test_modulate2x_generator();
    test_input_generator();
    test_color_key_generator();
    test_phase_e_generator();
    test_phase_d_kernels();
    test_mov();
    test_add_immediate();
    test_send_rt_write();
    test_mad();
    test_pln_and_refusals();
    return failures;
}
