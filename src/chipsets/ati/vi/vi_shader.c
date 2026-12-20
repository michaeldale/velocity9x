/*
 * GCN 3 instruction words and the bring-up shaders; see
 * include\velocity9x\vi_shader.h.
 */
#include "velocity9x/vi_shader.h"

#define V9X_VI_VOP1_PREFIX 0x7e000000ul
#define V9X_VI_VOPC_PREFIX 0x7c000000ul
#define V9X_VI_EXP_PREFIX  0xc4000000ul
#define V9X_VI_EXP_ALL     0x0000000ful
#define V9X_VI_EXP_DONE    0x00000800ul
#define V9X_VI_EXP_VM      0x00001000ul
/* FLAT's prefix and FLAT_STORE_DWORD (1Ch) in op 24:18. */
#define V9X_VI_FLAT_STORE_DWORD 0xdc700000ul
/* FLAT_LOAD_DWORDX4 (17h). */
#define V9X_VI_FLAT_LOAD_DWORDX4 0xdc5c0000ul
#define V9X_VI_SOPP_WAITCNT     0xbf8c0000ul
#define V9X_VI_SOPP_NOP         0xbf800000ul
#define V9X_VI_SOPP_CBRANCH_EXECZ 0xbf880000ul
#define V9X_VI_EXP_COMPR        0x00000400ul
/* VOP3 (GFX8): 110100 op[25:16] ... vdst[7:0], then src0[8:0]
 * src1[17:9] src2[26:18]; v_cvt_pkrtz_f16_f32 is op 296h. */
#define V9X_VI_VOP3_PREFIX      0xd0000000ul
#define V9X_VI_VOP3_CVT_PKRTZ   0x296ul
/* EXP target 9, null: no output, for the done a killed wave owes. */
#define V9X_VI_EXP_NULL         9ul
/* The built PS's temporaries (vi_shader.h). */
#define V9X_VI_PS_TEMP          16ul
#define V9X_VI_PS_SUM           17ul
#define V9X_VI_PS_REF           18ul
#define V9X_VI_PS_FOG_FACTOR    19ul
#define V9X_VI_SOP1_MOV_B32     0xbe800000ul
#define V9X_VI_VINTRP_PREFIX    0xd4000000ul
/* MIMG's prefix and IMAGE_SAMPLE (20h) in op 24:18. */
#define V9X_VI_IMAGE_SAMPLE     0xf0800000ul
#define V9X_VI_DMASK_RGBA       0xful
/* The textured PS's SGPRs (vi_shader.h). */
#define V9X_VI_TEXTURE_T_SGPR   0ul
#define V9X_VI_TEXTURE_S_SGPR   8ul
/* Where the textured PS keeps its exact EXEC while it samples in whole-
 * quad mode: s14-s15, free after PRIM_MASK in s12 (24 SGPRs). */
#define V9X_VI_TEXTURE_EXEC_SGPR 14ul
#define V9X_VI_SOP1_OP_MOV_B64  1ul
#define V9X_VI_SOP1_OP_WQM_B64  7ul
/* 1/255 as an IEEE single, the D3DCOLOR byte scale. */
#define V9X_VI_FLOAT_1_OVER_255 0x3b808081ul
/* TL vertex: sx, sy, sz, rhw in the first 16 bytes, D3DCOLOR at 16. */
#define V9X_VI_TL_SHIFT         5ul
#define V9X_VI_TL_COLOUR_OFFSET 16ul
/* The probe address's user SGPRs, after the four each solid shader has. */
#define V9X_VI_PROBE_SGPR_LO    4ul
#define V9X_VI_PROBE_SGPR_HI    5ul

v9x_u32 v9x_vi_vop1(v9x_u32 op, v9x_u32 vdst, v9x_u32 src0)
{
    return V9X_VI_VOP1_PREFIX | ((vdst & 0xfful) << 17) |
           ((op & 0xfful) << 9) | (src0 & 0x1fful);
}

v9x_u32 v9x_vi_vop2(v9x_u32 op, v9x_u32 vdst, v9x_u32 src0, v9x_u32 vsrc1)
{
    return ((op & 0x3ful) << 25) | ((vdst & 0xfful) << 17) |
           ((vsrc1 & 0xfful) << 9) | (src0 & 0x1fful);
}

v9x_u32 v9x_vi_vopc(v9x_u32 op, v9x_u32 src0, v9x_u32 vsrc1)
{
    return V9X_VI_VOPC_PREFIX | ((op & 0xfful) << 17) |
           ((vsrc1 & 0xfful) << 9) | (src0 & 0x1fful);
}

v9x_u32 v9x_vi_exp(v9x_u32 target, int done, int vm, v9x_u32 v0, v9x_u32 v1,
                   v9x_u32 v2, v9x_u32 v3, v9x_u32 *out)
{
    out[0] = V9X_VI_EXP_PREFIX | ((target & 0x3ful) << 4) | V9X_VI_EXP_ALL |
             (done ? V9X_VI_EXP_DONE : 0ul) | (vm ? V9X_VI_EXP_VM : 0ul);
    out[1] = (v0 & 0xfful) | ((v1 & 0xfful) << 8) | ((v2 & 0xfful) << 16) |
             ((v3 & 0xfful) << 24);
    return 2ul;
}

v9x_u32 v9x_vi_flat_store_dword(v9x_u32 vaddr, v9x_u32 vdata, v9x_u32 *out)
{
    out[0] = V9X_VI_FLAT_STORE_DWORD;
    out[1] = (vaddr & 0xfful) | ((vdata & 0xfful) << 8);
    return 2ul;
}

v9x_u32 v9x_vi_flat_load_dwordx4(v9x_u32 vaddr, v9x_u32 vdst, v9x_u32 *out)
{
    out[0] = V9X_VI_FLAT_LOAD_DWORDX4;
    out[1] = (vaddr & 0xfful) | ((vdst & 0xfful) << 24);
    return 2ul;
}

v9x_u32 v9x_vi_s_waitcnt(v9x_u32 simm16)
{
    return V9X_VI_SOPP_WAITCNT | (simm16 & 0xfffful);
}

v9x_u32 v9x_vi_s_nop(v9x_u32 simm16)
{
    return V9X_VI_SOPP_NOP | (simm16 & 0xfffful);
}

v9x_u32 v9x_vi_exp_compr(v9x_u32 target, int done, int vm, v9x_u32 v01,
                         v9x_u32 v23, v9x_u32 *out)
{
    out[0] = V9X_VI_EXP_PREFIX | ((target & 0x3ful) << 4) | V9X_VI_EXP_ALL |
             V9X_VI_EXP_COMPR | (done ? V9X_VI_EXP_DONE : 0ul) |
             (vm ? V9X_VI_EXP_VM : 0ul);
    out[1] = (v01 & 0xfful) | ((v23 & 0xfful) << 8);
    return 2ul;
}

v9x_u32 v9x_vi_cvt_pkrtz(v9x_u32 vdst, v9x_u32 src0, v9x_u32 src1,
                         v9x_u32 *out)
{
    out[0] = V9X_VI_VOP3_PREFIX | (V9X_VI_VOP3_CVT_PKRTZ << 16) |
             (vdst & 0xfful);
    out[1] = (src0 & 0x1fful) | ((src1 & 0x1fful) << 9);
    return 2ul;
}

v9x_u32 v9x_vi_s_cbranch_execz(v9x_u32 simm16)
{
    return V9X_VI_SOPP_CBRANCH_EXECZ | (simm16 & 0xfffful);
}

v9x_u32 v9x_vi_exp_null_done(v9x_u32 *out)
{
    out[0] = V9X_VI_EXP_PREFIX | (V9X_VI_EXP_NULL << 4) | V9X_VI_EXP_DONE |
             V9X_VI_EXP_VM;
    out[1] = 0ul;
    return 2ul;
}

v9x_u32 v9x_vi_s_mov_m0(v9x_u32 ssrc)
{
    return V9X_VI_SOP1_MOV_B32 | (V9X_VI_M0 << 16) | (ssrc & 0xfful);
}

v9x_u32 v9x_vi_s_mov_b64(v9x_u32 sdst, v9x_u32 ssrc)
{
    return V9X_VI_SOP1_MOV_B32 | ((sdst & 0x7ful) << 16) |
           (V9X_VI_SOP1_OP_MOV_B64 << 8) | (ssrc & 0xfful);
}

v9x_u32 v9x_vi_s_wqm_b64(v9x_u32 sdst, v9x_u32 ssrc)
{
    return V9X_VI_SOP1_MOV_B32 | ((sdst & 0x7ful) << 16) |
           (V9X_VI_SOP1_OP_WQM_B64 << 8) | (ssrc & 0xfful);
}

v9x_u32 v9x_vi_image_sample(v9x_u32 vdata, v9x_u32 vaddr, v9x_u32 srsrc,
                            v9x_u32 ssamp, v9x_u32 dmask, v9x_u32 *out)
{
    out[0] = V9X_VI_IMAGE_SAMPLE | ((dmask & 0xful) << 8);
    out[1] = (vaddr & 0xfful) | ((vdata & 0xfful) << 8) |
             (((srsrc / 4ul) & 0x1ful) << 16) |
             (((ssamp / 4ul) & 0x1ful) << 21);
    return 2ul;
}

v9x_u32 v9x_vi_vintrp(v9x_u32 op, v9x_u32 vdst, v9x_u32 vsrc, v9x_u32 attr,
                      v9x_u32 chan)
{
    return V9X_VI_VINTRP_PREFIX | ((vdst & 0xfful) << 18) |
           ((op & 3ul) << 16) | ((attr & 0x3ful) << 10) |
           ((chan & 3ul) << 8) | (vsrc & 0xfful);
}

v9x_u32 v9x_vi_vop3(v9x_u32 op, v9x_u32 vdst, v9x_u32 src0, v9x_u32 src1,
                    v9x_u32 src2, v9x_u32 mods, v9x_u32 *out)
{
    out[0] = V9X_VI_VOP3_PREFIX | ((op & 0x3fful) << 16) |
             ((mods & V9X_VI_CLAMP) != 0ul ? 0x8000ul : 0ul) |
             ((mods & 7ul) << 8) | (vdst & 0xfful);
    out[1] = (src0 & 0x1fful) | ((src1 & 0x1fful) << 9) |
             ((src2 & 0x1fful) << 18) | (((mods >> 8) & 3ul) << 27) |
             (((mods >> 3) & 7ul) << 29);
    return 2ul;
}

/* SMEM's prefix and its immediate-offset bit. */
#define V9X_VI_SMEM_PREFIX      0xc0000000ul
#define V9X_VI_SMEM_IMM         0x00020000ul
/* The largest offset SMRD's 8-bit dword field holds. */
#define V9X_VI_SMEM_OFFSET_MAX  1020ul

v9x_u32 v9x_vi_s_load(v9x_u32 dwords, v9x_u32 sdst, v9x_u32 sbase,
                      v9x_u32 offset, v9x_u32 *out)
{
    v9x_u32 op;

    if (dwords == 2ul) {
        op = 1ul;
    } else if (dwords == 4ul) {
        op = 2ul;
    } else if (dwords == 8ul) {
        op = 3ul;
    } else {
        return 0ul;
    }
    if ((offset & 3ul) != 0ul || offset > V9X_VI_SMEM_OFFSET_MAX ||
        (sbase & 1ul) != 0ul || sdst > 101ul) {
        return 0ul;
    }
    out[0] = V9X_VI_SMEM_PREFIX | (op << 18) | V9X_VI_SMEM_IMM |
             ((sdst & 0x7ful) << 6) | ((sbase >> 1) & 0x3ful);
    out[1] = offset;
    return 2ul;
}

/* Vertex 1 takes x2 and vertex 2 takes y2: v_cndmask picks its second
 * operand where VCC is set, its first elsewhere. Both operands are VGPRs:
 * VCC is v_cndmask's one constant-bus read, and an SGPR operand as well
 * made every lane take the first operand on Carrizo (V9XCZ3D's probe VS,
 * M-XP7053: all three corners came out (x1, y1), VCC correct). Leaves x in
 * v1, y in v3, 0 in v4 and 1.0 in v5. */
static v9x_u32 v9x_vi_solid_vs_position(v9x_u32 *out)
{
    v9x_u32 count = 0ul;

    out[count++] = v9x_vi_vopc(V9X_VI_VOPC_CMP_EQ_U32, V9X_VI_INLINE_INT(1),
                               0ul);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 1ul, 0ul);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 2ul, 2ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_CNDMASK_B32, 1ul, V9X_VI_VGPR(1),
                               2ul);
    out[count++] = v9x_vi_vopc(V9X_VI_VOPC_CMP_EQ_U32, V9X_VI_INLINE_INT(2),
                               0ul);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 3ul, 1ul);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 4ul, 3ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_CNDMASK_B32, 3ul, V9X_VI_VGPR(3),
                               4ul);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 4ul, V9X_VI_INLINE_INT(0));
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 5ul, V9X_VI_FLOAT_1);
    return count;
}

/* The parameter export the hardware pairs with the position carries
 * nothing the pixel shader reads. */
static v9x_u32 v9x_vi_solid_vs_exports(v9x_u32 *out)
{
    v9x_u32 count = 0ul;

    count += v9x_vi_exp(V9X_VI_EXP_PARAM0, 0, 0, 4ul, 4ul, 4ul, 4ul,
                        out + count);
    count += v9x_vi_exp(V9X_VI_EXP_POS0, 1, 0, 1ul, 3ul, 4ul, 5ul,
                        out + count);
    out[count++] = V9X_VI_S_ENDPGM;
    return count;
}

v9x_u32 v9x_vi_shader_solid_vs(v9x_u32 *out)
{
    v9x_u32 count = v9x_vi_solid_vs_position(out);

    return count + v9x_vi_solid_vs_exports(out + count);
}

/* The colour export is the pixel shader's last, so it carries done, and vm
 * (the valid mask) as every pixel shader's final export must. */
v9x_u32 v9x_vi_shader_solid_ps(v9x_u32 *out)
{
    v9x_u32 count = 0ul;
    v9x_u32 index;

    for (index = 0ul; index < 4ul; ++index) {
        out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, index, index);
    }
    count += v9x_vi_exp(V9X_VI_EXP_MRT0, 1, 1, 0ul, 1ul, 2ul, 3ul,
                        out + count);
    out[count++] = V9X_VI_S_ENDPGM;
    return count;
}

/* The store is waited for before the solid body, so a wave that dies in
 * its exports has still left its marker. */
v9x_u32 v9x_vi_shader_probe_vs(v9x_u32 *out)
{
    v9x_u32 count = 0ul;

    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 6ul, V9X_VI_PROBE_SGPR_LO);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 7ul, V9X_VI_PROBE_SGPR_HI);
    count += v9x_vi_flat_store_dword(6ul, 0ul, out + count);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_AND_B32, 6ul, V9X_VI_INLINE_INT(3),
                               0ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_LSHLREV_B32, 6ul,
                               V9X_VI_INLINE_INT(2), 6ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 6ul, V9X_VI_PROBE_SGPR_LO,
                               6ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 6ul,
                               V9X_VI_INLINE_INT(16), 6ul);
    count += v9x_vi_flat_store_dword(6ul, 0ul, out + count);
    out[count++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);
    count += v9x_vi_solid_vs_position(out + count);

    /* The position as computed: x 16 bytes on, y 16 more. VCC is free
     * again once the v_cndmasks have run. */
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 6ul,
                               V9X_VI_INLINE_INT(16), 6ul);
    count += v9x_vi_flat_store_dword(6ul, 1ul, out + count);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 6ul,
                               V9X_VI_INLINE_INT(16), 6ul);
    count += v9x_vi_flat_store_dword(6ul, 3ul, out + count);

    /* What the selects read: v2 (x2), and VCC as the first compare sets
     * it, 1.0 from v5 where set. v4 is put back to the 0 the exports
     * carry. */
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 6ul,
                               V9X_VI_INLINE_INT(16), 6ul);
    count += v9x_vi_flat_store_dword(6ul, 2ul, out + count);
    out[count++] = v9x_vi_vopc(V9X_VI_VOPC_CMP_EQ_U32, V9X_VI_INLINE_INT(1),
                               0ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_CNDMASK_B32, 4ul,
                               V9X_VI_INLINE_INT(0), 5ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 6ul,
                               V9X_VI_INLINE_INT(16), 6ul);
    count += v9x_vi_flat_store_dword(6ul, 4ul, out + count);
    out[count++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 4ul, V9X_VI_INLINE_INT(0));
    return count + v9x_vi_solid_vs_exports(out + count);
}

v9x_u32 v9x_vi_shader_probe_ps(v9x_u32 *out)
{
    v9x_u32 count = 0ul;

    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 4ul, V9X_VI_PROBE_SGPR_LO);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 5ul, V9X_VI_PROBE_SGPR_HI);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 6ul, 0ul);
    count += v9x_vi_flat_store_dword(4ul, 6ul, out + count);
    out[count++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);
    return count + v9x_vi_shader_solid_ps(out + count);
}

/* The vertex's address is s0:s1 + 32 x VertexID, carried into the high
 * dword: v_addc's inline 0 keeps VCC its one constant-bus read. FLAT has
 * no offset on GFX8, so the second half's address is computed too. */
/* GFX9's FLAT DW1 SADDR, 22:16: 7Fh, "off", as LLVM encodes every FLAT
 * instruction on GFX9 (the Cezanne). GFX8 has nothing there, and its DW0
 * bits GFX9 gave the offset and SEG to are 0, GFX9's FLAT segment with no
 * offset, so DW1 is the only word that differs. */
#define V9X_VI_FLAT_SADDR_OFF_GFX9  0x007f0000ul
#define V9X_VI_FLAT_PREFIX_MASK     0xfc000000ul
#define V9X_VI_FLAT_PREFIX          0xdc000000ul

v9x_u32 v9x_vi_shader_tl_vs_gfx9(v9x_u32 *out)
{
    v9x_u32 count = v9x_vi_shader_tl_vs(out);
    v9x_u32 index;

    /* The TL VS's words are all VOP1, VOP2 with literals, SOPP and FLAT;
     * a literal (1/255, 3B808081h) never carries FLAT's prefix, so the
     * FLAT instructions are found by their first word. */
    for (index = 0ul; index + 1ul < count; ++index) {
        if ((out[index] & V9X_VI_FLAT_PREFIX_MASK) == V9X_VI_FLAT_PREFIX) {
            out[index + 1ul] |= V9X_VI_FLAT_SADDR_OFF_GFX9;
            ++index;
        }
    }
    return count;
}

v9x_u32 v9x_vi_shader_tl_vs(v9x_u32 *out)
{
    static const v9x_u32 channel_op[4] = {
        V9X_VI_VOP1_CVT_F32_UBYTE0, V9X_VI_VOP1_CVT_F32_UBYTE1,
        V9X_VI_VOP1_CVT_F32_UBYTE2, V9X_VI_VOP1_CVT_F32_UBYTE3
    };
    /* Bytes 0-3 land in v1, v2, v7, v8, the address VGPRs, free once the
     * loads are done: memory order, so the CB writes a D3DCOLOR's bytes
     * back where they were and nothing swizzles (vi_shader.h). */
    static const v9x_u32 channel_vgpr[4] = { 1ul, 2ul, 7ul, 8ul };
    v9x_u32 count = 0ul;
    v9x_u32 index;

    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_LSHLREV_B32, 1ul,
                               V9X_VI_INLINE_INT(V9X_VI_TL_SHIFT), 0ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 1ul, 0ul, 1ul);
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 2ul, 1ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADDC_U32, 2ul, V9X_VI_INLINE_INT(0),
                               2ul);
    count += v9x_vi_flat_load_dwordx4(1ul, 3ul, out + count);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_U32, 7ul,
                               V9X_VI_INLINE_INT(V9X_VI_TL_COLOUR_OFFSET), 1ul);
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADDC_U32, 8ul, V9X_VI_INLINE_INT(0),
                               2ul);
    count += v9x_vi_flat_load_dwordx4(7ul, 9ul, out + count);
    out[count++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);

    /* D3DCOLOR is A8R8G8B8: blue the low byte. Each byte to a float, then
     * scaled by 1/255, the literal the one constant-bus read. Only alpha's
     * place matters to the hardware (w, for the blend and the alpha test);
     * the other three are the target's bytes in order. */
    for (index = 0ul; index < 4ul; ++index) {
        out[count++] = v9x_vi_vop1(channel_op[index], channel_vgpr[index],
                                   V9X_VI_VGPR(9));
    }
    for (index = 0ul; index < 4ul; ++index) {
        out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, channel_vgpr[index],
                                   V9X_VI_LITERAL, channel_vgpr[index]);
        out[count++] = V9X_VI_FLOAT_1_OVER_255;
    }
    count += v9x_vi_exp(V9X_VI_EXP_PARAM0, 0, 0, 1ul, 2ul, 7ul, 8ul,
                        out + count);

    /* Parameter 2: the specular's bytes (v10) into v13-v16, as the
     * diffuse's; its alpha byte is the fog factor the core leaves there.
     * New VGPRs rather than the exported ones: those are not the shader's
     * again until the export has read them. */
    for (index = 0ul; index < 3ul; ++index) {
        out[count++] = v9x_vi_vop1(channel_op[index], 13ul + index,
                                   V9X_VI_VGPR(10));
    }
    for (index = 0ul; index < 3ul; ++index) {
        out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, 13ul + index,
                                   V9X_VI_LITERAL, 13ul + index);
        out[count++] = V9X_VI_FLOAT_1_OVER_255;
    }
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_CVT_F32_UBYTE3, 16ul,
                               V9X_VI_VGPR(10));
    out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, 16ul, V9X_VI_LITERAL, 16ul);
    out[count++] = V9X_VI_FLOAT_1_OVER_255;
    count += v9x_vi_exp(V9X_VI_EXP_PARAM0 + 2ul, 0, 0, 13ul, 14ul, 15ul, 16ul,
                        out + count);

    /* Parameter 1: tu and tv as loaded (v11, v12), then 0 and 1.0 in the
     * colour and specular VGPRs, free after the conversions. */
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 9ul, V9X_VI_INLINE_INT(0));
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 10ul, V9X_VI_FLOAT_1);
    count += v9x_vi_exp(V9X_VI_EXP_PARAM0 + 1ul, 0, 0, 11ul, 12ul, 9ul, 10ul,
                        out + count);
    count += v9x_vi_exp(V9X_VI_EXP_POS0, 1, 0, 3ul, 4ul, 5ul, 6ul,
                        out + count);
    out[count++] = V9X_VI_S_ENDPGM;
    return count;
}

/* Parameter attr's channels first..first+count-1 into consecutive VGPRs
 * from vdst, perspective-correct from v0:v1. */
static v9x_u32 v9x_vi_interp(v9x_u32 vdst, v9x_u32 attr, v9x_u32 channels,
                             v9x_u32 *out)
{
    v9x_u32 count = 0ul;
    v9x_u32 chan;

    for (chan = 0ul; chan < channels; ++chan) {
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P1_F32, vdst + chan, 0ul,
                                     attr, chan);
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P2_F32, vdst + chan, 1ul,
                                     attr, chan);
    }
    return count;
}

/* GCN 3 wants one wait state between a SALU write of M0 and a v_interp
 * that reads it; s_nop 0 is that one. Leaves the colour in v2-v5. */
static v9x_u32 v9x_vi_gouraud_ps_body(v9x_u32 *out)
{
    v9x_u32 count = 0ul;

    out[count++] = v9x_vi_s_mov_m0(0ul);
    out[count++] = v9x_vi_s_nop(0ul);
    return count + v9x_vi_interp(2ul, 0ul, 4ul, out + count);
}

v9x_u32 v9x_vi_shader_gouraud_ps(v9x_u32 *out)
{
    return v9x_vi_shader_d3d_ps(V9X_VI_PS_COLOUR, 0, out);
}

/* The pixels' EXEC kept, then whole-quad mode: the sampler takes the level
 * of detail from the differences across each 2x2 quad, and on a
 * triangle's edge the quad's pixels outside it are lanes EXEC leaves off
 * unless WQM turns them on, so their texcoords are garbage and the level
 * is anyone's. One level hides it; a mip chain drew 3DMark 2000's
 * triangle edges as lines of a wrong level (M-XP7053 boot 31, gone with
 * the mip filter off at boot 32). radeonsi does the same for any shader
 * sampling with an implicit level. Then M0 from PRIM_MASK in s12, after
 * the descriptors, and parameter 1's u and v into v2 and v3. */
static v9x_u32 v9x_vi_texture_ps_head(v9x_u32 *out)
{
    v9x_u32 count = 0ul;
    v9x_u32 chan;

    out[count++] = v9x_vi_s_mov_b64(V9X_VI_TEXTURE_EXEC_SGPR, V9X_VI_EXEC);
    out[count++] = v9x_vi_s_wqm_b64(V9X_VI_EXEC, V9X_VI_EXEC);
    out[count++] = v9x_vi_s_mov_m0(V9X_VI_TEXTURE_USER_SGPRS);
    out[count++] = v9x_vi_s_nop(0ul);
    for (chan = 0ul; chan < 2ul; ++chan) {
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P1_F32, 2ul + chan, 0ul,
                                     1ul, chan);
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P2_F32, 2ul + chan, 1ul,
                                     1ul, chan);
    }
    return count;
}

/* The sample into v4-v7, waited for; then the pixels' own EXEC back, so
 * nothing after it - a kill, an export - acts for a helper lane. */
static v9x_u32 v9x_vi_texture_ps_sample(v9x_u32 *out)
{
    v9x_u32 count;

    count = v9x_vi_image_sample(4ul, 2ul, V9X_VI_TEXTURE_T_SGPR,
                                V9X_VI_TEXTURE_S_SGPR, V9X_VI_DMASK_RGBA, out);
    out[count++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);
    out[count++] = v9x_vi_s_mov_b64(V9X_VI_EXEC, V9X_VI_TEXTURE_EXEC_SGPR);
    return count;
}

v9x_u32 v9x_vi_shader_texture_ps(v9x_u32 *out)
{
    return v9x_vi_shader_d3d_ps(V9X_VI_PS_TEXTURE, 0, out);
}

v9x_u32 v9x_vi_shader_modulate_ps(v9x_u32 *out)
{
    return v9x_vi_shader_d3d_ps(V9X_VI_PS_MODULATE, 0, out);
}

/* A kill's branch to the null export, its offset patched once the tail's
 * place is known. */
static v9x_u32 v9x_vi_kill_branch(v9x_u32 *out, v9x_u32 at, v9x_u32 *branches,
                                  v9x_u32 *branch_count)
{
    branches[(*branch_count)++] = at;
    out[at] = v9x_vi_s_cbranch_execz(0ul);
    return 1ul;
}

/* The colour key on the texel in v4-v6: kept where the summed squared
 * differences from the key exceed the tolerance squared. */
static v9x_u32 v9x_vi_key_test(const struct v9x_vi_d3d_ps *ps, v9x_u32 *out)
{
    v9x_u32 count = 0ul;
    v9x_u32 chan;

    for (chan = 0ul; chan < 3ul; ++chan) {
        out[count++] = v9x_vi_vop2(V9X_VI_VOP2_SUBREV_F32, V9X_VI_PS_TEMP,
                                   V9X_VI_LITERAL, 4ul + chan);
        out[count++] = ps->key_colour[chan];
        out[count++] = v9x_vi_vop2(chan == 0ul ? V9X_VI_VOP2_MUL_F32
                                               : V9X_VI_VOP2_MAC_F32,
                                   V9X_VI_PS_SUM, V9X_VI_VGPR(V9X_VI_PS_TEMP),
                                   V9X_VI_PS_TEMP);
    }
    out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, V9X_VI_PS_REF,
                               V9X_VI_LITERAL);
    out[count++] = ps->key_tolerance2;
    out[count++] = v9x_vi_vopc(V9X_VI_VOPC_CMPX_LT_F32,
                               V9X_VI_VGPR(V9X_VI_PS_REF), V9X_VI_PS_SUM);
    return count;
}

v9x_u32 v9x_vi_shader_d3d_ps(v9x_u32 op, int specular, v9x_u32 *out)
{
    struct v9x_vi_d3d_ps ps;
    v9x_u32 index;

    for (index = 0ul; index < sizeof(ps) / sizeof(v9x_u32); ++index) {
        ((v9x_u32 *)&ps)[index] = 0ul;
    }
    ps.op = op;
    ps.specular = specular ? 1ul : 0ul;
    return v9x_vi_shader_d3d_ps_built(&ps, out);
}

/*
 * The two-unit body. SGPRs: s0:s1 the table, s2 PRIM_MASK, T# 0 s4-s11,
 * S# 0 s12-s15, T# 1 s16-s23, S# 1 s24-s27 (s_load x8 and x4 want their
 * first SGPR on a multiple of 4), the pixels' EXEC s28:s29. VGPRs: unit
 * 0's (u, v) v2:v3 and texel v4-v7, the diffuse and then the result
 * v8-v11, unit 1's texel v12-v15, the temporaries v16-v19, unit 1's
 * (u, v) v20:v21, free again for the specular. Both samples go in
 * whole-quad mode, as the one-unit PS's (v9x_vi_texture_ps_head).
 */
#define V9X_VI_TWO_T0_SGPR       4ul
#define V9X_VI_TWO_S0_SGPR       12ul
#define V9X_VI_TWO_T1_SGPR       16ul
#define V9X_VI_TWO_S1_SGPR       24ul
#define V9X_VI_TWO_EXEC_SGPR     28ul
#define V9X_VI_TWO_TABLE_SGPR    0ul
#define V9X_VI_TWO_PRIM_SGPR     2ul
#define V9X_VI_TWO_TEXEL0        4ul
#define V9X_VI_TWO_COLOUR        8ul
#define V9X_VI_TWO_TEXEL1        12ul
#define V9X_VI_TWO_UV1           20ul
#define V9X_VI_TWO_SPARE         20ul
#define V9X_VI_TWO_UV1_PARAM     3ul

/* One unit's combine of the texel from t into the colour in v8-v11. */
static v9x_u32 v9x_vi_two_unit_combine(v9x_u32 color_op, v9x_u32 alpha_op,
                                       v9x_u32 t, v9x_u32 *out)
{
    v9x_u32 count = 0ul;
    v9x_u32 c;
    v9x_u32 in;

    for (c = 0ul; c < 3ul; ++c) {
        in = V9X_VI_TWO_COLOUR + c;
        switch (color_op) {
        case V9X_VI_COMBINE_COLOR_REPLACE:
            out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, in,
                                       V9X_VI_VGPR(t + c));
            break;
        case V9X_VI_COMBINE_COLOR_MODULATE:
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, in,
                                       V9X_VI_VGPR(t + c), in);
            break;
        case V9X_VI_COMBINE_COLOR_DECAL:
            /* Cin += At (Ct - Cin): a v_subrev and a v_mac, as
             * DECALALPHA's. */
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_SUBREV_F32, V9X_VI_PS_TEMP,
                                       V9X_VI_VGPR(in), t + c);
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MAC_F32, in,
                                       V9X_VI_VGPR(V9X_VI_PS_TEMP), t + 3ul);
            break;
        default:
            /* ADD, saturated as Direct3D clamps a stage: the sum's
             * minimum with the inline 1.0. */
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_F32, in,
                                       V9X_VI_VGPR(t + c), in);
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MIN_F32, in,
                                       V9X_VI_FLOAT_1, in);
            break;
        }
    }
    in = V9X_VI_TWO_COLOUR + 3ul;
    if (alpha_op == V9X_VI_COMBINE_ALPHA_REPLACE) {
        out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, in,
                                   V9X_VI_VGPR(t + 3ul));
    } else if (alpha_op == V9X_VI_COMBINE_ALPHA_MODULATE) {
        out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, in,
                                   V9X_VI_VGPR(t + 3ul), in);
    }
    return count;
}

/* The table's descriptors, both units' coordinates and the diffuse, both
 * samples, then both combines: the colour in v8-v11. */
static v9x_u32 v9x_vi_two_unit_body(const struct v9x_vi_d3d_ps *ps,
                                    v9x_u32 *out)
{
    v9x_u32 count = 0ul;
    v9x_u32 chan;

    out[count++] = v9x_vi_s_mov_b64(V9X_VI_TWO_EXEC_SGPR, V9X_VI_EXEC);
    out[count++] = v9x_vi_s_wqm_b64(V9X_VI_EXEC, V9X_VI_EXEC);
    out[count++] = v9x_vi_s_mov_m0(V9X_VI_TWO_PRIM_SGPR);
    count += v9x_vi_s_load(8ul, V9X_VI_TWO_T0_SGPR, V9X_VI_TWO_TABLE_SGPR,
                           V9X_VI_TWO_UNIT_T0 * 4ul, out + count);
    count += v9x_vi_s_load(4ul, V9X_VI_TWO_S0_SGPR, V9X_VI_TWO_TABLE_SGPR,
                           V9X_VI_TWO_UNIT_S0 * 4ul, out + count);
    count += v9x_vi_s_load(8ul, V9X_VI_TWO_T1_SGPR, V9X_VI_TWO_TABLE_SGPR,
                           V9X_VI_TWO_UNIT_T1 * 4ul, out + count);
    count += v9x_vi_s_load(4ul, V9X_VI_TWO_S1_SGPR, V9X_VI_TWO_TABLE_SGPR,
                           V9X_VI_TWO_UNIT_S1 * 4ul, out + count);
    out[count++] = v9x_vi_s_nop(0ul);
    for (chan = 0ul; chan < 2ul; ++chan) {
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P1_F32, 2ul + chan, 0ul,
                                     1ul, chan);
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P2_F32, 2ul + chan, 1ul,
                                     1ul, chan);
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P1_F32,
                                     V9X_VI_TWO_UV1 + chan, 0ul,
                                     V9X_VI_TWO_UV1_PARAM, chan);
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P2_F32,
                                     V9X_VI_TWO_UV1 + chan, 1ul,
                                     V9X_VI_TWO_UV1_PARAM, chan);
    }
    count += v9x_vi_interp(V9X_VI_TWO_COLOUR, 0ul, 4ul, out + count);
    out[count++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);
    count += v9x_vi_image_sample(V9X_VI_TWO_TEXEL0, 2ul, V9X_VI_TWO_T0_SGPR,
                                 V9X_VI_TWO_S0_SGPR, V9X_VI_DMASK_RGBA,
                                 out + count);
    count += v9x_vi_image_sample(V9X_VI_TWO_TEXEL1, V9X_VI_TWO_UV1,
                                 V9X_VI_TWO_T1_SGPR, V9X_VI_TWO_S1_SGPR,
                                 V9X_VI_DMASK_RGBA, out + count);
    out[count++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);
    out[count++] = v9x_vi_s_mov_b64(V9X_VI_EXEC, V9X_VI_TWO_EXEC_SGPR);
    count += v9x_vi_two_unit_combine(ps->color_op[0], ps->alpha_op[0],
                                     V9X_VI_TWO_TEXEL0, out + count);
    count += v9x_vi_two_unit_combine(ps->color_op[1], ps->alpha_op[1],
                                     V9X_VI_TWO_TEXEL1, out + count);
    return count;
}

/*
 * Each op's body leaves its colour in four VGPRs from colour, and the
 * first VGPR past what it uses is where the specular goes. Direct3D's
 * order: the key on the texel, the texture blend, the specular, the fog,
 * the alpha test on what results.
 */
v9x_u32 v9x_vi_shader_d3d_ps_built(const struct v9x_vi_d3d_ps *ps,
                                   v9x_u32 *out)
{
    v9x_u32 branches[2];
    v9x_u32 branch_count = 0ul;
    v9x_u32 count;
    v9x_u32 pack;
    v9x_u32 colour;
    v9x_u32 spare;
    v9x_u32 chan;
    v9x_u32 index;

    if (ps->two_units != 0ul) {
        count = v9x_vi_two_unit_body(ps, out);
        colour = V9X_VI_TWO_COLOUR;
        spare = V9X_VI_TWO_SPARE;
    } else if (ps->op == V9X_VI_PS_COLOUR) {
        count = v9x_vi_gouraud_ps_body(out);
        colour = 2ul;
        spare = 6ul;
    } else {
        count = v9x_vi_texture_ps_head(out);
        if (ps->op == V9X_VI_PS_MODULATE || ps->op == V9X_VI_PS_DECALALPHA ||
            ps->op == V9X_VI_PS_INPUT) {
            count += v9x_vi_interp(8ul, 0ul, 4ul, out + count);
        }
        count += v9x_vi_texture_ps_sample(out + count);
        if (ps->key != 0ul) {
            count += v9x_vi_key_test(ps, out + count);
            count += v9x_vi_kill_branch(out, count, branches, &branch_count);
        }
        if (ps->op == V9X_VI_PS_MODULATE) {
            /* Texel times diffuse, both multiply operands VGPRs. With
             * alpha_texel the alpha stays the texel's (v7): DX5 MODULATE
             * on a texture with alpha ignores the diffuse's. */
            for (chan = 0ul; chan < (ps->alpha_texel != 0ul ? 3ul : 4ul);
                 ++chan) {
                out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, 4ul + chan,
                                           V9X_VI_VGPR(8ul + chan),
                                           4ul + chan);
            }
            spare = 12ul;
            colour = 4ul;
        } else if (ps->op == V9X_VI_PS_DECALALPHA) {
            /* diffuse += At (texel - diffuse) for B, G and R: a v_subrev
             * and a v_mac a channel, every operand a VGPR. The diffuse
             * alpha in v11 stays. */
            for (chan = 0ul; chan < 3ul; ++chan) {
                out[count++] = v9x_vi_vop2(V9X_VI_VOP2_SUBREV_F32,
                                           V9X_VI_PS_TEMP,
                                           V9X_VI_VGPR(8ul + chan),
                                           4ul + chan);
                out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MAC_F32, 8ul + chan,
                                           V9X_VI_VGPR(V9X_VI_PS_TEMP), 7ul);
            }
            spare = 12ul;
            colour = 8ul;
        } else if (ps->op == V9X_VI_PS_INPUT) {
            /* A decal stage: the diffuse in v8-v11 as it is, its alpha
             * the texel's (v7) with alpha_texel, else their product. */
            if (ps->alpha_texel != 0ul) {
                out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, 11ul,
                                           V9X_VI_VGPR(7ul));
            } else {
                out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, 11ul,
                                           V9X_VI_VGPR(7ul), 11ul);
            }
            spare = 12ul;
            colour = 8ul;
        } else {
            spare = 8ul;
            colour = 4ul;
        }
    }
    /* The specular add saturates, as Direct3D's does: the sum's minimum
     * with the inline 1.0. The export would clamp it anyway, but fog
     * comes first; unclamped, a sum over 1 came out too bright under fog
     * (V9XD32 T19 FfSpecFog on the Oland, docs\decisions\
     * 2026-11-25-t19-specular-saturate-before-fog.md). */
    if (ps->specular != 0ul) {
        count += v9x_vi_interp(spare, 2ul, 3ul, out + count);
        for (chan = 0ul; chan < 3ul; ++chan) {
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_ADD_F32, colour + chan,
                                       V9X_VI_VGPR(spare + chan),
                                       colour + chan);
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MIN_F32, colour + chan,
                                       V9X_VI_FLOAT_1, colour + chan);
        }
    }
    /* colour = fog + f (colour - fog), each channel a v_mac. */
    if (ps->fog != 0ul) {
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P1_F32, V9X_VI_PS_FOG_FACTOR,
                                     0ul, 2ul, 3ul);
        out[count++] = v9x_vi_vintrp(V9X_VI_VINTRP_P2_F32, V9X_VI_PS_FOG_FACTOR,
                                     1ul, 2ul, 3ul);
        for (chan = 0ul; chan < 3ul; ++chan) {
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_SUBREV_F32, V9X_VI_PS_TEMP,
                                       V9X_VI_LITERAL, colour + chan);
            out[count++] = ps->fog_colour[chan];
            out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, colour + chan,
                                       V9X_VI_LITERAL);
            out[count++] = ps->fog_colour[chan];
            out[count++] = v9x_vi_vop2(V9X_VI_VOP2_MAC_F32, colour + chan,
                                       V9X_VI_VGPR(V9X_VI_PS_TEMP),
                                       V9X_VI_PS_FOG_FACTOR);
        }
    }
    if (ps->alpha_test != 0ul) {
        out[count++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, V9X_VI_PS_REF,
                                   V9X_VI_LITERAL);
        out[count++] = ps->alpha_ref;
        out[count++] = v9x_vi_vopc(ps->alpha_func, V9X_VI_VGPR(colour + 3ul),
                                   V9X_VI_PS_REF);
        count += v9x_vi_kill_branch(out, count, branches, &branch_count);
    }
    /* The colour packed into two VGPRs free by now and exported
     * compressed (vi_shader.h). */
    pack = ps->op == V9X_VI_PS_COLOUR && ps->two_units == 0ul ? 0ul : 2ul;
    count += v9x_vi_cvt_pkrtz(pack, V9X_VI_VGPR(colour),
                              V9X_VI_VGPR(colour + 1ul), out + count);
    count += v9x_vi_cvt_pkrtz(pack + 1ul, V9X_VI_VGPR(colour + 2ul),
                              V9X_VI_VGPR(colour + 3ul), out + count);
    count += v9x_vi_exp_compr(V9X_VI_EXP_MRT0, 1, 1, pack, pack + 1ul,
                              out + count);
    out[count++] = V9X_VI_S_ENDPGM;
    if (branch_count != 0ul) {
        for (index = 0ul; index < branch_count; ++index) {
            out[branches[index]] =
                v9x_vi_s_cbranch_execz(count - branches[index] - 1ul);
        }
        count += v9x_vi_exp_null_done(out + count);
        out[count++] = V9X_VI_S_ENDPGM;
    }
    return count;
}
