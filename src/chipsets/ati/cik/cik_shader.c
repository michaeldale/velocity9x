/*
 * GCN 3 to GCN 2 shader translation for Mullins; see
 * include\velocity9x\cik_shader.h for what changes and where each mapping
 * comes from.
 */
#include "velocity9x/cik_shader.h"

/* Encoding prefixes, the bits that name a format. */
#define CIK_VOP2_MASK       0x80000000ul    /* bit 31 clear */
#define CIK_VOP1_MASK       0xfe000000ul
#define CIK_VOP1_PREFIX     0x7e000000ul
#define CIK_VOPC_PREFIX     0x7c000000ul
#define CIK_SOP1_MASK       0xff800000ul
#define CIK_SOP1_PREFIX     0xbe800000ul
#define CIK_SOPP_PREFIX     0xbf800000ul
#define CIK_SOPC_PREFIX     0xbf000000ul
#define CIK_SOP2_MASK       0xc0000000ul
#define CIK_SOP2_PREFIX     0x80000000ul
#define CIK_SOPK_FIRST      0x60ul
#define CIK_FORMAT6_MASK    0xfc000000ul
#define CIK_VOP3_PREFIX     0xd0000000ul
#define CIK_VI_EXP_PREFIX   0xc4000000ul
#define CIK_CI_EXP_PREFIX   0xf8000000ul
#define CIK_VI_VINTRP       0xd4000000ul
#define CIK_CI_VINTRP       0xc8000000ul
#define CIK_FLAT_PREFIX     0xdc000000ul
#define CIK_MIMG_PREFIX     0xf0000000ul
#define CIK_MUBUF_PREFIX    0xe0000000ul

/* src0 of 0FFh: a 32-bit literal follows the instruction. */
#define CIK_LITERAL         0x0fful

/* VOP3: VI op 25:16 and clamp 15; CI op 25:17 and clamp 11. */
#define CIK_VI_VOP3_OP_SHIFT 16u
#define CIK_VI_VOP3_OP_MASK  0x3fful
#define CIK_VI_VOP3_CLAMP    0x00008000ul
#define CIK_CI_VOP3_OP_SHIFT 17u
#define CIK_CI_VOP3_CLAMP    0x00000800ul
#define CIK_VOP3_KEEP        0x000007fful   /* abs 10:8, vdst 7:0 */

/* FLAT: op 24:18. */
#define CIK_FLAT_OP_SHIFT    18u
#define CIK_FLAT_OP_MASK     0x7ful

/* MIMG: op 24:18; image_sample (20h) and image_sample_b (25h), the same
 * on every generation before GFX10 (MIMGInstructions.td: samplers take
 * mimgopc's VI number on SI too). */
#define CIK_MIMG_SAMPLE      0x20ul
#define CIK_MIMG_SAMPLE_D    0x22ul
#define CIK_MIMG_SAMPLE_L    0x24ul
#define CIK_MIMG_SAMPLE_B    0x25ul

/* DS (110110): ds_swizzle_b32 is DS_Real_vi 3Dh and DS_Real_gfx6_gfx7
 * 35h (DSInstructions.td). */
#define CIK_DS_PREFIX        0xd8000000ul
#define CIK_VI_DS_OP_SHIFT   17u
#define CIK_VI_DS_GDS        0x00010000ul
#define CIK_CI_DS_OP_SHIFT   18u
#define CIK_VI_DS_SWIZZLE    0x3dul
#define CIK_CI_DS_SWIZZLE    0x35ul

/* MUBUF: op 24:18 on both, and offset, offen, idxen and the second dword's
 * addresses in the same places. Bits 17:14 (GLC, LDS, and SLC where GCN 1
 * and 2 have none; ADDR64 at 15 is theirs alone) and the second dword's
 * 23:22 (SLC on GCN 1 and 2, TFE) are not used by any shader here. */
#define CIK_MUBUF_OP_SHIFT   18u
#define CIK_MUBUF_OP_MASK    0x7ful
#define CIK_MUBUF_FLAGS      0x0003c000ul
#define CIK_MUBUF_FLAGS2     0x00c00000ul

/* s_movk_i32 (SOPK 0): sdst 22:16, a signed 16-bit immediate. */
#define CIK_S_MOVK_I32       0xb0000000ul
#define CIK_S_MOVK_MAX       0x7ffful
/* GCN 1 has s0-s103. */
#define CIK_SI_SGPRS         104ul
/* No scratch SGPR: a constant load past SMRD's immediate is refused. */
#define CIK_NO_SCRATCH       0xfffffffful

struct cik_op_map {
    v9x_u32 vi;
    v9x_u32 ci;
};

/* VOP2Instructions.td: VOP2_Real_e32e64_vi (or _vi_only) against
 * VOP2_Real_gfx6_gfx7 (VOP2be_ for the carry ops). */
static const struct cik_op_map cik_vop2[] = {
    { 0x00ul, 0x00ul },     /* v_cndmask_b32 */
    { 0x01ul, 0x03ul },     /* v_add_f32 */
    { 0x03ul, 0x05ul },     /* v_subrev_f32 */
    { 0x05ul, 0x08ul },     /* v_mul_f32 */
    { 0x12ul, 0x1aul },     /* v_lshlrev_b32 */
    { 0x13ul, 0x1bul },     /* v_and_b32 */
    { 0x16ul, 0x1ful },     /* v_mac_f32 */
    { 0x19ul, 0x25ul },     /* VI v_add_u32 is CI v_add_i32 */
    { 0x1cul, 0x28ul },     /* v_addc_u32 */
    /* Pixel shader 1.1 (docs\plans\ati-gcn-ps11.md); Mesa's
     * aco_opcodes.py, GFX6/GFX7 against GFX8 column. */
    { 0x02ul, 0x04ul },     /* v_sub_f32 */
    { 0x0aul, 0x0ful },     /* v_min_f32 */
    { 0x0bul, 0x10ul },     /* v_max_f32 */
    /* Pixel shader 2.0 (docs\plans\directx9c-shader-model-3.md step 3a):
     * VOP2_Real_e32e64_vi against VOP2_Real_gfx6_gfx7_gfx10. */
    { 0x04ul, 0x07ul },     /* v_mul_legacy_f32 */
    /* Vertex shaders (docs\plans\ati-gcn-hardware-vertex-processing.md
     * step 10): a point's corner. */
    { 0x10ul, 0x16ul }      /* v_lshrrev_b32 */
};

/* VOP1Instructions.td: the same numbers on both up to the conversions;
 * listed so nothing else gets through. */
static const struct cik_op_map cik_vop1[] = {
    { 0x01ul, 0x01ul },     /* v_mov_b32 */
    { 0x11ul, 0x11ul },     /* v_cvt_f32_ubyte0 */
    { 0x12ul, 0x12ul },     /* v_cvt_f32_ubyte1 */
    { 0x13ul, 0x13ul },     /* v_cvt_f32_ubyte2 */
    { 0x14ul, 0x14ul },     /* v_cvt_f32_ubyte3 */
    { 0x1bul, 0x20ul },     /* v_fract_f32 (vop3.s, D35Bh against D340h) */
    { 0x22ul, 0x2aul },     /* v_rcp_f32 (vop1.s, 45h against 55h) */
    /* Pixel shader 2.0: VOP1_Real_vi against VOP1_Real_gfx6_gfx7_...;
     * GCN 1 and 2 have the clamp and legacy forms in between. */
    { 0x20ul, 0x25ul },     /* v_exp_f32 */
    { 0x21ul, 0x27ul },     /* v_log_f32 */
    { 0x24ul, 0x2eul },     /* v_rsq_f32 */
    { 0x29ul, 0x35ul },     /* v_sin_f32 */
    { 0x2aul, 0x36ul },     /* v_cos_f32 */
    /* Pixel shader 3.0, v#[aL]: V_MOVRELS_B32, VOP1_Real_vi 37h against
     * VOP1_Real_gfx6_gfx7 43h. */
    { 0x37ul, 0x43ul },     /* v_movrels_b32 */
    /* Vertex shaders: expp, frc and the address register. */
    { 0x08ul, 0x08ul },     /* v_cvt_i32_f32 */
    { 0x1ful, 0x24ul }      /* v_floor_f32 */
};

/* VOP3Instructions.td / VOP2Instructions.td: VI's VOP3-only
 * v_cvt_pkrtz_f16_f32 (296h) is CI's VOP2 2Fh, which VOP3 encodes at
 * 100h + 2Fh. The rest are VOP3-only on both (aco_opcodes.py; vop3.s
 * v_mad_f32 D1C1h against D282h, v_cubeid_f32 D1C4h against D288h). */
static const struct cik_op_map cik_vop3[] = {
    { 0x296ul, 0x12ful },   /* v_cvt_pkrtz_f16_f32 */
    { 0x1c1ul, 0x141ul },   /* v_mad_f32 */
    { 0x1c4ul, 0x144ul },   /* v_cubeid_f32 */
    { 0x1c5ul, 0x145ul },   /* v_cubesc_f32 */
    { 0x1c6ul, 0x146ul },   /* v_cubetc_f32 */
    { 0x1c7ul, 0x147ul }    /* v_cubema_f32 */
};

/* Where VOP3 holds the other formats' opcodes: VOPC from 0 on both,
 * VOP2 from 100h on both, VOP1 from 140h on VI and 180h on CI. */
#define CIK_VOP3_VOP2_BASE    0x100ul
#define CIK_VI_VOP3_VOP1_BASE 0x140ul
#define CIK_CI_VOP3_VOP1_BASE 0x180ul
#define CIK_VI_VOP3_VOP1_END  0x1c0ul

/* SMEM (GFX8) against SMRD (GFX6/7), aco_assembler.cpp's two emitters:
 * SMEM 110000 op[25:18] imm[17] glc[16] sdata[12:6] sbase/2[5:0], then a
 * byte offset; SMRD 11000 op[26:22] sdst[21:15] sbase/2[14:9] imm[8]
 * offset/4[7:0]. The s_load_dwordx2/x4/x8 opcodes (1-3) are the same. */
#define CIK_SMEM_MASK         0xfc000000ul
#define CIK_SMEM_PREFIX       0xc0000000ul
#define CIK_SMEM_IMM          0x00020000ul
#define CIK_SMEM_GLC          0x00010000ul
#define CIK_SMRD_PREFIX       0xc0000000ul
#define CIK_SMRD_IMM          0x00000100ul
#define CIK_SMRD_OFFSET_MAX   1020ul
#define CIK_S_NOP             0xbf800000ul

/* SOPInstructions.td: SOP1_Real_vi against SOP1_Real_gfx6_gfx7. */
static const struct cik_op_map cik_sop1[] = {
    { 0x00ul, 0x03ul },     /* s_mov_b32 */
    { 0x01ul, 0x04ul },     /* s_mov_b64 */
    { 0x07ul, 0x0aul },     /* s_wqm_b64 */
    { 0x20ul, 0x24ul }      /* s_and_saveexec_b64 (step 3b) */
};

/* SOP2 (directx9c-shader-model-3.md step 3b): SOP2_Real_vi against
 * SOP2_Real_gfx6_gfx7. GFX8 has no s_cselect pair before the logical
 * ops, so they sit two lower there. */
static const struct cik_op_map cik_sop2[] = {
    { 0x00ul, 0x00ul },     /* s_add_u32 */
    { 0x01ul, 0x01ul },     /* s_sub_u32 */
    { 0x04ul, 0x04ul },     /* s_addc_u32 (step 4c) */
    { 0x0dul, 0x0ful },     /* s_and_b64 */
    { 0x0ful, 0x11ul },     /* s_or_b64 */
    { 0x11ul, 0x13ul },     /* s_xor_b64 */
    { 0x13ul, 0x15ul }      /* s_andn2_b64 */
};

/* SOPC: s_cmp_*_u32, the same numbers on both. */
static const struct cik_op_map cik_sopc[] = {
    { 0x06ul, 0x06ul },     /* s_cmp_eq_u32 */
    { 0x07ul, 0x07ul },     /* s_cmp_lg_u32 */
    { 0x08ul, 0x08ul },     /* s_cmp_gt_u32 */
    { 0x09ul, 0x09ul },     /* s_cmp_ge_u32 */
    { 0x0aul, 0x0aul },     /* s_cmp_lt_u32 */
    { 0x0bul, 0x0bul }      /* s_cmp_le_u32 */
};

/* SOPP: the ones the shaders use, the same numbers on both. */
static const struct cik_op_map cik_sopp[] = {
    { 0x00ul, 0x00ul },     /* s_nop */
    { 0x01ul, 0x01ul },     /* s_endpgm */
    { 0x02ul, 0x02ul },     /* s_branch */
    { 0x04ul, 0x04ul },     /* s_cbranch_scc0 */
    { 0x05ul, 0x05ul },     /* s_cbranch_scc1 */
    { 0x06ul, 0x06ul },     /* s_cbranch_vccz */
    { 0x07ul, 0x07ul },     /* s_cbranch_vccnz */
    { 0x08ul, 0x08ul },     /* s_cbranch_execz */
    { 0x09ul, 0x09ul },     /* s_cbranch_execnz */
    { 0x0cul, 0x0cul }      /* s_waitcnt */
};

/* FLATInstructions.td: FLAT_Real_vi against FLAT_Real_ci. */
static const struct cik_op_map cik_flat[] = {
    { 0x1cul, 0x1cul },     /* flat_store_dword */
    { 0x17ul, 0x0eul }      /* flat_load_dwordx4 */
};

/* BUFInstructions.td: MUBUF_Real_vi against MUBUF_Real_gfx6_gfx7; the
 * vertex shaders' loads (vi_vs.c, vi_vsfetch.c). */
static const struct cik_op_map cik_mubuf[] = {
    { 0x03ul, 0x03ul },     /* buffer_load_format_xyzw */
    { 0x14ul, 0x0cul },     /* buffer_load_dword */
    { 0x17ul, 0x0eul }      /* buffer_load_dwordx4 */
};

#define CIK_COUNT(table) (sizeof(table) / sizeof(table[0]))

/* The CI opcode for vi, or 0xFFFFFFFF if the table has none. */
static v9x_u32 cik_map(const struct cik_op_map *table, v9x_u32 entries,
                       v9x_u32 vi)
{
    v9x_u32 index;

    for (index = 0ul; index < entries; ++index) {
        if (table[index].vi == vi) {
            return table[index].ci;
        }
    }
    return 0xfffffffful;
}

/* A VOPC opcode: VI's v_cmp_*_f32 and v_cmpx_*_f32 runs, 40h-5Fh, are
 * CI's 00h-1Fh in the same order (vop3.s v_cmp_lt_f32_e64 D041h against
 * D002h); v_cmp_eq_u32 is CAh on VI, C2h on CI. */
static v9x_u32 cik_vopc(v9x_u32 op)
{
    if (op >= 0x40ul && op <= 0x5ful) {
        return op - 0x40ul;
    }
    if (op == 0xcaul) {
        return 0xc2ul;
    }
    return 0xfffffffful;
}

/* A VOP3 opcode, by the format it promotes. */
static v9x_u32 cik_vop3_op(v9x_u32 op)
{
    v9x_u32 ci;

    if (op < CIK_VOP3_VOP2_BASE) {
        return cik_vopc(op);
    }
    if (op < CIK_VI_VOP3_VOP1_BASE) {
        ci = cik_map(cik_vop2, CIK_COUNT(cik_vop2), op - CIK_VOP3_VOP2_BASE);
        return ci == 0xfffffffful ? ci : CIK_VOP3_VOP2_BASE + ci;
    }
    if (op < CIK_VI_VOP3_VOP1_END) {
        ci = cik_map(cik_vop1, CIK_COUNT(cik_vop1),
                     op - CIK_VI_VOP3_VOP1_BASE);
        return ci == 0xfffffffful ? ci : CIK_CI_VOP3_VOP1_BASE + ci;
    }
    return cik_map(cik_vop3, CIK_COUNT(cik_vop3), op);
}

/*
 * One instruction at words[at]. Returns its length in dwords (literal
 * included), or 0 if it cannot be translated. remaining is how many
 * words are left from at; scratch an SGPR for a load's offset, or
 * CIK_NO_SCRATCH.
 */
static v9x_u32 cik_one(v9x_u32 *words, v9x_u32 remaining, int gfx6,
                       v9x_u32 scratch)
{
    v9x_u32 word = words[0];
    v9x_u32 op;
    v9x_u32 ci;

    /* VOPC: 0111110, op 24:17. */
    if ((word & CIK_VOP1_MASK) == CIK_VOPC_PREFIX) {
        op = (word >> 17) & 0xfful;
        ci = cik_vopc(op);
        if (ci == 0xfffffffful) {
            return 0ul;
        }
        words[0] = (word & ~(0xfful << 17)) | (ci << 17);
        return (word & 0x1fful) == CIK_LITERAL ? 2ul : 1ul;
    }

    /* VOP1: 0111111, op 16:9. */
    if ((word & CIK_VOP1_MASK) == CIK_VOP1_PREFIX) {
        op = (word >> 9) & 0xfful;
        ci = cik_map(cik_vop1, CIK_COUNT(cik_vop1), op);
        if (ci == 0xfffffffful) {
            return 0ul;
        }
        words[0] = (word & ~(0xfful << 9)) | (ci << 9);
        return (word & 0x1fful) == CIK_LITERAL ? 2ul : 1ul;
    }

    /* VOP2: bit 31 clear, op 30:25. */
    if ((word & CIK_VOP2_MASK) == 0ul) {
        op = (word >> 25) & 0x3ful;
        ci = cik_map(cik_vop2, CIK_COUNT(cik_vop2), op);
        if (ci == 0xfffffffful) {
            return 0ul;
        }
        words[0] = (word & ~(0x3ful << 25)) | (ci << 25);
        return (word & 0x1fful) == CIK_LITERAL ? 2ul : 1ul;
    }

    /* SOPP: 101111111, op 22:16. */
    if ((word & CIK_SOP1_MASK) == CIK_SOPP_PREFIX) {
        op = (word >> 16) & 0x7ful;
        if (cik_map(cik_sopp, CIK_COUNT(cik_sopp), op) == 0xfffffffful) {
            return 0ul;
        }
        return 1ul;
    }

    /* SOP1: 101111101, op 15:8. */
    if ((word & CIK_SOP1_MASK) == CIK_SOP1_PREFIX) {
        op = (word >> 8) & 0xfful;
        ci = cik_map(cik_sop1, CIK_COUNT(cik_sop1), op);
        if (ci == 0xfffffffful) {
            return 0ul;
        }
        words[0] = (word & ~(0xfful << 8)) | (ci << 8);
        return (word & 0xfful) == CIK_LITERAL ? 2ul : 1ul;
    }

    /* SOPC: 101111110, op 22:16, two 8-bit sources. */
    if ((word & CIK_SOP1_MASK) == CIK_SOPC_PREFIX) {
        op = (word >> 16) & 0x7ful;
        if (cik_map(cik_sopc, CIK_COUNT(cik_sopc), op) == 0xfffffffful) {
            return 0ul;
        }
        return ((word & 0xfful) == CIK_LITERAL ||
                ((word >> 8) & 0xfful) == CIK_LITERAL) ? 2ul : 1ul;
    }

    /* SOP2: 10, op 29:23 (SOPK and the forms above it start at 60h). */
    if ((word & CIK_SOP2_MASK) == CIK_SOP2_PREFIX &&
        ((word >> 23) & 0x7ful) < CIK_SOPK_FIRST) {
        op = (word >> 23) & 0x7ful;
        ci = cik_map(cik_sop2, CIK_COUNT(cik_sop2), op);
        if (ci == 0xfffffffful) {
            return 0ul;
        }
        words[0] = (word & ~(0x7ful << 23)) | (ci << 23);
        return ((word & 0xfful) == CIK_LITERAL ||
                ((word >> 8) & 0xfful) == CIK_LITERAL) ? 2ul : 1ul;
    }

    /* VINTRP: one dword, the prefix only. */
    if ((word & CIK_FORMAT6_MASK) == CIK_VI_VINTRP) {
        words[0] = (word & ~CIK_FORMAT6_MASK) | CIK_CI_VINTRP;
        return 1ul;
    }

    /* The rest are two dwords. */
    if (remaining < 2ul) {
        return 0ul;
    }

    if ((word & CIK_FORMAT6_MASK) == CIK_VI_EXP_PREFIX) {
        words[0] = (word & ~CIK_FORMAT6_MASK) | CIK_CI_EXP_PREFIX;
        return 2ul;
    }

    /* VOP3: 110100 (D0h-D3h). */
    if ((word & CIK_FORMAT6_MASK) == CIK_VOP3_PREFIX) {
        op = (word >> CIK_VI_VOP3_OP_SHIFT) & CIK_VI_VOP3_OP_MASK;
        ci = cik_vop3_op(op);
        if (ci == 0xfffffffful) {
            return 0ul;
        }
        words[0] = CIK_VOP3_PREFIX | (ci << CIK_CI_VOP3_OP_SHIFT) |
                   ((word & CIK_VI_VOP3_CLAMP) != 0ul ? CIK_CI_VOP3_CLAMP : 0ul) |
                   (word & CIK_VOP3_KEEP);
        return 2ul;
    }

    /* FLAT is CI's: GFX6 has no such encoding, so a program using it is
     * refused for SI rather than sent as something else. */
    if ((word & CIK_FORMAT6_MASK) == CIK_FLAT_PREFIX) {
        if (gfx6) {
            return 0ul;
        }
        op = (word >> CIK_FLAT_OP_SHIFT) & CIK_FLAT_OP_MASK;
        ci = cik_map(cik_flat, CIK_COUNT(cik_flat), op);
        if (ci == 0xfffffffful) {
            return 0ul;
        }
        words[0] = (word & ~(CIK_FLAT_OP_MASK << CIK_FLAT_OP_SHIFT)) |
                   (ci << CIK_FLAT_OP_SHIFT);
        return 2ul;
    }

    /* SMEM, two dwords, becomes SMRD and an s_nop, so the program keeps
     * its length and every branch its target. Only an immediate offset,
     * without GLC. One SMRD's immediate cannot hold goes through the
     * scratch SGPR where there is one: s_movk_i32, then SMRD with the
     * SGPR as a byte offset, two dwords again. */
    if ((word & CIK_SMEM_MASK) == CIK_SMEM_PREFIX) {
        v9x_u32 offset = words[1];

        op = (word >> 18) & 0xfful;
        if (op < 1ul || op > 3ul || (word & CIK_SMEM_IMM) == 0ul ||
            (word & CIK_SMEM_GLC) != 0ul || (offset & 3ul) != 0ul) {
            return 0ul;
        }
        if (offset > CIK_SMRD_OFFSET_MAX) {
            if (scratch == CIK_NO_SCRATCH || offset > CIK_S_MOVK_MAX) {
                return 0ul;
            }
            words[0] = CIK_S_MOVK_I32 | (scratch << 16) | offset;
            words[1] = CIK_SMRD_PREFIX | (op << 22) |
                       (((word >> 6) & 0x7ful) << 15) |
                       ((word & 0x3ful) << 9) | scratch;
            return 2ul;
        }
        words[0] = CIK_SMRD_PREFIX | (op << 22) |
                   (((word >> 6) & 0x7ful) << 15) | ((word & 0x3ful) << 9) |
                   CIK_SMRD_IMM | (offset >> 2);
        words[1] = CIK_S_NOP;
        return 2ul;
    }

    if ((word & CIK_FORMAT6_MASK) == CIK_MIMG_PREFIX) {
        op = (word >> 18) & 0x7ful;
        if (op != CIK_MIMG_SAMPLE && op != CIK_MIMG_SAMPLE_B &&
            op != CIK_MIMG_SAMPLE_L && op != CIK_MIMG_SAMPLE_D) {
            return 0ul;
        }
        return 2ul;
    }

    if ((word & CIK_FORMAT6_MASK) == CIK_MUBUF_PREFIX) {
        op = (word >> CIK_MUBUF_OP_SHIFT) & CIK_MUBUF_OP_MASK;
        ci = cik_map(cik_mubuf, CIK_COUNT(cik_mubuf), op);
        if (ci == 0xfffffffful || (word & CIK_MUBUF_FLAGS) != 0ul ||
            (words[1] & CIK_MUBUF_FLAGS2) != 0ul) {
            return 0ul;
        }
        words[0] = (word & ~(CIK_MUBUF_OP_MASK << CIK_MUBUF_OP_SHIFT)) |
                   (ci << CIK_MUBUF_OP_SHIFT);
        return 2ul;
    }

    /* DS: GFX8 op 24:17 and gds 16; GFX6/7 op 25:18 and gds 17; offset
     * 15:0 and the second word the same (DSInstructions.td DS_Real_vi
     * against DS_Real_gfx6_gfx7). Only ds_swizzle_b32, without GDS. */
    if ((word & CIK_FORMAT6_MASK) == CIK_DS_PREFIX) {
        if (((word >> CIK_VI_DS_OP_SHIFT) & 0xfful) != CIK_VI_DS_SWIZZLE ||
            (word & CIK_VI_DS_GDS) != 0ul) {
            return 0ul;
        }
        words[0] = CIK_DS_PREFIX | (CIK_CI_DS_SWIZZLE << CIK_CI_DS_OP_SHIFT) |
                   (word & 0xfffful);
        return 2ul;
    }

    return 0ul;
}

static v9x_status cik_translate(v9x_u32 *words, v9x_u32 count,
                                v9x_u32 *failed_at, int gfx6,
                                v9x_u32 scratch)
{
    v9x_u32 at = 0ul;
    v9x_u32 length;

    if (words == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    while (at < count) {
        length = cik_one(words + at, count - at, gfx6, scratch);
        if (length == 0ul || length > count - at) {
            if (failed_at != 0) {
                *failed_at = at;
            }
            return V9X_STATUS_UNSUPPORTED;
        }
        at += length;
    }
    return V9X_STATUS_OK;
}

v9x_status v9x_cik_shader_from_vi(v9x_u32 *words, v9x_u32 count,
                                  v9x_u32 *failed_at)
{
    return cik_translate(words, count, failed_at, 0, CIK_NO_SCRATCH);
}

v9x_status v9x_si_shader_from_vi(v9x_u32 *words, v9x_u32 count,
                                 v9x_u32 *failed_at)
{
    return cik_translate(words, count, failed_at, 1, CIK_NO_SCRATCH);
}

v9x_status v9x_si_vertex_from_vi(v9x_u32 *words, v9x_u32 count,
                                 v9x_u32 scratch, v9x_u32 *failed_at)
{
    if (scratch >= CIK_SI_SGPRS) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return cik_translate(words, count, failed_at, 1, scratch);
}
