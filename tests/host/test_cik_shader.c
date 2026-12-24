#include <stdio.h>

#include "velocity9x/cik_shader.h"
#include "velocity9x/vi_shader.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* One VI word or pair in, the CI word or pair out: the encodings are
 * LLVM's assembler tests (llvm/test/MC/AMDGPU), SI/CI line against VI
 * line, as little-endian bytes read into dwords. */
static void expect1(v9x_u32 vi, v9x_u32 ci)
{
    v9x_u32 word = vi;
    v9x_u32 at = 0xfffffffful;

    CHECK(v9x_cik_shader_from_vi(&word, 1ul, &at) == V9X_STATUS_OK);
    CHECK(word == ci);
    if (word != ci) {
        printf("  %08lx -> %08lx, expected %08lx\n", (unsigned long)vi,
               (unsigned long)word, (unsigned long)ci);
    }
}

static void expect2(v9x_u32 vi0, v9x_u32 vi1, v9x_u32 ci0, v9x_u32 ci1)
{
    v9x_u32 words[2];
    v9x_u32 at = 0xfffffffful;

    words[0] = vi0;
    words[1] = vi1;
    CHECK(v9x_cik_shader_from_vi(words, 2ul, &at) == V9X_STATUS_OK);
    CHECK(words[0] == ci0 && words[1] == ci1);
    if (words[0] != ci0 || words[1] != ci1) {
        printf("  %08lx %08lx -> %08lx %08lx\n", (unsigned long)vi0,
               (unsigned long)vi1, (unsigned long)words[0],
               (unsigned long)words[1]);
    }
}

static void test_encodings(void)
{
    /* vop2.s: v_add_u32_e32 v1, vcc, v2, v3 (VI) / v_add_i32 (SICI). */
    expect1(0x32020702ul, 0x4a020702ul);
    /* vop2.s: v_and_b32_e32 v1, v2, v3. */
    expect1(0x26020702ul, 0x36020702ul);
    /* exp.s: exp mrt0 off, off, off, off done. */
    expect2(0xc4000800ul, 0x00000000ul, 0xf8000800ul, 0x00000000ul);
    /* vintrp.s: v_interp_p1_f32 v1, v0, attr0.x. */
    expect1(0xd4040000ul, 0xc8040000ul);
    /* flat.s: flat_load_dwordx4 v[5:8], v[3:4]. */
    expect2(0xdc5c0000ul, 0x05000003ul, 0xdc380000ul, 0x05000003ul);
    /* flat.s: flat_store_dword v[3:4], v1 (CIVI, the same). */
    expect2(0xdc700000ul, 0x00000103ul, 0xdc700000ul, 0x00000103ul);
    /* vop3.s VI: v_cvt_pkrtz_f16_f32 v1, v2, v3; CI's VOP3 holds the
     * VOP2 opcode 2Fh plus 100h in 25:17 (vop3.s SICI v_addc_u32_e64:
     * D2500001h, 100h + 28h). */
    expect2(0xd2960001ul, 0x00020702ul, 0xd25e0001ul, 0x00020702ul);
    /* sop1.s: s_mov_b32 s1, s2 (VI op 0, SICI 3). */
    expect1(0xbe810002ul, 0xbe810302ul);
    /* sop1.s: s_mov_b64 s[2:3], s[4:5] and s_wqm_b64 s[2:3], s[4:5]. */
    expect1(0xbe820104ul, 0xbe820404ul);
    expect1(0xbe820704ul, 0xbe820a04ul);
    /* SOPP and image_sample pass through. */
    expect1(V9X_VI_S_ENDPGM, V9X_VI_S_ENDPGM);
    expect2(0xf0800f00ul, 0x00020100ul, 0xf0800f00ul, 0x00020100ul);
}

/* Pixel shader 1.1's instructions (docs\plans\ati-gcn-ps11.md step 1):
 * LLVM's SICI line against its VI line where vop1.s/vop3.s have one,
 * else Mesa's aco_opcodes.py columns. */
static void test_ps11_encodings(void)
{
    v9x_u32 smem[2];

    /* vop1.s: v_rcp_f32_e32 v1, v2. */
    expect1(0x7e024502ul, 0x7e025502ul);
    /* aco_opcodes.py: v_min_f32 VI 0Ah / SI 0Fh, v_max_f32 0Bh / 10h. */
    expect1(v9x_vi_vop2(V9X_VI_VOP2_MIN_F32, 5ul, V9X_VI_VGPR(1), 2ul),
            0x1e0a0501ul);
    expect1(v9x_vi_vop2(V9X_VI_VOP2_MAX_F32, 5ul, V9X_VI_VGPR(1), 2ul),
            0x200a0501ul);
    /* vop3.s: v_sub_f32_e64 v1, v3, s5. */
    expect2(0xd1020001ul, 0x00000b03ul, 0xd2080001ul, 0x00000b03ul);
    /* vop3.s: v_mad_f32 v9, 0.5, v5, -v8 (neg survives). */
    expect2(0xd1c10009ul, 0x84220af0ul, 0xd2820009ul, 0x84220af0ul);
    /* vop3.s: v_cubeid_f32 v0, |-1|, |-1.0|, |1.0| (abs survives). */
    expect2(0xd1c40700ul, 0x03c9e6c1ul, 0xd2880700ul, 0x03c9e6c1ul);
    /* vop3.s: v_fract_f32_e64 v1, v2 clamp div:2: a promoted VOP1 at
     * 180h + 20h, clamp moved to bit 11, omod kept. */
    expect2(0xd15b8001ul, 0x18000102ul, 0xd3400801ul, 0x18000102ul);
    /* vop3.s: v_mac_f32_e64 v0, v1, v2 mul:2. */
    expect2(0xd1160000ul, 0x08020501ul, 0xd23e0000ul, 0x08020501ul);
    /* vop3.s: v_cmp_lt_f32_e64 s[2:3], v4, -v6 (VOPC in VOP3). */
    expect2(0xd0410002ul, 0x40020d04ul, 0xd0020002ul, 0x40020d04ul);
    /* vop3.s: v_cndmask_b32_e64 v1, v3, v5, s[4:5]. */
    expect2(0xd1000001ul, 0x00120b03ul, 0xd2000001ul, 0x00120b03ul);
    /* aco_assembler.cpp's SMRD: s_load_dwordx4 s[20:23], s[2:3], 16 is
     * C0h | op 2 << 22 | 20 << 15 | 1 << 9 | imm | 4, then the s_nop. */
    CHECK(v9x_vi_s_load(4ul, 20ul, 2ul, 16ul, smem) == 2ul);
    expect2(smem[0], smem[1], 0xc08a0304ul, 0xbf800000ul);
    CHECK(v9x_vi_s_load(8ul, 8ul, 0ul, 0x3fcul, smem) == 2ul);
    expect2(smem[0], smem[1], 0xc0c401fful, 0xbf800000ul);
}

/* Pixel shader 2.0's (docs\plans\directx9c-shader-model-3.md step 3a):
 * LLVM's VOP1Instructions.td, VOP2Instructions.td and
 * MIMGInstructions.td, the VOP1_Real_gfx6_gfx7 line against the
 * VOP1_Real_vi one. */
static void test_ps20_encodings(void)
{
    v9x_u32 w[2];

    /* v_exp_f32 v1, v2: 20h / 25h. v_log_f32: 21h / 27h. v_rsq_f32:
     * 24h / 2Eh. v_sin_f32: 29h / 35h. v_cos_f32: 2Ah / 36h. */
    expect1(v9x_vi_vop1(V9X_VI_VOP1_EXP_F32, 1ul, V9X_VI_VGPR(2)),
            0x7e024b02ul);
    expect1(v9x_vi_vop1(V9X_VI_VOP1_LOG_F32, 1ul, V9X_VI_VGPR(2)),
            0x7e024f02ul);
    expect1(v9x_vi_vop1(V9X_VI_VOP1_RSQ_F32, 1ul, V9X_VI_VGPR(2)),
            0x7e025d02ul);
    expect1(v9x_vi_vop1(V9X_VI_VOP1_SIN_F32, 1ul, V9X_VI_VGPR(2)),
            0x7e026b02ul);
    expect1(v9x_vi_vop1(V9X_VI_VOP1_COS_F32, 1ul, V9X_VI_VGPR(2)),
            0x7e026d02ul);
    /* v_mul_legacy_f32 v1, v2, v3: VOP2 04h / 07h. */
    expect1(v9x_vi_vop2(V9X_VI_VOP2_MUL_LEGACY_F32, 1ul, V9X_VI_VGPR(2), 3ul),
            0x0e020702ul);
    /* v_log_f32_e64 v1, |v2|: 140h + 21h against 180h + 27h. */
    v9x_vi_vop3(V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_LOG_F32), 1ul,
                V9X_VI_VGPR(2), 0ul, 0ul, V9X_VI_ABS(0), w);
    expect2(w[0], w[1], 0xd34e0101ul, 0x00000102ul);
    /* v_mul_legacy_f32_e64 v1, v2, s3: 100h + 04h against 100h + 07h. */
    v9x_vi_vop3(V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MUL_LEGACY_F32), 1ul,
                V9X_VI_VGPR(2), 3ul, 0ul, 0ul, w);
    expect2(w[0], w[1], 0xd20e0001ul, 0x00000702ul);
    /* image_sample_b is 25h on both: it passes through. */
    expect2(0xf0940f00ul, 0x00020100ul, 0xf0940f00ul, 0x00020100ul);

    /* Pixel shader 3.0 (slice 5d). image_sample_l (24h) and _d (22h)
     * pass through. v_movrels_b32 v1, v2: VOP1 37h against 43h.
     * ds_swizzle_b32 v1, v2 offset:0x80f5 (quad 1 1 3 3): DS op 3Dh at
     * 24:17 against 35h at 25:18, the second word kept. The numbers are
     * DSInstructions.td's and VOP1Instructions.td's; no LLVM bytes were
     * taken for these, and the card run is their check. */
    expect2(V9X_VI_MIMG_SAMPLE_L | 0xf0000f00ul, 0x00020100ul,
            0xf0900f00ul, 0x00020100ul);
    expect2(V9X_VI_MIMG_SAMPLE_D | 0xf0000f00ul, 0x00020100ul,
            0xf0880f00ul, 0x00020100ul);
    expect1(v9x_vi_vop1(V9X_VI_VOP1_MOVRELS_B32, 1ul, V9X_VI_VGPR(2)),
            0x7e028702ul);
    CHECK(v9x_vi_vop1(V9X_VI_VOP1_MOVRELS_B32, 1ul, V9X_VI_VGPR(2)) ==
          0x7e026f02ul);
    /* The macros' words, then the same words written out. */
    expect2(V9X_VI_DS_WORD0(V9X_VI_DS_SWIZZLE_B32, V9X_VI_DS_QUAD(1, 1, 3, 3)),
            V9X_VI_DS_WORD1(1ul, 2ul), 0xd8d480f5ul, 0x01000002ul);
    expect2(0xd87a80f5ul, 0x01000002ul, 0xd8d480f5ul, 0x01000002ul);
    {
        v9x_u32 words[2];

        /* GCN 1 the same, and a GDS swizzle or another DS op refused. */
        words[0] = 0xd87a80f5ul;
        words[1] = 0x01000002ul;
        CHECK(v9x_si_shader_from_vi(words, 2ul, 0) == V9X_STATUS_OK &&
              words[0] == 0xd8d480f5ul && words[1] == 0x01000002ul);
        words[0] = 0xd87b80f5ul;
        CHECK(v9x_si_shader_from_vi(words, 2ul, 0) ==
              V9X_STATUS_UNSUPPORTED);
        words[0] = 0xd87c0000ul;
        CHECK(v9x_si_shader_from_vi(words, 2ul, 0) ==
              V9X_STATUS_UNSUPPORTED);
    }
}

/* Structured flow control's scalar words (directx9c-shader-model-3.md
 * step 3b): SOPInstructions.td's SOP2_Real_vi / SOP1_Real_vi against
 * the _gfx6_gfx7 defs. The 64-bit logical ops sit two higher on GCN 1/2
 * (GFX8 dropped the s_cselect pair before them); s_and_saveexec_b64 is
 * 20h against 24h; s_add_u32, s_sub_u32, SOPC and SOPP are the same. */
static void test_branch_encodings(void)
{
    v9x_u32 words[2];

    /* s_and_b64 s[10:11], s[2:3], s[4:5]: gfx8_asm_sop2.s's
     * [0x02,0x04,0x8a,0x86]. */
    words[0] = V9X_VI_SOP2(V9X_VI_SOP2_AND_B64, 10ul, 2ul, 4ul);
    CHECK(words[0] == 0x868a0402ul);
    expect1(words[0], 0x878a0402ul);
    expect1(V9X_VI_SOP2(V9X_VI_SOP2_OR_B64, 10ul, 2ul, 4ul), 0x888a0402ul);
    expect1(V9X_VI_SOP2(V9X_VI_SOP2_XOR_B64, 10ul, 2ul, 4ul), 0x898a0402ul);
    /* s_andn2_b64 exec, s[10:11], exec. */
    expect1(V9X_VI_SOP2(V9X_VI_SOP2_ANDN2_B64, V9X_VI_EXEC, 10ul,
                        V9X_VI_EXEC), 0x8afe7e0aul);
    expect1(V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32, 12ul, 12ul, 0x81ul),
            0x800c810cul);
    expect1(V9X_VI_SOP2(V9X_VI_SOP2_SUB_U32, 12ul, 12ul, 0x81ul),
            0x808c810cul);
    /* s_addc_u32 s5, s1, 0: SOP2 4 on both (step 4c). */
    expect1(V9X_VI_SOP2(V9X_VI_SOP2_ADDC_U32, 5ul, 1ul, 0x80ul),
            0x82058001ul);
    /* s_and_saveexec_b64 s[10:11], vcc. */
    expect1(V9X_VI_SOP1(V9X_VI_SOP1_AND_SAVEEXEC_B64, 10ul, V9X_VCC),
            0xbe8a246aul);
    /* s_cmp_lt_u32 s12, 3 and the branches pass through. */
    expect1(V9X_VI_SOPC(V9X_VI_SOPC_CMP_LT_U32, 12ul, 0x83ul), 0xbf0a830cul);
    expect1(V9X_VI_SOPP(V9X_VI_SOPP_OP_BRANCH, 0xfffcul), 0xbf82fffcul);
    expect1(V9X_VI_SOPP(V9X_VI_SOPP_OP_CBRANCH_SCC0, 3ul), 0xbf840003ul);
    expect1(V9X_VI_SOPP(V9X_VI_SOPP_OP_CBRANCH_SCC1, 3ul), 0xbf850003ul);
    expect1(V9X_VI_SOPP(V9X_VI_SOPP_OP_CBRANCH_VCCZ, 3ul), 0xbf860003ul);
    expect1(V9X_VI_SOPP(V9X_VI_SOPP_OP_CBRANCH_VCCNZ, 3ul), 0xbf870003ul);
    expect1(V9X_VI_SOPP(V9X_VI_SOPP_OP_CBRANCH_EXECNZ, 3ul), 0xbf890003ul);
    /* A literal in SOP2 is the instruction's second dword and survives
     * even when it looks like an instruction. */
    words[0] = V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32, 12ul, 12ul, V9X_VI_LITERAL);
    words[1] = 0xc4000800ul;
    CHECK(v9x_si_shader_from_vi(words, 2ul, 0) == V9X_STATUS_OK);
    CHECK(words[1] == 0xc4000800ul);
}

static void test_opcode_maps(void)
{
    /* The encoder's own words, through its constants. */
    expect1(v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, 1ul, 0x102ul, 3ul),
            (0x08ul << 25) | (1ul << 17) | (3ul << 9) | 0x102ul);
    expect1(v9x_vi_vop2(V9X_VI_VOP2_MAC_F32, 4ul, 0x105ul, 6ul),
            (0x1ful << 25) | (4ul << 17) | (6ul << 9) | 0x105ul);
    expect1(v9x_vi_vopc(V9X_VI_VOPC_CMPX_LT_F32, 0x101ul, 2ul),
            0x7c000000ul | (0x11ul << 17) | (2ul << 9) | 0x101ul);
    expect1(v9x_vi_vopc(V9X_VI_VOPC_CMP_EQ_U32, 0x101ul, 2ul),
            0x7c000000ul | (0xc2ul << 17) | (2ul << 9) | 0x101ul);
    /* VOP1 is the same on both. */
    expect1(v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 3ul, 0x104ul),
            v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 3ul, 0x104ul));
}

/* The vertex shaders' words (docs\plans\ati-gcn-hardware-vertex-
 * processing.md step 10): MUBUF's loads, the shift and floor the
 * translator uses, and a constant load past what SMRD's immediate holds.
 * Opcodes from BUFInstructions.td, VOP1Instructions.td and
 * VOP2Instructions.td, gfx6_gfx7 against vi. */
static void test_vertex_encodings(void)
{
    v9x_u32 words[2];
    v9x_u32 at = 9ul;

    /* buffer_load_format_xyzw idxen: op 3 on both. */
    expect2(0xe00c2010ul, 0x80010100ul, 0xe00c2010ul, 0x80010100ul);
    /* buffer_load_dword offen: 14h against 0Ch. */
    expect2(0xe0501004ul, 0x80030a09ul, 0xe0301004ul, 0x80030a09ul);
    /* buffer_load_dwordx4 idxen: 17h against 0Eh. */
    expect2(0xe05c2000ul, 0x80000100ul, 0xe0382000ul, 0x80000100ul);
    /* v_lshrrev_b32_e64 v1, 3, v0: VOP2 10h against 16h. */
    expect2(0xd1100001ul, 0x00020083ul, 0xd22c0001ul, 0x00020083ul);
    /* v_floor_f32_e64 v1, v2: VOP1 1Fh against 24h. */
    expect2(0xd15f0001ul, 0x00000102ul, 0xd3480001ul, 0x00000102ul);
    /* v_cvt_i32_f32_e64 v1, v2: VOP1 8 on both. */
    expect2(0xd1480001ul, 0x00000102ul, 0xd3100001ul, 0x00000102ul);

    /* Another MUBUF op (a store), SLC (17 on GCN 3) and LDS (16) are
     * refused, as is the rest of what no shader here uses. */
    words[0] = 0xe0702000ul;
    words[1] = 0x80000100ul;
    CHECK(v9x_si_shader_from_vi(words, 2ul, 0) == V9X_STATUS_UNSUPPORTED);
    words[0] = 0xe00e2000ul;
    CHECK(v9x_si_shader_from_vi(words, 2ul, 0) == V9X_STATUS_UNSUPPORTED);
    words[0] = 0xe00d2000ul;
    CHECK(v9x_si_shader_from_vi(words, 2ul, 0) == V9X_STATUS_UNSUPPORTED);

    /* s_load_dwordx4 s[16:19], s[2:3], 0x3f0 (c63): still the immediate,
     * and an s_nop. */
    words[0] = 0xc00a0401ul;
    words[1] = 0x3f0ul;
    CHECK(v9x_si_vertex_from_vi(words, 2ul, 88ul, 0) == V9X_STATUS_OK);
    CHECK(words[0] == 0xc08803fcul);
    CHECK(words[1] == 0xbf800000ul);
    /* The same of c255 (FF0h): s_movk_i32 s88, 0xff0, then the load with
     * s88 for its byte offset. The length holds. */
    words[0] = 0xc00a0401ul;
    words[1] = 0xff0ul;
    CHECK(v9x_si_vertex_from_vi(words, 2ul, 88ul, 0) == V9X_STATUS_OK);
    CHECK(words[0] == 0xb0580ff0ul);
    CHECK(words[1] == 0xc0880258ul);
    /* Without a scratch register it is refused, as before. */
    words[0] = 0xc00a0401ul;
    words[1] = 0xff0ul;
    CHECK(v9x_si_shader_from_vi(words, 2ul, &at) == V9X_STATUS_UNSUPPORTED);
    CHECK(at == 0ul);
    /* Past s_movk_i32's positive range, and a scratch that is no SGPR. */
    words[0] = 0xc00a0401ul;
    words[1] = 0x8000ul;
    CHECK(v9x_si_vertex_from_vi(words, 2ul, 88ul, 0) ==
          V9X_STATUS_UNSUPPORTED);
    words[0] = 0xc00a0401ul;
    words[1] = 0xff0ul;
    CHECK(v9x_si_vertex_from_vi(words, 2ul, 104ul, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void test_literal(void)
{
    v9x_u32 words[3];

    /* v_mul_f32 v1, literal, v3; the literal must survive even when it
     * looks like an instruction. */
    words[0] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, 1ul, 0xfful, 3ul);
    words[1] = 0xc4000800ul;
    words[2] = V9X_VI_S_ENDPGM;
    CHECK(v9x_cik_shader_from_vi(words, 3ul, 0) == V9X_STATUS_OK);
    CHECK(words[1] == 0xc4000800ul);
    CHECK(words[2] == V9X_VI_S_ENDPGM);
}

static void test_refusals(void)
{
    v9x_u32 words[4];
    v9x_u32 at = 0ul;

    /* VOP2 op 6 (VI v_mul_i32_i24) is not mapped: refused at word 1.
     * (This was op 4, v_mul_legacy_f32, until pixel shader 2.0 mapped
     * it.) */
    words[0] = V9X_VI_S_ENDPGM;
    words[1] = v9x_vi_vop2(6ul, 1ul, 0x102ul, 3ul);
    CHECK(v9x_cik_shader_from_vi(words, 2ul, &at) == V9X_STATUS_UNSUPPORTED);
    CHECK(at == 1ul);
    /* SMEM (C0h prefix) is not translated. */
    words[0] = 0xc0020000ul;
    words[1] = 0ul;
    CHECK(v9x_cik_shader_from_vi(words, 2ul, &at) == V9X_STATUS_UNSUPPORTED);
    CHECK(at == 0ul);
    /* SMEM with an offset SMRD cannot hold, or with GLC. */
    words[0] = 0xc00a0501ul;
    words[1] = 0x400ul;
    CHECK(v9x_cik_shader_from_vi(words, 2ul, &at) == V9X_STATUS_UNSUPPORTED);
    words[0] = 0xc00a0501ul | 0x10000ul;
    words[1] = 0x10ul;
    CHECK(v9x_cik_shader_from_vi(words, 2ul, &at) == V9X_STATUS_UNSUPPORTED);
    /* A VOP3-only opcode with no row (VI v_fma_f32, 1CBh). */
    words[0] = 0xd1cb0005ul;
    words[1] = 0x040e0501ul;
    CHECK(v9x_cik_shader_from_vi(words, 2ul, &at) == V9X_STATUS_UNSUPPORTED);
    /* A two-dword instruction cut off by the count. */
    words[0] = 0xc4000800ul;
    CHECK(v9x_cik_shader_from_vi(words, 1ul, &at) == V9X_STATUS_UNSUPPORTED);
    /* A null pointer. */
    CHECK(v9x_cik_shader_from_vi(0, 1ul, &at) == V9X_STATUS_INVALID_ARGUMENT);
}

/* Every shader the GCN 3 encoder builds translates whole. */
static void test_whole_shaders(void)
{
    v9x_u32 words[512];
    v9x_u32 count;
    v9x_u32 at;

    count = v9x_vi_shader_solid_vs(words);
    CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
    count = v9x_vi_shader_solid_ps(words);
    CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
    count = v9x_vi_shader_probe_vs(words);
    CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
    count = v9x_vi_shader_probe_ps(words);
    CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
    count = v9x_vi_shader_tl_vs(words);
    CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
    count = v9x_vi_shader_gouraud_ps(words);
    CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
    count = v9x_vi_shader_texture_ps(words);
    CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
    count = v9x_vi_shader_modulate_ps(words);
    CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
}

/* The Direct3D pixel shaders the HAL builds: the slot shaders for every
 * op with and without specular, and the built one for every combination
 * of op, specular, colour key, fog and alpha test, the test under each of
 * the sixteen CMPX_*_F32 compares D3D's functions map to. */
static void test_d3d_shaders(void)
{
    v9x_u32 words[V9X_VI_D3D_PS_DWORDS_MAX];
    struct v9x_vi_d3d_ps ps;
    v9x_u32 count;
    v9x_u32 op;
    v9x_u32 options;
    v9x_u32 func;
    v9x_u32 at;

    /* Through V9X_VI_PS_INPUT, the decal stage (color_input), with both
     * of its alpha forms (alpha_texel from the fog bit below); each built
     * PS also through GCN 1's rewrite, the Oland's. */
    for (op = V9X_VI_PS_COLOUR; op <= V9X_VI_PS_INPUT; ++op) {
        count = v9x_vi_shader_d3d_ps(op, 0, words);
        CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
        count = v9x_vi_shader_d3d_ps(op, 1, words);
        CHECK(v9x_cik_shader_from_vi(words, count, &at) == V9X_STATUS_OK);
        for (options = 0ul; options < 16ul; ++options) {
            for (func = 0x50ul; func <= 0x5ful; ++func) {
                ps.op = op;
                ps.specular = options & 1ul;
                ps.key = (options >> 1) & 1ul;
                ps.key_colour[0] = 0x3f000000ul;
                ps.key_colour[1] = 0ul;
                ps.key_colour[2] = 0x3f800000ul;
                ps.key_tolerance2 = 0x3a000000ul;
                ps.fog = (options >> 2) & 1ul;
                ps.fog_colour[0] = 0ul;
                ps.fog_colour[1] = 0x3f800000ul;
                ps.fog_colour[2] = 0ul;
                ps.alpha_test = (options >> 3) & 1ul;
                ps.alpha_func = func;
                ps.alpha_ref = 0x3f000000ul;
                ps.alpha_texel = op == V9X_VI_PS_INPUT ? ps.fog : 0ul;
                count = v9x_vi_shader_d3d_ps_built(&ps, words);
                CHECK(count != 0ul && count <= V9X_VI_D3D_PS_DWORDS_MAX);
                CHECK(v9x_si_shader_from_vi(words, count, 0) ==
                      V9X_STATUS_OK);
                count = v9x_vi_shader_d3d_ps_built(&ps, words);
                CHECK(v9x_cik_shader_from_vi(words, count, &at) ==
                      V9X_STATUS_OK);
                if (ps.alpha_test == 0ul) {
                    break;
                }
            }
        }
    }
}

unsigned int v9x_run_cik_shader_tests(void)
{
    failures = 0u;
    test_encodings();
    test_ps11_encodings();
    test_ps20_encodings();
    test_branch_encodings();
    test_opcode_maps();
    test_vertex_encodings();
    test_literal();
    test_refusals();
    test_whole_shaders();
    test_d3d_shaders();
    return failures;
}
