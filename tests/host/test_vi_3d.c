#include <stdio.h>
#include <string.h>

#include "velocity9x/gfx9_standard.h"
#include "velocity9x/vi_3d.h"
#include "velocity9x/vi_shader.h"
#include "velocity9x/vi_clear_state.h"
#include "velocity9x/vi_gpu_init.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* The encoders against LLVM's GFX8 assembler tests, the little-endian
 * bytes read as a dword (build\external\carrizo\llvm-mc\). */
static void test_encodings(void)
{
    v9x_u32 out[2];

    /* gfx8_asm_vop1.s: v_mov_b32 v5, s1 [01 02 0a 7e]; v5, 0 [80 02 0a 7e]. */
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 5ul, 1ul) == 0x7e0a0201ul);
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 5ul, V9X_VI_INLINE_INT(0)) ==
          0x7e0a0280ul);
    /* gfx8_asm_vop2.s: v_cndmask_b32 v5, v1, v2, vcc [01 05 0a 00]. */
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_CNDMASK_B32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x000a0501ul);
    /* gfx8_asm_vopc.s: v_cmp_eq_u32 vcc, s1, v2 [01 04 94 7d];
     * vcc, -1, v2 [c1 04 94 7d]. */
    CHECK(v9x_vi_vopc(V9X_VI_VOPC_CMP_EQ_U32, 1ul, 2ul) == 0x7d940401ul);
    CHECK(v9x_vi_vopc(V9X_VI_VOPC_CMP_EQ_U32, 0xc1ul, 2ul) == 0x7d9404c1ul);
    /* exp.s: exp mrt0 v4, v3, v2, v1 done [0f 08 00 c4 04 03 02 01]. */
    CHECK(v9x_vi_exp(V9X_VI_EXP_MRT0, 1, 0, 4ul, 3ul, 2ul, 1ul, out) == 2ul);
    CHECK(out[0] == 0xc400080ful);
    CHECK(out[1] == 0x01020304ul);
    /* gfx8_asm_exp.s: exp pos0 v0 x4 [cf 00 00 c4], param0 [0f 02 00 c4],
     * mrt0 vm [0f 10 00 c4]. */
    (void)v9x_vi_exp(V9X_VI_EXP_POS0, 0, 0, 0ul, 0ul, 0ul, 0ul, out);
    CHECK(out[0] == 0xc40000cful);
    CHECK(out[1] == 0ul);
    (void)v9x_vi_exp(V9X_VI_EXP_PARAM0, 0, 0, 0ul, 0ul, 0ul, 0ul, out);
    CHECK(out[0] == 0xc400020ful);
    (void)v9x_vi_exp(V9X_VI_EXP_MRT0, 0, 1, 0ul, 0ul, 0ul, 0ul, out);
    CHECK(out[0] == 0xc400100ful);
    /* gfx8_asm_flat.s: flat_store_dword v[1:2], v2 [00 00 70 dc 01 02 00 00];
     * v[1:2], v255 [.. 01 ff 00 00]. */
    CHECK(v9x_vi_flat_store_dword(1ul, 2ul, out) == 2ul);
    CHECK(out[0] == 0xdc700000ul);
    CHECK(out[1] == 0x00000201ul);
    (void)v9x_vi_flat_store_dword(1ul, 255ul, out);
    CHECK(out[1] == 0x0000ff01ul);
    /* gfx8_asm_vop2.s: v_add_u32 v5, vcc, s1, v2 [01 04 0a 32];
     * v_lshlrev_b32 v5, s1, v2 [01 04 0a 24]. */
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 5ul, 1ul, 2ul) == 0x320a0401ul);
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_LSHLREV_B32, 5ul, 1ul, 2ul) ==
          0x240a0401ul);
    /* v_and_b32 v5, s1, v2 [01 04 0a 26]. */
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_AND_B32, 5ul, 1ul, 2ul) == 0x260a0401ul);
    /* gfx8_asm_vop2.s: v_addc_u32 v5, vcc, v1, v2, vcc [01 05 0a 38];
     * v_mul_f32 v5, v1, v2 [01 05 0a 0a]. */
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_ADDC_U32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x380a0501ul);
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x0a0a0501ul);
    /* gfx8_asm_vop1.s: v_cvt_f32_ubyte0 v5, v1 [01 23 0a 7e]; ubyte1
     * [01 25 ..]; ubyte2 [01 27 ..]; ubyte3 [01 29 ..]; v_mov_b32 v5,
     * 0xaf123456 [ff 02 0a 7e] then the literal. */
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_CVT_F32_UBYTE0, 5ul, V9X_VI_VGPR(1)) ==
          0x7e0a2301ul);
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_CVT_F32_UBYTE1, 5ul, V9X_VI_VGPR(1)) ==
          0x7e0a2501ul);
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_CVT_F32_UBYTE2, 5ul, V9X_VI_VGPR(1)) ==
          0x7e0a2701ul);
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_CVT_F32_UBYTE3, 5ul, V9X_VI_VGPR(1)) ==
          0x7e0a2901ul);
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 5ul, V9X_VI_LITERAL) ==
          0x7e0a02fful);
    /* gfx8_asm_flat.s: flat_load_dwordx4 v[5:8], v[1:2]
     * [00 00 5c dc 01 00 00 05]. */
    CHECK(v9x_vi_flat_load_dwordx4(1ul, 5ul, out) == 2ul);
    CHECK(out[0] == 0xdc5c0000ul);
    CHECK(out[1] == 0x05000001ul);
    /* vintrp.s, VI: v_interp_p1_f32 v1, v0, attr0.x [00 00 04 d4];
     * v10, v0, attr32.w [00 83 28 d4]; v_interp_p2_f32 v3, v1, attr0.y
     * [01 01 0d d4]. */
    CHECK(v9x_vi_vintrp(V9X_VI_VINTRP_P1_F32, 1ul, 0ul, 0ul, 0ul) ==
          0xd4040000ul);
    CHECK(v9x_vi_vintrp(V9X_VI_VINTRP_P1_F32, 10ul, 0ul, 32ul, 3ul) ==
          0xd4288300ul);
    CHECK(v9x_vi_vintrp(V9X_VI_VINTRP_P2_F32, 3ul, 1ul, 0ul, 1ul) ==
          0xd40d0101ul);
    /* v_interp_mov_f32 v1, p0, attr0.x [02 00 06 d4]. */
    CHECK(v9x_vi_vintrp(V9X_VI_VINTRP_MOV_F32, 1ul, V9X_VI_VINTRP_SRC_P0,
                        0ul, 0ul) == 0xd4060002ul);
    /* gfx8_asm_sop1.s: s_mov_b32 m0, s1 [01 00 fc be]; gfx8_asm_sopp.s:
     * s_nop 0x3141 [41 31 80 bf]. */
    CHECK(v9x_vi_s_mov_m0(1ul) == 0xbefc0001ul);
    CHECK(v9x_vi_s_nop(0x3141ul) == 0xbf803141ul);
    /* mimg.s, GCN: image_sample v193, v237, s[28:35], s[4:7]
     * [00 00 80 f0 ed c1 27 00]; dmask:0x7 unorm [00 17 80 f0 ...], unorm
     * being bit 12, which the encoder never sets. */
    CHECK(v9x_vi_image_sample(193ul, 237ul, 28ul, 4ul, 0ul, out) == 2ul);
    CHECK(out[0] == 0xf0800000ul);
    CHECK(out[1] == 0x0027c1edul);
    (void)v9x_vi_image_sample(193ul, 237ul, 28ul, 4ul, 7ul, out);
    CHECK((out[0] | 0x1000ul) == 0xf0801700ul);
    /* gfx8_asm_vopc.s: v_cmpx_lt_f32 vcc, v1, v2 [01 05 a2 7c]; _gt
     * [.. a8 7c]; _neq [.. ba 7c]; _tru [.. be 7c]. gfx8_asm_vop2.s:
     * v_subrev_f32 v5, v1, v2 [01 05 0a 06]; v_mac_f32 [01 05 0a 2c]. */
    CHECK(v9x_vi_vopc(V9X_VI_VOPC_CMPX_LT_F32, V9X_VI_VGPR(1), 2ul) ==
          0x7ca20501ul);
    CHECK(v9x_vi_vopc(V9X_VI_VOPC_CMPX_GT_F32, V9X_VI_VGPR(1), 2ul) ==
          0x7ca80501ul);
    CHECK(v9x_vi_vopc(V9X_VI_VOPC_CMPX_NEQ_F32, V9X_VI_VGPR(1), 2ul) ==
          0x7cba0501ul);
    CHECK(v9x_vi_vopc(V9X_VI_VOPC_CMPX_TRU_F32, V9X_VI_VGPR(1), 2ul) ==
          0x7cbe0501ul);
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_SUBREV_F32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x060a0501ul);
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_MAC_F32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x2c0a0501ul);
    /* gfx8_asm_sopp.s: s_cbranch_execz 12609 [41 31 88 bf]. gfx8_asm_exp.s:
     * exp null [9f 00 00 c4] with every channel; off and done vm here. */
    CHECK(v9x_vi_s_cbranch_execz(12609ul) == 0xbf883141ul);
    CHECK(v9x_vi_exp_null_done(out) == 2ul);
    CHECK(out[0] == 0xc4001890ul && out[1] == 0ul);
    /* gfx8_asm_sopp.s: s_waitcnt 0x3141 [41 31 8c bf]. */
    CHECK(v9x_vi_s_waitcnt(0x3141ul) == 0xbf8c3141ul);
}

/* The pixel shader 1.1 instructions (docs\plans\ati-gcn-ps11.md step 1),
 * each against LLVM's GFX8 bytes read as little-endian dwords. */
static void test_ps11_encodings(void)
{
    v9x_u32 out[2];

    /* gfx8_asm_vop2.s: v_sub_f32_e32 v5, v1, v2 [01 05 0a 04];
     * v_min_f32_e32 [.. 14]; v_max_f32_e32 [.. 16]. */
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_SUB_F32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x040a0501ul);
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_MIN_F32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x140a0501ul);
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_MAX_F32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x160a0501ul);
    /* vop1.s VI: v_rcp_f32_e32 v1, v2 [02 45 02 7e]. */
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_RCP_F32, 1ul, V9X_VI_VGPR(2)) ==
          0x7e024502ul);

    /* gfx8_vop3.txt: v_mad_f32 v5, v1, v2, v3 [05 00 c1 d1 01 05 0e 04]. */
    CHECK(v9x_vi_vop3(V9X_VI_VOP3_MAD_F32, 5ul, V9X_VI_VGPR(1),
                      V9X_VI_VGPR(2), V9X_VI_VGPR(3), 0ul, out) == 2ul);
    CHECK(out[0] == 0xd1c10005ul && out[1] == 0x040e0501ul);
    /* vop3.s VI: v_mad_f32 v9, 0.5, v5, -v8 [09 00 c1 d1 f0 0a 22 84]. */
    v9x_vi_vop3(V9X_VI_VOP3_MAD_F32, 9ul, 0xf0ul, V9X_VI_VGPR(5),
                V9X_VI_VGPR(8), V9X_VI_NEG(2), out);
    CHECK(out[0] == 0xd1c10009ul && out[1] == 0x84220af0ul);
    /* vop3.s VI: v_cubeid_f32 v0, |-1|, |-1.0|, |1.0|
     * [00 07 c4 d1 c1 e6 c9 03]. */
    v9x_vi_vop3(V9X_VI_VOP3_CUBEID_F32, 0ul, 0xc1ul, 0xf3ul, 0xf2ul,
                V9X_VI_ABS(0) | V9X_VI_ABS(1) | V9X_VI_ABS(2), out);
    CHECK(out[0] == 0xd1c40700ul && out[1] == 0x03c9e6c1ul);
    /* gfx8_vop3.txt: v_cubesc/tc/ma_f32 v5, v1, v2, v3 [05 00 c5|c6|c7
     * d1 01 05 0e 04]. */
    v9x_vi_vop3(V9X_VI_VOP3_CUBESC_F32, 5ul, V9X_VI_VGPR(1), V9X_VI_VGPR(2),
                V9X_VI_VGPR(3), 0ul, out);
    CHECK(out[0] == 0xd1c50005ul && out[1] == 0x040e0501ul);
    v9x_vi_vop3(V9X_VI_VOP3_CUBETC_F32, 5ul, V9X_VI_VGPR(1), V9X_VI_VGPR(2),
                V9X_VI_VGPR(3), 0ul, out);
    CHECK(out[0] == 0xd1c60005ul);
    v9x_vi_vop3(V9X_VI_VOP3_CUBEMA_F32, 5ul, V9X_VI_VGPR(1), V9X_VI_VGPR(2),
                V9X_VI_VGPR(3), 0ul, out);
    CHECK(out[0] == 0xd1c70005ul);
    /* gfx8_vop3.txt: v_min_f32_e64 v5, v1, v2 [05 00 0a d1 01 05 02 00];
     * v_rcp_f32_e64 v5, v1 [05 00 62 d1 01 01 00 00]. */
    v9x_vi_vop3(V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MIN_F32), 5ul,
                V9X_VI_VGPR(1), V9X_VI_VGPR(2), 0ul, 0ul, out);
    CHECK(out[0] == 0xd10a0005ul && out[1] == 0x00020501ul);
    v9x_vi_vop3(V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_RCP_F32), 5ul,
                V9X_VI_VGPR(1), 0ul, 0ul, 0ul, out);
    CHECK(out[0] == 0xd1620005ul && out[1] == 0x00000101ul);
    /* vop3.s VI: v_fract_f32_e64 v1, v2 clamp div:2
     * [01 80 5b d1 02 01 00 18]; v_mac_f32_e64 v0, v1, v2 mul:2
     * [00 00 16 d1 01 05 02 08]. fract is VOP1 1Bh. */
    v9x_vi_vop3(V9X_VI_VOP3_FROM_VOP1(0x1bul), 1ul, V9X_VI_VGPR(2), 0ul, 0ul,
                V9X_VI_CLAMP | V9X_VI_OMOD_D2, out);
    CHECK(out[0] == 0xd15b8001ul && out[1] == 0x18000102ul);
    v9x_vi_vop3(V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MAC_F32), 0ul,
                V9X_VI_VGPR(1), V9X_VI_VGPR(2), 0ul, V9X_VI_OMOD_X2, out);
    CHECK(out[0] == 0xd1160000ul && out[1] == 0x08020501ul);
    /* vop3.s VI: v_cmp_lt_f32_e64 s[2:3], v4, -v6
     * [02 00 41 d0 04 0d 02 40]. */
    v9x_vi_vop3(V9X_VI_VOPC_CMP_LT_F32, 2ul, V9X_VI_VGPR(4), V9X_VI_VGPR(6),
                0ul, V9X_VI_NEG(1), out);
    CHECK(out[0] == 0xd0410002ul && out[1] == 0x40020d04ul);
    /* gfx8_vop3.txt: v_cndmask_b32_e64 v5, v1, v2, s[6:7]
     * [05 00 00 d1 01 05 1a 00]. */
    v9x_vi_vop3(V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_CNDMASK_B32), 5ul,
                V9X_VI_VGPR(1), V9X_VI_VGPR(2), 6ul, 0ul, out);
    CHECK(out[0] == 0xd1000005ul && out[1] == 0x001a0501ul);

    /* gfx8_asm_smem.s: s_load_dwordx4 s[20:23], s[2:3], 0x7ffff
     * [01 05 0a c0 ff ff 07 00], x8 [.. 0e c0 ..]: the first dword is
     * checked with an offset SMRD can hold; 7FFFFh itself is refused. */
    CHECK(v9x_vi_s_load(4ul, 20ul, 2ul, 0x10ul, out) == 2ul);
    CHECK(out[0] == 0xc00a0501ul && out[1] == 0x10ul);
    CHECK(v9x_vi_s_load(8ul, 20ul, 2ul, 0ul, out) == 2ul);
    CHECK(out[0] == 0xc00e0501ul && out[1] == 0ul);
    CHECK(v9x_vi_s_load(2ul, 20ul, 2ul, 0ul, out) == 2ul);
    CHECK(out[0] == 0xc0060501ul);
    CHECK(v9x_vi_s_load(4ul, 20ul, 2ul, 0x7fffful, out) == 0ul);
    CHECK(v9x_vi_s_load(4ul, 20ul, 2ul, 0x402ul, out) == 0ul);
    CHECK(v9x_vi_s_load(4ul, 20ul, 3ul, 0ul, out) == 0ul);
    CHECK(v9x_vi_s_load(16ul, 20ul, 2ul, 0ul, out) == 0ul);
}

/* The two shaders word for word, as assembled by hand from those rules. */
static void test_shaders(void)
{
    static const v9x_u32 vs[V9X_VI_SOLID_VS_DWORDS] = {
        0x7d940081ul,   /* v_cmp_eq_u32 vcc, 1, v0 */
        0x7e020200ul,   /* v_mov_b32 v1, s0 (x1) */
        0x7e040202ul,   /* v_mov_b32 v2, s2 (x2) */
        0x00020501ul,   /* v_cndmask_b32 v1, v1, v2, vcc */
        0x7d940082ul,   /* v_cmp_eq_u32 vcc, 2, v0 */
        0x7e060201ul,   /* v_mov_b32 v3, s1 (y1) */
        0x7e080203ul,   /* v_mov_b32 v4, s3 (y2) */
        0x00060903ul,   /* v_cndmask_b32 v3, v3, v4, vcc */
        0x7e080280ul,   /* v_mov_b32 v4, 0 */
        0x7e0a02f2ul,   /* v_mov_b32 v5, 1.0 */
        0xc400020ful,   /* exp param0 v4, v4, v4, v4 */
        0x04040404ul,
        0xc40008cful,   /* exp pos0 v1, v3, v4, v5 done */
        0x05040301ul,
        0xbf810000ul    /* s_endpgm */
    };
    static const v9x_u32 ps[V9X_VI_SOLID_PS_DWORDS] = {
        0x7e000200ul,   /* v_mov_b32 v0, s0 */
        0x7e020201ul,   /* v_mov_b32 v1, s1 */
        0x7e040202ul,   /* v_mov_b32 v2, s2 */
        0x7e060203ul,   /* v_mov_b32 v3, s3 */
        0xc400180ful,   /* exp mrt0 v0, v1, v2, v3 done vm */
        0x03020100ul,
        0xbf810000ul    /* s_endpgm */
    };
    v9x_u32 out[16];

    CHECK(v9x_vi_shader_solid_vs(out) == V9X_VI_SOLID_VS_DWORDS);
    CHECK(memcmp(out, vs, sizeof(vs)) == 0);
    CHECK(v9x_vi_shader_solid_ps(out) == V9X_VI_SOLID_PS_DWORDS);
    CHECK(memcmp(out, ps, sizeof(ps)) == 0);
}

/* The probe VS: its head, the solid VS's eight ALU dwords, the position
 * stores, then the solid VS's five export dwords. */
typedef char probe_vs_length[
    V9X_VI_PROBE_VS_DWORDS == 11ul + V9X_VI_SOLID_VS_DWORDS + 16ul ? 1 : -1];

/* The probe shaders: a FLAT store of a marker to the address in s4:s5,
 * waited for, then the solid shader unchanged. */
static void test_probe_shaders(void)
{
    static const v9x_u32 vs_head[11] = {
        0x7e0c0204ul,   /* v_mov_b32 v6, s4 */
        0x7e0e0205ul,   /* v_mov_b32 v7, s5 */
        0xdc700000ul,   /* flat_store_dword v[6:7], v0 (VertexID) */
        0x00000006ul,
        0x260c0083ul,   /* v_and_b32 v6, 3, v0 */
        0x240c0c82ul,   /* v_lshlrev_b32 v6, 2, v6 */
        0x320c0c04ul,   /* v_add_u32 v6, vcc, s4, v6 */
        0x320c0c90ul,   /* v_add_u32 v6, vcc, 16, v6 */
        0xdc700000ul,   /* flat_store_dword v[6:7], v0 */
        0x00000006ul,
        0xbf8c0000ul    /* s_waitcnt 0 */
    };
    static const v9x_u32 ps_head[6] = {
        0x7e080204ul,   /* v_mov_b32 v4, s4 */
        0x7e0a0205ul,   /* v_mov_b32 v5, s5 */
        0x7e0c0200ul,   /* v_mov_b32 v6, s0 (red) */
        0xdc700000ul,   /* flat_store_dword v[4:5], v6 */
        0x00000604ul,
        0xbf8c0000ul    /* s_waitcnt 0 */
    };
    /* After the position is computed and before it is exported: x at
     * +32 + 4 x id, y at +48 + 4 x id. */
    /* Then v2 at +64 + 4 x id, and VCC as v_cmp_eq_u32 1, v0 sets it
     * (1.0 where set, 0 elsewhere) at +80 + 4 x id, v4 put back to 0. */
    static const v9x_u32 vs_positions[15] = {
        0x320c0c90ul,   /* v_add_u32 v6, vcc, 16, v6 */
        0xdc700000ul,   /* flat_store_dword v[6:7], v1 (x) */
        0x00000106ul,
        0x320c0c90ul,   /* v_add_u32 v6, vcc, 16, v6 */
        0xdc700000ul,   /* flat_store_dword v[6:7], v3 (y) */
        0x00000306ul,
        0x320c0c90ul,   /* v_add_u32 v6, vcc, 16, v6 */
        0xdc700000ul,   /* flat_store_dword v[6:7], v2 (x2) */
        0x00000206ul,
        0x7d940081ul,   /* v_cmp_eq_u32 vcc, 1, v0 */
        0x00080a80ul,   /* v_cndmask_b32 v4, 0, v5 (1.0), vcc */
        0x320c0c90ul,   /* v_add_u32 v6, vcc, 16, v6 */
        0xdc700000ul,   /* flat_store_dword v[6:7], v4 */
        0x00000406ul,
        0xbf8c0000ul    /* s_waitcnt 0 */
    };
    static const v9x_u32 vs_restore = 0x7e080280ul;  /* v_mov_b32 v4, 0 */
    v9x_u32 solid[16];
    v9x_u32 out[48];

    /* The solid VS is ten ALU dwords, then its exports and s_endpgm. */
    CHECK(v9x_vi_shader_probe_vs(out) == V9X_VI_PROBE_VS_DWORDS);
    CHECK(memcmp(out, vs_head, 11ul * sizeof(v9x_u32)) == 0);
    (void)v9x_vi_shader_solid_vs(solid);
    CHECK(memcmp(out + 11, solid, 10ul * sizeof(v9x_u32)) == 0);
    CHECK(memcmp(out + 21, vs_positions, sizeof(vs_positions)) == 0);
    CHECK(out[36] == vs_restore);
    CHECK(memcmp(out + 37, solid + 10, 5ul * sizeof(v9x_u32)) == 0);
    CHECK(v9x_vi_shader_probe_ps(out) == 6ul + V9X_VI_SOLID_PS_DWORDS);
    CHECK(memcmp(out, ps_head, 6ul * sizeof(v9x_u32)) == 0);
    (void)v9x_vi_shader_solid_ps(solid);
    CHECK(memcmp(out + 6, solid, V9X_VI_SOLID_PS_DWORDS * sizeof(v9x_u32)) == 0);
}

/* The Direct3D TL-vertex VS and the Gouraud PS, hand-assembled. Every VALU
 * word reads at most one SGPR, VCC or literal. */
/* The TL VS for GFX9 (the Cezanne): the same program, its two FLAT loads
 * with SADDR (DW1 22:16) 7Fh, "off", as LLVM encodes FLAT on GFX9; GFX8
 * has no SADDR there. The offset (DW0 12:0) and SEG (15:14, 0 = FLAT)
 * stay 0, which is where GFX8's DW0 has nothing. Every other word the
 * same. */
static void test_tl_vs_gfx9(void)
{
    static v9x_u32 vi[V9X_VI_TL_VS_DWORDS];
    static v9x_u32 gfx9[V9X_VI_TL_VS_DWORDS];
    v9x_u32 index;
    v9x_u32 differ = 0ul;

    CHECK(v9x_vi_shader_tl_vs(vi) == V9X_VI_TL_VS_DWORDS);
    CHECK(v9x_vi_shader_tl_vs_gfx9(gfx9) == V9X_VI_TL_VS_DWORDS);
    CHECK(gfx9[4] == 0xdc5c0000ul && gfx9[5] == 0x037f0001ul);
    CHECK(gfx9[8] == 0xdc5c0000ul && gfx9[9] == 0x097f0007ul);
    for (index = 0ul; index < V9X_VI_TL_VS_DWORDS; ++index) {
        if (vi[index] != gfx9[index]) {
            ++differ;
        }
    }
    CHECK(differ == 2ul);

    /* The GCN 3 encoders are unchanged afterwards. */
    CHECK(v9x_vi_shader_tl_vs(vi) == V9X_VI_TL_VS_DWORDS);
    CHECK(vi[5] == 0x03000001ul && vi[9] == 0x09000007ul);
}

/* Defined further down, with the stream tests. */
static v9x_u32 walk(const v9x_u32 *dwords, v9x_u32 count);
static v9x_u32 find_context(const v9x_u32 *dwords, v9x_u32 count, v9x_u32 reg);
static v9x_u32 buffer[2048];

/* As find_context, the LAST SET_CONTEXT_REG starting at reg: the write
 * that holds when shared state writes it first. */
static v9x_u32 find_context_last(const v9x_u32 *dwords, v9x_u32 count,
                                 v9x_u32 reg)
{
    v9x_u32 at = 0ul;
    v9x_u32 found = 0ul;

    while (at < count) {
        if ((dwords[at] & 0xff00ul) ==
                (V9X_VI_P3_SET_CONTEXT_REG << 8) &&
            dwords[at + 1ul] == reg - V9X_VI_CONTEXT_REG_START) {
            found = at + 2ul;
        }
        at += dwords[at] == V9X_VI_RING_NOP ? 1ul :
              ((dwords[at] >> 16) & 0x3ffful) + 2ul;
    }
    return found;
}

/* The SET_SH_REG packet at SPI_SHADER_USER_DATA_PS_0 (2C0Ch), the T#
 * from its third dword; 0 when there is none. */
static v9x_u32 ps_user_data_at(const v9x_u32 *dwords, v9x_u32 count)
{
    v9x_u32 at = 0ul;

    while (at < count) {
        if ((dwords[at] & 0xff00ul) == (V9X_VI_P3_SET_SH_REG << 8) &&
            dwords[at + 1ul] == 0x0cul) {
            return at;
        }
        at += dwords[at] == V9X_VI_RING_NOP ? 1ul :
              ((dwords[at] >> 16) & 0x3ffful) + 2ul;
    }
    return 0ul;
}

/* A Gouraud TL draw in GFX9 mode: six vertices, no depth or texture,
 * built with GFX9's packets (ACQUIRE_MEM first, RELEASE_MEM last); depth
 * and a texture refused until ported. */
static void test_tl_draw_gfx9(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;

    memset(&draw, 0, sizeof(draw));
    draw.target_low = 0x0f849000ul;
    draw.target_high = 0xf4ul;
    draw.pitch_pixels = 64ul;
    draw.height = 16ul;
    draw.format = V9X_VI_CB_FORMAT_8_8_8_8;
    draw.vs_low = 0x0f848100ul;
    draw.ps_low = 0x0f848200ul;
    draw.shader_high = 0xf4ul;
    draw.vertex_low = 0x0f848000ul;
    draw.vertex_high = 0xf4ul;
    draw.vertex_count = 6ul;
    draw.fence_low = 0x0f848300ul;
    draw.fence_high = 0xf4ul;
    draw.fence_value = 0x0d1a0002ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);
    CHECK(buffer[0] == 0xc0055800ul);
    CHECK(buffer[stream.count - 8ul] == 0xc0064900ul);
    CHECK(buffer[stream.count - 3ul] == 0x0d1a0002ul);

    /* Depth on GFX9: SW_4KB_Z (gfx9_zorder.h) unless depth_linear asks
     * for SW_MODE 0, the measurement of boots 201-202; stencil refused.
     * Z_INFO FORMAT Z_16 (1) with SW_MODE 4 at 8:4. */
    draw.depth_low = 0x0f84a000ul;
    draw.depth_high = 0xf4ul;
    draw.depth_func = V9X_VI_ZFUNC_LESS;
    draw.depth_write = 1ul;
    draw.depth_pitch = 64ul;
    draw.depth_height = 32ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    {
        v9x_u32 at = find_context_last(buffer, stream.count, 0xa00eul);

        CHECK(at != 0ul && buffer[at] == (1ul | (4ul << 4)));
        at = find_context_last(buffer, stream.count, 0xa007ul);
        CHECK(at != 0ul && buffer[at] == (63ul | (31ul << 16)));
    }
    /* A D24S8 (Phase 5b slice b): Z_24 in SW_4KB_Z with its stencil
     * plane, DB_STENCIL_INFO (A00Fh) FORMAT STENCIL_8 (1, bit 0) and
     * SW_MODE 4 at 8:4 (Mesa gfx9.json), the stencil's read and write
     * bases (A012h, A016h) the plane, DB_STENCIL_INFO2 (A01Bh) EPITCH its
     * pitch, 64-byte blocks, less one; the stencil bits join
     * DB_DEPTH_CONTROL. */
    draw.depth_32 = 1ul;
    draw.stencil_low = 0x0f84c000ul;
    draw.stencil_enable = 1ul;
    draw.stencil_func = V9X_VI_ZFUNC_ALWAYS;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    {
        v9x_u32 at = find_context_last(buffer, stream.count, 0xa00eul);

        CHECK(at != 0ul && buffer[at] == (2ul | (4ul << 4)));
        CHECK(buffer[at + 1ul] == (1ul | (4ul << 4)));
        CHECK(buffer[at + 2ul] == 0xf40f84a0ul);
        CHECK(buffer[at + 4ul] == 0xf40f84c0ul);
        CHECK(buffer[at + 6ul] == 0xf40f84a0ul);
        CHECK(buffer[at + 8ul] == 0xf40f84c0ul);
        at = find_context_last(buffer, stream.count, 0xa01aul);
        CHECK(at != 0ul && buffer[at] == 63ul && buffer[at + 1ul] == 63ul);
        at = find_context_last(buffer, stream.count, 0xa200ul);
        CHECK(at != 0ul && (buffer[at] & 0x1ul) == 0x1ul);
    }
    draw.depth_32 = 0ul;
    draw.stencil_enable = 0ul;
    draw.stencil_func = 0ul;

    /* Stencil over a linear depth (the boots 201-202 measurement only):
     * refused. */
    draw.depth_pitch = 0ul;
    draw.depth_height = 0ul;
    draw.depth_linear = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.stencil_low = 0ul;

    /* Built: GC 9's DB layout (Linux v6.12 gc_9_0_offset.h, _sh_mask.h).
     * DB_DEPTH_SIZE (A007h) X_MAX 13:0 and Y_MAX 29:16; DB_Z_INFO (A00Eh)
     * FORMAT Z_16 (1), SW_MODE 7:4 0; then STENCIL_INFO invalid and the
     * read and write bases with their _HI halves (address bits 47:40);
     * DB_Z_INFO2 and DB_STENCIL_INFO2 (A01Ah, A01Bh) EPITCH, the pitch
     * less one. The last writes are the ones that hold. */
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);
    {
        v9x_u32 at = find_context_last(buffer, stream.count, 0xa00eul);

        CHECK(at != 0ul);
        CHECK(((buffer[at - 2ul] >> 16) & 0x3ffful) == 10ul);
        CHECK(buffer[at + 0ul] == 1ul);
        CHECK(buffer[at + 1ul] == 0ul);
        CHECK(buffer[at + 2ul] == 0xf40f84a0ul);
        CHECK(buffer[at + 3ul] == 0ul);
        CHECK(buffer[at + 4ul] == 0xf40f84a0ul);
        CHECK(buffer[at + 5ul] == 0ul);
        CHECK(buffer[at + 6ul] == 0xf40f84a0ul);
        CHECK(buffer[at + 7ul] == 0ul);
        CHECK(buffer[at + 8ul] == 0xf40f84a0ul);
        CHECK(buffer[at + 9ul] == 0ul);
        at = find_context_last(buffer, stream.count, 0xa007ul);
        CHECK(at != 0ul && buffer[at] == (63ul | (15ul << 16)));
        at = find_context_last(buffer, stream.count, 0xa01aul);
        CHECK(at != 0ul && buffer[at] == 63ul && buffer[at + 1ul] == 63ul);
        /* No VI DB_DEPTH_INFO run (A00Fh is STENCIL_INFO on GFX9). */
        CHECK(find_context(buffer, stream.count, 0xa00ful) == 0ul);
        /* DB_DEPTH_CONTROL: Z_ENABLE, Z_WRITE, ZFUNC LESS (1 at 6:4). */
        at = find_context_last(buffer, stream.count, 0xa200ul);
        CHECK(at != 0ul && buffer[at] == 0x00000016ul);
    }

    /* Z24: FORMAT Z_24 (2). */
    draw.depth_32 = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(buffer[find_context_last(buffer, stream.count, 0xa00eul)] == 2ul);
    draw.depth_32 = 0ul;
    draw.depth_linear = 0ul;
    draw.depth_low = 0ul;
    draw.depth_high = 0ul;

    /* A linear, single-level 2D texture: GFX9's T# keeps VI's fields
     * where VI has them (Mesa sid.h), word 3's 24:20 being SW_MODE, 0 for
     * linear, where VI has the tile index; word 4's PITCH at 13. Built. */
    draw.texture_low = 0x0f84b000ul;
    draw.texture_high = 0xf4ul;
    draw.texture_width = 64ul;
    draw.texture_height = 16ul;
    draw.texture_pitch = 64ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    {
        v9x_u32 at = 0ul;

        /* SET_SH_REG at SPI_SHADER_USER_DATA_PS_0 (2C0Ch): the T#. */
        while (at < stream.count &&
               !((buffer[at] & 0xff00ul) == (V9X_VI_P3_SET_SH_REG << 8) &&
                 buffer[at + 1ul] == 0x0cul)) {
            at += buffer[at] == V9X_VI_RING_NOP ? 1ul :
                  ((buffer[at] >> 16) & 0x3ffful) + 2ul;
        }
        CHECK(at < stream.count);
        CHECK(buffer[at + 2ul] == 0xf40f84b0ul);
        CHECK((buffer[at + 5ul] & 0x01f00000ul) == 0ul);
        CHECK((buffer[at + 5ul] >> 28) == 9ul);
        CHECK(buffer[at + 6ul] == (63ul << 13));
    }

    /* A border table (TA_BC_BASE_ADDR, A020h, address >> 8), taken on
     * GFX9 as on VI: the same context register (Linux gc_9_0_offset.h). */
    draw.border_low = 0x0f80f000ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    {
        v9x_u32 at = find_context_last(buffer, stream.count, 0xa020ul);

        CHECK(at != 0ul && buffer[at] == 0xf40f80f0ul);
    }
    draw.border_low = 0ul;

    /* 4x anisotropy on GFX9, built: its S# fields where VI has them
     * (gfx9.json SQ_IMG_SAMP_WORD0 MAX_ANISO_RATIO 11:9, ANISO_THRESHOLD
     * 18:16, ANISO_BIAS 26:21; WORD2 XY_MAG and XY_MIN ANISO_BILINEAR,
     * 3, at 21:20 and 23:22). */
    draw.texture_aniso = 2ul;
    draw.texture_bilinear = 1ul;
    draw.texture_gfx9 = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    {
        v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];

        v9x_vi_3d_texture_sharps(&draw, sharps);
        CHECK(((sharps[8] >> 9) & 7ul) == 2ul);
        CHECK(((sharps[8] >> 16) & 7ul) == 1ul);
        CHECK(((sharps[8] >> 21) & 0x3ful) == 2ul);
        CHECK(((sharps[10] >> 20) & 0xful) == 0xful);
    }
    draw.texture_aniso = 0ul;
    draw.texture_bilinear = 0ul;
    draw.texture_gfx9 = 0ul;

    /* A GFX9 linear chain's pitch field is its rows (epitch,
     * texture_gfx9): V9XD9's Size9 Wide13, 4096 x 4 over 13 levels, 17
     * rows, which a pitch-at-least-width check refused (M-VEYK4N boot
     * 223 drew its fixed-function cases not at all). */
    draw.texture_width = 4096ul;
    draw.texture_height = 4ul;
    draw.texture_pitch = 17ul;
    draw.texture_last_level = 12ul;
    draw.texture_gfx9 = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    draw.texture_width = 64ul;
    draw.texture_height = 16ul;
    draw.texture_pitch = 64ul;
    draw.texture_last_level = 0ul;

    /* GFX9 cubes, volumes and DXT (Phase 5b slices c and d), built. A
     * cube: TYPE CUBE (11), DEPTH (word 4's 12:0) its last array slice,
     * 5 (Mesa ac_descriptors.c: on GFX9 DEPTH is the last layer), and
     * nothing at word 5's 25:13, which is ARRAY_PITCH and the metadata
     * fields on GFX9 (gfx9.json), not VI's LAST_ARRAY. */
    draw.texture_cube = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    {
        v9x_u32 at = ps_user_data_at(buffer, stream.count);

        CHECK(at != 0ul);
        CHECK((buffer[at + 5ul] >> 28) == 11ul);
        CHECK(buffer[at + 6ul] == ((63ul << 13) | 5ul));
        CHECK((buffer[at + 7ul] & 0x0ffffffful) == 0ul);
    }
    draw.texture_cube = 0ul;
    /* A volume of eight slices: TYPE 3D (10), DEPTH 7. */
    draw.texture_volume = 1ul;
    draw.texture_depth = 8ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    {
        v9x_u32 at = ps_user_data_at(buffer, stream.count);

        CHECK(at != 0ul);
        CHECK((buffer[at + 5ul] >> 28) == 10ul);
        CHECK(buffer[at + 6ul] == ((63ul << 13) | 7ul));
    }
    draw.texture_volume = 0ul;
    draw.texture_depth = 0ul;
    /* DXT: linear refused, GFX9 sampling no linear BC (addrlib); in
     * SW_4KB_S (5, word 3's SW_MODE at 24:20) built, its pitch field
     * addrlib's epitch (32, below the width) and MAX_MIP (word 5's 31:28)
     * the placed chain's last level, 7 for 128 x 64, while LAST_LEVEL
     * keeps the view's 0. */
    draw.texture_format = V9X_VI_IMG_FORMAT_BC1;
    draw.texture_width = 128ul;
    draw.texture_height = 64ul;
    draw.texture_pitch = 32ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_tile_mode_index = V9X_GFX9_SW_4KB_S;
    draw.texture_max_mip = 7ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    {
        v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];

        v9x_vi_3d_texture_sharps(&draw, sharps);
        CHECK(((sharps[3] >> 20) & 0x1ful) == V9X_GFX9_SW_4KB_S);
        CHECK(((sharps[3] >> 16) & 0xful) == 0ul);
        CHECK((sharps[4] & 0x1fffe000ul) == (31ul << 13));
        CHECK((sharps[5] >> 28) == 7ul);
    }
    /* SW_4KB_S for a texture that is not BC, or without the GFX9 T#:
     * refused. */
    draw.texture_format = 0ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_format = V9X_VI_IMG_FORMAT_BC1;
    draw.texture_gfx9 = 0ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_format = 0ul;
    draw.texture_tile_mode_index = 0ul;
    draw.texture_max_mip = 0ul;
    draw.texture_width = 64ul;
    draw.texture_height = 16ul;
    draw.texture_pitch = 64ul;

    /* Mipmaps or a tile index: refused in GFX9 mode. */
    draw.texture_last_level = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_last_level = 0ul;
    draw.texture_tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
}

static void test_tl_shaders(void)
{
    static const v9x_u32 vs[V9X_VI_TL_VS_DWORDS] = {
        0x24020085ul,   /* v_lshlrev_b32 v1, 5, v0 (32 bytes a vertex) */
        0x32020200ul,   /* v_add_u32 v1, vcc, s0, v1 */
        0x7e040201ul,   /* v_mov_b32 v2, s1 */
        0x38040480ul,   /* v_addc_u32 v2, vcc, 0, v2, vcc */
        0xdc5c0000ul,   /* flat_load_dwordx4 v[3:6], v[1:2] (sx sy sz rhw) */
        0x03000001ul,
        0x320e0290ul,   /* v_add_u32 v7, vcc, 16, v1 */
        0x38100480ul,   /* v_addc_u32 v8, vcc, 0, v2, vcc */
        0xdc5c0000ul,   /* flat_load_dwordx4 v[9:12], v[7:8] (colour ..) */
        0x09000007ul,
        0xbf8c0000ul,   /* s_waitcnt 0 */
        0x7e022309ul,   /* v_cvt_f32_ubyte0 v1, v9 (blue, byte 0) */
        0x7e042509ul,   /* v_cvt_f32_ubyte1 v2, v9 (green) */
        0x7e0e2709ul,   /* v_cvt_f32_ubyte2 v7, v9 (red) */
        0x7e102909ul,   /* v_cvt_f32_ubyte3 v8, v9 (alpha) */
        0x0a0202fful,   /* v_mul_f32 v1, 1/255, v1 */
        0x3b808081ul,
        0x0a0404fful,   /* v_mul_f32 v2, 1/255, v2 */
        0x3b808081ul,
        0x0a0e0efful,   /* v_mul_f32 v7, 1/255, v7 */
        0x3b808081ul,
        0x0a1010fful,   /* v_mul_f32 v8, 1/255, v8 */
        0x3b808081ul,
        0xc400020ful,   /* exp param0 v1, v2, v7, v8 */
        0x08070201ul,
        0x7e1a230aul,   /* v_cvt_f32_ubyte0 v13, v10 (specular) */
        0x7e1c250aul,   /* v_cvt_f32_ubyte1 v14, v10 */
        0x7e1e270aul,   /* v_cvt_f32_ubyte2 v15, v10 */
        0x0a1a1afful,   /* v_mul_f32 v13, 1/255, v13 */
        0x3b808081ul,
        0x0a1c1cfful,   /* v_mul_f32 v14, 1/255, v14 */
        0x3b808081ul,
        0x0a1e1efful,   /* v_mul_f32 v15, 1/255, v15 */
        0x3b808081ul,
        0x7e20290aul,   /* v_cvt_f32_ubyte3 v16, v10 (fog factor) */
        0x0a2020fful,   /* v_mul_f32 v16, 1/255, v16 */
        0x3b808081ul,
        0xc400022ful,   /* exp param2 v13, v14, v15, v16 */
        0x100f0e0dul,
        0x7e120280ul,   /* v_mov_b32 v9, 0 */
        0x7e1402f2ul,   /* v_mov_b32 v10, 1.0 */
        0xc400021ful,   /* exp param1 v11, v12, v9, v10 (tu tv 0 1) */
        0x0a090c0bul,
        0xc40008cful,   /* exp pos0 v3, v4, v5, v6 done */
        0x06050403ul,
        0xbf810000ul    /* s_endpgm */
    };
    static const v9x_u32 ps[V9X_VI_GOURAUD_PS_DWORDS] = {
        0xbefc0000ul,   /* s_mov_b32 m0, s0 (PRIM_MASK) */
        0xbf800000ul,   /* s_nop 0: M0 to v_interp needs a wait state */
        0xd4080000ul,   /* v_interp_p1_f32 v2, v0, attr0.x */
        0xd4090001ul,   /* v_interp_p2_f32 v2, v1, attr0.x */
        0xd40c0100ul,   /* v_interp_p1_f32 v3, v0, attr0.y */
        0xd40d0101ul,   /* v_interp_p2_f32 v3, v1, attr0.y */
        0xd4100200ul,   /* v_interp_p1_f32 v4, v0, attr0.z */
        0xd4110201ul,   /* v_interp_p2_f32 v4, v1, attr0.z */
        0xd4140300ul,   /* v_interp_p1_f32 v5, v0, attr0.w */
        0xd4150301ul,   /* v_interp_p2_f32 v5, v1, attr0.w */
        0xd2960000ul,   /* v_cvt_pkrtz_f16_f32 v0, v2, v3 */
        0x00020702ul,
        0xd2960001ul,   /* v_cvt_pkrtz_f16_f32 v1, v4, v5 */
        0x00020b04ul,
        0xc4001c0ful,   /* exp mrt0 v0, v0, v1, v1 done compr vm */
        0x00000100ul,
        0xbf810000ul    /* s_endpgm */
    };
    v9x_u32 out[48];

    /* gfx8_vop3.txt (LLVM's disassembler test): v_cvt_pkrtz_f16_f32 v5,
     * v1, v2 [05 00 96 d2 01 05 02 00]; gfx8_asm_exp.s: exp mrt0 ... compr
     * [0f 04 00 c4]. */
    CHECK(v9x_vi_cvt_pkrtz(5ul, V9X_VI_VGPR(1), V9X_VI_VGPR(2), out) == 2ul);
    CHECK(out[0] == 0xd2960005ul && out[1] == 0x00020501ul);
    CHECK(v9x_vi_exp_compr(V9X_VI_EXP_MRT0, 0, 0, 0ul, 0ul, out) == 2ul);
    CHECK(out[0] == 0xc400040ful && out[1] == 0ul);

    CHECK(v9x_vi_shader_tl_vs(out) == V9X_VI_TL_VS_DWORDS);
    CHECK(memcmp(out, vs, sizeof(vs)) == 0);
    CHECK(v9x_vi_shader_gouraud_ps(out) == V9X_VI_GOURAUD_PS_DWORDS);
    CHECK(memcmp(out, ps, sizeof(ps)) == 0);
}

/* The textured pixel shaders: T# s[0:7] and S# s[8:11] are user SGPRs, so
 * PRIM_MASK is s12. Replace samples parameter 1's (u, v); modulate also
 * interpolates parameter 0 and multiplies. */
static void test_texture_shaders(void)
{
    static const v9x_u32 replace[V9X_VI_TEXTURE_PS_DWORDS] = {
        0xbe8e017eul,   /* s_mov_b64 s[14:15], exec */
        0xbefe077eul,   /* s_wqm_b64 exec, exec */
        0xbefc000cul,   /* s_mov_b32 m0, s12 (PRIM_MASK) */
        0xbf800000ul,   /* s_nop 0 */
        0xd4080400ul,   /* v_interp_p1_f32 v2, v0, attr1.x */
        0xd4090401ul,   /* v_interp_p2_f32 v2, v1, attr1.x */
        0xd40c0500ul,   /* v_interp_p1_f32 v3, v0, attr1.y */
        0xd40d0501ul,   /* v_interp_p2_f32 v3, v1, attr1.y */
        0xf0800f00ul,   /* image_sample v[4:7], v[2:3], s[0:7], s[8:11] */
        0x00400402ul,   /*   dmask:0xf */
        0xbf8c0000ul,   /* s_waitcnt 0 */
        0xbefe010eul,   /* s_mov_b64 exec, s[14:15] */
        0xd2960002ul,   /* v_cvt_pkrtz_f16_f32 v2, v4, v5 */
        0x00020b04ul,
        0xd2960003ul,   /* v_cvt_pkrtz_f16_f32 v3, v6, v7 */
        0x00020f06ul,
        0xc4001c0ful,   /* exp mrt0 v2, v2, v3, v3 done compr vm */
        0x00000302ul,
        0xbf810000ul    /* s_endpgm */
    };
    static const v9x_u32 modulate_tail[V9X_VI_MODULATE_PS_DWORDS - 8u] = {
        0xd4200000ul,   /* v_interp_p1_f32 v8, v0, attr0.x */
        0xd4210001ul,   /* v_interp_p2_f32 v8, v1, attr0.x */
        0xd4240100ul,   /* v_interp_p1_f32 v9, v0, attr0.y */
        0xd4250101ul,   /* v_interp_p2_f32 v9, v1, attr0.y */
        0xd4280200ul,   /* v_interp_p1_f32 v10, v0, attr0.z */
        0xd4290201ul,   /* v_interp_p2_f32 v10, v1, attr0.z */
        0xd42c0300ul,   /* v_interp_p1_f32 v11, v0, attr0.w */
        0xd42d0301ul,   /* v_interp_p2_f32 v11, v1, attr0.w */
        0xf0800f00ul,   /* image_sample v[4:7], v[2:3], s[0:7], s[8:11] */
        0x00400402ul,
        0xbf8c0000ul,   /* s_waitcnt 0 */
        0xbefe010eul,   /* s_mov_b64 exec, s[14:15] */
        0x0a080908ul,   /* v_mul_f32 v4, v8, v4 */
        0x0a0a0b09ul,   /* v_mul_f32 v5, v9, v5 */
        0x0a0c0d0aul,   /* v_mul_f32 v6, v10, v6 */
        0x0a0e0f0bul,   /* v_mul_f32 v7, v11, v7 */
        0xd2960002ul,   /* v_cvt_pkrtz_f16_f32 v2, v4, v5 */
        0x00020b04ul,
        0xd2960003ul,   /* v_cvt_pkrtz_f16_f32 v3, v6, v7 */
        0x00020f06ul,
        0xc4001c0ful,   /* exp mrt0 v2, v2, v3, v3 done compr vm */
        0x00000302ul,
        0xbf810000ul    /* s_endpgm */
    };
    v9x_u32 out[48];

    CHECK(v9x_vi_shader_texture_ps(out) == V9X_VI_TEXTURE_PS_DWORDS);
    CHECK(memcmp(out, replace, sizeof(replace)) == 0);
    CHECK(v9x_vi_shader_modulate_ps(out) == V9X_VI_MODULATE_PS_DWORDS);
    /* The same eight-dword head: EXEC kept, WQM, M0, the wait, parameter
     * 1's u and v. */
    CHECK(memcmp(out, replace, 8u * sizeof(v9x_u32)) == 0);
    CHECK(memcmp(out + 8, modulate_tail, sizeof(modulate_tail)) == 0);

    /* gfx8_asm_sop1.s: s_mov_b64 s[10:11], exec [7e 01 8a be];
     * s_wqm_b64 exec, s[2:3] [02 07 fe be]. */
    CHECK(v9x_vi_s_mov_b64(10ul, V9X_VI_EXEC) == 0xbe8a017eul);
    CHECK(v9x_vi_s_wqm_b64(V9X_VI_EXEC, 2ul) == 0xbefe0702ul);
}

/* Direct3D's specular: parameter 2 interpolated and added to the colour's
 * three channels just before the export, after any texturing. The
 * builder without specular is the three shaders above, word for word. */
static void test_specular_shaders(void)
{
    /* Gouraud: colour v2-v5, specular into v6-v8. */
    static const v9x_u32 gouraud_add[12] = {
        0xd4180800ul,   /* v_interp_p1_f32 v6, v0, attr2.x */
        0xd4190801ul,   /* v_interp_p2_f32 v6, v1, attr2.x */
        0xd41c0900ul,   /* v_interp_p1_f32 v7, v0, attr2.y */
        0xd41d0901ul,   /* v_interp_p2_f32 v7, v1, attr2.y */
        0xd4200a00ul,   /* v_interp_p1_f32 v8, v0, attr2.z */
        0xd4210a01ul,   /* v_interp_p2_f32 v8, v1, attr2.z */
        0x02040506ul,   /* v_add_f32 v2, v6, v2 */
        0x140404f2ul,   /* v_min_f32 v2, 1.0, v2 */
        0x02060707ul,   /* v_add_f32 v3, v7, v3 */
        0x140606f2ul,   /* v_min_f32 v3, 1.0, v3 */
        0x02080908ul,   /* v_add_f32 v4, v8, v4 */
        0x140808f2ul    /* v_min_f32 v4, 1.0, v4 */
    };
    v9x_u32 plain[48];
    v9x_u32 out[48];
    v9x_u32 count;

    /* gfx8_asm_vop2.s: v_add_f32 v5, v1, v2 [01 05 0a 02]. */
    CHECK(v9x_vi_vop2(V9X_VI_VOP2_ADD_F32, 5ul, V9X_VI_VGPR(1), 2ul) ==
          0x020a0501ul);

    count = v9x_vi_shader_d3d_ps(V9X_VI_PS_COLOUR, 0, out);
    CHECK(count == V9X_VI_GOURAUD_PS_DWORDS);
    CHECK(v9x_vi_shader_gouraud_ps(plain) == count);
    CHECK(memcmp(out, plain, count * sizeof(v9x_u32)) == 0);
    count = v9x_vi_shader_d3d_ps(V9X_VI_PS_TEXTURE, 0, out);
    CHECK(v9x_vi_shader_texture_ps(plain) == count);
    CHECK(memcmp(out, plain, count * sizeof(v9x_u32)) == 0);
    count = v9x_vi_shader_d3d_ps(V9X_VI_PS_MODULATE, 0, out);
    CHECK(v9x_vi_shader_modulate_ps(plain) == count);
    CHECK(memcmp(out, plain, count * sizeof(v9x_u32)) == 0);

    /* With specular: the plain shader's words up to its export, the
     * twelve above (each sum saturated by a v_min_f32 with the inline
     * 1.0), then the export and s_endpgm. */
    count = v9x_vi_shader_d3d_ps(V9X_VI_PS_COLOUR, 1, out);
    CHECK(count == V9X_VI_GOURAUD_PS_DWORDS + 12ul);
    (void)v9x_vi_shader_gouraud_ps(plain);
    CHECK(memcmp(out, plain, 10ul * sizeof(v9x_u32)) == 0);
    CHECK(memcmp(out + 10, gouraud_add, sizeof(gouraud_add)) == 0);
    CHECK(memcmp(out + 22, plain + 10, 7ul * sizeof(v9x_u32)) == 0);

    /* Texture: the texel in v4-v7, specular into v8-v10. */
    count = v9x_vi_shader_d3d_ps(V9X_VI_PS_TEXTURE, 1, out);
    CHECK(count == V9X_VI_TEXTURE_PS_DWORDS + 12ul);
    CHECK(out[12] == 0xd4200800ul);     /* v_interp_p1_f32 v8, v0, attr2.x */
    CHECK(out[18] == 0x02080908ul);     /* v_add_f32 v4, v8, v4 */
    CHECK(out[19] == 0x140808f2ul);     /* v_min_f32 v4, 1.0, v4 */
    CHECK(out[22] == 0x020c0d0aul);     /* v_add_f32 v6, v10, v6 */

    /* Modulate: diffuse in v8-v11, specular into v12-v14. */
    count = v9x_vi_shader_d3d_ps(V9X_VI_PS_MODULATE, 1, out);
    CHECK(count == V9X_VI_MODULATE_PS_DWORDS + 12ul);
    CHECK(out[24] == 0xd4300800ul);     /* v_interp_p1_f32 v12, v0, attr2.x */
    CHECK(out[30] == 0x0208090cul);     /* v_add_f32 v4, v12, v4 */
}

/* The built shaders: nothing extra is the plain shader; fog, the alpha
 * test and the colour key each where Direct3D applies them, the kills
 * branching to the null export. */
static void test_built_shaders(void)
{
    struct v9x_vi_d3d_ps ps;
    v9x_u32 plain[96];
    v9x_u32 out[96];
    v9x_u32 count;
    v9x_u32 at;

    memset(&ps, 0, sizeof(ps));
    ps.op = V9X_VI_PS_MODULATE;
    ps.specular = 1ul;
    count = v9x_vi_shader_d3d_ps_built(&ps, out);
    CHECK(count == v9x_vi_shader_d3d_ps(V9X_VI_PS_MODULATE, 1, plain));
    CHECK(memcmp(out, plain, count * sizeof(v9x_u32)) == 0);

    /* Gouraud with fog (colour 0.25, 0.5, 0.75) and alpha GREATER 0.5. */
    memset(&ps, 0, sizeof(ps));
    ps.op = V9X_VI_PS_COLOUR;
    ps.fog = 1ul;
    ps.fog_colour[0] = 0x3e800000ul;
    ps.fog_colour[1] = 0x3f000000ul;
    ps.fog_colour[2] = 0x3f400000ul;
    ps.alpha_test = 1ul;
    ps.alpha_func = V9X_VI_VOPC_CMPX_GT_F32;
    ps.alpha_ref = 0x3f000000ul;
    count = v9x_vi_shader_d3d_ps_built(&ps, out);
    (void)v9x_vi_shader_gouraud_ps(plain);
    CHECK(memcmp(out, plain, 10ul * sizeof(v9x_u32)) == 0);
    at = 10ul;
    CHECK(out[at++] == 0xd44c0b00ul);   /* v_interp_p1_f32 v19, v0, attr2.w */
    CHECK(out[at++] == 0xd44d0b01ul);   /* v_interp_p2_f32 v19, v1, attr2.w */
    CHECK(out[at++] == 0x062004fful);   /* v_subrev_f32 v16, 0.25, v2 */
    CHECK(out[at++] == 0x3e800000ul);
    CHECK(out[at++] == 0x7e0402fful);   /* v_mov_b32 v2, 0.25 */
    CHECK(out[at++] == 0x3e800000ul);
    CHECK(out[at++] == 0x2c042710ul);   /* v_mac_f32 v2, v16, v19 */
    at += 10ul;                         /* green and red alike */
    CHECK(out[at++] == 0x7e2402fful);   /* v_mov_b32 v18, 0.5 */
    CHECK(out[at++] == 0x3f000000ul);
    CHECK(out[at++] == 0x7ca82505ul);   /* v_cmpx_gt_f32 vcc, v5, v18 */
    CHECK(out[at++] == 0xbf880007ul);   /* s_cbranch_execz to the tail */
    CHECK(out[at++] == 0xd2960000ul);   /* v_cvt_pkrtz_f16_f32 v0, v2, v3 */
    CHECK(out[at++] == 0x00020702ul);
    CHECK(out[at++] == 0xd2960001ul);   /* v_cvt_pkrtz_f16_f32 v1, v4, v5 */
    CHECK(out[at++] == 0x00020b04ul);
    CHECK(out[at++] == 0xc4001c0ful);   /* exp mrt0 compr v0, v1 done vm */
    CHECK(out[at++] == 0x00000100ul);
    CHECK(out[at++] == 0xbf810000ul);   /* s_endpgm */
    CHECK(out[at++] == 0xc4001890ul);   /* exp null done vm */
    CHECK(out[at++] == 0ul);
    CHECK(out[at++] == 0xbf810000ul);
    CHECK(at == count);
    CHECK(count <= V9X_VI_D3D_PS_DWORDS_MAX);

    /* Texture with a key: the sum of squared differences of v4-v6 from
     * the key, kept where the tolerance is below it. */
    memset(&ps, 0, sizeof(ps));
    ps.op = V9X_VI_PS_TEXTURE;
    ps.key = 1ul;
    ps.key_colour[0] = 0ul;
    ps.key_colour[1] = 0x3f800000ul;
    ps.key_colour[2] = 0ul;
    ps.key_tolerance2 = 0x38800000ul;
    count = v9x_vi_shader_d3d_ps_built(&ps, out);
    (void)v9x_vi_shader_texture_ps(plain);
    CHECK(memcmp(out, plain, 12ul * sizeof(v9x_u32)) == 0);
    at = 12ul;
    CHECK(out[at++] == 0x062008fful);   /* v_subrev_f32 v16, 0, v4 */
    CHECK(out[at++] == 0ul);
    CHECK(out[at++] == 0x0a222110ul);   /* v_mul_f32 v17, v16, v16 */
    at += 6ul;                          /* green and red, v_mac */
    CHECK(out[at++] == 0x7e2402fful);   /* v_mov_b32 v18, tolerance^2 */
    CHECK(out[at++] == 0x38800000ul);
    CHECK(out[at++] == 0x7ca22312ul);   /* v_cmpx_lt_f32 vcc, v18, v17 */
    CHECK(out[at++] == 0xbf880007ul);
    CHECK(out[count - 3ul] == 0xc4001890ul);

    /* DECALALPHA: modulate's head, interpolation and sample, then for B,
     * G and R diffuse += At (texel - diffuse), and the diffuse in v8-v11
     * exported with its own alpha. */
    memset(&ps, 0, sizeof(ps));
    ps.op = V9X_VI_PS_DECALALPHA;
    count = v9x_vi_shader_d3d_ps_built(&ps, out);
    (void)v9x_vi_shader_modulate_ps(plain);
    CHECK(memcmp(out, plain, 20ul * sizeof(v9x_u32)) == 0);
    at = 20ul;
    CHECK(out[at++] == 0x06200908ul);   /* v_subrev_f32 v16, v8, v4 */
    CHECK(out[at++] == 0x2c100f10ul);   /* v_mac_f32 v8, v16, v7 */
    CHECK(out[at++] == 0x06200b09ul);   /* v_subrev_f32 v16, v9, v5 */
    CHECK(out[at++] == 0x2c120f10ul);   /* v_mac_f32 v9, v16, v7 */
    CHECK(out[at++] == 0x06200d0aul);   /* v_subrev_f32 v16, v10, v6 */
    CHECK(out[at++] == 0x2c140f10ul);   /* v_mac_f32 v10, v16, v7 */
    CHECK(out[at++] == 0xd2960002ul);   /* v_cvt_pkrtz_f16_f32 v2, v8, v9 */
    CHECK(out[at++] == 0x00021308ul);
    CHECK(out[at++] == 0xd2960003ul);   /* v_cvt_pkrtz_f16_f32 v3, v10, v11 */
    CHECK(out[at++] == 0x0002170aul);
    CHECK(out[at++] == 0xc4001c0ful);   /* exp mrt0 v2, v2, v3, v3 done compr vm */
    CHECK(out[at++] == 0x00000302ul);
    CHECK(out[at++] == 0xbf810000ul);
    CHECK(at == count);

    /* INPUT (a decal stage, color_input): DECALALPHA's head, the diffuse
     * in v8-v11 kept, its alpha the texel's (v_mov_b32 v11, v7) or the
     * product (v_mul_f32 v11, v7, v11), then the same export of v8-v11. */
    memset(&ps, 0, sizeof(ps));
    ps.op = V9X_VI_PS_INPUT;
    ps.alpha_texel = 1ul;
    count = v9x_vi_shader_d3d_ps_built(&ps, out);
    CHECK(memcmp(out, plain, 20ul * sizeof(v9x_u32)) == 0);
    CHECK(out[20] == 0x7e160307ul);     /* v_mov_b32 v11, v7 */
    CHECK(out[21] == 0xd2960002ul && out[22] == 0x00021308ul);
    CHECK(out[23] == 0xd2960003ul && out[24] == 0x0002170aul);
    CHECK(out[25] == 0xc4001c0ful && out[26] == 0x00000302ul);
    CHECK(out[27] == 0xbf810000ul && count == 28ul);
    ps.alpha_texel = 0ul;
    count = v9x_vi_shader_d3d_ps_built(&ps, out);
    CHECK(out[20] == 0x0a161707ul);     /* v_mul_f32 v11, v7, v11 */
    CHECK(count == 28ul);
    memset(&ps, 0, sizeof(ps));
    ps.op = V9X_VI_PS_DECALALPHA;

    /* With specular: into v12-v14 and added to v8-v10. */
    ps.specular = 1ul;
    count = v9x_vi_shader_d3d_ps_built(&ps, out);
    CHECK(count == 33ul + 12ul);
    CHECK(out[26] == 0xd4300800ul);     /* v_interp_p1_f32 v12, v0, attr2.x */
    CHECK(out[32] == 0x0210110cul);     /* v_add_f32 v8, v12, v8 */
}

/* The Z16 1D tile order as V9XCZ3D /ztile read it on M-XP7053 (boot 35):
 * tile 0's samples in buffer order as x then y, Tile0Order verbatim. */
static void test_z16_tiles(void)
{
    static const char measured[] =
        "00 10 01 11 20 30 21 31 02 12 03 13 22 32 23 33 "
        "40 50 41 51 60 70 61 71 42 52 43 53 62 72 63 73 "
        "04 14 05 15 24 34 25 35 06 16 07 17 26 36 27 37 "
        "44 54 45 55 64 74 65 75 46 56 47 57 66 76 67 77";
    static v9x_u16 tiled[24u * 8u];
    static v9x_u16 linear[24u * 8u];
    static v9x_u16 back[24u * 8u];
    v9x_u32 sample;
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 index;

    for (sample = 0ul; sample < 64ul; ++sample) {
        x = (v9x_u32)(measured[sample * 3ul] - '0');
        y = (v9x_u32)(measured[sample * 3ul + 1ul] - '0');
        CHECK(v9x_vi_z16_tile_sample(x, y) == sample);
    }
    /* The next tile to the right starts 64 samples on. */
    CHECK(v9x_vi_z16_tile_sample(8ul, 0ul) == 64ul);
    CHECK(v9x_vi_z16_tile_sample(23ul, 7ul) == 191ul);

    /* A 24-pixel band: tiled sample s holds s; detiled, (x, y) holds its
     * tiled index; retiled, the band is as it was. */
    for (index = 0ul; index < 24ul * 8ul; ++index) {
        tiled[index] = (v9x_u16)index;
    }
    v9x_vi_z16_detile_band(tiled, linear, 24ul);
    CHECK(linear[0] == 0u && linear[1] == 1u && linear[24] == 2u);
    CHECK(linear[8] == 64u && linear[7 * 24 + 23] == 191u);
    v9x_vi_z16_retile_band(linear, back, 24ul);
    CHECK(memcmp(back, tiled, sizeof(tiled)) == 0);
}

/* A Z24 band: the depth sample order is the element size's own (AMD
 * addrlib's ADDR_DEPTH_SAMPLE_ORDER: x0 y0 x1 y1 x2 y2 at every bpp), so a
 * 32-bit cell takes the Z16 sample index, 256 bytes a tile. */
static void test_z32_tiles(void)
{
    static v9x_u32 tiled[24u * 8u];
    static v9x_u32 linear[24u * 8u];
    static v9x_u32 back[24u * 8u];
    v9x_u32 index;
    v9x_u32 x;
    v9x_u32 y;

    for (index = 0ul; index < 24ul * 8ul; ++index) {
        tiled[index] = 0x00ab0000ul | index;
    }
    v9x_vi_z32_detile_band(tiled, linear, 24ul);
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 24ul; ++x) {
            CHECK(linear[y * 24ul + x] ==
                  (0x00ab0000ul | v9x_vi_z16_tile_sample(x, y)));
        }
    }
    v9x_vi_z32_retile_band(linear, back, 24ul);
    CHECK(memcmp(back, tiled, sizeof(tiled)) == 0);
}

/* Every type-3 packet's count must land the next header exactly at the
 * stream's end. Returns the number of packets, 0 on a mismatch. */
static v9x_u32 walk(const v9x_u32 *dwords, v9x_u32 count)
{
    v9x_u32 at = 0ul;
    v9x_u32 packets = 0ul;

    while (at < count) {
        if ((dwords[at] >> 30) != 3ul) {
            return 0ul;
        }
        if (dwords[at] == V9X_VI_RING_NOP) {
            at += 1ul;
        } else {
            at += ((dwords[at] >> 16) & 0x3ffful) + 2ul;
        }
        ++packets;
    }
    return at == count ? packets : 0ul;
}

static v9x_u32 buffer[2048];

static void test_clear_state(void)
{
    v9x_u32 index;
    v9x_u32 total = 0ul;

    for (index = 0ul; index < V9X_VI_CLEAR_STATE_RUNS; ++index) {
        total += v9x_vi_clear_state_runs[index].count;
    }
    CHECK(total == V9X_VI_CLEAR_STATE_DWORDS);
    CHECK(v9x_vi_clear_state_runs[0].first == 0xa000ul);
    CHECK(v9x_vi_clear_state_runs[0].count == 212ul);
    CHECK(v9x_vi_clear_state_runs[6].first == 0xa2a5ul);
    CHECK(v9x_vi_clear_state_runs[6].count == 233ul);
}

static void test_start(void)
{
    struct v9x_vi_pm4 stream;

    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    v9x_vi_3d_start(&stream);
    CHECK(stream.overflow == 0ul);
    CHECK(stream.count == V9X_VI_START_DWORDS);
    CHECK(walk(buffer, stream.count) != 0ul);
    CHECK(buffer[0] == 0xc0004a00ul);
    CHECK(buffer[1] == 0x20000000ul);
    CHECK(buffer[2] == 0xc0012800ul);
    /* The first context run: SET_CONTEXT_REG of 212 at offset 0. */
    CHECK(buffer[5] == V9X_VI_PACKET3(V9X_VI_P3_SET_CONTEXT_REG, 212ul));
    CHECK(buffer[6] == 0ul);
    /* The end: CLEAR_STATE, then SET_BASE CE partitions 8000h. */
    CHECK(buffer[stream.count - 6ul] == 0xc0001200ul);
    CHECK(buffer[stream.count - 4ul] == 0xc0021100ul);
    CHECK(buffer[stream.count - 3ul] == 3ul);
    CHECK(buffer[stream.count - 1ul] == 0x8000ul);
}

static void base_rect(struct v9x_vi_solid_rect *rect)
{
    memset(rect, 0, sizeof(*rect));
    rect->target_low = 0x0f809000ul;
    rect->target_high = 0xf4ul;
    rect->pitch_pixels = 64ul;
    rect->height = 16ul;
    rect->format = V9X_VI_CB_FORMAT_8_8_8_8;
    rect->tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    rect->vs_low = 0x0f804000ul;
    rect->ps_low = 0x0f804100ul;
    rect->shader_high = 0xf4ul;
    rect->left = 8ul;
    rect->top = 4ul;
    rect->right = 40ul;
    rect->bottom = 12ul;
    rect->color[0] = 0x3f800000ul;
    rect->fence_low = 0x0f808100ul;
    rect->fence_high = 0xf4ul;
    rect->fence_value = 0x12345678ul;
}

/* Finds the first SET_CONTEXT_REG whose offset is reg's; returns the index
 * of its first value, 0 if none. */
static v9x_u32 find_context(const v9x_u32 *dwords, v9x_u32 count, v9x_u32 reg)
{
    v9x_u32 at = 0ul;

    while (at < count) {
        if ((dwords[at] & 0xff00ul) ==
                (V9X_VI_P3_SET_CONTEXT_REG << 8) &&
            dwords[at + 1ul] == reg - V9X_VI_CONTEXT_REG_START) {
            return at + 2ul;
        }
        at += dwords[at] == V9X_VI_RING_NOP ? 1ul :
              ((dwords[at] >> 16) & 0x3ffful) + 2ul;
    }
    return 0ul;
}

static void test_solid_rect(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_solid_rect rect;
    v9x_u32 at;

    base_rect(&rect);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_solid_rect(&stream, &rect) == V9X_STATUS_OK);
    CHECK(stream.overflow == 0ul);
    CHECK(walk(buffer, stream.count) != 0ul);

    /* First, gfx_v8_0_emit_mem_sync: SURFACE_SYNC invalidating the SQ
     * instruction and constant caches and TC L1/L2, writing L2 back. */
    CHECK(buffer[0] == V9X_VI_PACKET3(V9X_VI_P3_SURFACE_SYNC, 3ul));
    CHECK(buffer[1] == 0x28c40000ul);
    CHECK(buffer[2] == 0xfffffffful);
    CHECK(buffer[3] == 0ul);
    CHECK(buffer[4] == 0x0000000aul);

    /* CB_COLOR0_BASE..ATTRIB: the 40-bit address >> 8, pitch and slice in
     * 8-pixel and 64-pixel tiles less one, INFO's format, the tile index. */
    at = find_context(buffer, stream.count, 0xa318ul);
    CHECK(at != 0ul);
    CHECK(buffer[at] == 0xf40f8090ul);
    CHECK(buffer[at + 1ul] == 7ul);
    CHECK(buffer[at + 2ul] == 15ul);
    CHECK(buffer[at + 4ul] == (V9X_VI_CB_FORMAT_8_8_8_8 << 2));
    CHECK(buffer[at + 5ul] == V9X_VI_TILE_LINEAR_ALIGNED);

    /* VGT_MAX_VTX_INDX, _MIN_, _INDX_OFFSET: radeonsi's values over the
     * clear state's maximum of 0. */
    at = find_context(buffer, stream.count, 0xa100ul);
    CHECK(at != 0ul);
    CHECK(buffer[at] == 0xfffffffful);
    CHECK(buffer[at + 1ul] == 0ul);
    CHECK(buffer[at + 2ul] == 0ul);

    /* The VS user SGPRs: 8, 4, 40 and 12 as float bits. */
    at = 0ul;
    while (at < stream.count &&
           !((buffer[at] & 0xff00ul) == (V9X_VI_P3_SET_SH_REG << 8) &&
             buffer[at + 1ul] == 0x4cul)) {
        at += buffer[at] == V9X_VI_RING_NOP ? 1ul :
              ((buffer[at] >> 16) & 0x3ffful) + 2ul;
    }
    CHECK(at < stream.count);
    CHECK(buffer[at + 2ul] == 0x41000000ul);
    CHECK(buffer[at + 3ul] == 0x40800000ul);
    CHECK(buffer[at + 4ul] == 0x42200000ul);
    CHECK(buffer[at + 5ul] == 0x41400000ul);

    /* The tail: DRAW_INDEX_AUTO of 3 auto-indexed vertices, then the
     * end-of-pipe fence (Linux's ring_emit_fence_gfx with a 32-bit value). */
    CHECK(buffer[stream.count - 9ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_AUTO, 1ul));
    CHECK(buffer[stream.count - 8ul] == 3ul);
    CHECK(buffer[stream.count - 7ul] == 2ul);
    CHECK(buffer[stream.count - 6ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_EVENT_WRITE_EOP, 4ul));
    /* EOP_TCL1_ACTION_EN | EOP_TC_ACTION_EN | EOP_TC_WB_ACTION_EN |
     * EVENT_TYPE(CACHE_FLUSH_AND_INV_TS_EVENT) | EVENT_INDEX(5). */
    CHECK(buffer[stream.count - 5ul] == 0x00038514ul);
    CHECK(buffer[stream.count - 4ul] == 0x0f808100ul);
    CHECK(buffer[stream.count - 3ul] == (0xf4ul | (1ul << 29)));
    CHECK(buffer[stream.count - 2ul] == 0x12345678ul);
    CHECK(buffer[stream.count - 1ul] == 0ul);

    /* Refusals: a rectangle past the target, an odd pitch, an unaligned
     * shader. */
    base_rect(&rect);
    rect.right = 65ul;
    CHECK(v9x_vi_3d_solid_rect(&stream, &rect) == V9X_STATUS_INVALID_ARGUMENT);
    base_rect(&rect);
    rect.pitch_pixels = 60ul;
    CHECK(v9x_vi_3d_solid_rect(&stream, &rect) == V9X_STATUS_INVALID_ARGUMENT);
    base_rect(&rect);
    rect.ps_low = 0x0f804104ul;
    CHECK(v9x_vi_3d_solid_rect(&stream, &rect) == V9X_STATUS_INVALID_ARGUMENT);
    base_rect(&rect);
    rect.probe_vs_low = 0x0f80a002ul;
    CHECK(v9x_vi_3d_solid_rect(&stream, &rect) == V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * The same rectangle in GFX9 mode (the Cezanne, docs\plans\ati-cezanne-
 * gfx9-3d.md Phase 2), against Linux v6.12 gc_9_0_offset.h, _sh_mask.h,
 * soc15d.h and gfx_v9_0.c: ACQUIRE_MEM in place of SURFACE_SYNC
 * (gfx_v9_0_emit_mem_sync), the GFX9 colour block (BASE, BASE_EXT,
 * ATTRIB2, VIEW, INFO, ATTRIB: no PITCH or SLICE; SW_LINEAR, 2D), DB_Z_INFO
 * at A00Eh, VGT_SHADER_STAGES_EN's MAX_PRIMGRP_IN_WAVE 2 (radeonsi's GFX9
 * value), RELEASE_MEM in place of EVENT_WRITE_EOP
 * (gfx_v9_0_ring_emit_fence, 32-bit data).
 */
static void test_solid_rect_gfx9(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_solid_rect rect;
    v9x_u32 at;

    base_rect(&rect);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_solid_rect(&stream, &rect) == V9X_STATUS_OK);
    CHECK(stream.overflow == 0ul);
    CHECK(walk(buffer, stream.count) != 0ul);

    /* ACQUIRE_MEM: CP_COHER_CNTL SH_ICACHE | SH_KCACHE | TC | TCL1 | TC_WB,
     * SIZE all, SIZE_HI FFFFFFh, BASE 0, BASE_HI 0, POLL_INTERVAL 10. */
    CHECK(buffer[0] == 0xc0055800ul);
    CHECK(buffer[1] == 0x28c40000ul);
    CHECK(buffer[2] == 0xfffffffful);
    CHECK(buffer[3] == 0x00fffffful);
    CHECK(buffer[4] == 0ul && buffer[5] == 0ul);
    CHECK(buffer[6] == 0x0000000aul);

    /* CB_COLOR0_BASE A318h: address >> 8; BASE_EXT 0; ATTRIB2 MIP0_HEIGHT
     * 15 (13:0), MIP0_WIDTH 63 (27:14); VIEW 0; INFO's format; ATTRIB
     * COLOR_SW_MODE 0 (linear), RESOURCE_TYPE 1 (2D, 29:28). */
    at = find_context(buffer, stream.count, 0xa318ul);
    CHECK(at != 0ul);
    CHECK(buffer[at] == 0xf40f8090ul);
    CHECK(buffer[at + 1ul] == 0ul);
    CHECK(buffer[at + 2ul] == (15ul | (63ul << 14)));
    CHECK(buffer[at + 3ul] == 0ul);
    CHECK(buffer[at + 4ul] == (V9X_VI_CB_FORMAT_8_8_8_8 << 2));
    CHECK(buffer[at + 5ul] == (1ul << 28));

    /* CB_MRT0_EPITCH A1E8h: the pitch less one. Left at the clear
     * state's 0, M-VEYK4N's first draw (boot 158) put every row of the
     * rectangle on row 0. */
    at = find_context(buffer, stream.count, 0xa1e8ul);
    CHECK(at != 0ul);
    CHECK(buffer[at] == 63ul);

    /* No depth: DB_Z_INFO and DB_STENCIL_INFO at A00Eh, both 0; nothing at
     * VI's A010h. */
    at = find_context(buffer, stream.count, 0xa00eul);
    CHECK(at != 0ul);
    CHECK(buffer[at] == 0ul && buffer[at + 1ul] == 0ul);
    CHECK(find_context(buffer, stream.count, 0xa010ul) == 0ul);

    /* VGT_SHADER_STAGES_EN: MAX_PRIMGRP_IN_WAVE 2 at bit 15. */
    at = find_context(buffer, stream.count, 0xa2d5ul);
    CHECK(at != 0ul);
    CHECK(buffer[at] == (2ul << 15));

    /* The tail: DRAW_INDEX_AUTO of 3, then RELEASE_MEM: TCL1 | TC |
     * TC_MD | TC_WB | CACHE_FLUSH_AND_INV_TS_EVENT | EVENT_INDEX(5);
     * DATA_SEL(1); the address; the value; high 0; a reserved 0. */
    CHECK(buffer[stream.count - 11ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_AUTO, 1ul));
    CHECK(buffer[stream.count - 10ul] == 3ul);
    CHECK(buffer[stream.count - 8ul] == 0xc0064900ul);
    CHECK(buffer[stream.count - 7ul] == 0x00238514ul);
    CHECK(buffer[stream.count - 6ul] == (1ul << 29));
    CHECK(buffer[stream.count - 5ul] == 0x0f808100ul);
    CHECK(buffer[stream.count - 4ul] == 0xf4ul);
    CHECK(buffer[stream.count - 3ul] == 0x12345678ul);
    CHECK(buffer[stream.count - 2ul] == 0ul);
    CHECK(buffer[stream.count - 1ul] == 0ul);
}

/* Finds the first SET_SH_REG whose offset is reg's; returns the index of
 * its header, count if none. */
static v9x_u32 find_sh(const v9x_u32 *dwords, v9x_u32 count, v9x_u32 reg)
{
    v9x_u32 at = 0ul;

    while (at < count &&
           !((dwords[at] & 0xff00ul) == (V9X_VI_P3_SET_SH_REG << 8) &&
             dwords[at + 1ul] == reg - V9X_VI_SH_REG_START)) {
        at += dwords[at] == V9X_VI_RING_NOP ? 1ul :
              ((dwords[at] >> 16) & 0x3ffful) + 2ul;
    }
    return at;
}

static void base_tl(struct v9x_vi_tl_draw *draw)
{
    memset(draw, 0, sizeof(*draw));
    draw->target_low = 0x0f809000ul;
    draw->target_high = 0xf4ul;
    draw->pitch_pixels = 64ul;
    draw->height = 16ul;
    draw->format = V9X_VI_CB_FORMAT_8_8_8_8;
    draw->tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    draw->vs_low = 0x0f804000ul;
    draw->ps_low = 0x0f804100ul;
    draw->shader_high = 0xf4ul;
    draw->vertex_low = 0x0f80b000ul;
    draw->vertex_high = 0xf4ul;
    draw->vertex_count = 6ul;
    draw->fence_low = 0x0f808100ul;
    draw->fence_high = 0xf4ul;
    draw->fence_value = 0x12345678ul;
}

/* A TL-vertex triangle list: the cache sync first, the same target and
 * screen-space state as the rectangle, the VS's vertex address as its
 * two user SGPRs, one Gouraud interpolant, a TRILIST of vertex_count. */
static void test_tl_draw(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(stream.overflow == 0ul);
    CHECK(walk(buffer, stream.count) != 0ul);
    CHECK(buffer[0] == V9X_VI_PACKET3(V9X_VI_P3_SURFACE_SYNC, 3ul));

    at = find_context(buffer, stream.count, 0xa318ul);
    CHECK(at != 0ul && buffer[at] == 0xf40f8090ul);
    /* PA_CL_VTE_CNTL: screen-space XY, Z and 1/W. */
    at = find_context(buffer, stream.count, 0xa206ul);
    CHECK(at != 0ul && buffer[at] == 0x00000300ul);
    /* Three parameters, colour, (tu, tv) and specular: SPI_VS_OUT_CONFIG
     * VS_EXPORT_COUNT 2 at 5:1; SPI_PS_IN_CONTROL three interpolants;
     * SPI_PS_INPUT_CNTL_0, _1 and _2 parameters 0, 1 and 2. */
    at = find_context(buffer, stream.count, 0xa1b1ul);
    CHECK(at != 0ul && buffer[at] == 4ul);
    at = find_context(buffer, stream.count, 0xa1b6ul);
    CHECK(at != 0ul && buffer[at] == 3ul);
    at = find_context(buffer, stream.count, 0xa191ul);
    CHECK(at != 0ul && buffer[at] == 0ul);
    at = find_context(buffer, stream.count, 0xa192ul);
    CHECK(at != 0ul && buffer[at] == 1ul);
    at = find_context(buffer, stream.count, 0xa193ul);
    CHECK(at != 0ul && buffer[at] == 2ul);

    /* VS: RSRC1 with 20 VGPRs (granule 4), two user SGPRs, then the
     * vertex address. */
    at = find_sh(buffer, stream.count, 0x2c46ul);
    CHECK(at < stream.count);
    CHECK(buffer[at + 4ul] == 0xf40f8040ul);
    CHECK((buffer[at + 6ul] & 0x3ful) == 4ul);
    CHECK(buffer[at + 7ul] == (2ul << 1));
    at = find_sh(buffer, stream.count, 0x2c4cul);
    CHECK(at < stream.count);
    CHECK(buffer[at] == V9X_VI_PACKET3(V9X_VI_P3_SET_SH_REG, 2ul));
    CHECK(buffer[at + 2ul] == 0x0f80b000ul);
    CHECK(buffer[at + 3ul] == 0xf4ul);
    /* PS: no user SGPRs, so PRIM_MASK lands in s0. */
    at = find_sh(buffer, stream.count, 0x2c07ul);
    CHECK(at < stream.count);
    CHECK(buffer[at + 6ul] == 0ul);

    /* VGT_PRIMITIVE_TYPE TRILIST, NUM_INSTANCES, then six auto-indexed
     * vertices and the fence. */
    CHECK(buffer[stream.count - 14ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_SET_UCONFIG_REG, 1ul));
    CHECK(buffer[stream.count - 12ul] == 4ul);
    CHECK(buffer[stream.count - 9ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_AUTO, 1ul));
    CHECK(buffer[stream.count - 8ul] == 6ul);
    CHECK(buffer[stream.count - 6ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_EVENT_WRITE_EOP, 4ul));

    /* Refused: no vertices, a count not a whole number of triangles, an
     * unaligned vertex buffer. */
    base_tl(&draw);
    draw.vertex_count = 0ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    base_tl(&draw);
    draw.vertex_count = 4ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    base_tl(&draw);
    draw.vertex_low = 0x0f80b002ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
}

/* An open draw (no_cache_sync, no_fence) carries neither the leading
 * SURFACE_SYNC nor an end-of-pipe event: it ends at its DRAW_INDEX_AUTO.
 * The group's fence on its own is the draw's tail: the EOP alone on GFX8,
 * CP_COHER_CNTL2, the SURFACE_SYNC and the EOP on GFX6. */
static void test_tl_open_and_fence(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;
    v9x_u32 eop = 0ul;

    base_tl(&draw);
    draw.no_cache_sync = 1ul;
    draw.no_fence = 1ul;
    draw.fence_low = 0ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);
    CHECK(buffer[0] != V9X_VI_PACKET3(V9X_VI_P3_SURFACE_SYNC, 3ul));
    CHECK(buffer[stream.count - 3ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_AUTO, 1ul));
    CHECK(buffer[stream.count - 2ul] == 6ul);
    for (at = 0ul; at < stream.count; ++at) {
        if (buffer[at] == V9X_VI_PACKET3(V9X_VI_P3_EVENT_WRITE_EOP, 4ul) ||
            buffer[at] == V9X_VI_PACKET3(V9X_VI_P3_SURFACE_SYNC, 3ul)) {
            ++eop;
        }
    }
    CHECK(eop == 0ul);

    /* The sync alone stays when only the fence is left out. */
    base_tl(&draw);
    draw.no_fence = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(buffer[0] == V9X_VI_PACKET3(V9X_VI_P3_SURFACE_SYNC, 3ul));
    CHECK(buffer[stream.count - 3ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_AUTO, 1ul));

    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_fence(&stream, 0x0f808100ul, 0xf4ul, 0x12345678ul) ==
          V9X_STATUS_OK);
    CHECK(stream.count == 6ul);
    CHECK(buffer[0] == V9X_VI_PACKET3(V9X_VI_P3_EVENT_WRITE_EOP, 4ul));
    CHECK(buffer[1] == 0x00038514ul);
    CHECK(buffer[2] == 0x0f808100ul);
    CHECK(buffer[3] == (0xf4ul | (1ul << 29)));
    CHECK(buffer[4] == 0x12345678ul);
    CHECK(buffer[5] == 0ul);

    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx6 = 1ul;
    CHECK(v9x_vi_3d_fence(&stream, 0x0f808100ul, 0xf4ul, 0x12345678ul) ==
          V9X_STATUS_OK);
    CHECK(stream.count == 3ul + 5ul + 6ul);
    CHECK(buffer[3] == V9X_VI_PACKET3(V9X_VI_P3_SURFACE_SYNC, 3ul));
    CHECK(buffer[4] == 0x28c00000ul);
    CHECK(buffer[8] == V9X_VI_PACKET3(V9X_VI_P3_EVENT_WRITE_EOP, 4ul));
    CHECK(buffer[9] == 0x00000514ul);

    /* GFX7 (gfx_v7_0.c): GFX8's packets without the L2 write-back actions,
     * TC_WB_ACTION_ENA (18) and EOP_TC_WB_ACTION_EN (15). */
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx7 = 1ul;
    CHECK(v9x_vi_3d_fence(&stream, 0x0f808100ul, 0xf4ul, 0x12345678ul) ==
          V9X_STATUS_OK);
    CHECK(stream.count == 6ul);
    CHECK(buffer[1] == 0x00030514ul);
    base_tl(&draw);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx7 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(buffer[0] == V9X_VI_PACKET3(V9X_VI_P3_SURFACE_SYNC, 3ul));
    CHECK(buffer[1] == 0x28c00000ul);

    /* The ring's wait for that fence: WAIT_REG_MEM on memory (bit 4),
     * greater or equal (5), the ME; the address, the value, a whole mask
     * and a poll interval. The same on every chip. */
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_fence_wait(&stream, 0x0f808100ul, 0xf4ul,
                               0x12345678ul) == V9X_STATUS_OK);
    CHECK(stream.count == 7ul);
    CHECK(buffer[0] == V9X_VI_PACKET3(V9X_VI_P3_WAIT_REG_MEM, 5ul));
    CHECK(buffer[1] == 0x00000015ul);
    CHECK(buffer[2] == 0x0f808100ul);
    CHECK(buffer[3] == 0xf4ul);
    CHECK(buffer[4] == 0x12345678ul);
    CHECK(buffer[5] == 0xfffffffful);
    CHECK(buffer[6] == 0x00000004ul);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_fence_wait(&stream, 0x0f808102ul, 0xf4ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* An unaligned fence address is refused. */
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_fence(&stream, 0x0f808102ul, 0xf4ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* An indexed draw: INDEX_TYPE 16-bit, then DRAW_INDEX_2 (max size, the
 * index buffer's address, the count, DI_SRC_SEL_DMA), as radeonsi emits
 * it; the vertex count is the pool's and need not be a multiple of 3, and
 * the GFX6 V# covers the pool. An odd index count or address is refused. */
static void test_tl_indexed(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    draw.no_fence = 1ul;
    draw.vertex_count = 4ul;
    draw.index_low = 0x0f80c000ul;
    draw.index_high = 0xf4ul;
    draw.index_count = 6ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);
    CHECK(buffer[stream.count - 8ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_INDEX_TYPE, 0ul));
    CHECK(buffer[stream.count - 7ul] == 0ul);
    CHECK(buffer[stream.count - 6ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_2, 4ul));
    CHECK(buffer[stream.count - 5ul] == 6ul);
    CHECK(buffer[stream.count - 4ul] == 0x0f80c000ul);
    CHECK(buffer[stream.count - 3ul] == 0xf4ul);
    CHECK(buffer[stream.count - 2ul] == 6ul);
    CHECK(buffer[stream.count - 1ul] == 0ul);

    /* GFX6: the V# names the pool, four vertices of 32 bytes. */
    base_tl(&draw);
    draw.no_fence = 1ul;
    draw.vertex_count = 4ul;
    draw.index_low = 0x0f80c000ul;
    draw.index_high = 0xf4ul;
    draw.index_count = 6ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx6 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c4cul);
    CHECK(at < stream.count);
    CHECK(buffer[at + 4ul] == 4ul * 32ul);

    /* GFX9: no INDEX_TYPE packet, which is GFX6-8's (Mesa sid.h); the
     * index type is VGT_INDEX_TYPE, uconfig 3090h (gfx9.json, C243h
     * here), VGT_INDEX_16 (0), written as VGT_PRIMITIVE_TYPE beside it
     * is, then the same DRAW_INDEX_2. */
    base_tl(&draw);
    draw.no_fence = 1ul;
    draw.vertex_count = 4ul;
    draw.index_low = 0x0f80c000ul;
    draw.index_high = 0xf4ul;
    draw.index_count = 6ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);
    CHECK(buffer[stream.count - 9ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_SET_UCONFIG_REG, 1ul));
    CHECK(buffer[stream.count - 8ul] == 0x243ul);
    CHECK(buffer[stream.count - 7ul] == 0ul);
    CHECK(buffer[stream.count - 6ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_2, 4ul));
    for (at = 0ul; at < stream.count; ++at) {
        CHECK(buffer[at] != V9X_VI_PACKET3(V9X_VI_P3_INDEX_TYPE, 0ul));
    }

    base_tl(&draw);
    draw.index_low = 0x0f80c000ul;
    draw.index_count = 4ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    base_tl(&draw);
    draw.index_low = 0x0f80c001ul;
    draw.index_count = 6ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);

    /* 32-bit indices (a resident index buffer read in place): INDEX_TYPE
     * 1 on GFX8, VGT_INDEX_TYPE 1 on GFX9; the address 4-byte aligned. */
    base_tl(&draw);
    draw.no_fence = 1ul;
    draw.vertex_count = 1ul;
    draw.index_low = 0x0f80c004ul;
    draw.index_high = 0xf4ul;
    draw.index_count = 6ul;
    draw.index_32 = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(buffer[stream.count - 8ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_INDEX_TYPE, 0ul));
    CHECK(buffer[stream.count - 7ul] == 1ul);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx9 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(buffer[stream.count - 8ul] == 0x243ul);
    CHECK(buffer[stream.count - 7ul] == 1ul);
    draw.index_low = 0x0f80c002ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
}

/* tl_draw's primitive: a strip or fan of 4 vertices is taken (a list of 4
 * is not), its VGT_PRIMITIVE_TYPE is the primitive, indexed too; an
 * unknown primitive and a strip under 3 are refused. On GFX8 and GFX9. */
static int strip_prim_written(const v9x_u32 *dwords, v9x_u32 count,
                              v9x_u32 prim)
{
    v9x_u32 at = 0ul;

    while (at + 2ul < count) {
        if (dwords[at] == V9X_VI_PACKET3(V9X_VI_P3_SET_UCONFIG_REG, 1ul) &&
            dwords[at + 1ul] == 0x242ul) {
            return dwords[at + 2ul] == prim;
        }
        at += dwords[at] == V9X_VI_RING_NOP ? 1ul :
              ((dwords[at] >> 16) & 0x3ffful) + 2ul;
    }
    return 0;
}

static void test_tl_strip(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    int pass;

    for (pass = 0; pass < 2; ++pass) {
        base_tl(&draw);
        draw.vertex_count = 4ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) ==
              V9X_STATUS_INVALID_ARGUMENT);

        draw.primitive = V9X_VI_PRIM_TRISTRIP;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        CHECK(strip_prim_written(buffer, stream.count,
                                 V9X_VI_PRIM_TRISTRIP));

        draw.primitive = V9X_VI_PRIM_TRIFAN;
        draw.index_low = 0x0f80e000ul;
        draw.index_count = 5ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        CHECK(strip_prim_written(buffer, stream.count, V9X_VI_PRIM_TRIFAN));

        draw.index_count = 2ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) ==
              V9X_STATUS_INVALID_ARGUMENT);
        draw.index_count = 0ul;
        /* A point list is not the GPU's (points are drawn as triangles,
         * vi_vs.h's point mode). */
        draw.primitive = 0x01ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) ==
              V9X_STATUS_INVALID_ARGUMENT);

        /* Lines: a list of whole lines, a strip of 2 or more, the VGT's
         * own primitive, one pixel wide. */
        draw.primitive = V9X_VI_PRIM_LINELIST;
        draw.index_count = 4ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        CHECK(strip_prim_written(buffer, stream.count,
                                 V9X_VI_PRIM_LINELIST));
        CHECK(find_context(buffer, stream.count, 0xa282ul) != 0ul &&
              buffer[find_context(buffer, stream.count, 0xa282ul)] == 8ul);
        draw.index_count = 3ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) ==
              V9X_STATUS_INVALID_ARGUMENT);
        draw.primitive = V9X_VI_PRIM_LINESTRIP;
        draw.index_count = 2ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        CHECK(strip_prim_written(buffer, stream.count,
                                 V9X_VI_PRIM_LINESTRIP));
        draw.index_count = 1ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) ==
              V9X_STATUS_INVALID_ARGUMENT);
        draw.index_count = 0ul;
    }
}

/* tl_draw's clip_space: the VTE divides by W (VTX_W0_FMT) where the
 * common state's screen space held; z_clip then clips z (DX_CLIP_SPACE_DEF,
 * DX_LINEAR_ATTR_CLIP_ENA) with the guard band at 8192 pixels; without
 * them the common state's values hold. */
static void test_tl_clip_space(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;
    int pass;

    for (pass = 0; pass < 2; ++pass) {
        base_tl(&draw);
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa206ul);
        CHECK(at != 0ul && buffer[at] == 0x00000300ul);
        at = find_context_last(buffer, stream.count, 0xa204ul);
        CHECK(at != 0ul && buffer[at] == 0x00090000ul);
        CHECK(find_context_last(buffer, stream.count, 0xa2faul) == 0ul);

        draw.clip_space = 1ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa206ul);
        CHECK(at != 0ul && buffer[at] == 0x00000400ul);
        at = find_context_last(buffer, stream.count, 0xa204ul);
        CHECK(at != 0ul && buffer[at] == 0x00090000ul);

        draw.z_clip = 1ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa204ul);
        CHECK(at != 0ul && buffer[at] == 0x01080000ul);
        at = find_context_last(buffer, stream.count, 0xa2faul);
        CHECK(at != 0ul && buffer[at] == 0x46000000ul &&
              buffer[at + 3ul] == 0x46000000ul);
    }
}

/* Step 5's viewport state. v9x_vi_3d_viewport for (10, 20) 640 x 480,
 * depth 0.25-0.75: x scale 320, offset 330; y scale -240, offset 260;
 * z scale 0.5, offset 0.25. A draw with it: the VTE's scale and offset
 * enables and W divide (43Fh); the six registers; guard bands (8192 -
 * 260) / 240 vertically and (8192 - 330) / 320 across, discard 1; z
 * clipped; the viewport scissored; ZMIN and ZMAX; and CULL_BACK for
 * D3DCULL_CCW, CULL_FRONT for CW, clockwise front. Without z_clip the
 * clipper is off; past the limit the band is 1. */
static float tl_bits_float(v9x_u32 u)
{
    union {
        v9x_u32 u;
        float f;
    } x;

    x.u = u;
    return x.f;
}

static v9x_u32 tl_float_bits(float f)
{
    union {
        v9x_u32 u;
        float f;
    } x;

    x.f = f;
    return x.u;
}

static int tl_near(v9x_u32 bits, float want)
{
    float d = tl_bits_float(bits) - want;

    return d < 1.0e-4f && d > -1.0e-4f;
}

static void test_tl_viewport(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 vport[6];
    v9x_u32 at;
    int pass;

    v9x_vi_3d_viewport(10.0f, 20.0f, 640.0f, 480.0f, 0.25f, 0.75f, vport);
    CHECK(tl_near(vport[0], 320.0f) && tl_near(vport[1], 330.0f));
    CHECK(tl_near(vport[2], -240.0f) && tl_near(vport[3], 260.0f));
    CHECK(tl_near(vport[4], 0.5f) && tl_near(vport[5], 0.25f));

    for (pass = 0; pass < 2; ++pass) {
        base_tl(&draw);
        draw.clip_space = 1ul;
        draw.viewport = 1ul;
        draw.z_clip = 1ul;
        memcpy(draw.vport, vport, sizeof(vport));
        draw.vport_rect[0] = 10ul;
        draw.vport_rect[1] = 20ul;
        draw.vport_rect[2] = 650ul;
        draw.vport_rect[3] = 500ul;
        draw.vport_z[0] = tl_float_bits(0.25f);
        draw.vport_z[1] = tl_float_bits(0.75f);
        draw.cull = V9X_VI_CULL_CCW;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa206ul);
        CHECK(at != 0ul && buffer[at] == 0x0000043ful);
        at = find_context_last(buffer, stream.count, 0xa10ful);
        CHECK(at != 0ul && memcmp(&buffer[at], vport, sizeof(vport)) == 0);
        at = find_context_last(buffer, stream.count, 0xa2faul);
        CHECK(at != 0ul && tl_near(buffer[at], (8192.0f - 260.0f) / 240.0f) &&
              tl_near(buffer[at + 1ul], 1.0f) &&
              tl_near(buffer[at + 2ul], (8192.0f - 330.0f) / 320.0f) &&
              tl_near(buffer[at + 3ul], 1.0f));
        at = find_context_last(buffer, stream.count, 0xa204ul);
        CHECK(at != 0ul && buffer[at] == 0x01080000ul);
        at = find_context_last(buffer, stream.count, 0xa094ul);
        CHECK(at != 0ul && buffer[at] == (0x80000000ul | 10ul | (20ul << 16)) &&
              buffer[at + 1ul] == (650ul | (500ul << 16)));
        /* PA_SC_MODE_CNTL_0 VPORT_SCISSOR_ENABLE (bit 1): the clear
         * state's 0 leaves that rectangle unread. */
        at = find_context_last(buffer, stream.count, 0xa292ul);
        CHECK(at != 0ul && buffer[at] == 0x00000002ul);
        at = find_context_last(buffer, stream.count, 0xa0b4ul);
        CHECK(at != 0ul && tl_near(buffer[at], 0.25f) &&
              tl_near(buffer[at + 1ul], 0.75f));
        at = find_context_last(buffer, stream.count, 0xa205ul);
        CHECK(at != 0ul && buffer[at] == 0x00000006ul);

        draw.cull = V9X_VI_CULL_CW;
        draw.z_clip = 0ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa205ul);
        CHECK(at != 0ul && buffer[at] == 0x00000005ul);
        at = find_context_last(buffer, stream.count, 0xa204ul);
        CHECK(at != 0ul && buffer[at] == 0x00090000ul);

        /* User clip planes: PA_CL_UCP_0_X on, UCP_ENA a bit each, and the
         * clipper on for them alone when z is not to be cut (ZCLIP_NEAR_
         * and _FAR_DISABLE). None: no plane is written. */
        CHECK(find_context_last(buffer, stream.count, 0xa16ful) == 0ul);
        draw.planes = 2ul;
        for (at = 0ul; at < 8ul; ++at) {
            draw.plane[at / 4ul][at % 4ul] = 0x51ul + at;
        }
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa204ul);
        CHECK(at != 0ul && buffer[at] == 0x0d080003ul);
        at = find_context_last(buffer, stream.count, 0xa16ful);
        CHECK(at != 0ul && memcmp(&buffer[at], draw.plane, 32u) == 0);
        draw.z_clip = 1ul;
        draw.planes = 6ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa204ul);
        CHECK(at != 0ul && buffer[at] == 0x0108003ful);
        draw.planes = 7ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) ==
              V9X_STATUS_INVALID_ARGUMENT);
        draw.planes = 0ul;
        draw.z_clip = 0ul;

        /* No cull: the common state's 0 holds. */
        draw.cull = V9X_VI_CULL_NONE;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa205ul);
        CHECK(at != 0ul && buffer[at] == 0ul);

        /* An offset past the limit: a band of 1. */
        v9x_vi_3d_viewport(9000.0f, 0.0f, 64.0f, 64.0f, 0.0f, 1.0f,
                           draw.vport);
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        at = find_context_last(buffer, stream.count, 0xa2faul);
        CHECK(at != 0ul && tl_near(buffer[at + 2ul], 1.0f));
    }
}

/* A stream with a shadow (vi_3d.h): a SET packet that would change
 * nothing the shadow knows is not built, any new value builds the whole
 * packet, a register written twice in a stream is tracked in order, a
 * zeroed or forgotten shadow knows nothing, and registers past it are
 * always written. Then two identical draws: the second builds a fraction,
 * ends with its draw, and a new vertex address brings its user data
 * back. */
static struct v9x_vi_pm4_shadow shadow_regs;

static void test_pm4_shadow(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 two[2];
    v9x_u32 first;
    v9x_u32 at;
    int pass;

    two[0] = 1ul;
    two[1] = 2ul;
    /* Zeroed: knows nothing, learns nothing. */
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.shadow = &shadow_regs;
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 2ul);
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 2ul);
    CHECK(stream.count == 8ul);

    v9x_vi_pm4_shadow_forget(&shadow_regs);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.shadow = &shadow_regs;
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 2ul);
    v9x_vi_pm4_set_sh(&stream, 0x2c05ul, two, 1ul);
    CHECK(stream.count == 7ul);
    CHECK(buffer[0] == V9X_VI_PACKET3(V9X_VI_P3_SET_CONTEXT_REG, 2ul));
    CHECK(buffer[1] == 0x10ul && buffer[2] == 1ul && buffer[3] == 2ul);
    /* The same again: nothing built. */
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 2ul);
    v9x_vi_pm4_set_sh(&stream, 0x2c05ul, two, 1ul);
    CHECK(stream.count == 7ul);
    /* Context and SH spaces apart: the same offset in the other space is
     * new. */
    v9x_vi_pm4_set_sh(&stream, 0x2c10ul, two, 1ul);
    CHECK(stream.count == 10ul);
    /* One value new: the whole packet. */
    two[1] = 3ul;
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 2ul);
    CHECK(stream.count == 14ul);
    CHECK(buffer[12] == 1ul && buffer[13] == 3ul);
    /* Written to 9 and back to 1 in one stream: both built. */
    two[0] = 9ul;
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 1ul);
    two[0] = 1ul;
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 1ul);
    CHECK(stream.count == 20ul);
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 1ul);
    CHECK(stream.count == 20ul);
    /* Past the shadow: always built. */
    v9x_vi_pm4_set_context(&stream, 0xa000ul + V9X_VI_PM4_SHADOW_REGS - 1ul,
                           two, 2ul);
    v9x_vi_pm4_set_context(&stream, 0xa000ul + V9X_VI_PM4_SHADOW_REGS - 1ul,
                           two, 2ul);
    CHECK(stream.count == 28ul);
    /* Forgotten: built again. */
    v9x_vi_pm4_shadow_forget(&shadow_regs);
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 1ul);
    CHECK(stream.count == 31ul);
    /* No shadow: always built. */
    stream.shadow = 0;
    v9x_vi_pm4_set_context(&stream, 0xa010ul, two, 1ul);
    CHECK(stream.count == 34ul);
    /* A packet that does not fit: overflow, nothing partial after. */
    v9x_vi_pm4_init(&stream, buffer, 3ul);
    v9x_vi_pm4_set_context(&stream, 0xa020ul, two, 2ul);
    CHECK(stream.overflow != 0ul);

    for (pass = 0; pass < 2; ++pass) {
        v9x_vi_pm4_shadow_forget(&shadow_regs);
        base_tl(&draw);
        draw.no_fence = 1ul;
        draw.vertex_count = 3ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        stream.shadow = &shadow_regs;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        first = stream.count;
        CHECK(walk(buffer, stream.count) != 0ul);

        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        stream.shadow = &shadow_regs;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        CHECK(stream.count != 0ul && stream.count * 4ul < first);
        CHECK(walk(buffer, stream.count) != 0ul);
        at = stream.count >= 3ul ? stream.count - 3ul : 0ul;
        CHECK(buffer[at] == V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_AUTO, 1ul));
        CHECK(find_sh(buffer, stream.count, 0x2c4cul) >= stream.count);

        draw.vertex_low += 0x100ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        stream.shadow = &shadow_regs;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        CHECK(find_sh(buffer, stream.count, 0x2c4cul) < stream.count);
    }
}

/* The fetch VS (step 3 of docs\plans\ati-gcn-hardware-vertex-
 * processing.md): two user SGPRs, the V# table's address and vertex_high,
 * in place of an inline V#; RSRC1's SGPRS for 52 and VCC's two, granules
 * of eight less one, 6; RSRC2's USER_SGPR 2. On GFX8 and GFX9 alike. */
/* A translated VS's constant block (vs_consts_low): USER_DATA_VS takes
 * four SGPRs, table and block with vertex_high each, and RSRC2's
 * USER_SGPR (5:1) says 4. */
static void test_tl_vs_consts(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    draw.no_fence = 1ul;
    draw.vertex_count = 3ul;
    draw.vs_table_low = 0x0f80d000ul;
    draw.vs_consts_low = 0x0f80e000ul;
    draw.vs_sgprs = 80ul;
    draw.vs_vgprs = 40ul;
    draw.vertex_high = 0xf4ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c4cul);
    CHECK(at < stream.count);
    if (at < stream.count) {
        CHECK(((buffer[at] >> 16) & 0x3ffful) == 4ul);
        CHECK(buffer[at + 2ul] == 0x0f80d000ul &&
              buffer[at + 3ul] == 0xf4ul &&
              buffer[at + 4ul] == 0x0f80e000ul &&
              buffer[at + 5ul] == 0xf4ul);
    }
    at = find_sh(buffer, stream.count, 0x2c46ul);
    CHECK(at < stream.count);
    if (at < stream.count) {
        CHECK(((buffer[at + 7ul] >> 1) & 0x1ful) == 4ul);
    }
}

static void test_tl_vs_table(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;
    int pass;

    for (pass = 0; pass < 2; ++pass) {
        base_tl(&draw);
        draw.no_fence = 1ul;
        draw.vertex_count = 3ul;
        draw.vs_table_low = 0x0f80d000ul;
        draw.vs_sgprs = 52ul;
        draw.vs_vgprs = 49ul;
        draw.vertex_high = 0xf4ul;
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        stream.gfx9 = pass != 0 ? 1ul : 0ul;
        CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
        CHECK(walk(buffer, stream.count) != 0ul);
        at = find_sh(buffer, stream.count, 0x2c4cul);
        CHECK(at < stream.count);
        if (at < stream.count) {
            CHECK(((buffer[at] >> 16) & 0x3ffful) == 2ul);
            CHECK(buffer[at + 2ul] == 0x0f80d000ul);
            CHECK(buffer[at + 3ul] == 0xf4ul);
        }
        at = find_sh(buffer, stream.count, 0x2c46ul);
        CHECK(at < stream.count);
        if (at < stream.count) {
            CHECK(((buffer[at + 6ul] >> 6) & 0xful) == 6ul);
            CHECK((buffer[at + 6ul] & 0x3ful) == (49ul + 3ul) / 4ul - 1ul);
            CHECK(((buffer[at + 7ul] >> 1) & 0x1ful) == 2ul);
        }
    }
}

/* With a depth buffer: Z16 in Carrizo's 1D depth tile mode 5, the size of
 * the target, LESS with writes; HiZ, HiS and compression forced off. */
static void test_tl_depth(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;
    v9x_u32 last;

    base_tl(&draw);
    draw.depth_low = 0x0f80d000ul;
    draw.depth_high = 0xf4ul;
    draw.depth_func = V9X_VI_ZFUNC_LESS;
    draw.depth_write = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);

    /* The last write of each register is the one that holds: the depth
     * state comes after the shared no-depth state. */
    at = find_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul);
    CHECK(buffer[at - 2ul] ==
          V9X_VI_PACKET3(V9X_VI_P3_SET_CONTEXT_REG, 9ul));
    CHECK(buffer[at] == 0x00000021ul);         /* DB_DEPTH_INFO */
    CHECK(buffer[at + 1ul] == 0x0050a001ul);   /* DB_Z_INFO */
    CHECK(buffer[at + 2ul] == 0ul);            /* DB_STENCIL_INFO */
    CHECK(buffer[at + 3ul] == 0xf40f80d0ul);   /* DB_Z_READ_BASE */
    CHECK(buffer[at + 5ul] == 0xf40f80d0ul);   /* DB_Z_WRITE_BASE */
    CHECK(buffer[at + 7ul] == 0x00000807ul);   /* DB_DEPTH_SIZE */
    CHECK(buffer[at + 8ul] == 15ul);           /* DB_DEPTH_SLICE */
    /* Searches from the depth packet's header on. */
    last = at - 2ul;
    CHECK(find_context(buffer + last, stream.count - last, 0xa010ul) == 0ul);

    /* Linear: ARRAY_LINEAR_ALIGNED in DB_DEPTH_INFO, tile index 7 and no
     * tile split in DB_Z_INFO, the rest the same. */
    draw.depth_linear = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul && buffer[at] == 0x00000011ul);
    CHECK(buffer[at + 1ul] == 0x00700001ul);
    CHECK(buffer[at + 7ul] == 0x00000807ul);

    /* Z24 in a 32-bit cell: FORMAT Z_24 (2) in DB_Z_INFO, linear or
     * tiled; DB_DEPTH_INFO and the size words as Z16's, in pixels. */
    draw.depth_32 = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul && buffer[at] == 0x00000011ul);
    CHECK(buffer[at + 1ul] == 0x00700002ul);
    CHECK(buffer[at + 7ul] == 0x00000807ul);
    draw.depth_linear = 0ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul && buffer[at] == 0x00000021ul);
    CHECK(buffer[at + 1ul] == 0x0050a002ul);
    CHECK(buffer[at + 7ul] == 0x00000807ul);
    CHECK(buffer[at + 8ul] == 15ul);

    /* GFX6: the tile index alone, 4, with Z_16 or Z_24. */
    draw.depth_32 = 0ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx6 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul && buffer[at] == 0x00000001ul);
    CHECK(buffer[at + 1ul] == 0x00400001ul);
    draw.depth_32 = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx6 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul && buffer[at] == 0x00000001ul);
    CHECK(buffer[at + 1ul] == 0x00400002ul);
    draw.depth_32 = 0ul;

    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa00ful);
    last = at - 2ul;

    at = find_context(buffer + last, stream.count - last, 0xa200ul);
    CHECK(at != 0ul && buffer[last + at] == 0x00000016ul);
    at = find_context(buffer + last, stream.count - last, 0xa000ul);
    CHECK(at != 0ul && buffer[last + at] == 0x00000060ul);
    at = find_context(buffer + last, stream.count - last, 0xa003ul);
    CHECK(at != 0ul && buffer[last + at] == 0x0000002aul);
    at = find_context(buffer + last, stream.count - last, 0xa002ul);
    CHECK(at != 0ul && buffer[last + at] == 0ul);
    at = find_context(buffer + last, stream.count - last, 0xa005ul);
    CHECK(at != 0ul && buffer[last + at] == 0ul);

    /* Refused: an unaligned depth buffer, a function past ALWAYS. */
    base_tl(&draw);
    draw.depth_low = 0x0f80d080ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    base_tl(&draw);
    draw.depth_low = 0x0f80d000ul;
    draw.depth_func = 8ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
}

/* With a texture: the PS's twelve user SGPRs are the T# (64x16 ARGB8888,
 * linear aligned, components X, Y, Z, W in memory order, 2D) and the S#
 * (clamp to the last texel, point or bilinear, LOD 0). */
static void test_tl_texture(void)
{
    static const v9x_u32 expected[12] = {
        0xf40f80e0ul,   /* T# 0: address 39:8 */
        0x00a00000ul,   /* 1: DATA_FORMAT 8_8_8_8, UNORM */
        0x0003c03ful,   /* 2: width 63, height 15 */
        0x90800facul,   /* 3: X, Y, Z, W; tiling index 8; IMG_2D */
        0x0007e000ul,   /* 4: pitch 63 */
        0ul, 0ul, 0ul,
        0x00000092ul,   /* S# 0: CLAMP_LAST_TEXEL in X, Y, Z */
        0ul,            /* 1: LOD 0 to 0 */
        0ul,            /* 2: point */
        0ul
    };
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    draw.texture_low = 0x0f80e000ul;
    draw.texture_high = 0xf4ul;
    draw.texture_width = 64ul;
    draw.texture_height = 16ul;
    draw.texture_pitch = 64ul;
    draw.texture_tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    draw.texture_format = V9X_VI_IMG_FORMAT_8_8_8_8;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);

    at = find_sh(buffer, stream.count, 0x2c07ul);
    CHECK(at < stream.count && buffer[at + 6ul] == (12ul << 1));
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count);
    CHECK(buffer[at] == V9X_VI_PACKET3(V9X_VI_P3_SET_SH_REG, 12ul));
    CHECK(memcmp(buffer + at + 2, expected, sizeof(expected)) == 0);

    /* Bilinear: XY_MAG_FILTER and XY_MIN_FILTER 1 at 21:20 and 23:22. */
    draw.texture_bilinear = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count && buffer[at + 12ul] == 0x00500000ul);

    /* Wrap and mirror: CLAMP_X, _Y, _Z 0 and 1. */
    draw.texture_bilinear = 0ul;
    draw.texture_address = V9X_VI_TEX_ADDRESS_WRAP;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count && buffer[at + 10ul] == 0ul);
    draw.texture_address = V9X_VI_TEX_ADDRESS_MIRROR;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count && buffer[at + 10ul] == 0x49ul);
    /* Past BORDER (slice 5f3 took 3 and 4). */
    draw.texture_address = V9X_VI_TEX_ADDRESS_BORDER + 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_address = V9X_VI_TEX_ADDRESS_CLAMP;

    /* RGB565: DATA_FORMAT 5_6_5 (10h). */
    draw.texture_bilinear = 0ul;
    draw.texture_format = V9X_VI_IMG_FORMAT_5_6_5;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count && buffer[at + 3ul] == 0x01000000ul);
    /* Its W the constant 1 (SQ_SEL_1): 5_6_5 has no fourth component, and
     * asked for one the sampler reads 0, which MODULATE under SRCALPHA
     * draws as nothing (Cedar's 565 alpha, V9XDDP's untagged texture). */
    CHECK(buffer[at + 5ul] == 0x908003acul);
    /* XRGB8888: DATA_FORMAT 8_8_8_8 with W SQ_SEL_1, so its top byte,
     * which is not alpha, never reaches the blend. */
    draw.texture_format = V9X_VI_IMG_FORMAT_8_8_8_8;
    draw.texture_opaque = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count && buffer[at + 3ul] == 0x00a00000ul);
    CHECK(buffer[at + 5ul] == 0x908003acul);
    draw.texture_opaque = 0ul;

    /* Refused: an unaligned texture, a zero or oversized width, a format
     * no T# here describes. */
    draw.texture_format = V9X_VI_IMG_FORMAT_8_8_8_8;
    draw.texture_low = 0x0f80e010ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_low = 0x0f80e000ul;
    draw.texture_width = 0ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_width = 16385ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_width = 64ul;
    draw.texture_format = 0x12ul;       /* 5_5_5_1, not described here */
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
}

/* A mip chain: T# BASE_LEVEL 15:12 and LAST_LEVEL 19:16 with POW2_PAD
 * (bit 25) as radeonsi sets it for a chain; S# MAX_LOD the last level in
 * u4.8 at 23:12 and MIP_FILTER at 27:26 (point 1, linear 2). */
static void test_tl_mips(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    draw.texture_low = 0x0f80d000ul;
    draw.texture_high = 0xf4ul;
    draw.texture_width = 32ul;
    draw.texture_height = 32ul;
    draw.texture_pitch = 32ul;
    draw.texture_tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    draw.texture_last_level = 5ul;
    draw.texture_mip_filter = V9X_VI_MIP_FILTER_LINEAR;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count);
    CHECK(buffer[at + 5ul] == (0x92800facul | (5ul << 16)));
    CHECK(buffer[at + 11ul] == (5ul << 20));      /* S# 1: MAX_LOD 5.0 */
    CHECK(buffer[at + 12ul] == (2ul << 26));      /* S# 2: MIP_FILTER */

    /* One level forced (the layout probe): BASE_LEVEL = LAST_LEVEL. */
    draw.texture_base_level = 3ul;
    draw.texture_last_level = 3ul;
    draw.texture_mip_filter = V9X_VI_MIP_FILTER_POINT;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(buffer[at + 5ul] ==
          (0x92800facul | (3ul << 12) | (3ul << 16)));

    /* Refused: a base level past the last, a last level past 15. */
    draw.texture_base_level = 4ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.texture_base_level = 0ul;
    draw.texture_last_level = 16ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
}

/* The chain layout against M-XP7053's /mip:0-6 (boot 27): a 64x16
 * A8R8G8B8 chain's offsets and row pitches as the sampler read them. */
static void test_mip_layout(void)
{
    static const v9x_u32 want_offsets[7] = {
        0ul, 4096ul, 5120ul, 5376ul, 5632ul, 5888ul, 6144ul
    };
    static const v9x_u32 want_pitches[7] = {
        64ul, 32ul, 16ul, 32ul, 64ul, 64ul, 64ul
    };
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total;
    v9x_u32 level;

    CHECK(v9x_vi_3d_mip_layout(4ul, 64ul, 16ul, 7ul, offsets, pitches,
                               &total));
    for (level = 0ul; level < 7ul; ++level) {
        CHECK(offsets[level] == want_offsets[level]);
        CHECK(pitches[level] == want_pitches[level]);
    }
    CHECK(total == 6400ul);

    /* 16 bpp: 256x256's level 0 rows of 512 bytes; a 1x1 level 256. */
    CHECK(v9x_vi_3d_mip_layout(2ul, 256ul, 256ul, 9ul, offsets, pitches,
                               &total));
    CHECK(pitches[0] == 256ul && offsets[1] == 131072ul);
    CHECK(offsets[8] + 256ul == total);

    /* Refused: not a power of two, more levels than the sides allow. */
    CHECK(!v9x_vi_3d_mip_layout(4ul, 48ul, 16ul, 2ul, offsets, pitches,
                                &total));
    CHECK(!v9x_vi_3d_mip_layout(4ul, 64ul, 16ul, 8ul, offsets, pitches,
                                &total));

    /* Slice 5f3b: a 4096-wide chain has 13 levels, 4096 x 4 down to
     * 1 x 1, each level rows of whole 64 bytes widened to whole 256-byte
     * blocks; from level 7 every level is one 256-byte block. */
    CHECK(v9x_vi_3d_mip_layout(4ul, 4096ul, 4ul, 13ul, offsets, pitches,
                               &total));
    CHECK(offsets[1] == 65536ul && offsets[2] == 81920ul &&
          offsets[6] == 89600ul && offsets[7] == 89856ul);
    CHECK(offsets[12] == 91136ul && pitches[12] == 64ul &&
          total == 91392ul);
    CHECK(!v9x_vi_3d_mip_layout(4ul, 4096ul, 4ul, 14ul, offsets, pitches,
                                &total));
}

/* Slice 5f5: a volume level by level, each level's slices (its depth,
 * halved down the chain) whole 256-byte blocks of its rows as
 * v9x_vi_3d_mip_layout widens them, every slice of a level before the
 * next level. A 4x4x4 A8R8G8B8 of two levels: level 0's slices 256 bytes
 * (rows of 64), level 1's 2x2x2 at 1024 with rows widened to 128 (pitch
 * 32). Deeper than wide, the levels follow the depth. */
static void test_volume_layout(void)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 slices[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total;

    CHECK(v9x_vi_3d_volume_layout(4ul, 4ul, 4ul, 4ul, 2ul, offsets, slices,
                                  pitches, &total));
    CHECK(offsets[0] == 0ul && slices[0] == 256ul && pitches[0] == 16ul);
    CHECK(offsets[1] == 1024ul && slices[1] == 256ul && pitches[1] == 32ul);
    CHECK(total == 1536ul);
    /* 4x4x16, five levels: depth 16, 8, 4, 2, 1. */
    CHECK(v9x_vi_3d_volume_layout(4ul, 4ul, 4ul, 16ul, 5ul, offsets, slices,
                                  pitches, &total));
    CHECK(offsets[1] == 16ul * 256ul && offsets[2] == offsets[1] + 8ul * 256ul);
    CHECK(total == offsets[4] + slices[4]);
    /* Refused: a side not a power of two, more levels than any side
     * allows. */
    CHECK(!v9x_vi_3d_volume_layout(4ul, 4ul, 4ul, 3ul, 1ul, offsets, slices,
                                   pitches, &total));
    CHECK(!v9x_vi_3d_volume_layout(4ul, 4ul, 4ul, 16ul, 6ul, offsets, slices,
                                   pitches, &total));
}

/* Slice 5f5's T#: TYPE 3D (10) at 31:28 and DEPTH, the slices less one,
 * at word 4's 12:0 beside its PITCH. */
static void test_volume_sharp(void)
{
    struct v9x_vi_tl_draw draw;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];

    base_tl(&draw);
    draw.texture_low = 0x0f80e000ul;
    draw.texture_high = 0xf4ul;
    draw.texture_width = 4ul;
    draw.texture_height = 4ul;
    draw.texture_pitch = 16ul;
    draw.texture_tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    draw.texture_volume = 1ul;
    draw.texture_depth = 4ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[3] >> 28) == 10ul);
    CHECK(sharps[4] == ((15ul << 13) | 3ul));
    CHECK(sharps[5] == 0ul);
}

/*
 * GFX9's T# for a linear chain (Mesa ac_descriptors.c's GFX9 branch;
 * fields from Mesa's gfx9.json): no POW2_PAD (word 3 has none on GFX9,
 * bit 25 unused), MAX_MIP in word 5's 31:28, the pitch field whatever
 * the caller gives (the chain's rows less one, epitch). The same draw
 * without texture_gfx9 keeps VI's POW2_PAD and an empty word 5.
 */
static void test_gfx9_mip_sharp(void)
{
    struct v9x_vi_tl_draw draw;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];

    base_tl(&draw);
    draw.texture_low = 0x0f80e000ul;
    draw.texture_high = 0xf4ul;
    draw.texture_width = 64ul;
    draw.texture_height = 32ul;
    draw.texture_pitch = 64ul;
    draw.texture_last_level = 6ul;
    draw.texture_gfx9 = 1ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[3] & 0x02000000ul) == 0ul);
    CHECK(((sharps[3] >> 16) & 0xful) == 6ul);
    CHECK(((sharps[3] >> 20) & 0x1ful) == 0ul);
    CHECK(sharps[4] == (63ul << 13));
    CHECK(sharps[5] == (6ul << 28));

    /* BC_SWIZZLE, word 4's 31:29 (gfx9.json): GFX9 passes the border
     * colour through DST_SEL, which VI does not, so a T# that swaps X and
     * Z (texture_rgba) takes ZYXW (4) to undo it for the border, as Mesa's
     * ac_border_color_swizzle does; M-VEYK4N read the PS path's border
     * with red and blue swapped without it (boot 222). Identity stays
     * XYZW (0). */
    draw.texture_rgba = 1ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[4] >> 29) == 4ul);
    draw.texture_rgba = 0ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[4] >> 29) == 0ul);

    draw.texture_gfx9 = 0ul;
    draw.texture_rgba = 1ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[3] & 0x02000000ul) != 0ul);
    CHECK(sharps[5] == 0ul);
    CHECK((sharps[4] >> 29) == 0ul);
}

/* A cube as an array of six slices, level by level: T19's 8x8 A8R8G8B8
 * cube of two levels, each level's slices whole 256-byte blocks. */
static void test_cube_layout(void)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 slices[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total;

    CHECK(v9x_vi_3d_cube_layout(4ul, 8ul, 2ul, offsets, slices, pitches,
                                &total));
    CHECK(offsets[0] == 0ul && slices[0] == 512ul && pitches[0] == 16ul);
    /* Level 1 after eight level-0 slots, not six: POW2_PAD pads the
     * array to a power of two once the cube has levels. Face 5 of it at
     * 5376. */
    CHECK(offsets[1] == 4096ul && slices[1] == 256ul && pitches[1] == 16ul);
    CHECK(offsets[1] + 5ul * slices[1] == 5376ul);
    CHECK(total == 6144ul);

    /* V9XSICP CubeMap on the R7 250 (the 4570, 2026-12-09): an 8x8
     * A8R8G8B8 cube of four levels, every face of every level read back,
     * levels at 0, 4096, 6144 and 8192 bytes, faces 512, 256, 256, 256
     * apart, rows of 16, 16, 32 and 64 dwords. */
    CHECK(v9x_vi_3d_cube_layout(4ul, 8ul, 4ul, offsets, slices, pitches,
                                &total));
    CHECK(offsets[0] == 0ul && offsets[1] == 4096ul &&
          offsets[2] == 6144ul && offsets[3] == 8192ul);
    CHECK(slices[0] == 512ul && slices[1] == 256ul && slices[2] == 256ul &&
          slices[3] == 256ul);
    CHECK(pitches[0] == 16ul && pitches[1] == 16ul && pitches[2] == 32ul &&
          pitches[3] == 64ul);
    CHECK(total == 10240ul);
    /* The slots a level takes: six for a cube of one level, which the T#
     * does not pad, eight once it has more. */
    CHECK(v9x_vi_3d_cube_slots(1ul) == 6ul);
    CHECK(v9x_vi_3d_cube_slots(2ul) == 8ul);

    /* A 1x1 V8U8 face: rows widened to one 256-byte block. */
    CHECK(v9x_vi_3d_cube_layout(2ul, 1ul, 1ul, offsets, slices, pitches,
                                &total));
    CHECK(slices[0] == 256ul && pitches[0] == 128ul && total == 1536ul);

    /* Refused: not a power of two, more levels than the side allows, a
     * texel size the layout does not take. */
    CHECK(!v9x_vi_3d_cube_layout(4ul, 6ul, 1ul, offsets, slices, pitches,
                                 &total));
    CHECK(!v9x_vi_3d_cube_layout(4ul, 8ul, 5ul, offsets, slices, pitches,
                                 &total));
    CHECK(!v9x_vi_3d_cube_layout(3ul, 8ul, 1ul, offsets, slices, pitches,
                                 &total));
}

/* BC blocks in 1D-thin tiles, against V9XSICP BcMap's measurements on
 * W9QI0DAD (tile index 13): within a tile x0 8, y0 16, x1 32, y1 64,
 * x2 128, y2 256 bytes for BC1; the next tile across 512, the next tile
 * row 1024 at a pitch of 16 blocks and 2048 at 32. */
static void test_bc_block_offset(void)
{
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 0ul, 0ul) == 0ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 1ul, 0ul) == 8ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 0ul, 1ul) == 16ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 2ul, 0ul) == 32ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 0ul, 2ul) == 64ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 4ul, 0ul) == 128ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 0ul, 4ul) == 256ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 7ul, 7ul) == 504ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 8ul, 0ul) == 512ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 16ul, 0ul, 8ul) == 1024ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 32ul, 0ul, 8ul) == 2048ul);
    CHECK(v9x_vi_3d_bc_block_offset(8ul, 32ul, 9ul, 9ul) == 2048ul + 512ul +
                                                            24ul);
    /* BC2/3: the same order at 16 bytes a block. */
    CHECK(v9x_vi_3d_bc_block_offset(16ul, 16ul, 1ul, 1ul) == 48ul);
    CHECK(v9x_vi_3d_bc_block_offset(16ul, 16ul, 8ul, 8ul) == 3072ul);
}

/* A TEXBLT's rectangle of BC blocks, handed over in rows, lands at each
 * block's tile offset and nowhere else: a 4 x 3 rectangle of BC1 blocks
 * at block (6, 7) of a level 16 blocks across, which straddles four tiles,
 * from rows 40 bytes apart; then a BC3 rectangle at (0, 0). The 3DMark03
 * GT1 garbage on the R7 250 was these blocks written as rows
 * (docs\issues\2026-12-08-r7-250-3dmark03-gt1-garbled-textures.md). */
static void test_bc_write_blocks(void)
{
    static v9x_u8 tiled[16ul * 16ul * 16ul];
    static v9x_u8 rows[3ul * 40ul];
    static v9x_u8 rows16[2ul * 32ul];
    v9x_u32 bx;
    v9x_u32 by;
    v9x_u32 i;
    v9x_u32 written = 0ul;
    v9x_u32 at;

    memset(tiled, 0xEE, sizeof(tiled));
    for (by = 0ul; by < 3ul; ++by) {
        for (bx = 0ul; bx < 4ul; ++bx) {
            for (i = 0ul; i < 8ul; ++i) {
                rows[by * 40ul + bx * 8ul + i] =
                    (v9x_u8)(0x10ul * (by + 1ul) + bx);
            }
        }
    }
    v9x_vi_3d_bc_write_blocks(tiled, 8ul, 16ul, 6ul, 7ul, rows, 40ul, 4ul,
                              3ul);
    for (by = 0ul; by < 3ul; ++by) {
        for (bx = 0ul; bx < 4ul; ++bx) {
            at = v9x_vi_3d_bc_block_offset(8ul, 16ul, 6ul + bx, 7ul + by);
            for (i = 0ul; i < 8ul; ++i) {
                CHECK(tiled[at + i] == (v9x_u8)(0x10ul * (by + 1ul) + bx));
            }
        }
    }
    for (i = 0ul; i < 16ul * 16ul * 8ul; ++i) {
        if (tiled[i] != 0xEE) {
            ++written;
        }
    }
    CHECK(written == 4ul * 3ul * 8ul);

    memset(tiled, 0xEE, sizeof(tiled));
    for (i = 0ul; i < sizeof(rows16); ++i) {
        rows16[i] = (v9x_u8)(i / 16ul + 1ul);
    }
    v9x_vi_3d_bc_write_blocks(tiled, 16ul, 8ul, 0ul, 0ul, rows16, 32ul, 2ul,
                              2ul);
    CHECK(tiled[0] == 1 && tiled[15] == 1);     /* (0,0) at 0 */
    CHECK(tiled[16] == 2 && tiled[31] == 2);    /* (1,0) at 16 */
    CHECK(tiled[32] == 3 && tiled[47] == 3);    /* (0,1) at 32 */
    CHECK(tiled[48] == 4 && tiled[63] == 4);    /* (1,1) at 48 */
    CHECK(tiled[64] == 0xEE);
}

/* A BC chain against BcMap /bcl1-6 on W9QI0DAD: a 64x64 BC1's levels at
 * 0, 2048, 2560, 3072, 3584, (4096), 4608, each past level 0 one tile. */
static void test_bc_layout(void)
{
    v9x_u32 offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 sizes[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 total;

    CHECK(v9x_vi_3d_bc_layout(8ul, 64ul, 64ul, 7ul, offsets, sizes, pitches,
                              &total));
    CHECK(offsets[0] == 0ul && sizes[0] == 2048ul && pitches[0] == 16ul);
    CHECK(offsets[1] == 2048ul && sizes[1] == 512ul && pitches[1] == 8ul);
    CHECK(offsets[2] == 2560ul && offsets[3] == 3072ul &&
          offsets[4] == 3584ul && offsets[5] == 4096ul &&
          offsets[6] == 4608ul);
    CHECK(pitches[6] == 8ul && total == 5120ul);

    /* BC3, 16 bytes a block: a tile is 1 KB. 256x64: 64x16 blocks. */
    CHECK(v9x_vi_3d_bc_layout(16ul, 256ul, 64ul, 3ul, offsets, sizes, pitches,
                              &total));
    CHECK(pitches[0] == 64ul && sizes[0] == 64ul * 16ul * 16ul);
    CHECK(offsets[1] == sizes[0] && pitches[1] == 32ul &&
          sizes[1] == 32ul * 8ul * 16ul);
    CHECK(offsets[2] == offsets[1] + sizes[1] && pitches[2] == 16ul &&
          sizes[2] == 16ul * 8ul * 16ul);

    /* Refused: a block size the formats do not have, not a power of two,
     * more levels than the sides allow. */
    CHECK(!v9x_vi_3d_bc_layout(4ul, 64ul, 64ul, 1ul, offsets, sizes, pitches,
                               &total));
    CHECK(!v9x_vi_3d_bc_layout(8ul, 48ul, 64ul, 1ul, offsets, sizes, pitches,
                               &total));
    CHECK(!v9x_vi_3d_bc_layout(8ul, 64ul, 64ul, 8ul, offsets, sizes, pitches,
                               &total));
}

/* The Direct3D options: D3D pixel centres (PA_SU_VTX_CNTL PIX_CENTER 0), a
 * target mask without alpha for an XRGB target, and a depth buffer whose
 * pitch and height are its own, not the target's. */
static void test_tl_d3d_options(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa2f9ul);
    CHECK(at != 0ul && buffer[at] == 0x0000002dul);
    at = find_context(buffer, stream.count, 0xa08eul);
    CHECK(at != 0ul && buffer[at] == 0xful && buffer[at + 1ul] == 0xful);

    draw.d3d_pixel_centres = 1ul;
    draw.target_mask = 0x7ul;
    draw.depth_low = 0x0f80d000ul;
    draw.depth_high = 0xf4ul;
    draw.depth_func = V9X_VI_ZFUNC_LESS;
    draw.depth_pitch = 640ul;
    draw.depth_height = 480ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa2f9ul);
    CHECK(at != 0ul && buffer[at] == 0x0000002cul);
    at = find_context(buffer, stream.count, 0xa08eul);
    CHECK(at != 0ul && buffer[at] == 0x7ul && buffer[at + 1ul] == 0xful);
    /* DB_DEPTH_SIZE: pitch 640 / 8 - 1 = 79, height 480 / 8 - 1 = 59;
     * slice 640 x 480 / 64 - 1. */
    at = find_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul);
    CHECK(buffer[at + 7ul] == (79ul | (59ul << 11)));
    CHECK(buffer[at + 8ul] == 4799ul);

    /* A depth height not whole tiles is refused. */
    draw.depth_height = 470ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
}

/* Blending, a killing PS, no channel written, and the 16-bit alpha
 * texture formats. */
static void test_tl_blend_kill(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    /* None of it by default: blending off, no kill, INFO as before. */
    base_tl(&draw);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa1e0ul);
    CHECK(at != 0ul && buffer[at] == 0ul);
    /* DB_SHADER_CONTROL: Z_ORDER EARLY_Z_THEN_LATE_Z (bits 5:4 = 1), and
     * below with KILL_ENABLE (bit 6). */
    at = find_context(buffer, stream.count, 0xa203ul);
    CHECK(at != 0ul && buffer[at] == 0x10ul);
    at = find_context(buffer, stream.count, 0xa318ul);
    CHECK(at != 0ul && buffer[at + 4ul] == (V9X_VI_CB_FORMAT_8_8_8_8 << 2));

    /* SRCALPHA, INVSRCALPHA with ENABLE (bit 30); BLEND_CLAMP (bit 15)
     * in CB_COLOR0_INFO, which radeonsi sets for a UNORM target. */
    draw.blend_control = v9x_vi_3d_blend(V9X_VI_BLEND_SRC_ALPHA,
                                         V9X_VI_BLEND_ONE_MINUS_SRC_ALPHA);
    CHECK(draw.blend_control == 0x45040504ul);
    draw.ps_kill = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa1e0ul);
    CHECK(at != 0ul && buffer[at] == 0x45040504ul);
    at = find_context(buffer, stream.count, 0xa203ul);
    CHECK(at != 0ul && buffer[at] == 0x50ul);
    at = find_context(buffer, stream.count, 0xa318ul);
    CHECK(at != 0ul &&
          buffer[at + 4ul] == ((V9X_VI_CB_FORMAT_8_8_8_8 << 2) | 0x8000ul));
    /* CB_COLOR_CONTROL: DISABLE_DUAL_QUAD (bit 0) with blending. */
    at = find_context(buffer, stream.count, 0xa202ul);
    CHECK(at != 0ul && buffer[at] == 0x00cc0011ul);

    /* SPI_SHADER_Z_FORMAT 0 and SPI_SHADER_COL_FORMAT (A1C4h, A1C5h):
     * MRT0 FP16_ABGR (4) for the TL draws' compressed exports, which an
     * 8-bit target blends from; the rectangle keeps 32_ABGR (9). */
    at = find_context(buffer, stream.count, 0xa1c4ul);
    CHECK(at != 0ul && buffer[at] == 0ul && buffer[at + 1ul] == 4ul);
    {
        struct v9x_vi_solid_rect rect;

        base_rect(&rect);
        v9x_vi_pm4_init(&stream, buffer, 2048ul);
        CHECK(v9x_vi_3d_solid_rect(&stream, &rect) == V9X_STATUS_OK);
        at = find_context(buffer, stream.count, 0xa1c4ul);
        CHECK(at != 0ul && buffer[at + 1ul] == 9ul);
    }

    /* No channel written: CB_TARGET_MASK 0. */
    base_tl(&draw);
    draw.target_mask_none = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa08eul);
    CHECK(at != 0ul && buffer[at] == 0ul);

    /* ARGB1555 and ARGB4444: IMG_DATA_FORMAT_1_5_5_5 (11h), 4_4_4_4 (13h). */
    base_tl(&draw);
    draw.texture_low = 0x0f80e000ul;
    draw.texture_high = 0xf4ul;
    draw.texture_width = 32ul;
    draw.texture_height = 16ul;
    draw.texture_pitch = 32ul;
    draw.texture_tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    draw.texture_format = V9X_VI_IMG_FORMAT_1_5_5_5;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count && buffer[at + 3ul] == 0x01100000ul);
    draw.texture_format = V9X_VI_IMG_FORMAT_4_4_4_4;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_sh(buffer, stream.count, 0x2c0cul);
    CHECK(at < stream.count && buffer[at + 3ul] == 0x01300000ul);
}

/* 5f1's blending: COLOR_COMB_FCN (7:5) and ALPHA_COMB_FCN (23:21) from
 * V9X_VI_BLEND_COMB, and the constant colour in CB_BLEND_RED..ALPHA
 * (A105h-A108h) only when the draw states one. */
static v9x_u32 blend_comb(v9x_u32 fcn)
{
    return V9X_VI_BLEND_COMB(fcn);
}

static void test_tl_blend_constant(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    CHECK(blend_comb(V9X_VI_BLEND_FCN_SRC_MINUS_DST) == 0x00200020ul);
    CHECK(blend_comb(V9X_VI_BLEND_FCN_DST_MINUS_SRC) == 0x00800080ul);
    CHECK((v9x_vi_3d_blend(V9X_VI_BLEND_CONSTANT_COLOR,
                           V9X_VI_BLEND_ONE_MINUS_CONSTANT_COLOR) |
           blend_comb(V9X_VI_BLEND_FCN_MAX)) == 0x4e6d0e6dul);

    base_tl(&draw);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(find_context(buffer, stream.count, 0xa105ul) == 0ul);

    draw.blend_control = v9x_vi_3d_blend(V9X_VI_BLEND_CONSTANT_COLOR,
                                         V9X_VI_BLEND_ZERO);
    draw.blend_constant = 1ul;
    draw.blend_red = 0x3f800000ul;
    draw.blend_green = 0x3f000000ul;
    draw.blend_blue = 0x3e800000ul;
    draw.blend_alpha = 0ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa105ul);
    CHECK(at != 0ul && buffer[at] == 0x3f800000ul &&
          buffer[at + 1ul] == 0x3f000000ul &&
          buffer[at + 2ul] == 0x3e800000ul && buffer[at + 3ul] == 0ul);
}

static v9x_u32 find_last_context(const v9x_u32 *dwords, v9x_u32 count,
                                 v9x_u32 reg);

/*
 * 5f3's sampler (Mesa's sid.h SQ_IMG_SAMP_WORD0-3): CLAMP_X and CLAMP_Y
 * apart when the draw splits them, MIRROR_ONCE_LAST_TEXEL (3) and
 * CLAMP_BORDER (6); MAX_ANISO_RATIO (11:9), ANISO_THRESHOLD (18:16) at
 * half of it and ANISO_BIAS (26:21) at it, as radeonsi sets them, with
 * the XY filters ANISO_BILINEAR (3) or ANISO_POINT (2); BORDER_COLOR_PTR
 * (11:0) and BORDER_COLOR_TYPE (31:30); TA_BC_BASE_ADDR (A020h) from
 * border_low when set.
 */
static void test_tl_sampler9(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 sharps[V9X_VI_TEXTURE_SHARP_DWORDS];
    v9x_u32 at;

    base_tl(&draw);
    draw.texture_low = 0x0f80e000ul;
    draw.texture_high = 0xf4ul;
    draw.texture_width = 32ul;
    draw.texture_height = 16ul;
    draw.texture_pitch = 64ul;
    draw.texture_tile_mode_index = V9X_VI_TILE_LINEAR_ALIGNED;
    draw.texture_address = V9X_VI_TEX_ADDRESS_MIRROR_ONCE;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[8] & 0x1fful) == (3ul | (3ul << 3) | (3ul << 6)));
    draw.texture_address = V9X_VI_TEX_ADDRESS_BORDER;
    draw.texture_address_v_set = 1ul;
    draw.texture_address_v = V9X_VI_TEX_ADDRESS_WRAP;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[8] & 0x1fful) == (6ul | (0ul << 3) | (6ul << 6)));
    CHECK(sharps[11] == 0ul);
    draw.texture_border_type = V9X_VI_BORDER_REGISTER;
    draw.texture_border_ptr = 5ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK(sharps[11] == (5ul | (3ul << 30)));
    draw.texture_border_type = V9X_VI_BORDER_OPAQUE_WHITE;
    draw.texture_border_ptr = 0ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK(sharps[11] == (2ul << 30));

    /* 16x (ratio code 4) over bilinear, then 2x (1) over point. */
    draw.texture_aniso = 4ul;
    draw.texture_bilinear = 1ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[8] & 0x07ff0e00ul) ==
          ((4ul << 9) | (2ul << 16) | (4ul << 21)));
    CHECK((sharps[10] & 0x00f00000ul) == ((3ul << 20) | (3ul << 22)));
    draw.texture_aniso = 1ul;
    draw.texture_bilinear = 0ul;
    v9x_vi_3d_texture_sharps(&draw, sharps);
    CHECK((sharps[8] & 0x07ff0e00ul) ==
          ((1ul << 9) | (0ul << 16) | (1ul << 21)));
    CHECK((sharps[10] & 0x00f00000ul) == ((2ul << 20) | (2ul << 22)));

    /* The border table's base, 256-byte units, only when set. */
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(find_context(buffer, stream.count, 0xa020ul) == 0ul);
    draw.border_low = 0x0f80f000ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa020ul);
    CHECK(at != 0ul && buffer[at] == 0xf40f80f0ul);
}

/*
 * 5f4's stencil (Mesa's sid.h): with stencil_low, DB_STENCIL_INFO (A011h)
 * FORMAT STENCIL_8 (1) and the depth's tile index (22:20), the stencil
 * read and write bases (A013h, A015h); DB_DEPTH_CONTROL STENCIL_ENABLE
 * (0), BACKFACE_ENABLE (7), STENCILFUNC (10:8) and STENCILFUNC_BF
 * (22:20); DB_STENCIL_CONTROL (A10Bh) the front ops at 3:0, 7:4 (z
 * pass), 11:8 (z fail) and the back ones 12 above; DB_STENCILREFMASK and
 * _BF (A10Ch, A10Dh) TESTVAL, MASK, WRITEMASK, OPVAL; two-sided puts
 * PA_SU_SC_MODE_CNTL's FACE (clockwise front). None of it without.
 */
static void test_tl_stencil(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    draw.depth_low = 0x0f810000ul;
    draw.depth_high = 0xf4ul;
    draw.depth_func = V9X_VI_ZFUNC_LESS;
    draw.depth_write = 1ul;
    draw.depth_32 = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx6 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul && buffer[at + 2ul] == 0ul);
    CHECK(find_context(buffer, stream.count, 0xa10bul) == 0ul);

    draw.stencil_low = 0x0f812000ul;
    draw.stencil_enable = 1ul;
    draw.stencil_func = V9X_VI_ZFUNC_EQUAL;
    draw.stencil_fail = V9X_VI_STENCIL_KEEP;
    draw.stencil_zfail = V9X_VI_STENCIL_ADD_CLAMP;
    draw.stencil_pass = V9X_VI_STENCIL_REPLACE_TEST;
    draw.stencil_ref = 0x12ul;
    draw.stencil_mask = 0x34ul;
    draw.stencil_write_mask = 0x56ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx6 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa00ful);
    CHECK(at != 0ul && buffer[at + 2ul] == (1ul | (4ul << 20)));
    CHECK(buffer[at + 4ul] == 0xf40f8120ul && buffer[at + 6ul] == 0xf40f8120ul);
    CHECK(buffer[at + 3ul] == 0xf40f8100ul);
    at = find_last_context(buffer, stream.count, 0xa200ul);
    CHECK(at != 0ul &&
          buffer[at] == (1ul | 2ul | 4ul | (1ul << 4) | (2ul << 8)));
    at = find_context(buffer, stream.count, 0xa10bul);
    CHECK(at != 0ul && buffer[at] == (0ul | (3ul << 4) | (5ul << 8)));
    CHECK(buffer[at + 1ul] == (0x12ul | (0x34ul << 8) | (0x56ul << 16) |
                               (1ul << 24)));
    at = find_last_context(buffer, stream.count, 0xa205ul);
    CHECK(at != 0ul && buffer[at] == 0ul);

    /* Two-sided: the back's function, ops and masks beside the front's. */
    draw.stencil_two_sided = 1ul;
    draw.stencil_bf_func = V9X_VI_ZFUNC_ALWAYS;
    draw.stencil_bf_fail = V9X_VI_STENCIL_ZERO;
    draw.stencil_bf_zfail = V9X_VI_STENCIL_SUB_WRAP;
    draw.stencil_bf_pass = V9X_VI_STENCIL_INVERT;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    stream.gfx6 = 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa200ul);
    CHECK(at != 0ul &&
          buffer[at] == (1ul | 2ul | 4ul | (1ul << 4) | 0x80ul | (2ul << 8) |
                         (7ul << 20)));
    at = find_context(buffer, stream.count, 0xa10bul);
    CHECK(at != 0ul &&
          buffer[at] == ((3ul << 4) | (5ul << 8) | (1ul << 12) |
                         (7ul << 16) | (9ul << 20)));
    CHECK(buffer[at + 2ul] == buffer[at + 1ul]);
    at = find_last_context(buffer, stream.count, 0xa205ul);
    CHECK(at != 0ul && buffer[at] == 4ul);
}

/* 5f2's polygon offset: PA_SU_POLY_OFFSET_DB_FMT_CNTL, CLAMP (0, none),
 * FRONT_SCALE, FRONT_OFFSET, BACK_SCALE, BACK_OFFSET (A2DEh-A2E3h), and
 * PA_SU_SC_MODE_CNTL's POLY_OFFSET_FRONT_ENABLE and BACK_ENABLE (bits 11,
 * 12) beside vFace's FACE bit; none of it without an offset. */
static void test_tl_poly_offset(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(find_context(buffer, stream.count, 0xa2deul) == 0ul);
    at = find_last_context(buffer, stream.count, 0xa205ul);
    CHECK(at != 0ul && buffer[at] == 0ul);

    draw.poly_offset = 1ul;
    draw.poly_db_bits = 0xf0ul;
    draw.poly_scale = 0x42000000ul;
    draw.poly_units = 0x40000000ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_context(buffer, stream.count, 0xa2deul);
    CHECK(at != 0ul && buffer[at] == 0xf0ul && buffer[at + 1ul] == 0ul &&
          buffer[at + 2ul] == 0x42000000ul &&
          buffer[at + 3ul] == 0x40000000ul &&
          buffer[at + 4ul] == 0x42000000ul &&
          buffer[at + 5ul] == 0x40000000ul);
    at = find_last_context(buffer, stream.count, 0xa205ul);
    CHECK(at != 0ul && buffer[at] == 0x1800ul);
    draw.ps_face = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa205ul);
    CHECK(at != 0ul && buffer[at] == 0x1804ul);
}

/* The last write of a context register, which is the one that holds. */
static v9x_u32 find_last_context(const v9x_u32 *dwords, v9x_u32 count,
                                 v9x_u32 reg)
{
    v9x_u32 last = 0ul;
    v9x_u32 at = 0ul;
    v9x_u32 found;

    while (at < count) {
        found = find_context(dwords + at, count - at, reg);
        if (found == 0ul) {
            break;
        }
        last = at + found;
        at = last;
    }
    return last;
}

/* Pixel shader 3.0's vPos and vFace (slice 5c): SPI_PS_INPUT_ENA and
 * _ADDR (A1B3h, A1B4h) gain POS_X/Y_FLOAT (300h) and FRONT_FACE (1000h)
 * after PERSP_CENTER (2); with the face, SPI_BARYC_CNTL (A1B8h)
 * FRONT_FACE_ALL_BITS (1000000h) and PA_SU_SC_MODE_CNTL (A205h) FACE
 * (4), clockwise front. Neither: PERSP_CENTER alone, both registers 0. */
static void test_tl_position_face(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 at;

    base_tl(&draw);
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa1b3ul);
    CHECK(at != 0ul && buffer[at] == 2ul && buffer[at + 1ul] == 2ul);
    at = find_last_context(buffer, stream.count, 0xa1b8ul);
    CHECK(at != 0ul && buffer[at] == 0ul);
    at = find_last_context(buffer, stream.count, 0xa205ul);
    CHECK(at != 0ul && buffer[at] == 0ul);

    /* Flat shading: FLAT_SHADE (bit 10) on inputs 0 and 1 only, over the
     * common state's offsets, which every draw writes first. */
    at = find_last_context(buffer, stream.count, 0xa191ul);
    CHECK(at != 0ul && buffer[at] == 0ul);
    draw.flat_params = 2ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa191ul);
    CHECK(at != 0ul && buffer[at] == 0x400ul);
    at = find_last_context(buffer, stream.count, 0xa192ul);
    CHECK(at != 0ul && buffer[at] == 0x401ul);
    at = find_last_context(buffer, stream.count, 0xa193ul);
    CHECK(at != 0ul && buffer[at] == 2ul);
    /* SPI_INTERP_CONTROL_0 FLAT_SHADE_ENA: the clear state's 0 ignores
     * those bits. One more input reads parameter 1 smooth. */
    at = find_last_context(buffer, stream.count, 0xa1b5ul);
    CHECK(at != 0ul && buffer[at] == 1ul);
    at = find_last_context(buffer, stream.count, 0xa1b6ul);
    CHECK(at != 0ul && buffer[at] >= 3ul);
    if (at != 0ul && buffer[at] >= 3ul) {
        at = find_last_context(buffer, stream.count,
                               0xa191ul + buffer[at] - 1ul);
        CHECK(at != 0ul && buffer[at] == 1ul);
    }
    draw.flat_params = 0ul;

    draw.ps_position = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa1b3ul);
    CHECK(at != 0ul && buffer[at] == 0x302ul && buffer[at + 1ul] == 0x302ul);
    at = find_last_context(buffer, stream.count, 0xa205ul);
    CHECK(at != 0ul && buffer[at] == 0ul);

    draw.ps_face = 1ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa1b3ul);
    CHECK(at != 0ul && buffer[at] == 0x1302ul &&
          buffer[at + 1ul] == 0x1302ul);
    at = find_last_context(buffer, stream.count, 0xa1b8ul);
    CHECK(at != 0ul && buffer[at] == 0x01000000ul);
    at = find_last_context(buffer, stream.count, 0xa205ul);
    CHECK(at != 0ul && buffer[at] == 4ul);

    draw.ps_position = 0ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    at = find_last_context(buffer, stream.count, 0xa1b3ul);
    CHECK(at != 0ul && buffer[at] == 0x1002ul);
}

/* With probe addresses, each stage takes six user SGPRs: the four it had,
 * then its probe address low and high. */
static void test_probe_rect(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_solid_rect rect;
    v9x_u32 at;

    base_rect(&rect);
    rect.probe_vs_low = 0x0f80a000ul;
    rect.probe_ps_low = 0x0f80a004ul;
    rect.probe_high = 0xf4ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_solid_rect(&stream, &rect) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);

    /* SET_SH_REG from RSRC3_VS (2C46h): RSRC2 is the sixth value. */
    at = 0ul;
    while (at < stream.count &&
           !((buffer[at] & 0xff00ul) == (V9X_VI_P3_SET_SH_REG << 8) &&
             buffer[at + 1ul] == 0x46ul)) {
        at += buffer[at] == V9X_VI_RING_NOP ? 1ul :
              ((buffer[at] >> 16) & 0x3ffful) + 2ul;
    }
    CHECK(at < stream.count);
    CHECK(buffer[at + 7ul] == (6ul << 1));
    /* USER_DATA_VS: six values, the probe address last. */
    at += ((buffer[at] >> 16) & 0x3ffful) + 2ul;
    CHECK(buffer[at] == V9X_VI_PACKET3(V9X_VI_P3_SET_SH_REG, 6ul));
    CHECK(buffer[at + 1ul] == 0x4cul);
    CHECK(buffer[at + 6ul] == 0x0f80a000ul);
    CHECK(buffer[at + 7ul] == 0xf4ul);
    /* RSRC3_PS (2C07h): RSRC2 the fifth value; then USER_DATA_PS. */
    at += ((buffer[at] >> 16) & 0x3ffful) + 2ul;
    CHECK(buffer[at + 1ul] == 0x07ul);
    CHECK(buffer[at + 6ul] == (6ul << 1));
    at += ((buffer[at] >> 16) & 0x3ffful) + 2ul;
    CHECK(buffer[at] == V9X_VI_PACKET3(V9X_VI_P3_SET_SH_REG, 6ul));
    CHECK(buffer[at + 1ul] == 0x0cul);
    CHECK(buffer[at + 2ul] == 0x3f800000ul);
    CHECK(buffer[at + 6ul] == 0x0f80a004ul);
    CHECK(buffer[at + 7ul] == 0xf4ul);
}

/* The engine configuration list: Linux's tables in order, then gpu_init's
 * own writes, with the values Linux computes for Carrizo. */
static struct v9x_vi_reg_seq ops[V9X_VI_GPU_INIT_OPS_MAX];

static v9x_u32 find_op(v9x_u32 count, v9x_u32 offset, v9x_u32 from)
{
    v9x_u32 index;

    for (index = from; index < count; ++index) {
        if (ops[index].offset == offset) {
            return index;
        }
    }
    return count;
}

static void test_gpu_init(void)
{
    v9x_u32 count;
    v9x_u32 at;
    v9x_u32 vmid;

    count = v9x_vi_gpu_init_ops(ops, V9X_VI_GPU_INIT_OPS_MAX);
    /* 75 + 12 + 8 table entries, GRBM_CNTL, two address configs, 28 tile
     * and 15 macrotile modes, 16 VMIDs of select and four SH_MEM writes,
     * the select back, the broadcast and the FIFO sizes. */
    CHECK(count == 224ul);
    CHECK(v9x_vi_gpu_init_ops(ops, 100ul) == 0ul);

    /* The first entry is cz_mgcg_cgcg_init's RLC_CGTT_MGCG_OVERRIDE. */
    CHECK(ops[0].clear == 0xfffffffful && ops[0].set == 0xfffffffful);
    /* Golden settings' RLC_CGCG_CGLS_CTRL is a read-modify-write. */
    at = find_op(count, 0x3b124ul, 75ul);
    CHECK(at < count && ops[at].clear == 3ul && ops[at].set == 0x3cul);

    at = find_op(count, V9X_VI_GRBM_CNTL, 0ul);
    CHECK(at < count && ops[at].clear == 0xfful && ops[at].set == 0xfful);
    at = find_op(count, V9X_VI_HDP_ADDR_CONFIG, 0ul);
    CHECK(at < count && ops[at].set == 0x22010001ul);

    /* Tile modes: 0 and 8 as Linux's macros give them, 7 and 12 skipped;
     * macrotile 7 skipped. */
    at = find_op(count, V9X_VI_GB_TILE_MODE0, 0ul);
    CHECK(at < count && ops[at].set == 0x00800010ul);
    at = find_op(count, V9X_VI_GB_TILE_MODE0 + 8ul * 4ul, 0ul);
    CHECK(at < count && ops[at].set == 0x00000004ul);
    CHECK(find_op(count, V9X_VI_GB_TILE_MODE0 + 7ul * 4ul, 0ul) == count);
    CHECK(find_op(count, V9X_VI_GB_TILE_MODE0 + 12ul * 4ul, 0ul) == count);
    CHECK(find_op(count, V9X_VI_GB_MACROTILE_MODE0 + 7ul * 4ul, 0ul) ==
          count);

    /* SH_MEM_CONFIG: UC with unaligned access for VMID 0, NC for the
     * others, each behind its SRBM_GFX_CNTL select. */
    at = 0ul;
    for (vmid = 0ul; vmid < 16ul; ++vmid) {
        at = find_op(count, V9X_VI_SRBM_GFX_CNTL, at);
        CHECK(at < count && ops[at].set == (vmid << 4));
        at = find_op(count, V9X_VI_SH_MEM_CONFIG, at);
        CHECK(at < count && ops[at].set == (vmid == 0ul ? 0x378ul : 0x138ul));
    }
    at = find_op(count, V9X_VI_SRBM_GFX_CNTL, at);
    CHECK(at < count && ops[at].set == 0ul);

    /* The end: broadcast, then Carrizo's FIFO sizes 20h, 100h, 30h, 130h. */
    CHECK(ops[count - 2ul].offset == V9X_VI_GRBM_GFX_INDEX);
    CHECK(ops[count - 2ul].set == 0xe0000000ul);
    CHECK(ops[count - 1ul].offset == V9X_VI_PA_SC_FIFO_SIZE);
    CHECK(ops[count - 1ul].set == 0x98184020ul);
}

/* A scissor: PA_SC_GENERIC_SCISSOR_TL/BR written again after the common
 * state's whole-target one, TL with WINDOW_OFFSET_DISABLE; one outside
 * the target or empty refused. */
static void test_tl_scissor(void)
{
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    v9x_u32 first;
    v9x_u32 second;

    base_tl(&draw);
    draw.scissor_left = 3ul;
    draw.scissor_top = 2ul;
    draw.scissor_right = 40ul;
    draw.scissor_bottom = 12ul;
    v9x_vi_pm4_init(&stream, buffer, 2048ul);
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_OK);
    CHECK(walk(buffer, stream.count) != 0ul);
    first = find_context(buffer, stream.count, 0xa090ul);
    CHECK(first != 0ul);
    CHECK(buffer[first] == 0x80000000ul && buffer[first + 1ul] ==
          (64ul | (16ul << 16)));
    /* From the packet after that one. */
    first = first - 2ul + ((buffer[first - 2ul] >> 16) & 0x3ffful) + 2ul;
    second = find_context(buffer + first, stream.count - first, 0xa090ul);
    CHECK(second != 0ul);
    CHECK(buffer[first + second] == (0x80000000ul | 3ul | (2ul << 16)));
    CHECK(buffer[first + second + 1ul] == (40ul | (12ul << 16)));

    draw.scissor_right = 3ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
    draw.scissor_right = draw.pitch_pixels + 1ul;
    CHECK(v9x_vi_3d_tl_draw(&stream, &draw) == V9X_STATUS_INVALID_ARGUMENT);
}

unsigned int v9x_run_vi_3d_tests(void)
{
    failures = 0u;
    test_gpu_init();
    test_encodings();
    test_ps11_encodings();
    test_shaders();
    test_clear_state();
    test_start();
    test_solid_rect();
    test_solid_rect_gfx9();
    test_probe_shaders();
    test_probe_rect();
    test_tl_shaders();
    test_tl_vs_gfx9();
    test_tl_draw_gfx9();
    test_tl_draw();
    test_tl_open_and_fence();
    test_tl_indexed();
    test_tl_vs_table();
    test_tl_vs_consts();
    test_pm4_shadow();
    test_tl_strip();
    test_tl_clip_space();
    test_tl_viewport();
    test_tl_depth();
    test_texture_shaders();
    test_specular_shaders();
    test_built_shaders();
    test_tl_texture();
    test_tl_d3d_options();
    test_tl_blend_kill();
    test_tl_blend_constant();
    test_tl_poly_offset();
    test_tl_sampler9();
    test_tl_stencil();
    test_tl_position_face();
    test_tl_mips();
    test_mip_layout();
    test_cube_layout();
    test_volume_layout();
    test_volume_sharp();
    test_gfx9_mip_sharp();
    test_bc_block_offset();
    test_bc_write_blocks();
    test_bc_layout();
    test_z16_tiles();
    test_z32_tiles();
    test_tl_scissor();
    return failures;
}
