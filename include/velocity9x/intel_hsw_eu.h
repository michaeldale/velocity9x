/*
 * Haswell (Gen7.5) EU instruction encoding: the subset a Direct3D pixel
 * shader needs.
 *
 * Phase E of docs\plans\intel-haswell-direct3d.md. Pure encoding, no I/O:
 * each 128-bit native instruction is built from the field tables of HSW
 * PRM Vol 7 ("Instruction Machine Formats": DW0 operation, DW1 destination,
 * DW2 source 0, DW3 source 1, and the separate 3-source layout), and a
 * decoder takes it apart again so every encoding is checked by round trip.
 *
 * Covered:
 *   - 1- and 2-source instructions, direct addressing, Align1 and Align16;
 *     an immediate is allowed as the last source only (Vol 7 "Imm32").
 *   - 3-source instructions (mad, lrp), which are Align16 only.
 *   - send, with the shared function ID in DW0 27:24 and the message
 *     descriptor plus EOT in DW3 (Vol 7 DW3 notes; Vol 2d MsgDescpt31).
 * Not covered: compaction, flags beyond f0.0/f0.1 selection; indirect
 * addressing only as below (V9X_HSW_EU_FILE_GRF_IND).
 *
 * The encodings are checked against the PRM's bit tables and by round
 * trip; none has executed on hardware.
 */
#ifndef VELOCITY9X_INTEL_HSW_EU_H
#define VELOCITY9X_INTEL_HSW_EU_H

#include "velocity9x/status.h"
#include "velocity9x/types.h"

/* Opcodes, Vol 7 "Opcode Encoding". */
#define V9X_HSW_EU_OP_MOV  ((v9x_u8)0x01u)
#define V9X_HSW_EU_OP_SEL  ((v9x_u8)0x02u)
#define V9X_HSW_EU_OP_AND  ((v9x_u8)0x05u)
#define V9X_HSW_EU_OP_OR   ((v9x_u8)0x06u)
#define V9X_HSW_EU_OP_CMP  ((v9x_u8)0x10u)
#define V9X_HSW_EU_OP_SEND ((v9x_u8)0x31u)
#define V9X_HSW_EU_OP_MATH ((v9x_u8)0x38u)
#define V9X_HSW_EU_OP_ADD  ((v9x_u8)0x40u)
#define V9X_HSW_EU_OP_MUL  ((v9x_u8)0x41u)
#define V9X_HSW_EU_OP_FRC  ((v9x_u8)0x43u)
#define V9X_HSW_EU_OP_RNDD ((v9x_u8)0x45u)
#define V9X_HSW_EU_OP_MAC  ((v9x_u8)0x48u)
#define V9X_HSW_EU_OP_DP4  ((v9x_u8)0x54u)
#define V9X_HSW_EU_OP_DP3  ((v9x_u8)0x56u)
#define V9X_HSW_EU_OP_LINE ((v9x_u8)0x59u)
#define V9X_HSW_EU_OP_PLN  ((v9x_u8)0x5au)
#define V9X_HSW_EU_OP_MAD  ((v9x_u8)0x5bu)
#define V9X_HSW_EU_OP_LRP  ((v9x_u8)0x5cu)
#define V9X_HSW_EU_OP_NOP  ((v9x_u8)0x7eu)

/*
 * Structured flow control, for the PS 3.0 kernels (H5b of docs\plans\
 * haswell-ps20-ps30-pixel-shaders.md). Gen7 encodes each as a two-source
 * instruction, destination and src0 null, src1 an immediate whose bits
 * are the jumps: JIP in DW3 15:0, UIP in DW3 31:16, each signed and
 * counted in 8-byte units, so one instruction is 2, relative to the
 * instruction itself. v9x_intel_hsw_eu_jumps packs them. Opcodes and
 * field places recalled from Mesa's brw_eu_defines.h and Gen7 brw_inst
 * (jip 111:96, uip 127:112, brw_jump_scale 2), not read in the PRM here
 * and not run on the HD 4600 when added. What each jumps to:
 *   IF      JIP: the ELSE + 1 (with an ELSE) or the ENDIF; UIP: the ENDIF.
 *   ELSE    JIP = UIP: the ENDIF.
 *   ENDIF   JIP: the next instruction (2).
 *   WHILE   JIP: the loop's first instruction (negative); Gen7 has no DO.
 *   BREAK   JIP: the end of the innermost block holding it (its ENDIF,
 *           ELSE or WHILE); UIP: the loop's WHILE.
 *   CONT    as BREAK, UIP the WHILE.
 */
#define V9X_HSW_EU_OP_IF    ((v9x_u8)0x22u)
#define V9X_HSW_EU_OP_ELSE  ((v9x_u8)0x24u)
#define V9X_HSW_EU_OP_ENDIF ((v9x_u8)0x25u)
#define V9X_HSW_EU_OP_WHILE ((v9x_u8)0x27u)
#define V9X_HSW_EU_OP_BREAK ((v9x_u8)0x28u)
#define V9X_HSW_EU_OP_CONT  ((v9x_u8)0x29u)
#define V9X_HSW_EU_JUMP_UNIT 2

/* ExecSize, DW0 23:21: log2 of the channel count. */
#define V9X_HSW_EU_EXEC_1  ((v9x_u8)0u)
#define V9X_HSW_EU_EXEC_2  ((v9x_u8)1u)
#define V9X_HSW_EU_EXEC_4  ((v9x_u8)2u)
#define V9X_HSW_EU_EXEC_8  ((v9x_u8)3u)
#define V9X_HSW_EU_EXEC_16 ((v9x_u8)4u)

/* Register files, DW1 RegFile fields. 10b is reserved. */
#define V9X_HSW_EU_FILE_ARF ((v9x_u8)0u)
#define V9X_HSW_EU_FILE_GRF ((v9x_u8)1u)
#define V9X_HSW_EU_FILE_IMM ((v9x_u8)3u)
/*
 * A GRF source by register-indirect addressing (AddrMode 1), for the vertex
 * shaders' c[a0.x + n] (src\chipsets\intel\hsw_vs11.c): src0 only, Align1
 * only. subnr names the address subregister a0.0-a0.7 the region starts
 * from and imm the signed byte offset added to it (10 bits, -512 to 511);
 * nr is not encoded. With vstride V9X_HSW_EU_VSTRIDE_VXH, width 1 and
 * hstride 0, channel n reads the dword at a0.(subnr + n) + imm bytes from
 * g0. The fields (src0 AddrMode 79, AddrSubRegNum 76:74, AddrImm 73:64)
 * and VxH are recalled from Mesa's Gen7 brw_inst and brw_VxH_indirect, not
 * read in the PRM here; the guest probe (V9XTNLP) is what checks them. On
 * the HD 4600 the immediate's bytes inside a register do not carry into
 * the register number (a0 at byte 16 of g27 plus 16 read g27 byte 0,
 * VsBoneCol3, 2026-12-19): an immediate is safe as whole registers only.
 */
#define V9X_HSW_EU_FILE_GRF_IND ((v9x_u8)0x81u)
/* The address register a0 as an ARF number; its eight 16-bit subregisters
 * at byte subnr 2n. */
#define V9X_HSW_EU_ARF_A0 ((v9x_u8)0x10u)

/*
 * Register types, DW1 "Source Register Type Encoding" (identical for the
 * destination). An immediate uses the Source Immediate Type Encoding, which
 * agrees for UD, D, UW, W and F and puts the packed vectors UV, VF and V at
 * 100b-110b; V9X_HSW_EU_TYPE_IMM_VF is that 101b.
 */
#define V9X_HSW_EU_TYPE_UD     ((v9x_u8)0u)
#define V9X_HSW_EU_TYPE_D      ((v9x_u8)1u)
#define V9X_HSW_EU_TYPE_UW     ((v9x_u8)2u)
#define V9X_HSW_EU_TYPE_W      ((v9x_u8)3u)
#define V9X_HSW_EU_TYPE_UB     ((v9x_u8)4u)
#define V9X_HSW_EU_TYPE_B      ((v9x_u8)5u)
#define V9X_HSW_EU_TYPE_F      ((v9x_u8)7u)
/* An immediate of eight signed 4-bit integers, element n in bits 4n+3:4n
 * (110b, above): channel n reads element n % 8 (Mesa brw_imm_v; used for
 * the pixel offsets of vPos, H5c). */
#define V9X_HSW_EU_TYPE_IMM_V  ((v9x_u8)6u)
/* Its unsigned twin UV (100b): eight 4-bit values 0-15. */
#define V9X_HSW_EU_TYPE_IMM_UV ((v9x_u8)4u)
#define V9X_HSW_EU_TYPE_IMM_VF ((v9x_u8)5u)

/* 3-source types, DW1 16:15 and 14:13. */
#define V9X_HSW_EU_TYPE3_F  ((v9x_u8)0u)
#define V9X_HSW_EU_TYPE3_D  ((v9x_u8)1u)
#define V9X_HSW_EU_TYPE3_UD ((v9x_u8)2u)

/* Region encodings, Vol 7 "Common Instruction Fields". */
#define V9X_HSW_EU_VSTRIDE_0 ((v9x_u8)0u)
#define V9X_HSW_EU_VSTRIDE_1 ((v9x_u8)1u)
#define V9X_HSW_EU_VSTRIDE_2 ((v9x_u8)2u)
#define V9X_HSW_EU_VSTRIDE_4 ((v9x_u8)3u)
#define V9X_HSW_EU_VSTRIDE_8 ((v9x_u8)4u)
#define V9X_HSW_EU_VSTRIDE_16 ((v9x_u8)5u)
/* An indirect region's VxH: a row a channel, each from its own address
 * subregister (V9X_HSW_EU_FILE_GRF_IND). */
#define V9X_HSW_EU_VSTRIDE_VXH ((v9x_u8)0xfu)
#define V9X_HSW_EU_WIDTH_1   ((v9x_u8)0u)
#define V9X_HSW_EU_WIDTH_2   ((v9x_u8)1u)
#define V9X_HSW_EU_WIDTH_4   ((v9x_u8)2u)
#define V9X_HSW_EU_WIDTH_8   ((v9x_u8)3u)
#define V9X_HSW_EU_WIDTH_16  ((v9x_u8)4u)
#define V9X_HSW_EU_HSTRIDE_0 ((v9x_u8)0u)
#define V9X_HSW_EU_HSTRIDE_1 ((v9x_u8)1u)
#define V9X_HSW_EU_HSTRIDE_2 ((v9x_u8)2u)
#define V9X_HSW_EU_HSTRIDE_4 ((v9x_u8)3u)

/* SrcMod. */
#define V9X_HSW_EU_MOD_NONE    ((v9x_u8)0u)
#define V9X_HSW_EU_MOD_ABS     ((v9x_u8)1u)
#define V9X_HSW_EU_MOD_NEG     ((v9x_u8)2u)
#define V9X_HSW_EU_MOD_NEG_ABS ((v9x_u8)3u)

/* The identity swizzle xyzw: ChanSel 11 10 01 00b. */
#define V9X_HSW_EU_SWIZZLE_XYZW ((v9x_u8)0xe4u)

/* Shared function IDs for send, Vol 2a "SFID". */
#define V9X_HSW_SFID_NULL       ((v9x_u8)0x0u)
#define V9X_HSW_SFID_SAMPLER    ((v9x_u8)0x2u)
#define V9X_HSW_SFID_GATEWAY    ((v9x_u8)0x3u)
#define V9X_HSW_SFID_DP_SAMPLER ((v9x_u8)0x4u)
#define V9X_HSW_SFID_DP_RC      ((v9x_u8)0x5u)
#define V9X_HSW_SFID_URB        ((v9x_u8)0x6u)
#define V9X_HSW_SFID_SPAWNER    ((v9x_u8)0x7u)
#define V9X_HSW_SFID_DP_DC0     ((v9x_u8)0xau)
#define V9X_HSW_SFID_PI         ((v9x_u8)0xbu)

/* Render target write message types, Vol 2d "Message Descriptor - Render
 * Target Write" 10:8. */
#define V9X_HSW_RT_SIMD16        ((v9x_u8)0u)
#define V9X_HSW_RT_SIMD16_REP    ((v9x_u8)1u)
#define V9X_HSW_RT_SIMD8_DUAL_LO ((v9x_u8)2u)
#define V9X_HSW_RT_SIMD8_DUAL_HI ((v9x_u8)3u)
#define V9X_HSW_RT_SIMD8_LO      ((v9x_u8)4u)
/* Data port render cache message type 17:14, Vol 7: Render Target Write. */
#define V9X_HSW_DP_RC_RT_WRITE   ((v9x_u8)0xcu)

/* Sampler SIMD modes, Vol 7 sampler message descriptor 18:17. */
#define V9X_HSW_SAMPLER_SIMD4X2 ((v9x_u8)0u)
#define V9X_HSW_SAMPLER_SIMD8   ((v9x_u8)1u)
#define V9X_HSW_SAMPLER_SIMD16  ((v9x_u8)2u)

/* Sampler message types, descriptor 16:12: sample 0 (every kernel before
 * PS 2.0) and sample_b 1, whose bias goes in the first parameter
 * register, before u, v and r. Both recalled from Mesa's
 * GFX5_SAMPLER_MESSAGE_SAMPLE_BIAS and its Gen7 sampler lowering, which
 * puts the bias or LOD first; not read in the PRM here and not measured
 * until H4 of docs\plans\haswell-ps20-ps30-pixel-shaders.md. */
#define V9X_HSW_SAMPLE          ((v9x_u8)0u)
#define V9X_HSW_SAMPLE_B        ((v9x_u8)1u)
/* sample_l 2 (the level first, then u v r) and sample_d 4 (each
 * coordinate followed by its d/dx and d/dy: u dudx dudy v dvdx dvdy, then
 * r's for 3D): GFX5_SAMPLER_MESSAGE_SAMPLE_LOD and _DERIVS and Mesa's
 * Gen7 TXL/TXD lowering, recalled for H5d, not read in the PRM. */
#define V9X_HSW_SAMPLE_L        ((v9x_u8)2u)
#define V9X_HSW_SAMPLE_D        ((v9x_u8)4u)
/* ld 7: integer texel u, the level, then v and r (Mesa's Gen7 TXF lowering:
 * "the parameters for LD are intermixed: u, lod, v, r"); the sampler
 * state is not read. Recalled for H5e2's pulled constants. */
#define V9X_HSW_SAMPLE_LD       ((v9x_u8)7u)

/*
 * One operand. For a GRF operand, nr is the register (0-127) and subnr the
 * byte offset within it (0-31; Align16 uses only bit 4). For ARF, nr and
 * subnr are the architecture register encoding. For IMM, imm holds the 32
 * bits and only type matters. hstride applies to the destination and, with
 * vstride and width, to Align1 sources. chan is the destination's channel
 * enable (Align16) or a source's swizzle (Align16).
 */
struct v9x_hsw_eu_operand {
    v9x_u8 file;
    v9x_u8 type;
    v9x_u8 nr;
    v9x_u8 subnr;
    v9x_u8 vstride;
    v9x_u8 width;
    v9x_u8 hstride;
    v9x_u8 mod;
    v9x_u8 chan;
    v9x_u8 rep;     /* 3-source replicate control */
    v9x_u32 imm;
};

struct v9x_hsw_eu_inst {
    v9x_u8 opcode;
    v9x_u8 exec_size;
    v9x_u8 align16;      /* AccessMode */
    v9x_u8 mask_disable; /* MaskCtrl = NoMask */
    v9x_u8 saturate;
    v9x_u8 pred_ctrl;
    v9x_u8 pred_inv;
    v9x_u8 cond_mod;     /* not send */
    v9x_u8 sfid;         /* send only: DW0 27:24 */
    v9x_u8 flag_reg;     /* f0 or f1 */
    v9x_u8 flag_subreg;
    v9x_u8 eot;          /* send only */
    v9x_u8 sources;      /* 1, 2 or 3 */
    struct v9x_hsw_eu_operand dst;
    struct v9x_hsw_eu_operand src0;
    struct v9x_hsw_eu_operand src1;
    struct v9x_hsw_eu_operand src2;
    v9x_u32 desc;        /* send only: MsgDescpt31 */
};

v9x_status v9x_intel_hsw_eu_encode(const struct v9x_hsw_eu_inst *inst,
                                   v9x_u32 out[4]);

v9x_status v9x_intel_hsw_eu_decode(const v9x_u32 in[4],
                                   struct v9x_hsw_eu_inst *inst);

/* A flow-control instruction's src1 immediate (above): jip and uip in
 * instructions, relative to the instruction, scaled to 8-byte units. */
v9x_u32 v9x_intel_hsw_eu_jumps(v9x_s32 jip, v9x_s32 uip);

/* MsgDescpt31: message length 28:25 (1-15), response length 24:20 (0-16),
 * header present 19, function control 18:0 (Vol 2d). */
v9x_status v9x_intel_hsw_eu_send_desc(v9x_u8 mlen, v9x_u8 rlen,
                                      v9x_u8 header, v9x_u32 function,
                                      v9x_u32 *desc);

/* Render target write function control: last RT 12, slot group 11,
 * message type 10:8, data port message type 17:14, binding table 7:0. */
v9x_status v9x_intel_hsw_eu_rt_write_fc(v9x_u8 last_rt, v9x_u8 slot_hi,
                                        v9x_u8 msg_type, v9x_u8 bti,
                                        v9x_u32 *function);

/* Sampler function control: SIMD mode 18:17, message type 16:12, sampler
 * index 11:8, binding table 7:0. Header present is the descriptor's bit. */
v9x_status v9x_intel_hsw_eu_sampler_fc(v9x_u8 simd, v9x_u8 msg_type,
                                       v9x_u8 sampler, v9x_u8 bti,
                                       v9x_u32 *function);

/*
 * Phase D pixel shader kernels, SIMD8, ending in a render target write to
 * binding table entry 0 with EOT. The colour payload goes in g112-g115,
 * the range Mesa requires an EOT send's payload to be in on Gen7 (the PRM
 * text read here does not state it). Each writes whole 4-dword
 * instructions into out (capacity in dwords) and reports the dwords used.
 */
#define V9X_HSW_PS_PAYLOAD_GRF ((v9x_u8)112u)

/* Four movs of rgba (IEEE float bit patterns) and the write. */
v9x_status v9x_intel_hsw_ps_kernel_constant(v9x_u32 *out, v9x_u32 capacity,
                                            const v9x_u32 rgba[4],
                                            v9x_u32 *used);

/* Four plns of attribute 0's planes, two components per register from
 * setup_grf (component c at register setup_grf + c / 2, byte (c % 2) * 16),
 * against the perspective pixel barycentrics in g2-g3; then the write. */
v9x_status v9x_intel_hsw_ps_kernel_interpolated(v9x_u32 *out,
                                                v9x_u32 capacity,
                                                v9x_u8 setup_grf,
                                                v9x_u32 *used);

/*
 * Phase E: one generator for the texture-stage combinations. Stage 0
 * combines texture 0 (binding table entry 1) with the diffuse colour;
 * stage 1 optionally modulates by texture 1 (entry 2); vertex fog blends
 * towards fog_rgb (float bit patterns) by the specular alpha, as D3D's
 * vertex fog does. Attributes: 0 diffuse, 1 specular, 2 and 3 texture
 * coordinates. Sampler 0 for texture 0 and, since render interface step
 * 4, sampler 1 for texture 1.
 */
#define V9X_HSW_PS_DIFFUSE       ((v9x_u8)0u) /* SELECTARG diffuse */
#define V9X_HSW_PS_TEXTURE       ((v9x_u8)1u) /* SELECTARG texture */
#define V9X_HSW_PS_MODULATE      ((v9x_u8)2u)
#define V9X_HSW_PS_ADD           ((v9x_u8)3u) /* colour add, alpha modulate */
#define V9X_HSW_PS_DECAL         ((v9x_u8)4u) /* texture colour, diffuse alpha */
/* Phase F2: D3D's MODULATE on a texture with alpha, colour multiplied and
 * the texture's alpha. */
#define V9X_HSW_PS_MODULATE_TEXALPHA ((v9x_u8)5u)
#define V9X_HSW_PS_STAGE1_NONE   ((v9x_u8)0u)
#define V9X_HSW_PS_MODULATE_TEX1 ((v9x_u8)1u)

/*
 * General combines, for the second Direct3D texture stage (appended
 * 2026-10-25): a colour op and an alpha op, each against the stage's
 * input - the diffuse colour for stage 0, stage 0's result for stage 1 -
 * and the stage's texel. V9X_HSW_PS_STAGE0_OPS(c, a) is a stage0 code and
 * V9X_HSW_PS_STAGE1_OPS(c, a) a stage1 code, for the combinations the
 * codes above do not name.
 *   colour: REPLACE Ct; MODULATE C Ct; ADD C + Ct, saturated; DECALALPHA
 *           Ct At + C (1 - At); MODULATE2X 2 C Ct, saturated (appended
 *           2026-11-13 for UT2004's lighting); INPUT C, the texel's colour
 *           unread (appended 2026-12-14 for decals whose alpha alone is
 *           the texture's: Madagascar's footprints, GitHub issue 50)
 *   alpha:  INPUT A; REPLACE At; MODULATE A At
 */
#define V9X_HSW_PS_OP_REPLACE    ((v9x_u8)0u)
#define V9X_HSW_PS_OP_MODULATE   ((v9x_u8)1u)
#define V9X_HSW_PS_OP_ADD        ((v9x_u8)2u)
#define V9X_HSW_PS_OP_DECALALPHA ((v9x_u8)3u)
#define V9X_HSW_PS_OP_MODULATE2X ((v9x_u8)4u)
#define V9X_HSW_PS_OP_INPUT      ((v9x_u8)5u)
#define V9X_HSW_PS_AOP_INPUT     ((v9x_u8)0u)
#define V9X_HSW_PS_AOP_REPLACE   ((v9x_u8)1u)
#define V9X_HSW_PS_AOP_MODULATE  ((v9x_u8)2u)
#define V9X_HSW_PS_OPS_FIRST0    ((v9x_u8)6u)
#define V9X_HSW_PS_OPS_FIRST1    ((v9x_u8)2u)
#define V9X_HSW_PS_STAGE0_OPS(c, a) \
    ((v9x_u8)(V9X_HSW_PS_OPS_FIRST0 + (c) * 3u + (a)))
#define V9X_HSW_PS_STAGE1_OPS(c, a) \
    ((v9x_u8)(V9X_HSW_PS_OPS_FIRST1 + (c) * 3u + (a)))
#define V9X_HSW_PS_STAGE0_LAST V9X_HSW_PS_STAGE0_OPS(5u, 2u)
#define V9X_HSW_PS_STAGE1_LAST V9X_HSW_PS_STAGE1_OPS(5u, 2u)

struct v9x_hsw_ps_desc {
    v9x_u8 stage0;
    v9x_u8 stage1;
    v9x_u8 fog;
    v9x_u32 fog_rgb[3];
    /* Phase F2: add the specular colour after the stages, saturated, as
     * Direct3D's SPECULARENABLE does, before fog. */
    v9x_u8 specular;
    /* Appended 2026-12-27: unit 0's source colour key, V9X_HSW_PS_KEY(
     * layout, value), or 0 for none. A pixel whose texel, as sampled, is
     * within half a step of the finest field of the key in R, G and B is
     * not written; a 1555 or 4444 key's alpha is not compared, Direct3D
     * keying on colour. A filtered texel that blends the key with another
     * colour is kept (as eg_shader.h's). The draw must say its shader may
     * kill (struct v9x_hsw_draw, alpha_test). */
    v9x_u32 color_key;
    /* The kill goes through the write's header and its pixel mask, not a
     * predicated write: Ivy Bridge, which draws a predicated EOT write
     * whole (hsw_ps11.c). Gen6's kernels always do; read only with a
     * colour key. */
    v9x_u8 kill_by_mask;
};

/* A key's layout, in 31:24 of color_key; the key itself, in the texture's
 * format without its alpha, in 23:0. */
#define V9X_HSW_PS_KEY_565  ((v9x_u32)1ul)
#define V9X_HSW_PS_KEY_555  ((v9x_u32)2ul)
#define V9X_HSW_PS_KEY_444  ((v9x_u32)3ul)
#define V9X_HSW_PS_KEY_888  ((v9x_u32)4ul)
#define V9X_HSW_PS_KEY(layout, value) \
    (((v9x_u32)(layout) << 24) | (v9x_u32)(value))
/* Haswell: the fixed-function kernels v9x_intel_hsw_ps_kernel_build makes
 * from here on are SIMD16 ones (on) or SIMD8 (off, the default). */
void v9x_intel_hsw_ps_set_simd16(int on);
int v9x_intel_hsw_ps_simd16_on(void);

v9x_status v9x_intel_hsw_ps_kernel_build(v9x_u32 *out, v9x_u32 capacity,
                                         const struct v9x_hsw_ps_desc *desc,
                                         v9x_u32 *used);

/*
 * The vertex shader (docs\plans\hardware-tnl.md, step 3; every field below
 * is licensed by docs\specifications\haswell-vertex-stage-tnl.md, section 1).
 *
 * DPH: a 4-component dot product with src0's w taken as 1.0 (Vol 2b p28).
 * The math function codes share DW0 27:24 with the conditional modifier
 * (Vol 2a p22) and go in the instruction's cond_mod; the conditional
 * modifiers are Vol 2a p15's. sel with .ge against an immediate is max().
 */
#define V9X_HSW_EU_OP_DPH  ((v9x_u8)0x55u)

#define V9X_HSW_EU_MATH_INV  ((v9x_u8)0x1u)
#define V9X_HSW_EU_MATH_LOG  ((v9x_u8)0x2u)
#define V9X_HSW_EU_MATH_EXP  ((v9x_u8)0x3u)
#define V9X_HSW_EU_MATH_SQRT ((v9x_u8)0x4u)
#define V9X_HSW_EU_MATH_RSQ  ((v9x_u8)0x5u)
/* SIN and COS, 6 and 7: recalled from Mesa's BRW_MATH_FUNCTION_SIN/COS,
 * not read in the PRM here; first used by hsw_ps20.c's sincos (H3a of
 * docs\plans\haswell-ps20-ps30-pixel-shaders.md), unmeasured. */
#define V9X_HSW_EU_MATH_SIN  ((v9x_u8)0x6u)
#define V9X_HSW_EU_MATH_COS  ((v9x_u8)0x7u)
#define V9X_HSW_EU_MATH_FDIV ((v9x_u8)0x9u)
#define V9X_HSW_EU_MATH_POW  ((v9x_u8)0xau)

#define V9X_HSW_EU_COND_Z  ((v9x_u8)0x1u)
#define V9X_HSW_EU_COND_NZ ((v9x_u8)0x2u)
#define V9X_HSW_EU_COND_G  ((v9x_u8)0x3u)
#define V9X_HSW_EU_COND_GE ((v9x_u8)0x4u)
#define V9X_HSW_EU_COND_L  ((v9x_u8)0x5u)
#define V9X_HSW_EU_COND_LE ((v9x_u8)0x6u)

/* Destination channel enables (Align16 writemask). */
#define V9X_HSW_EU_MASK_X    ((v9x_u8)0x1u)
#define V9X_HSW_EU_MASK_XYZW ((v9x_u8)0xfu)

/*
 * URB write function control (Vol 7 p316-323): opcode 2:0 WRITE_HWORD (0),
 * global offset 13:3 in 256-bit units, swizzle 14 (1 = interleaved: one
 * message carries both SIMD4x2 vertices), complete 15, per-slot offset 16
 * off. Mesa sets complete on the write that ends a vec4 thread
 * (brw_eu_emit.c brw_set_urb_message), and so does this driver.
 */
v9x_status v9x_intel_hsw_eu_urb_write_fc(v9x_u32 global_offset,
                                         v9x_u8 interleave, v9x_u8 complete,
                                         v9x_u32 *function);

/*
 * Step 3's vertex kernel: position only, SIMD4x2. Register map, fixed:
 *
 *   g0        the thread payload header (URB handles for both vertices)
 *   g1-g2     push constants: the model-view-projection rows 0-3, two per
 *             register (row r at g(1 + r/2), byte (r % 2) * 16); the first
 *             two GRFs of V9X_R3D_TNL_CONSTANTS
 *   g3-g7     the five inputs the VF writes: object position (x y z w),
 *             diffuse, specular, texture coordinates 0 and 1
 *   g112      the URB write header: g0, with dword 5's channel masks set
 *   g113      the VUE header slot, zero
 *   g114      the clip-space position: four DP4s, one per row
 *   g115-g118 diffuse, specular, texture coordinates 0 and 1, copied
 *
 * One interleaved URB write of the six data registers at offset 0 ends the
 * thread, so the VUE is header, position, then the four attributes in the
 * order SBE already reads them (read offset 1).
 */
#define V9X_HSW_VS_DISPATCH_GRF   ((v9x_u8)1u)
#define V9X_HSW_VS_CONSTANT_GRFS  ((v9x_u8)2u)
#define V9X_HSW_VS_INPUTS         ((v9x_u8)5u)
/* Vertex URB Entry Read Length counts pairs of elements (Vol 2b p728). */
#define V9X_HSW_VS_READ_LENGTH    ((v9x_u8)3u)
#define V9X_HSW_VS_URB_HEADER_GRF ((v9x_u8)112u)
#define V9X_HSW_VS_URB_DATA_GRFS  ((v9x_u8)6u)

v9x_status v9x_intel_hsw_vs_kernel_position(v9x_u32 *out, v9x_u32 capacity,
                                            v9x_u32 *used);

/*
 * Sandy Bridge (Gen6), step 3 of docs\plans\intel-sandybridge-direct3d.md.
 *
 * Gen6 encodes these instructions as Gen7 does (Mesa brw_inst.h: the
 * fields this encoder writes sit at the same bits; Gen7 adds the flag
 * register number and nibble control, which stay 0), with two
 * differences that matter here:
 *
 *   - Messages go out of the Message Register File, file 10b, which Gen7
 *     reserves: 24 write-only registers per thread (SNB PRM Vol 4 Part 2,
 *     table 5-4). A send's src0 is the first MRF of the payload; Gen6
 *     dropped Gen4-5's implied move (Mesa gfx6_resolve_implied_move), so
 *     the payload is MOVed there first.
 *   - The descriptors move. The sampler's SIMD mode is 17:16 and its
 *     message type 15:12 (SNB PRM Vol 4 Part 1, 2.12.1.1.1); the render
 *     cache's message type is 16:13 and its control 12:8 (Mesa
 *     dp_msg_type and dp_msg_control for Gen6; the PRM's own table,
 *     3.9.9.2.1, gives last render target 12, slot group 11 and the
 *     subtype 10:8, as on Gen7).
 *
 * v9x_intel_snb_eu_encode: v9x_intel_hsw_eu_encode with the MRF file
 * allowed where Gen6 allows it, as the destination of a non-send,
 * non-math instruction and as a send's src0, numbers 0-23; anywhere else
 * INVALID_ARGUMENT.
 */
#define V9X_SNB_EU_FILE_MRF  ((v9x_u8)2u)
#define V9X_SNB_EU_MRF_COUNT 24u

v9x_status v9x_intel_snb_eu_encode(const struct v9x_hsw_eu_inst *inst,
                                   v9x_u32 out[4]);
v9x_status v9x_intel_snb_eu_rt_write_fc(v9x_u8 last_rt, v9x_u8 slot_hi,
                                        v9x_u8 msg_type, v9x_u8 bti,
                                        v9x_u32 *function);
v9x_status v9x_intel_snb_eu_sampler_fc(v9x_u8 simd, v9x_u8 msg_type,
                                       v9x_u8 sampler, v9x_u8 bti,
                                       v9x_u32 *function);

/*
 * The fixed-function pixel kernel for Gen6: v9x_intel_hsw_ps_kernel_build's
 * program, instruction for instruction, except at the two sends. Each
 * sample MOVs u and v to m1-m2 and sends from m1; the colour in g112-g115
 * is MOVed to m1-m4 and the render-target write sent from m1, header-less
 * (allowed on SNB, Vol 4 Part 1 3.9.9.3.1), with EOT. The MOVs disable the
 * execution mask, as Mesa's payload moves do. The thread payload is
 * Gen7's for SIMD8 (SNB PRM Vol 2 Part 1, 7.7.3.1), so the PLNs read the
 * same registers.
 */
#define V9X_SNB_PS_MRF ((v9x_u8)1u)

v9x_status v9x_intel_snb_ps_kernel_build(v9x_u32 *out, v9x_u32 capacity,
                                         const struct v9x_hsw_ps_desc *desc,
                                         v9x_u32 *used);

#endif
