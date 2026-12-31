/*
 * Intel Gen3 3D command constants, for Phase 5's single triangle.
 *
 * Every value here is licensed by a section of
 * docs\decisions\2026-09-14-intel-gen3-3d-packet-audit.md, cited per constant.
 * That audit's rule is that a value may enter a builder only if two code paths
 * with different authors and purposes use it; where that could not be met the
 * audit says so explicitly and records the judgement instead. Nothing here is
 * guessed, and nothing here has been confirmed on this machine - the GMA 950
 * has executed one blitter command in its life and nothing 3D.
 *
 * Separate from intel_gma.h deliberately: that header is already three hundred
 * lines of Phase 1-4 material, and the 3D command set is a different subject
 * with a different source.
 */
#ifndef VELOCITY9X_INTEL_GEN3_3D_H
#define VELOCITY9X_INTEL_GEN3_3D_H

#include "velocity9x/backend.h"
#include "velocity9x/intel16.h"

/* ------------------------------------------------------------------ */
/* Command opcodes. Audit section 4, 5, 6, 7.                          */
/* ------------------------------------------------------------------ */

/* The 3D client's top three bits. Audit section 2 (both trees, CMD_3D). */
#define V9X_I9XX_CMD_3D                  ((v9x_u32)0x60000000ul)

/* Target description, three dwords. Audit section 4. */
#define V9X_I9XX_3DSTATE_BUF_INFO        ((v9x_u32)0x7d8e0001ul)
/* Colour back buffer id, BUF_INFO dword 1. Audit section 4. */
#define V9X_I9XX_BUF_3D_ID_COLOR_BACK    ((v9x_u32)0x03000000ul)
/* Depth buffer id, BUF_INFO dword 1. Audit section 8 (depth is declared,
 * never referenced), Mesa-sourced and recorded as such. */
#define V9X_I9XX_BUF_3D_ID_DEPTH         ((v9x_u32)0x07000000ul)
/* Both must be CLEAR for a linear target. Audit section 4. */
#define V9X_I9XX_BUF_3D_USE_FENCE        ((v9x_u32)0x00800000ul)
#define V9X_I9XX_BUF_3D_TILED_SURFACE    ((v9x_u32)0x00400000ul)
/*
 * Pitch field: the byte pitch with its low two bits discarded. The audit
 * records the encoding as ((x)/4)<<2, which is the same thing said twice, and
 * is why the pitch must be a multiple of four. Audit section 4.
 */
#define V9X_I9XX_BUF_3D_PITCH_MASK       ((v9x_u32)0x0000fffcul)

/* Destination variables, two dwords. Audit section 4. */
#define V9X_I9XX_3DSTATE_DST_BUF_VARS    ((v9x_u32)0x7d850000ul)
/* RGB565 colour buffer format, dword 1 bits 8-11. Audit section 4, two
 * independent assignments. */
#define V9X_I9XX_COLR_BUF_RGB565         ((v9x_u32)0x00000200ul)
/*
 * ARGB8888, for a 32 bpp desktop's target (docs\plans\32bpp-acceleration-
 * and-3d.md, Phase 3). Mesa 20.3.5 i915_reg.h:167, (3<<8); xf86-video-intel
 * 2.99.917 i915_render.c:154 and i915_video.c:155 use it for a 32-bit
 * destination. Emitted only by v9x_i9xx_retarget_state, in flat builds.
 */
#define V9X_I9XX_COLR_BUF_ARGB8888       ((v9x_u32)0x00000300ul)
/* 16-bit fixed depth format. Its encoded value is zero, so this is documented
 * rather than emitted. Audit section 8. */
#define V9X_I9XX_DEPTH_FRMT_16_FIXED     ((v9x_u32)0x00000000ul)
/* 24-bit fixed depth in a 32-bit cell, its top byte unused (no stencil is
 * enabled). Mesa 20.3.5 i915_reg.h:170, (2<<2), chosen from the depth
 * buffer's cpp alone (i915_vtbl.c:611-616). Emitted only by
 * v9x_i9xx_retarget_state, in flat builds. */
#define V9X_I9XX_DEPTH_FRMT_24_FIXED_8_OTHER ((v9x_u32)0x00000008ul)
/* DST_BUF_VARS's colour format field, bits 8-11. */
#define V9X_I9XX_COLR_BUF_MASK           ((v9x_u32)0x00000f00ul)
/*
 * Half-pixel sampling bias, horizontal and vertical. 0x8 in a four-bit field
 * is one half, and it is what puts sampling at pixel centres - the same
 * convention src\common\d3d_raster.c uses, which is why a software reference
 * can agree at all. Double-sourced: both trees set exactly 0x8/0x8, and Mesa
 * comments each one ".5". Audit sections 4 and 8.
 */
#define V9X_I9XX_DSTORG_HORT_BIAS_HALF   ((v9x_u32)0x00800000ul)
#define V9X_I9XX_DSTORG_VERT_BIAS_HALF   ((v9x_u32)0x00080000ul)

/* Drawing rectangle, five dwords. Audit section 4. */
#define V9X_I9XX_3DSTATE_DRAW_RECT       ((v9x_u32)0x7d800003ul)

/* Scissor. The rect packet's length field is part of its opcode, so the two
 * zero dwords after it are structural, not conventional. Audit section 8. */
#define V9X_I9XX_3DSTATE_SCISSOR_ENABLE  ((v9x_u32)0x7c800000ul)
#define V9X_I9XX_DISABLE_SCISSOR_RECT    ((v9x_u32)0x00000002ul)
#define V9X_I9XX_3DSTATE_SCISSOR_RECT_0  ((v9x_u32)0x7d810001ul)

/* Indirect state, disabled with an empty enable mask and one zero dword. This
 * is what makes an inline pixel shader legal and was the plan's largest
 * structural unknown. Audit section 6. */
#define V9X_I9XX_3DSTATE_LOAD_INDIRECT   ((v9x_u32)0x7d070000ul)

/* Invariant-state packets both drivers emit. Audit section 8; the set is the
 * intersection of the two drivers' invariant blocks, which is the largest set
 * double-sourced as invariant state. */
#define V9X_I9XX_3DSTATE_AA              ((v9x_u32)0x66000000ul)
#define V9X_I9XX_AA_LINE_ECAAR_WIDTH_EN  ((v9x_u32)0x00010000ul)
#define V9X_I9XX_AA_LINE_ECAAR_WIDTH_1_0 ((v9x_u32)0x00004000ul)
#define V9X_I9XX_AA_LINE_REGION_WIDTH_EN ((v9x_u32)0x00000100ul)
#define V9X_I9XX_AA_LINE_REGION_WID_1_0  ((v9x_u32)0x00000040ul)
#define V9X_I9XX_3DSTATE_DFLT_DIFFUSE    ((v9x_u32)0x7d990000ul)
#define V9X_I9XX_3DSTATE_DFLT_SPEC       ((v9x_u32)0x7d9a0000ul)
#define V9X_I9XX_3DSTATE_DFLT_Z          ((v9x_u32)0x7d980000ul)
#define V9X_I9XX_3DSTATE_COORD_SET_BIND  ((v9x_u32)0x76000000ul)
/* Identity texture-coordinate bindings, CSB_TCB(0,0)..(7,7). Audit section 8. */
#define V9X_I9XX_CSB_TCB_IDENTITY        ((v9x_u32)0x00fac688ul)
#define V9X_I9XX_3DSTATE_DEPTH_SUBRECT_DISABLE ((v9x_u32)0x7c880002ul)

/* State-immediate loads. The trailing length field is (S dwords - 1), which
 * five independent use sites agree on. Audit sections 5 and 7. */
#define V9X_I9XX_3DSTATE_LOAD_STATE_IMM1 ((v9x_u32)0x7d040000ul)
/*
 * S0, the vertex buffer's address, and S1, its vertices' width and pitch in
 * dwords (i9xx_vbuf.h). Measured on the netbook:
 * docs\decisions\2026-12-22-gen3-vertex-fetch-indices-and-cull-work.md.
 */
#define V9X_I9XX_I1_LOAD_S0              ((v9x_u32)0x00000010ul)
#define V9X_I9XX_I1_LOAD_S1              ((v9x_u32)0x00000020ul)
#define V9X_I9XX_S0_ADDRESS_MASK         ((v9x_u32)0x0ffffffcul)
#define V9X_I9XX_S1_WIDTH_SHIFT          24u
#define V9X_I9XX_S1_PITCH_SHIFT          16u
#define V9X_I9XX_S1_DWORDS_MAX           ((v9x_u32)63ul)
#define V9X_I9XX_I1_LOAD_S2              ((v9x_u32)0x00000040ul)
#define V9X_I9XX_I1_LOAD_S3              ((v9x_u32)0x00000080ul)
#define V9X_I9XX_I1_LOAD_S4              ((v9x_u32)0x00000100ul)
#define V9X_I9XX_I1_LOAD_S5              ((v9x_u32)0x00000200ul)
#define V9X_I9XX_I1_LOAD_S6              ((v9x_u32)0x00000400ul)

/*
 * S2: texture coordinate formats. Every unit set to NOT_PRESENT, which is the
 * all-ones encoding, because Phase 5 is untextured. Audit section 8.
 */
#define V9X_I9XX_S2_ALL_TEXCOORD_ABSENT  ((v9x_u32)0xfffffffful)

/*
 * S3: per-coordinate-set interpolation controls, one nibble per set, set 0 in
 * bits 0-3. WRAP_SHORTEST interpolates that coordinate the short way round
 * the unit interval - 0.9 to 0.1 through 1.0/0.0 rather than back through 0.5
 * - which is Direct3D's D3DRENDERSTATE_WRAPU (TCX) and WRAPV (TCY),
 * "cylindrical" wrap.
 *
 * Sources: xf86-video-intel src\sna\gen3_render.h:350-358
 * (TEXCOORD_WRAP_SHORTEST_TCX 8, _TCY 4, shifted by unit * 4) and Mesa
 * 21.3's classic src\mesa\drivers\dri\i915\intel_reg.h:97-100
 * (S3_TEXCOORD_WRAP_SHORTEST_TCX(unit) 1 << (unit*4+3), _TCY +2). Two trees
 * DEFINE it identically; neither USES the wrap bits - GL has no cylindrical
 * wrap - so the audit's two-use-site rule is not met. What is used is the
 * layout: Mesa's i915_fragprog.c:1306 sets S3_TEXCOORD_PERSPECTIVE_DISABLE,
 * bit 0 of the same nibble. A recorded judgement, overturnable by evidence,
 * and measured by 3D WinBench 98's Cylindrical Wrap u/v tests
 * (docs\decisions\2026-09-25-cylindrical-wrap-through-s3.md).
 *
 * Every other S3 bit stays zero, and the decoder holds it there.
 */
#define V9X_I9XX_S3_WRAP_SHORTEST_TCX0   ((v9x_u32)0x00000008ul)
#define V9X_I9XX_S3_WRAP_SHORTEST_TCY0   ((v9x_u32)0x00000004ul)

/*
 * The runtime builder's cylinder request: which of tu and tv wrap the short
 * way. Driver vocabulary, not a hardware field - the builder translates it to
 * the S3 bits above, so a caller cannot set an S3 bit by mistake.
 */
#define V9X_I9XX_CYLINDER_U              ((v9x_u32)0x00000001ul)
#define V9X_I9XX_CYLINDER_V              ((v9x_u32)0x00000002ul)

/*
 * S4: vertex format, culling and shading.
 *
 * XYZW plus per-vertex colour. Audit section 7 records why this is Mesa's
 * format rather than xf86's XY, and section 8 records plainly that the
 * two-use-site rule cannot be met for this field at all - the trees genuinely
 * disagree - so it is a recorded judgement, overturnable by evidence.
 */
#define V9X_I9XX_S4_VFMT_XYZW            ((v9x_u32)0x00000080ul)
#define V9X_I9XX_S4_VFMT_COLOR           ((v9x_u32)0x00000400ul)
#define V9X_I9XX_S4_CULLMODE_NONE        ((v9x_u32)0x00002000ul)
/* Zero in this field, BOTH, discards every triangle. CW and CCW as seen on
 * the monitor, y down: measured with S0 and S1 above. */
#define V9X_I9XX_S4_CULLMODE_MASK        ((v9x_u32)0x00006000ul)
#define V9X_I9XX_S4_CULLMODE_CW          ((v9x_u32)0x00004000ul)
#define V9X_I9XX_S4_CULLMODE_CCW         ((v9x_u32)0x00006000ul)
#define V9X_I9XX_S4_LINE_WIDTH_ONE       ((v9x_u32)0x00100000ul)
#define V9X_I9XX_S4_POINT_WIDTH_ONE      ((v9x_u32)0x00800000ul)

/*
 * S5: no stencil, no dither, no logic op, and no write-disable. Every relevant
 * enable is a set bit and the write-disable bits at 28-31 disable when SET, so
 * zero is the correct value and this name says so deliberately.
 */
#define V9X_I9XX_S5_PHASE5               ((v9x_u32)0x00000000ul)
/* Alpha channel writes disabled: an ARGB8888 target's top byte is the
 * X8R8G8B8 desktop's X and keeps what the clear wrote. Mesa 20.3.5
 * intel_reg.h:140, (1<<31); i915_state.c:706 sets it from the colour mask. */
#define V9X_I9XX_S5_WRITEDISABLE_ALPHA   ((v9x_u32)0x80000000ul)

/*
 * S5's STENCIL fields. Mesa 20.3.5 intel_reg.h (classic i915) and gallium
 * i915_reg.h agree: reference 23:16, test function 15:13 (the depth
 * test's COMPAREFUNC table), the three operations at 12:10 (stencil
 * fail), 9:7 (pass, depth fail) and 6:4 (both pass), write enable bit 3,
 * test enable bit 2. Not measured on silicon yet; step 2 of
 * docs\plans\stencil-buffers.md.
 */
#define V9X_I9XX_S5_STENCIL_REF_SHIFT        16u
#define V9X_I9XX_S5_STENCIL_FUNC_SHIFT       13u
#define V9X_I9XX_S5_STENCIL_FAIL_SHIFT       10u
#define V9X_I9XX_S5_STENCIL_ZFAIL_SHIFT      7u
#define V9X_I9XX_S5_STENCIL_ZPASS_SHIFT      4u
#define V9X_I9XX_S5_STENCIL_WRITE_ENABLE     ((v9x_u32)0x00000008ul)
#define V9X_I9XX_S5_STENCIL_TEST_ENABLE      ((v9x_u32)0x00000004ul)
/* Every bit above: what the decoder lets through beyond the base S5. */
#define V9X_I9XX_S5_STENCIL_FIELDS           ((v9x_u32)0x00fffffcul)

/*
 * _3DSTATE_MODES_4: the stencil test and write masks. CMD_3D | 0x0d << 24
 * in every Gen3 header (Mesa 20.3.5 classic and gallium i915_reg.h, xf86
 * sna gen3_render.h and uxa i915_reg.h). i830_reg.h's 0x16 is Gen2's and
 * on Gen3 is COORD_SET_BINDINGS (V9X_I9XX_3DSTATE_COORD_SET_BIND above);
 * the plan first carried that value. The test mask sits at 15:8 and is
 * taken only with bit 17 set, the write mask at 7:0 with bit 16. One
 * dword. The logic-op enable, bit 23, stays clear, so the packet changes
 * nothing else.
 */
#define V9X_I9XX_3DSTATE_MODES_4             ((v9x_u32)0x6d000000ul)
#define V9X_I9XX_MODES4_ENABLE_TEST_MASK     ((v9x_u32)0x00020000ul)
#define V9X_I9XX_MODES4_TEST_MASK_SHIFT      8u
#define V9X_I9XX_MODES4_ENABLE_WRITE_MASK    ((v9x_u32)0x00010000ul)
#define V9X_I9XX_MODES4_WRITE_MASK_SHIFT     0u
#define V9X_I9XX_STENCIL_BYTE                ((v9x_u32)0x000000fful)

/*
 * S6: colour writes ENABLED, and nothing else.
 *
 * This was zero until 2026-09-15, on the reasoning that every relevant enable
 * in S5 and S6 is a set bit so zero disables everything unwanted. That is true
 * of alpha test, depth test, depth write and blend - and it is also true of
 * S6_COLOR_WRITE_ENABLE, which is the one enable Phase 5 needs. Zeroing S6
 * therefore turned off the only thing that makes a rasterised pixel reach the
 * render target.
 *
 * Measured consequence, builds 4628b66 and 9064942: the GPU accepted the
 * _3DPRIMITIVE, reported no error, and wrote nothing. All fourteen probes read
 * the fill colour. The fill landed because it is an XY_COLOR_BLT and S6 does
 * not gate the blitter.
 *
 * Mesa is unambiguous. i915_state_immediate.c, upload_S6:
 *
 *     unsigned LIS6 = 0;
 *     if (i915->framebuffer.cbufs[0].texture)
 *        LIS6 |= S6_COLOR_WRITE_ENABLE;
 *
 * It is set whenever a colour buffer exists, before any blend or depth
 * consideration.
 */
#define V9X_I9XX_S6_COLOR_WRITE_ENABLE   ((v9x_u32)0x00000004ul)
#define V9X_I9XX_S6_PHASE5               V9X_I9XX_S6_COLOR_WRITE_ENABLE
/* Named so a reader can see what is being left clear. Audit section 8. */
#define V9X_I9XX_S6_DEPTH_TEST_ENABLE    ((v9x_u32)0x00080000ul)
/*
 * The depth-test FUNCTION: a three-bit field at shift 16.
 *
 * Double-sourced BY USE, which matters more here than a header would:
 * xf86's i915_video.c:136 emits `(2 << S6_DEPTH_TEST_FUNC_SHIFT)` - a
 * literal 2, which is COMPAREFUNC_LESS in Mesa's table, written into the
 * same shift by an author who never included Mesa's enum.
 *
 * docs\decisions\2026-09-16-intel-gen3-modulate-and-depth-audit.md section 4.
 */
#define V9X_I9XX_S6_DEPTH_FUNC_SHIFT     16u
#define V9X_I9XX_COMPAREFUNC_LESS        ((v9x_u32)2ul)
#define V9X_I9XX_COMPAREFUNC_GREATER     ((v9x_u32)5ul)

/*
 * S6's ALPHA TEST: enable, a three-bit function at 28 and an EIGHT-BIT
 * reference at 20.
 *
 * Eight bits, not five or six: Mesa converts the reference with
 * float_to_ubyte and shifts it in whole, so the comparison happens at byte
 * precision whatever the render target's format is.
 *
 * The fields are double-sourced. The USE is not - only Mesa ever enables
 * alpha test, in any tree - which is weaker than the depth function, where
 * xf86 independently wrote a literal into the same shift. Recorded in
 * docs\decisions\2026-09-16-intel-gen3-alpha-test-and-blend-audit.md.
 */
#define V9X_I9XX_S6_ALPHA_TEST_ENABLE    ((v9x_u32)0x80000000ul)
#define V9X_I9XX_S6_ALPHA_FUNC_SHIFT     28u
#define V9X_I9XX_S6_ALPHA_REF_SHIFT      20u
/* The whole field: enable 31, function 30:28, reference 27:20. */
#define V9X_I9XX_S6_ALPHA_TEST_MASK      ((v9x_u32)0xfff00000ul)

/*
 * S6's COLOUR BLEND. Double-sourced by use: Mesa and xf86 assemble the same
 * four terms - enable, function, source factor, destination factor.
 *
 * The destination-ALPHA factors are not licensed. Mesa carries a remap that
 * rewrites DST_ALPHA factors for targets whose alpha does not exist and does
 * NOT apply it to 565, so whether a 565 destination reads alpha as one is
 * stated by neither tree. SRC_ALPHA and INV_SRC_ALPHA are functions of the
 * fragment and are unaffected - and they are what "source-alpha blend"
 * means. (Until 2026-09-25 this said only SOURCE-side factors were licensed;
 * the destination COLOUR factors below read channels a 565 target has.)
 */
#define V9X_I9XX_S6_BLEND_ENABLE         ((v9x_u32)0x00008000ul)
#define V9X_I9XX_S6_BLEND_FUNC_SHIFT     12u
#define V9X_I9XX_S6_SRC_FACTOR_SHIFT     8u
#define V9X_I9XX_S6_DST_FACTOR_SHIFT     4u
#define V9X_I9XX_BLENDFUNC_ADD           ((v9x_u32)0ul)
#define V9X_I9XX_BLENDFACT_SRC_ALPHA     ((v9x_u32)5ul)
#define V9X_I9XX_BLENDFACT_INV_SRC_ALPHA ((v9x_u32)6ul)
/*
 * The colour factors, from 2026-09-25, for Direct3D's SRCCOLOR,
 * INVSRCCOLOR, DESTCOLOR and INVDESTCOLOR - what 3D WinBench 98's Add and
 * Modulate pixel blending need beside ONE/ONE. Defined identically in Mesa
 * gallium src\gallium\drivers\i915\i915_reg.h:930-937 and xf86-video-intel
 * src\sna\gen3_render.h:240-247, and used by Mesa gallium
 * i915_state_inlines.h:122-128. DST_COLR reads the destination's COLOUR,
 * which a 565 target has - unlike the destination-alpha codes (7 and 8),
 * which stay unlicensed for the reason given above.
 */
#define V9X_I9XX_BLENDFACT_SRC_COLR      ((v9x_u32)3ul)
#define V9X_I9XX_BLENDFACT_INV_SRC_COLR  ((v9x_u32)4ul)
#define V9X_I9XX_BLENDFACT_DST_COLR      ((v9x_u32)9ul)
#define V9X_I9XX_BLENDFACT_INV_DST_COLR  ((v9x_u32)10ul)
/*
 * The destination-alpha factors (Mesa gallium i915_reg.h BLENDFACT_DST_ALPHA
 * 7, BLENDFACT_INV_DST_ALPHA 8), the 32-bit side's for an A8R8G8B8 target.
 * Where the target has no alpha - 565, or X8R8G8B8 whose top byte is not
 * Direct3D's - they are rewritten to ONE and ZERO, as Mesa's i915 rewrites
 * DST_ALPHA for a format without alpha, so what the cell's top byte holds,
 * or whether a 565 read gives one, never matters.
 */
#define V9X_I9XX_BLENDFACT_DST_ALPHA     ((v9x_u32)7ul)
#define V9X_I9XX_BLENDFACT_INV_DST_ALPHA ((v9x_u32)8ul)
/*
 * Direct3D's SRCALPHASAT and BLENDFACTOR (the same header:
 * BLENDFACT_SRC_ALPHA_SATURATE 0Bh, CONST_COLOR 0Ch, INV_CONST_COLOR 0Dh),
 * the 32-bit side's. The constant is i9xx_dx9.h's packet. SRCALPHASAT is
 * min(As, 1 - Ad), so zero where the target has no alpha.
 */
#define V9X_I9XX_BLENDFACT_SRC_ALPHA_SAT ((v9x_u32)11ul)
#define V9X_I9XX_BLENDFACT_CONST_COLR    ((v9x_u32)12ul)
#define V9X_I9XX_BLENDFACT_INV_CONST_COLR ((v9x_u32)13ul)
/* A factor as drawn into a target with (V9X_TRUE) or without alpha. */
v9x_u32 v9x_i9xx_blend_factor_for_target(v9x_u32 factor,
                                         v9x_u16 target_alpha);

/*
 * _3DSTATE_INDEPENDENT_ALPHA_BLEND, emitted ONLY to disable it.
 *
 * This driver has never emitted this packet. xf86 puts it in its INVARIANT
 * block, twice and independently, each time commented "Disable independent
 * alpha blend"; Mesa emits it from blend state. So it appears in neither
 * tree's half of the intersection the 2026-09-14 packet audit took as this
 * driver's floor - the intersection rule is sound and this is where it
 * under-emits.
 *
 * It has been harmless because IAB blends the alpha channel independently and
 * nothing consults it while the colour blend enable is clear, which is every
 * stream run so far. The moment a blend scene sets that bit, whatever IAB
 * state the engine last had applies, and this driver has never seen a freshly
 * reset engine.
 *
 * The MODIFY bits are the trap: the packet changes only the fields whose
 * modify bit is set, so a disable that set IAB_MODIFY_ENABLE alone would
 * leave the factors as they were. All three field-modify bits are set here,
 * and IAB_ENABLE is left clear. Both xf86 sites emit this dword bit for bit.
 */
#define V9X_I9XX_3DSTATE_IAB             ((v9x_u32)0x6b000000ul)
#define V9X_I9XX_IAB_MODIFY_ENABLE       ((v9x_u32)0x00800000ul)
#define V9X_I9XX_IAB_ENABLE              ((v9x_u32)0x00400000ul)
#define V9X_I9XX_IAB_MODIFY_FUNC         ((v9x_u32)0x00200000ul)
#define V9X_I9XX_IAB_FUNC_SHIFT          16u
#define V9X_I9XX_IAB_MODIFY_SRC_FACTOR   ((v9x_u32)0x00000800ul)
#define V9X_I9XX_IAB_SRC_FACTOR_SHIFT    6u
#define V9X_I9XX_IAB_MODIFY_DST_FACTOR   ((v9x_u32)0x00000020ul)
#define V9X_I9XX_IAB_DST_FACTOR_SHIFT    0u
#define V9X_I9XX_BLENDFACT_ONE           ((v9x_u32)2ul)
#define V9X_I9XX_BLENDFACT_ZERO          ((v9x_u32)1ul)
/* The whole disable, as one value, because it is emitted in one place and
 * checked in another and the two must not assemble it differently. */
#define V9X_I9XX_IAB_DISABLE_DWORD       ((v9x_u32)0x6ba008a1ul)
#define V9X_I9XX_S6_DEPTH_WRITE_ENABLE   ((v9x_u32)0x00000008ul)
/*
 * Polygon stipple, OFF: _3DSTATE_STIPPLE = CMD_3D | (0x1d << 24) |
 * (0x83 << 16), two dwords; ST1 bit 16 enables a 4x4 pattern in bits 15:0.
 * Both reference drivers emit it with ST1 zero (Mesa i915_state_dynamic.c
 * upload_STIPPLE, xf86 i915_3d.c), outside the invariant block this driver
 * copied, so it was never sent. The engine then draws with whatever
 * stipple the part held: on a GMA 900 that writes six pixels in sixteen
 * (GitHub issue 7, docs\issues\2026-10-11-3dmark2000-pattern-corruption-
 * gma900.md). Every runtime batch now opens with this pair; the decoder
 * accepts it, in a runtime stream, with ST1 exactly zero.
 */
#define V9X_I9XX_3DSTATE_STIPPLE         ((v9x_u32)0x7d830000ul)
#define V9X_I9XX_STIPPLE_OFF             ((v9x_u32)0x00000000ul)

/* ------------------------------------------------------------------ */
/* Fragment program. Audit section 7.                                  */
/* ------------------------------------------------------------------ */

#define V9X_I9XX_3DSTATE_PIXEL_SHADER    ((v9x_u32)0x7d050000ul)
/* Declaration and MOV opcodes, and the register-type encodings. Every
 * instruction is exactly three dwords, agreed by two independently written
 * emitters. Audit section 7. */
#define V9X_I9XX_FS_D0_DCL               ((v9x_u32)0x19000000ul)
#define V9X_I9XX_FS_A0_MOV               ((v9x_u32)0x02000000ul)
#define V9X_I9XX_FS_REG_TYPE_T           ((v9x_u32)1ul)
#define V9X_I9XX_FS_REG_TYPE_OC          ((v9x_u32)4ul)
#define V9X_I9XX_FS_T_DIFFUSE            ((v9x_u32)8ul)
#define V9X_I9XX_FS_TYPE_SHIFT           19u
#define V9X_I9XX_FS_NR_SHIFT             14u
#define V9X_I9XX_FS_CHANNEL_ALL          ((v9x_u32)0x00003c00ul)
/* The same field, partial: X, Y, Z are bits 10, 11, 12 and W is bit 13
 * (Mesa A0_DEST_CHANNEL_X..W, 1/2/4/8 << 10; the audit's 0xf << 10 is the
 * four together). Used to write a colour and an alpha from different
 * sources in one program, which legacy MODULATE requires. */
#define V9X_I9XX_FS_CHANNEL_XYZ          ((v9x_u32)0x00001c00ul)
#define V9X_I9XX_FS_CHANNEL_W            ((v9x_u32)0x00002000ul)
#define V9X_I9XX_FS_A0_SRC0_TYPE_SHIFT   7u
#define V9X_I9XX_FS_A0_SRC0_NR_SHIFT     2u
/*
 * A1 source swizzle .xyzw: channel selectors 0,1,2,3 at shifts 28,24,20,16.
 * Audit section 7. The composed value is spelled out because a builder that
 * assembles it from four shifts is harder to review than the constant it
 * always produces.
 */
#define V9X_I9XX_FS_A1_SWIZZLE_XYZW      ((v9x_u32)0x01230000ul)

/* ------------------------------------------------------------------ */
/* Primitive dispatch. Audit section 7.                                */
/* ------------------------------------------------------------------ */

/* Inline form: bit 23 clear. The length field is (vertex dwords - 1), counting
 * dwords and excluding the command dword - two independently derived formulas
 * agree. Audit section 7. */
#define V9X_I9XX_3DPRIMITIVE_INLINE      ((v9x_u32)0x7f000000ul)
#define V9X_I9XX_PRIM3D_TRILIST          ((v9x_u32)0x00000000ul)
/* Vertices from S0's buffer: with ELTS, 16-bit indices follow, two a dword,
 * the first in the low half; without it, one dword, the first vertex. The
 * low half of the command is then the vertex count. */
#define V9X_I9XX_PRIM3D_INDIRECT         ((v9x_u32)0x00800000ul)
#define V9X_I9XX_PRIM3D_ELTS             ((v9x_u32)0x00020000ul)

/* ------------------------------------------------------------------ */
/* Phase 5's own parameters.                                           */
/* ------------------------------------------------------------------ */

/*
 * Five dwords per vertex: x, y, z, w as IEEE-754 floats, then one packed
 * colour dword. Audit section 7 - the colour is NOT four floats.
 */
#define V9X_I9XX_VERTEX_DWORDS           ((v9x_u32)5ul)
#define V9X_I9XX_VERTEX_COUNT            ((v9x_u32)3ul)

/*
 * The triangle, in screen pixels. Deliberately asymmetric in both axes so a
 * transposed X/Y is visible in the artefact rather than plausible.
 */
#define V9X_I9XX_TRI_X0                  160
#define V9X_I9XX_TRI_Y0                  120
#define V9X_I9XX_TRI_X1                  480
#define V9X_I9XX_TRI_Y1                  120
#define V9X_I9XX_TRI_X2                  320
#define V9X_I9XX_TRI_Y2                  400

/*
 * The triangle's colour, packed BGRA: B=0x28, G=0x64, R=0xf8, A=0xff.
 *
 * Two constraints, both satisfied. No byte repeats, so a channel swap is
 * visible in the artefact. And it is exactly representable in RGB565 - red and
 * blue have their low three bits clear and green its low two - because
 * dithering is on by default on this hardware and cannot be cleanly disabled
 * (audit section 8). A colour the hardware must dither would disagree with the
 * software reference across the triangle's interior, not merely at the edges
 * the plan licenses.
 */
/*
 * Changed 2026-09-15, from 0xfff86428, to measure the hardware's 8-bit to
 * 5/6-bit conversion. R=21, G=135, B=249: no byte repeats, and between them the
 * three channels separate round(v*max/255) from trunc, round8, floor and ceil.
 * The prediction table and what the result licenses are in
 * plans\intel-phase5-colour-conversion-experiment.md.
 *
 * It drops the previous colour's 565-exactness, which was chosen because the
 * audit recorded dithering as on by default and not cleanly disableable. Two
 * observations sit against that premise: S5 leaves S5_COLOR_DITHER_ENABLE
 * clear, and on 6c81c52 all seven interior probes read an identical F325.
 *
 * The second is weak and should not be leaned on. An ordered dither has a
 * period, so seven scattered points can all land on cells carrying the same
 * value - agreement does not exclude dithering. Nor would disagreement
 * uniquely establish it: interpolation or two genuinely different regions
 * would look the same. The probes are worth reading and cannot settle it.
 */
#define V9X_I9XX_TRI_COLOR_BGRA          ((v9x_u32)0xff1587f9ul)

/*
 * The per-vertex colour of the TEXTURED triangle: opaque white, which
 * renders to 0xffff under either rounding rule.
 *
 * A textured fragment takes its colour from the sampler, so this is present
 * because the vertex layout demands a colour and is otherwise unread. Its
 * value is chosen to be DIAGNOSTIC rather than meaningful: 0xffff is not any
 * of the four quadrant colours and not the fill, so a fragment that somehow
 * took the vertex colour instead of the texel reads as white and says so.
 *
 * The fill would have been the obvious choice and is wrong: a probe reading
 * the fill could then mean either "took the vertex colour" or "nothing was
 * drawn here at all", and those are different faults.
 */
#define V9X_I9XX_TEX_VERTEX_COLOR_BGRA   ((v9x_u32)0xfffffffful)
#define V9X_I9XX_TEX_VERTEX_COLOR_565    ((v9x_u16)0xffffu)

/*
 * The MODULATED scene's vertex colour: half intensity in every channel.
 *
 * Half, so that every product differs visibly from the texel it came from -
 * the check that the multiply happened at all is that no probe reads its raw
 * quadrant colour. A colour near white would multiply to something within a
 * level or two of the texel and that check would be worthless.
 *
 * 0x80 rather than 0x7f because it is the value a driver would actually pick
 * for "half", and the exact product is a PREDICTION either way: it depends on
 * the shader's arithmetic and then on the 565 conversion at channel values
 * nobody has measured. The capture reports the products; it fails only on
 * the two things that are not predictions.
 */
#define V9X_I9XX_TEX_MODULATE_COLOR_BGRA ((v9x_u32)0xff808080ul)

/*
 * The second and third measured colours, for the DEPTH scenes' triangles.
 *
 * Three triangles need three distinguishable colours, and all three are
 * values this part has been seen to store: 0xff1587f9 reads 1C3E, 0xfff86428
 * reads F325 and 0xff2e03c8 reads 3038, measured 2026-09-15 and 2026-09-16.
 * Measured rather than predicted on purpose - the depth scenes ask which
 * triangle won a pixel, and an unmeasured colour would put a second unknown
 * in that answer.
 */
#define V9X_I9XX_TRI_COLOR_B             ((v9x_u32)0xfff86428ul)
#define V9X_I9XX_TRI_COLOR_C             ((v9x_u32)0xff2e03c8ul)

/*
 * The ALPHA TEST triangles: the same three measured colours, with their top
 * byte - the alpha - varied.
 *
 * The reference is 0x80 and the function is GREATER, so A at 0xFF and C at
 * 0xC0 pass and B at 0x40 is rejected. B is BRACKETED by the two that draw,
 * in one primitive whose vertex count the decoder pins, which is what makes
 * "B was rejected" distinguishable from "B never ran": a probe cannot say so
 * on its own, because a rejected triangle and an absent one leave the same
 * pixels.
 *
 * This scene measures the alpha test and, in the same picture, that the top
 * byte IS the alpha. If it is not, all three triangles draw and the probes in
 * A-and-B read B instead of A.
 */
#define V9X_I9XX_ALPHA_REF               ((v9x_u32)0x80ul)
#define V9X_I9XX_ALPHA_COLOR_PASS        ((v9x_u32)0xff1587f9ul)
#define V9X_I9XX_ALPHA_COLOR_FAIL        ((v9x_u32)0x40f86428ul)
#define V9X_I9XX_ALPHA_COLOR_PASS2       ((v9x_u32)0xc02e03c8ul)

/*
 * The BLEND triangles: one opaque, one half.
 *
 * The opaque one is drawn first so that the half one blends against a colour
 * this part is MEASURED to store rather than against whatever the fill leaves.
 * Its own non-overlapping region blends against the fill instead, which is a
 * second product on a different background.
 */
#define V9X_I9XX_BLEND_COLOR_UNDER       ((v9x_u32)0xff1587f9ul)
#define V9X_I9XX_BLEND_COLOR_OVER        ((v9x_u32)0x80f86428ul)
/*
 * MEASURED on the 945GSE, 2026-09-15, build 83f24ec: all seven interior probes
 * read 0x1c3e. round(21*31/255)=3, round(135*63/255)=33, round(249*31/255)=30.
 *
 * This colour was chosen to separate the candidates, and it did. trunc would
 * have given 0x143f, floor 0x143e, round8 and ceil 0x1c5f; none was observed.
 *
 * It does NOT establish the rule for every channel. Green agreed with
 * truncation at both tested values, so a backend that rounds red and blue and
 * truncates green fits everything measured. See the decision record.
 *
 * Seven identical reads also make dithering unlikely here, but do not exclude
 * it: an ordered dither has a period and scattered points can share a cell.
 * What this licenses is a claim about the conversion, not about the dither.
 */
#define V9X_I9XX_TRI_COLOR_RGB565        ((v9x_u32)0x00001c3eul)

/* The background the target is filled with before the draw. Distinct from the
 * triangle colour in every byte, and likewise 565-exact. */
#define V9X_I9XX_FILL_RGB565             ((v9x_u32)0x00000842ul)
/*
 * The same word duplicated into a dword, because the GPU fills the target
 * rather than the CPU.
 *
 * At 16 bpp a 640x480 target is exactly a 320x480 THIRTY-TWO-BIT surface at
 * the same 1280-byte pitch, so Phase 4's proven XY_COLOR_BLT fills it with no
 * new packet type and no unproven depth encoding. The span works out to
 * V9X_I9XX_TARGET_BYTES to the byte, so the builder's existing bounds check is
 * the bound.
 *
 * The CPU no longer writes the target at all - it only reads it back. That is
 * a condition of the errata gate opening, not an implementation preference:
 * 600 KiB of CPU writes immediately before the GPU reads adjacent memory was
 * the closest thing in this design to erratum 12's own description of its
 * trigger (docs\decisions6-09-15-intel-phase5-errata-gate.md).
 */
#define V9X_I9XX_FILL_DWORD              ((v9x_u32)0x08420842ul)
#define V9X_I9XX_FILL_BLT_WIDTH          ((v9x_u16)320u)
#define V9X_I9XX_FILL_BLT_HEIGHT         ((v9x_u16)480u)

/* ------------------------------------------------------------------ */
/* Decoder refusal reasons. Every one is a distinct number, and the      */
/* decoder also returns the dword index it rejected.                    */
/* ------------------------------------------------------------------ */

#define V9X_I9XX_P5_OK                    0u
#define V9X_I9XX_P5_TRUNCATED             1u
#define V9X_I9XX_P5_BAD_OPCODE            2u
#define V9X_I9XX_P5_BAD_LENGTH            3u
#define V9X_I9XX_P5_TARGET_RANGE          4u
#define V9X_I9XX_P5_PITCH                 5u
#define V9X_I9XX_P5_FORMAT                6u
#define V9X_I9XX_P5_DRAW_RECT             7u
#define V9X_I9XX_P5_SCISSOR_ENABLED       8u
#define V9X_I9XX_P5_INDIRECT_FORBIDDEN    9u
#define V9X_I9XX_P5_TEXTURE_FORBIDDEN    10u
#define V9X_I9XX_P5_DEPTH_FORBIDDEN      11u
#define V9X_I9XX_P5_TILED_FORBIDDEN      12u
#define V9X_I9XX_P5_VERTEX_FORMAT        13u
#define V9X_I9XX_P5_VERTEX_COUNT         14u
#define V9X_I9XX_P5_VERTEX_RANGE         15u
#define V9X_I9XX_P5_SHADER               16u
#define V9X_I9XX_P5_MISSING_PACKET       17u
/*
 * A texture packet that is well-formed and says something this build never
 * said: a map footprint, a sampler filter, a map index.
 *
 * Distinct from TEXTURE_FORBIDDEN, which means a texture packet in a stream
 * that allows none. These two send a reader to different places - one to the
 * mode, one to the dword - and a capture that conflated them would name the
 * wrong one.
 */
#define V9X_I9XX_P5_TEXTURE_STATE        18u
/*
 * The breadcrumb contract broken (review R4): a store with no licence or to
 * another offset; a licensed stream with no store, or more than one; a store
 * not directly behind an MI_FLUSH; anything but MI_NOOP after it. Licence is
 * requirement: a stream whose limits name an offset is one a submit will
 * WAIT for, so the store has to be there, once, last.
 */
#define V9X_I9XX_P5_BREADCRUMB           19u

/* Every field of the limits to zero, appended ones included, so a caller
 * that sets what it means gets the scene default for the rest. The 16-bit
 * scene callers left the appended fields unset before this existed. */
struct v9x_i9xx_decode_limits;
struct v9x_i9xx_dx9_state;
struct v9x_i9xx_dx9_sampler;
void v9x_i9xx_decode_limits_clear(
    struct v9x_i9xx_decode_limits *limits);

/* Float transport refusal reasons, from i9xx_float.c. */
#define V9X_I9XX_FLOAT_OK                 0u
#define V9X_I9XX_FLOAT_NEGATIVE           1u
#define V9X_I9XX_FLOAT_TOO_LARGE          2u
#define V9X_I9XX_FLOAT_NOT_FINITE         3u
#define V9X_I9XX_FLOAT_DENORMAL           4u
#define V9X_I9XX_FLOAT_FRACTIONAL         5u
#define V9X_I9XX_FLOAT_NEGATIVE_ZERO      6u

/* ------------------------------------------------------------------ */
/* Leaf unit entry points.                                              */
/* ------------------------------------------------------------------ */

/* src\chipsets\intel\i9xx_float.c */
v9x_u16 v9x_i9xx_float_from_int(v9x_u32 value, v9x_u32 *bits);
v9x_u16 v9x_i9xx_float_to_int(v9x_u32 bits, v9x_u32 *value);

/*
 * src\chipsets\intel\i9xx_3d_stream.c - the 8-bit-to-565 conversion this
 * chip's colour backend was MEASURED to use, 2026-09-15.
 *
 * Intel-specific on purpose. The shared software rasteriser truncates, which
 * is a legitimate and common choice, and nothing here says it is wrong; the
 * two simply disagree by up to one level per channel. Changing the shared
 * rasteriser to match one chip would be a change to every chip's output made
 * on one chip's evidence, so the expectation lives on the Intel side and the
 * disagreement is reported rather than hidden.
 *
 * round(v * max / 255), evaluated as (v * max + 127) / 255 so it is integer
 * throughout. Clamping is structural rather than applied: v <= 255 gives a
 * result <= max for every max here, so no channel can overflow its field.
 *
 * docs\decisions6-09-15-intel-565-conversion-rounds.md carries the two
 * colours that separate this from truncation on all three channels.
 */
v9x_u16 v9x_i9xx_rgb565_round(v9x_u32 red, v9x_u32 green, v9x_u32 blue);

/* src\chipsets\intel\i9xx_3d.c */
/* Dwords before the 3D state block: the GPU fill plus its MI_FLUSH. */
v9x_u32 v9x_i9xx_phase5_fill_extent(void);
v9x_u32 v9x_i9xx_3d_state_extent(void);
/* The same block plus MAP_STATE and SAMPLER_STATE, and S2 declaring one 2D
 * coordinate set. One emission path serves both. */
v9x_u32 v9x_i9xx_textured_state_extent(void);
/*
 * The DEPTH state block: the untextured one plus a depth BUF_INFO, with S6
 * carrying the test enable, the LESS function, and - only when `writes` is
 * non-zero - the write enable.
 */
/*
 * The ALPHA state block: the untextured one with S6 carrying the alpha test,
 * and for a blend scene the IAB disable as well - one dword more.
 */
v9x_u32 v9x_i9xx_alpha_state_extent(v9x_u32 kind);
v9x_status v9x_i9xx_build_alpha_state(
    v9x_u32 target_offset, v9x_u32 target_pitch,
    v9x_u32 width, v9x_u32 height, v9x_u32 kind,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
v9x_u32 v9x_i9xx_depth_state_extent(void);
v9x_status v9x_i9xx_build_depth_state(
    v9x_u32 target_offset, v9x_u32 target_pitch,
    v9x_u32 width, v9x_u32 height,
    v9x_u32 depth_offset, v9x_u32 depth_pitch, v9x_u32 writes,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/*
 * The depth CLEAR: one XY_COLOR_BLT filling the depth buffer with the far
 * value, then an MI_FLUSH. Mesa clears depth this way too - its blitter path
 * calls i915_fill_blit - so this needs no packet the driver does not have and
 * keeps the CPU out of the aperture, which the errata gate requires.
 */
v9x_u32 v9x_i9xx_depth_clear_extent(void);
v9x_status v9x_i9xx_build_depth_clear(
    v9x_u32 depth_offset, v9x_u32 depth_pitch, v9x_u32 depth_bytes,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
v9x_status v9x_i9xx_build_textured_state(
    v9x_u32 target_offset, v9x_u32 target_pitch,
    v9x_u32 width, v9x_u32 height,
    const struct v9x_i9xx_texture *texture,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
v9x_status v9x_i9xx_build_3d_state(
    v9x_u32 target_offset, v9x_u32 target_pitch,
    v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/*
 * The runtime block: target, and whichever of a texture and a depth buffer
 * the application bound. The only block that may carry both - every scene
 * carries one thing, which is what makes a scene readable.
 *
 * texture null is untextured; depth_offset zero is un-Z'd. blend_src and
 * blend_dst are S6 factor codes from the four the audit sources - ZERO 1,
 * ONE 2, SRC_ALPHA 5, INV_SRC_ALPHA 6 - and both zero is an opaque draw.
 * Non-zero enables the colour blend, ADD, with those factors and the IAB
 * disable in front, exactly as the blend scene carries them; the scene
 * measured SRC_ALPHA over INV_SRC_ALPHA (intel47), and the other pairings of
 * the same four codes are the same two fields with other values, UNMEASURED.
 * Destination-alpha factors are not codes this builder accepts.
 *
 * cylinder is V9X_I9XX_CYLINDER_U and/or _V, or zero: which texture
 * coordinates wrap the short way (S3). Refused without a texture - there is
 * no coordinate to wrap - and refused with any other bit.
 *
 * alpha_test is S6's alpha-test field as v9x_i9xx_alpha_test_bits builds
 * it - enable, function, reference - or zero for none. Refused with any bit
 * outside the field, or with the field set and the enable clear.
 */
v9x_u32 v9x_i9xx_runtime_state_extent(v9x_u32 textured, v9x_u32 depthed,
                                      v9x_u32 blend);
/* The block with no fog: v9x_i9xx_build_runtime_state_fog, declared with
 * the fog encodings below, with fog zero. A macro rather than a function so
 * the 16-bit driver, which compiles i9xx_3d.c into I9XXCODE and never builds
 * a runtime stream, carries no forwarding body (2026-10-04: the segment
 * stood 61 bytes over its budget with one). */
#define v9x_i9xx_build_runtime_state(target_offset, target_pitch, width,     \
                                     height, texture, depth_offset,          \
                                     depth_pitch, depth_writes,              \
                                     depth_compare, blend_src, blend_dst,    \
                                     cylinder, alpha_test, stream, capacity, \
                                     written)                                \
    v9x_i9xx_build_runtime_state_fog((target_offset), (target_pitch),       \
                                     (width), (height), (texture),          \
                                     (depth_offset), (depth_pitch),         \
                                     (depth_writes), (depth_compare),       \
                                     (blend_src), (blend_dst), (cylinder),  \
                                     (alpha_test), 0ul, (stream),           \
                                     (capacity), (written))
/* Is this one of the four S6 factor codes this driver emits? */
v9x_u16 v9x_i9xx_blend_factor_known(v9x_u32 factor);

/* src\chipsets\intel\i9xx_fragprog.c - no arguments, because the program is a
 * constant, and it is a constant because Phase 6 forbids a shader compiler. */
v9x_u32 v9x_i9xx_fragment_program_extent(void);
v9x_status v9x_i9xx_build_fragment_program(
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/* src\chipsets\intel\i9xx_vertex.c */
v9x_u32 v9x_i9xx_vertex_run_extent(void);
v9x_status v9x_i9xx_build_vertex_run(
    v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/* ------------------------------------------------------------------ */
/* Texture state. Every value below is licensed by a section of         */
/* docs\decisions\2026-09-16-intel-gen3-texture-packet-audit.md.        */
/* ------------------------------------------------------------------ */

/*
 * Both packets share major opcode 0x1d and differ only in the sub-opcode,
 * which is the same shape LOAD_STATE_IMMEDIATE_1 (0x04) already uses. Audit
 * sections 4 and 5; both headers agree and both trees emit them DIRECTLY into
 * the batch rather than through LOAD_INDIRECT, which is why Phase 6 needs no
 * indirect state at all.
 */
#define V9X_I9XX_3DSTATE_MAP_STATE       ((v9x_u32)0x7d000000ul)
#define V9X_I9XX_3DSTATE_SAMPLER_STATE   ((v9x_u32)0x7d010000ul)

/*
 * MS3, the first per-map dword after the address. Both trees compose it as
 * format | tiling | ((height - 1) << 21) | ((width - 1) << 10). Dimensions are
 * MINUS ONE, stated by both use sites rather than inferred. Audit section 4.
 */
#define V9X_I9XX_MS3_HEIGHT_SHIFT        21
#define V9X_I9XX_MS3_WIDTH_SHIFT         10
/*
 * MS3 format field: MAPSURF_16BIT (2 << 7) with one of the MT_16BIT_* types
 * in bits 5:3. RGB565 is 0, ARGB1555 is 1, ARGB4444 is 2 - the values Mesa's
 * i915_reg.h names MT_16BIT_RGB565 / _ARGB1555 / _ARGB4444 and that its
 * translate_texture_format selects for MESA_FORMAT_RGB565, ARGB1555 and
 * ARGB4444; xf86-video-intel's i915 format table reaches the same three
 * encodings. Texture-packet audit (2026-09-16) section 4 for the field; the
 * alpha/blend audit section 8 recorded the two alpha types as present and
 * not needed - intel56 measured Final Reality's textures as 4:4:4:4, and
 * they are needed now.
 *
 * RGB565 remains the scene format, chosen so a wrong pixel is not also a
 * conversion question. The two alpha formats are UNMEASURED on this part
 * until a capture samples one.
 */
#define V9X_I9XX_MAPSURF_16BIT_RGB565    ((v9x_u32)0x00000100ul)
#define V9X_I9XX_MAPSURF_16BIT_ARGB1555  ((v9x_u32)0x00000108ul)
#define V9X_I9XX_MAPSURF_16BIT_ARGB4444  ((v9x_u32)0x00000110ul)
/*
 * Four more, for pixel shaders (step 5a of docs\plans\gen3-ps11-pixel-
 * shaders.md), emitted by the 32-bit side only (V9X_I9XX_TWO_UNITS below):
 * MAPSURF_32BIT (3 << 7) with ARGB8888 (0), XRGB8888 (2) and the signed
 * QWVU8888 (4), and MAPSURF_16BIT with the signed 88DVDU (5), each type
 * << 3. Mesa's and xf86's i915_reg.h give the same codes. Neither
 * driver ever selects the two signed ones, so their channel order (U in
 * the lowest byte read as the first channel, as the names run Q W V U
 * from the top) and their signed range are read from the names alone,
 * UNMEASURED until the netbook samples them.
 */
#define V9X_I9XX_MAPSURF_32BIT_ARGB8888  ((v9x_u32)0x00000180ul)
#define V9X_I9XX_MAPSURF_32BIT_XRGB8888  ((v9x_u32)0x00000190ul)
#define V9X_I9XX_MAPSURF_32BIT_QWVU8888  ((v9x_u32)0x000001a0ul)
#define V9X_I9XX_MAPSURF_16BIT_88DVDU    ((v9x_u32)0x00000128ul)
/* MT_16BIT_L16 (8 << 3, i915_reg.h): one 16-bit luminance read into red,
 * green and blue, alpha one. 3DMark03's volumes. */
#define V9X_I9XX_MAPSURF_16BIT_L16       ((v9x_u32)0x00000140ul)
/*
 * The two bump formats with a luminance, for BUMPENVMAPLUMINANCE:
 * MAPSURF_16BIT with MT_16BIT_BUMP_655LDVDU (6) and MAPSURF_32BIT with
 * MT_32BIT_XLVU8888 (7), Mesa's i915_reg.h codes, each << 3. As with the
 * two signed ones no driver selects them: that du is the first channel,
 * dv the second and the luminance, unsigned, the third is read from the
 * names, UNMEASURED until a probe samples them.
 */
#define V9X_I9XX_MAPSURF_16BIT_655LDVDU  ((v9x_u32)0x00000130ul)
#define V9X_I9XX_MAPSURF_32BIT_XLVU8888  ((v9x_u32)0x000001b8ul)
/*
 * DXT1, DXT3 and DXT5: MAPSURF_COMPRESSED (6 << 7) with MT_COMPRESS_DXT1
 * (0), MT_COMPRESS_DXT2_3 (1) and MT_COMPRESS_DXT4_5 (2), each << 3 (Mesa
 * gallium i915_reg.h; i915_state_sampler.c selects them for DXT1_RGBA,
 * DXT3_RGBA and DXT5_RGBA). MS3 keeps the size in texels; MS4's pitch is
 * a row of 4 x 4 blocks in bytes (i915_resource_texture.c's stride).
 * 32-bit side only.
 */
#define V9X_I9XX_MAPSURF_DXT1            ((v9x_u32)0x00000300ul)
#define V9X_I9XX_MAPSURF_DXT2_3          ((v9x_u32)0x00000308ul)
#define V9X_I9XX_MAPSURF_DXT4_5          ((v9x_u32)0x00000310ul)
/* MS3's surface-size field, MAPSURF_32BIT and MAPSURF_COMPRESSED in it. */
#define V9X_I9XX_MAPSURF_SIZE_MASK       ((v9x_u32)0x00000380ul)
#define V9X_I9XX_MAPSURF_32BIT           ((v9x_u32)0x00000180ul)
#define V9X_I9XX_MAPSURF_COMPRESSED      ((v9x_u32)0x00000300ul)
/* Is this one of the MS3 formats this driver emits: the three 16-bit
 * colour formats everywhere, and the four above on the 32-bit side? Also
 * in i9xx_texture.c, where the builder refuses anything else. */
v9x_u16 v9x_i9xx_map_format_known(v9x_u32 format);
/* Both must be CLEAR for a linear texture, on the same argument the render
 * target's BUF_INFO uses. */
#define V9X_I9XX_MS3_TILED_SURFACE       ((v9x_u32)0x00000002ul)
#define V9X_I9XX_MS3_TILE_WALK           ((v9x_u32)0x00000001ul)

/*
 * MS4. Pitch in DWORDS minus one, which both trees state.
 *
 * xf86 sets this field and nothing else; Mesa additionally ORs a cube-face
 * enable mask even for 2D textures. The audit records that divergence and
 * takes xf86's minimal form as a judgement: enabling six faces on a texture
 * that has none is a claim with nothing behind it. If the part refuses, Mesa's
 * form is one constant away.
 */
#define V9X_I9XX_MS4_PITCH_SHIFT         21
/*
 * MS4 MAX_LOD: the lowest-resolution level the sampler may reach, in QUARTER
 * levels (u4.2). Mesa gallium i915_reg.h:751-752 defines the field at bits
 * 9-14; i915_state_sampler.c:291 fills it with num_levels * 4, and Mesa 21.3
 * classic i915_texstate.c:196 with U_FIXED(maxlod, 2) clamped to 11 - the
 * two trees agree on the unit and on the ceiling. Zero, the value every map
 * carried before 2026-09-25, keeps the sampler on the top level. The macro is
 * shared by the builder and the decoder so the two cannot compose it
 * differently.
 */
#define V9X_I9XX_MS4_MAX_LOD_SHIFT       9
#define V9X_I9XX_MAX_LOD_LEVELS          ((v9x_u32)11ul)
#define V9X_I9XX_MS4_MAX_LOD(levels) \
    ((v9x_u32)((levels) << 2) << V9X_I9XX_MS4_MAX_LOD_SHIFT)

/*
 * The field widths, which bound what a texture may be. Height occupies bits
 * 21-31 and width bits 10-20, eleven bits each; the pitch field is bits 21-31
 * of MS4 and holds dwords minus one.
 */
#define V9X_I9XX_MAP_DIMENSION_MAX       ((v9x_u32)2048ul)
#define V9X_I9XX_MAP_PITCH_MAX           ((v9x_u32)8192ul)

/*
 * SS2: three filter fields. FILTER_NEAREST and MIPFILTER_NONE are both zero,
 * so nearest sampling with no mips leaves every filter field clear - named
 * rather than written as a bare 0, because "the value is zero" and "the field
 * was forgotten" must not look alike. Audit section 5.
 */
#define V9X_I9XX_SS2_NEAREST_NO_MIP      ((v9x_u32)0x00000000ul)
/*
 * The filter fields by name, for the one other filter this driver emits.
 * Shifts from the audit's SS2 table (both trees); FILTER_LINEAR is 1 in
 * i915_reg.h beside FILTER_NEAREST 0. MIN and MAG are separate fields and
 * are set separately, because Direct3D's TEXTUREMIN and TEXTUREMAG are two
 * render states and an application may ask for one without the other. The
 * mip field is V9X_I9XX_SS2_MIP's, below, and stays MIPFILTER_NONE for a map
 * without levels. Added 2026-09-17 for Final Reality's linear filter;
 * UNMEASURED until the boot that carries it.
 */
#define V9X_I9XX_SS2_MIN_FILTER_SHIFT    14
#define V9X_I9XX_SS2_MAG_FILTER_SHIFT    17
#define V9X_I9XX_SS2_MIP_FILTER_SHIFT    20
#define V9X_I9XX_FILTER_NEAREST          ((v9x_u32)0ul)
#define V9X_I9XX_FILTER_LINEAR           ((v9x_u32)1ul)
#define V9X_I9XX_SS2_MIN_LINEAR \
    (V9X_I9XX_FILTER_LINEAR << V9X_I9XX_SS2_MIN_FILTER_SHIFT)
#define V9X_I9XX_SS2_MAG_LINEAR \
    (V9X_I9XX_FILTER_LINEAR << V9X_I9XX_SS2_MAG_FILTER_SHIFT)
/* The SS2 word for a map: nearest is the absence of both bits. */
v9x_u32 v9x_i9xx_sampler_filter_word(v9x_u32 min_linear, v9x_u32 mag_linear);
/*
 * The SS2 mip filter field, bits 20-21: NONE 0, NEAREST 1, LINEAR 3. Mesa
 * gallium i915_reg.h:773-775 defines the three; gallium i915_state.c:90-95
 * maps PIPE_TEX_MIPFILTER_* onto them and Mesa 21.3 classic
 * i915_texstate.c:203-227 maps the GL mipmap minification filters, both
 * shifting by SS2_MIP_FILTER_SHIFT. Value 2 is defined by neither and is
 * refused. Added 2026-09-25 with the mip trees; NONE is what every map
 * without levels still carries.
 */
#define V9X_I9XX_MIPFILTER_NONE          ((v9x_u32)0ul)
#define V9X_I9XX_MIPFILTER_NEAREST       ((v9x_u32)1ul)
#define V9X_I9XX_MIPFILTER_LINEAR        ((v9x_u32)3ul)
#define V9X_I9XX_MIPFILTER_KNOWN(filter) \
    ((filter) == V9X_I9XX_MIPFILTER_NONE || \
     (filter) == V9X_I9XX_MIPFILTER_NEAREST || \
     (filter) == V9X_I9XX_MIPFILTER_LINEAR)
#define V9X_I9XX_SS2_MIP(filter) \
    ((v9x_u32)(filter) << V9X_I9XX_SS2_MIP_FILTER_SHIFT)

/*
 * SS3: addressing. Coordinates are normalized to [0,1], every axis clamps to
 * the edge, and the MAP INDEX names which map this sampler reads - a sampler
 * and a map are not implicitly paired, which is why unit 0 is written out.
 */
#define V9X_I9XX_SS3_NORMALIZED_COORDS   ((v9x_u32)0x00000020ul)
#define V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE ((v9x_u32)2ul)
/* TEXCOORDMODE_WRAP is 0 in i915_reg.h (WRAP 0, MIRROR 1, CLAMP_EDGE 2). A
 * tiled texture under CLAMP_EDGE repeats its edge texel outside [0,1], which
 * is the horizontal streaking intel62's photograph shows on Final Reality's
 * sky and terrain. Added 2026-09-17; UNMEASURED until that boot. */
#define V9X_I9XX_TEXCOORDMODE_WRAP       ((v9x_u32)0ul)
/*
 * TEXCOORDMODE_MIRROR, 1: Direct3D's D3DTADDRESS_MIRROR, the texture
 * reflected on every repeat. Defined identically in Mesa gallium
 * src\gallium\drivers\i915\i915_reg.h:809 and xf86-video-intel
 * src\sna\gen3_render.h:822, and USED by Mesa gallium i915_state.c:69-70
 * (PIPE_TEX_WRAP_MIRROR_REPEAT), Mesa 21.3 classic i915_texstate.c:126-127
 * (GL_MIRRORED_REPEAT) and xf86-video-intel gen3_render.c:362. Added
 * 2026-09-25; measured by 3D WinBench 98's Mirror Texture Addressing test.
 */
#define V9X_I9XX_TEXCOORDMODE_MIRROR     ((v9x_u32)1ul)

/*
 * The address mode a map asks for, in struct v9x_i9xx_texture's `wrap` and
 * the decode limits' `texture_wrap`. Driver vocabulary, translated to a
 * TEXCOORDMODE by the two macros below, which the builder and the decoder
 * both use so the two cannot disagree. Macros rather than a function so the
 * translation adds no exported symbol. 0 and 1 are the values every caller
 * used before MIRROR existed, and they keep their meanings.
 */
#define V9X_I9XX_ADDRESS_CLAMP           ((v9x_u32)0ul)
#define V9X_I9XX_ADDRESS_WRAP            ((v9x_u32)1ul)
#define V9X_I9XX_ADDRESS_MIRROR          ((v9x_u32)2ul)
#define V9X_I9XX_ADDRESS_KNOWN(address) \
    ((address) <= V9X_I9XX_ADDRESS_MIRROR)
#define V9X_I9XX_ADDRESS_TEXCOORDMODE(address) \
    ((address) == V9X_I9XX_ADDRESS_WRAP ? V9X_I9XX_TEXCOORDMODE_WRAP : \
     (address) == V9X_I9XX_ADDRESS_MIRROR ? V9X_I9XX_TEXCOORDMODE_MIRROR : \
     V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE)
#define V9X_I9XX_SS3_TCX_SHIFT           12
#define V9X_I9XX_SS3_TCY_SHIFT           9
#define V9X_I9XX_SS3_TCZ_SHIFT           6
#define V9X_I9XX_SS3_MAP_INDEX_SHIFT     1

/* SS4 is the border colour. Nothing samples it under clamp-to-edge, so zero
 * is both correct and inert. */
#define V9X_I9XX_SS4_BORDER_COLOR        ((v9x_u32)0x00000000ul)

/*
 * S2 is eight nibbles, one per coordinate unit. Phase 5 emits all-ones - every
 * unit absent. The textured form clears unit 0's nibble and leaves
 * TEXCOORDFMT_2D, which is zero. Audit section 6.
 */
#define V9X_I9XX_TEXCOORDFMT_2D          ((v9x_u32)0x0ul)
#define V9X_I9XX_TEXCOORDFMT_NOT_PRESENT ((v9x_u32)0xful)
/*
 * 0xFFFFFFF0: unit 0's nibble is TEXCOORDFMT_2D (zero) and units 1-7 remain
 * NOT_PRESENT (0xf).
 *
 * Not asserted by a host test. A test comparing a constant with the literal it
 * was defined as cannot fail - the compiler says so, calling the failure
 * branch unreachable - and it would be the third such tautology in this tree.
 * The value is established by the audit and will be checked where it is USED,
 * against the stream a builder produces.
 */
#define V9X_I9XX_S2_TEXTURED_UNIT0       ((v9x_u32)0xfffffff0ul)

/*
 * The fragment program's texture instructions. Three dwords each, the same
 * width as the arithmetic instructions the untextured program already uses.
 * Audit section 8.
 */
#define V9X_I9XX_T0_TEXLD                ((v9x_u32)0x15000000ul)
#define V9X_I9XX_T0_DEST_TYPE_SHIFT      19
#define V9X_I9XX_T0_DEST_NR_SHIFT        14
#define V9X_I9XX_T0_SAMPLER_NR_SHIFT     0
#define V9X_I9XX_T1_ADDR_TYPE_SHIFT      24
#define V9X_I9XX_T1_ADDR_NR_SHIFT        17
/*
 * The declaration opcode, its shifts, the channel mask and the T and OC
 * register types ALREADY EXIST as V9X_I9XX_FS_* - the untextured program
 * declares and moves with them. Only the sampler type and the coordinate
 * register are new here.
 *
 * A second spelling of a constant is the defect this file has spent two days
 * removing, so these are not redefined.
 */
#define V9X_I9XX_FS_REG_TYPE_S           ((v9x_u32)3ul)
/* Interpolated texture coordinate set 0. The diffuse colour is T8; the
 * coordinate sets are the low numbers. */
#define V9X_I9XX_FS_T_TEX0               ((v9x_u32)0ul)

/*
 * The MODULATE instruction and the fields it needs.
 *
 * docs\decisions\2026-09-16-intel-gen3-modulate-and-depth-audit.md section 1.
 * A0_MUL is stated identically by Mesa and by four xf86 headers, with the
 * same comment, and an arithmetic instruction is three dwords:
 *
 *   A0 = op | dest | channel mask | src0 type and nr
 *   A1 = src0 swizzle | src1 type, nr, X and Y
 *   A2 = src1 Z and W | src2
 *
 * SRC1'S SWIZZLE IS SPLIT. Its X and Y selectors live in A1 at shifts 4 and
 * 0; its Z and W live in A2 at shifts 28 and 24. src0's four all live in A1.
 * Putting all four of src1's in A1 - the obvious reading, and the one the
 * audit exists to forestall - emits a colour multiplied by (r, g, r, r),
 * which is a wrong picture with no error anywhere.
 */
#define V9X_I9XX_FS_A0_MUL               ((v9x_u32)0x03000000ul)
/* Temporaries. Mesa: "no need to dcl, must be written before read". */
#define V9X_I9XX_FS_REG_TYPE_R           ((v9x_u32)0ul)
#define V9X_I9XX_FS_A1_SRC1_TYPE_SHIFT   13u
#define V9X_I9XX_FS_A1_SRC1_NR_SHIFT     8u
/*
 * The identity swizzle for src1, split over the two dwords it occupies.
 * X=0 and Y=1 in A1; Z=2 and W=3 in A2. Written as the two halves they are,
 * rather than as one constant that could only be wrong.
 */
#define V9X_I9XX_FS_A1_SRC1_SWIZZLE_XY   ((v9x_u32)0x00000001ul)
#define V9X_I9XX_FS_A2_SRC1_SWIZZLE_ZW   ((v9x_u32)0x23000000ul)

/*
 * One linear 2D texture: where it is, how big, and how wide a row is.
 *
 * offset is a graphics address in the same space as the render target's
 * BUF_INFO address - the space Phase 4 measured and Phase 5 uses. The audit
 * records that neither reference tree states an alignment requirement, so the
 * page alignment this driver applies is a choice and not a finding.
 */
struct v9x_i9xx_texture {
    v9x_u32 offset;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 pitch;
    /* One of the V9X_I9XX_MAPSURF_16BIT_* values. Zero is NOT a default:
     * the builder refuses it, so a caller that forgot to say gets an error
     * rather than a 565 sampler over a 4444 surface. */
    v9x_u32 format;
    /*
     * How the sampler reads this map. Non-zero `wrap` tiles outside [0,1]
     * (TEXCOORDMODE_WRAP) instead of clamping to the edge; non-zero
     * `mag_linear` and `min_linear` filter bilinearly instead of nearest
     * when the texture is enlarged and when it is shrunk, each its own SS2
     * field because Direct3D sets them as two render states. Zero for all
     * three IS the default here, deliberately unlike `format`: it is the
     * audited state every scene and every earlier initialiser meant, and a
     * wrong guess draws a blurred or stretched texture rather than reading
     * the wrong memory.
     */
    v9x_u32 wrap;
    v9x_u32 mag_linear;
    v9x_u32 min_linear;
    /*
     * The mip chain, APPENDED 2026-09-25 so every positional initialiser
     * keeps its meaning with zeros here: no levels below the top, no mip
     * filter. `max_lod` counts the levels BELOW the top (a 256 chain to 1x1
     * is 8), at most V9X_I9XX_MAX_LOD_LEVELS; the sampler finds each one at
     * the offset Gen3's fixed layout gives it from `offset` and `pitch`,
     * which is v9x_d3d_i9xx_layout_miptree's business and not this
     * builder's. `mip_filter` is a V9X_I9XX_MIPFILTER_* value.
     */
    v9x_u32 mip_filter;
    v9x_u32 max_lod;
};

/* src\chipsets\intel\i9xx_texture.c */
v9x_u32 v9x_i9xx_map_state_extent(v9x_u32 count);
v9x_status v9x_i9xx_build_map_state(
    const struct v9x_i9xx_texture *maps, v9x_u32 count,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
v9x_u32 v9x_i9xx_sampler_state_extent(v9x_u32 count);
/* Four quadrant blits and an MI_FLUSH: the texture is painted by the GPU,
 * which keeps the CPU out of the aperture as the errata gate requires. */
v9x_u32 v9x_i9xx_texture_paint_extent(void);
v9x_status v9x_i9xx_build_texture_paint(
    const struct v9x_i9xx_texture *texture,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* What a probe should read in quadrant n. Zero for an index that is not a
 * quadrant, which no caller may treat as a colour. */
v9x_u32 v9x_i9xx_texture_quadrant_color(v9x_u32 quadrant);
/* One sampler per map, reading each map's wrap and linear fields; the map
 * index is the array index. */
v9x_status v9x_i9xx_build_sampler_state(
    const struct v9x_i9xx_texture *maps, v9x_u32 count,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/* src\chipsets\intel\i9xx_fragprog.c - the sampling program. texld writes the
 * output colour directly, which xf86 does in terms ("load directly to output
 * color"), so this is three instructions and not four. */
v9x_u32 v9x_i9xx_sampling_program_extent(void);
v9x_status v9x_i9xx_build_sampling_program(
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* The MODULATE program: sample into a temporary, multiply by the interpolated
 * diffuse colour, write that. Five instructions where sampling has three. */
/*
 * The textured programs, by what they do with ALPHA.
 *
 * Direct3D's legacy MODULATE multiplies the colour channels and takes the
 * alpha from the TEXTURE when the texture has one, from the vertex when it
 * does not; MODULATEALPHA multiplies alpha too. The first program this
 * driver wrote multiplied all four channels, which is MODULATEALPHA: with a
 * half-alpha texel over a half-alpha vertex it blends at a quarter where
 * MODULATE blends at a half, visible the moment blending is on. So there are
 * three, and the HAL picks by the blend state and the map format:
 *
 *   MODULATE_ALPHA    mul oC, R0, T8                 (the original; 16 dwords)
 *   MODULATE_TEXALPHA mul oC.xyz, R0, T8; mov oC.w, R0   (alpha formats)
 *   MODULATE_DIFFALPHA mul oC.xyz, R0, T8; mov oC.w, T8  (565, no alpha)
 *
 * The partial destination masks are the same field as CHANNEL_ALL with fewer
 * bits; MOV is the untextured program's opcode with a register source. The
 * decoder pins a runtime stream to the declared program's length. All three
 * are DERIVED from the same audit and only the first has been sampled.
 */
#define V9X_I9XX_TEXPROG_MODULATE_ALPHA     ((v9x_u32)0ul)
#define V9X_I9XX_TEXPROG_MODULATE_TEXALPHA  ((v9x_u32)1ul)
#define V9X_I9XX_TEXPROG_MODULATE_DIFFALPHA ((v9x_u32)2ul)
/*
 * DECAL, from 2026-09-25: Direct3D's D3DTBLEND_DECAL, the texel's colour and
 * alpha as the result with the vertex colour ignored. That is the sampling
 * program - texld straight to oC - which scene 1 has run on this part, so no
 * new instruction is involved; the declaration only lets a runtime stream
 * carry it.
 */
#define V9X_I9XX_TEXPROG_DECAL              ((v9x_u32)3ul)
v9x_u32 v9x_i9xx_texture_program_extent(v9x_u32 program);
v9x_status v9x_i9xx_build_texture_program(
    v9x_u32 program, v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
v9x_u32 v9x_i9xx_modulate_program_extent(void);
v9x_status v9x_i9xx_build_modulate_program(
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/* ------------------------------------------------------------------ */
/* Phase 6 scenes. src\chipsets\intel\i9xx_scene.c                     */
/* ------------------------------------------------------------------ */

/*
 * A scene is one complete, independent draw: a fill, a full state block, the
 * fragment program, an MI probe and a run of triangles. Several scenes run on
 * one armed boot, one after another, each with its own probes written to disk
 * before the next submits anything.
 *
 * The rule that makes that safe is INDEPENDENCE, not brevity: a scene may not
 * depend on state another scene left behind. Every scene re-emits complete
 * state, which is what the Phase 5 constraint "complete state re-emitted every
 * draw" bought and what makes a failure attributable to one scene.
 * docs\plans\intel-phase6-bundled-scenes.md has the argument in full.
 *
 * Scenes REUSE the single render target rather than each owning one. That is
 * forced arithmetic, not a preference: the reserve is 0x100000 bytes, the
 * ring, status page, scratch page, target and upper guard already consume
 * 0xA9000, and a second 640x480x16 target needs 0x96000 against the 0x57000
 * that remains. The earlier plan asserted a per-scene allocator without doing
 * this subtraction.
 *
 * Reuse costs nothing that matters. A scene's pixels are destroyed by the next
 * scene's fill, but the probes are the evidence and they are already on disk -
 * the same flush-after-every-step property that makes a hang localisable.
 */
/*
 * Three, raised from two on 2026-09-16 for the depth-write scene.
 *
 * That scene needs exactly three: two that draw at different depths and a
 * third BEHIND both, which is the only draw that distinguishes a working depth
 * test from paint order. Two triangles cannot ask the question - the second
 * simply overwrites the first, which is what an unconditional draw does.
 */
#define V9X_I9XX_SCENE_MAX_TRIANGLES     ((v9x_u32)3ul)
/*
 * How many triangles ONE APPLICATION BATCH may carry, which is a different
 * number from a scene's and was the same one by accident until 2026-09-16.
 *
 * A scene draws three triangles because three is what its probes read back.
 * The runtime run builders reused that bound, so every DrawPrimitive call
 * with more than three triangles was refused before it reached the stream -
 * and a refused batch is an error return the application sees as a failed
 * draw. intel52 measured the damage: 404 RenderPrimitive calls produced about
 * eighty submissions, and the gap was this.
 *
 * Sixty-four, which is what the HAL's vertex buffer holds. The bound is not
 * arbitrary: both run builders multiply it in SIXTEEN BITS, because a 32-bit
 * multiply in I9XXCODE calls __U4M in the default code segment and a near
 * call cannot reach it. 64 * 21 dwords is 1344, which fits; raising this
 * without checking that product is how a link error appears in a file nobody
 * edited.
 */
#define V9X_I9XX_RUNTIME_MAX_TRIANGLES   ((v9x_u32)64ul)
#define V9X_I9XX_SCENE_MAX_PROBES        ((v9x_u32)14ul)

/*
 * The five kinds of scene.
 *
 * PLAIN is Phase 5: no texture, no depth. TEXTURED samples straight to the
 * output colour. MODULATED multiplies the texel by the vertex colour.
 * DEPTH_TEST binds a depth buffer and tests against it without writing;
 * DEPTH_WRITE also writes.
 *
 * Numbered rather than derived, and stable: a kind is published in the capture
 * and read back by the validator.
 */
#define V9X_I9XX_SCENE_PLAIN             ((v9x_u32)0ul)
#define V9X_I9XX_SCENE_TEXTURED          ((v9x_u32)1ul)
#define V9X_I9XX_SCENE_MODULATED         ((v9x_u32)2ul)
#define V9X_I9XX_SCENE_DEPTH_TEST        ((v9x_u32)3ul)
#define V9X_I9XX_SCENE_DEPTH_WRITE       ((v9x_u32)4ul)
/* ALPHA_TEST rejects fragments below a reference; BLEND mixes the fragment
 * with what is already there, by its own alpha. Both are untextured and
 * un-Z'd: the alpha comes from the vertex colour, which the untextured
 * program already moves to the output, so neither needs a texture format
 * this driver has never emitted. Audit section 4. */
#define V9X_I9XX_SCENE_ALPHA_TEST        ((v9x_u32)5ul)
#define V9X_I9XX_SCENE_BLEND             ((v9x_u32)6ul)
/*
 * A RUNTIME stream: geometry an application supplied, into a surface it owns.
 *
 * Every other kind describes a stream this build wrote in full, and the
 * generated CRC pins it byte for byte. A runtime stream cannot be pinned -
 * nobody knows the geometry until the application sends it - and the
 * 2026-09-16 amendment that authorised sustained 3D says so explicitly: the
 * decoder's allowlist stops being a second opinion and becomes the primary
 * guard.
 *
 * So what it relaxes is EXACTLY two things: the geometry and the colours. The
 * triangle count is whatever the primitive declares, within the bound below;
 * the coordinates are any float inside the declared rectangle; the colours are
 * unchecked, because every 32-bit value is a legal colour and a decoder
 * asserting one would be asserting what the application may draw.
 *
 * Everything else stays pinned, and that is the point: the target address, the
 * pitch, the drawing rectangle, the state block's shape, S4, S6, the program
 * length, and the refusal of every texture and depth packet a plain stream may
 * not carry.
 */
#define V9X_I9XX_SCENE_RUNTIME           ((v9x_u32)7ul)

/*
 * THREE COLOURS ON ONE TRIANGLE: the Gouraud scene.
 *
 * Every triangle this project has drawn carries one colour on all three
 * vertices, which makes flat shading and Gouraud shading indistinguishable -
 * and the engine publishes both. Two things are unmeasured behind that:
 *
 *  - Whether the hardware interpolates the diffuse colour across a triangle
 *    at all, which D3DPSHADECAPS_COLORGOURAUDRGB claims.
 *  - Which vertex a FLAT triangle takes its colour from. Intel's datasheet
 *    307502-005 says the provoking vertex "is selectable by state variable
 *    for D3D vs OpenGL"; this driver sets no such bit, so whichever the
 *    hardware defaults to is what every draw gets
 *    (docs\issues\2026-09-17-flat-shading-is-claimed-and-the-provoking-
 *    vertex-is-not-programmed.md).
 *
 * This scene answers the first and gives the numbers the second needs. It
 * cannot answer the second by itself: the flat-shade control is unidentified,
 * so there is no way to draw the same triangle both ways in one boot.
 *
 * Untextured and un-Z'd, so the only thing varying is the vertex colour.
 */
#define V9X_I9XX_SCENE_GOURAUD           ((v9x_u32)8ul)

/*
 * The three vertex colours, BGRA, one primary each.
 *
 * Primaries rather than arbitrary values because the question is direction
 * before it is precision: a probe near the red vertex reading mostly red says
 * the interpolator runs the way the vertex order implies, and reading mostly
 * blue says it does not. Arbitrary colours would need the interpolation model
 * this scene exists to obtain before they could be read at all.
 *
 * Alpha is 0xff in all three. This scene enables no alpha test and no blend,
 * so the top byte is inert here - and holding it constant keeps it that way
 * rather than making it a second variable.
 */
/*
 * Same dword layout as V9X_I9XX_TRI_COLOR_BGRA: alpha in bits 31..24, red in
 * 23..16, green in 15..8, blue in 7..0 - "BGRA" names the byte order in
 * memory. The first cut had A and C the other way round, which would have
 * made a correct interpolator read as a reversed one.
 */
#define V9X_I9XX_GOURAUD_COLOR_A         ((v9x_u32)0xffff0000ul)  /* red   */
#define V9X_I9XX_GOURAUD_COLOR_B         ((v9x_u32)0xff00ff00ul)  /* green */
#define V9X_I9XX_GOURAUD_COLOR_C         ((v9x_u32)0xff0000fful)  /* blue  */

/*
 * The most triangles one runtime submission may carry.
 *
 * A bound rather than no bound: the vertex loop below reads three vertices per
 * triangle out of the stream, so a primitive declaring a count nobody checked
 * would have the decoder walk past the dwords it was given. The core's own
 * batch is smaller than this, so a stream reaching it is already wrong.
 */
#define V9X_I9XX_RUNTIME_TRIANGLES_MAX   ((v9x_u32)1024ul)

/* Does this kind sample a texture? Does it bind a depth buffer, and does it
 * write to one? Derived in one place, so no caller re-derives them. */
/* The word a capture carries for an expectation. Never null, and
 * "unknown" only for a value no expectation constant names. */
const char *v9x_i9xx_probe_expectation_name(v9x_u16 expect);
v9x_u16 v9x_i9xx_scene_kind_textured(v9x_u32 kind);
v9x_u16 v9x_i9xx_scene_kind_depth(v9x_u32 kind);
v9x_u16 v9x_i9xx_scene_kind_depth_writes(v9x_u32 kind);

/*
 * What a probe expects to find, or that it expects nothing.
 *
 * MEASURE is not "unknown because nobody worked it out". It marks a pixel
 * whose value IS the measurement - the shared-edge samples - and writing an
 * expectation there would be a guess recorded as evidence. The validator
 * reports those and fails on the others.
 */
#define V9X_I9XX_PROBE_FILL              ((v9x_u16)0u)
#define V9X_I9XX_PROBE_TRIANGLE0         ((v9x_u16)1u)
#define V9X_I9XX_PROBE_TRIANGLE1         ((v9x_u16)2u)
#define V9X_I9XX_PROBE_TRIANGLE2         ((v9x_u16)3u)
/*
 * The probe expects the colour of texture quadrant n. Four more values, so
 * a probe can name which quadrant it should have read - which is the whole
 * addressing question, and a single TEXTURE expectation could not express
 * it.
 */
#define V9X_I9XX_PROBE_QUADRANT0         ((v9x_u16)16u)
#define V9X_I9XX_PROBE_QUADRANT1         ((v9x_u16)17u)
#define V9X_I9XX_PROBE_QUADRANT2         ((v9x_u16)18u)
#define V9X_I9XX_PROBE_QUADRANT3         ((v9x_u16)19u)
/*
 * The same quadrant, MODULATED by the vertex colour.
 *
 * A separate set rather than a flag on the scene, because what the validator
 * does with them differs in kind: a quadrant expectation is compared against
 * a known bit pattern, a modulated one is compared against the product - and
 * that product is a prediction. The validator fails a modulated probe only
 * for reading the RAW quadrant colour, which means the multiply did not
 * happen, or the fill, which means nothing drew; the value itself is
 * reported.
 */
#define V9X_I9XX_PROBE_MODQUAD0          ((v9x_u16)20u)
#define V9X_I9XX_PROBE_MODQUAD1          ((v9x_u16)21u)
#define V9X_I9XX_PROBE_MODQUAD2          ((v9x_u16)22u)
#define V9X_I9XX_PROBE_MODQUAD3          ((v9x_u16)23u)
/*
 * The probe expects a BLENDED pixel: neither source colour and not the fill.
 *
 * The exact value is a prediction - it depends on the blend arithmetic and
 * then on the 565 conversion - so the validator reports it. What it fails on
 * is the two things that are not predictions: reading either source colour
 * means no blend happened, and reading the fill means nothing drew.
 */
#define V9X_I9XX_PROBE_BLENDED           ((v9x_u16)24u)
/*
 * The probe expects a DRAWN pixel: anything but the fill.
 *
 * For an interior reading whose value is the measurement - the Gouraud
 * interpolator, never read back on this part - but whose presence is not
 * open: the pixel is well inside a triangle the scene submitted, so the one
 * thing it may not read is the fill. MEASURE cannot say that; a scene whose
 * interior probes were all MEASURE passed on a boot where nothing drew, as
 * long as the exterior probes read the fill they would have read anyway.
 * The value is reported, and only the fill fails.
 */
#define V9X_I9XX_PROBE_DRAWN             ((v9x_u16)25u)
#define V9X_I9XX_PROBE_MEASURE           ((v9x_u16)0xffffu)

struct v9x_i9xx_probe {
    /* Published as the capture key, so it survives into every record that
     * cites the result. Static storage; never freed. */
    const char *name;
    v9x_u16 x;
    v9x_u16 y;
    v9x_u16 expect;
};

struct v9x_i9xx_triangle {
    /* Whole pixels, inclusive of the drawing rectangle's last addressable
     * pixel. The builder refuses anything outside it rather than letting the
     * hardware clip, because a clipped vertex is invisible in the capture. */
    v9x_u32 x[3];
    v9x_u32 y[3];
    /* BGRA, one colour for all three vertices - see the vertex builder for
     * why that keeps provoking-vertex rules off the critical path. */
    v9x_u32 color;
    /*
     * V9X_TRUE when this colour's 565 store has been OBSERVED on this chip,
     * V9X_FALSE when it is a prediction the boot exists to test.
     *
     * The distinction decides whether a probe reading something else is a
     * regression or a result. Scene 1 carries a colour chosen precisely
     * because the conversion rule is not established at those channel values;
     * requiring its predicted store would let the experiment confirm and
     * never inform, and would report the most interesting possible outcome -
     * green truncating - as a fault.
     */
    v9x_u16 color_measured;
    /*
     * APPENDED 2026-09-17, and appended rather than inserted because the
     * scene table initialises this struct positionally: a field in the middle
     * silently reassigns every value after it and C89 has no designated form
     * to make that visible.
     *
     * Per-vertex colours, used only when per_vertex is set. `color` above
     * stays the one colour a flat triangle carries, and every scene written
     * before this one leaves these zero and is unaffected.
     *
     * The comment on `color` says one colour keeps provoking-vertex rules off
     * the critical path. That was right while nothing measured them; this is
     * the scene that does, so it is the one place the rule is ON the path.
     */
    v9x_u16 per_vertex;
    v9x_u32 vertex_color[3];
};

struct v9x_i9xx_scene {
    /* Stable across builds and published in the capture. A scene's number is
     * how a probe set is attributed, so reordering the table must not silently
     * renumber the evidence: ids are assigned, not derived from the index. */
    v9x_u32 id;
    /* The BLT fill pattern: two RGB565 pixels in one dword. */
    v9x_u32 fill_dword;
    v9x_u32 triangle_count;
    struct v9x_i9xx_triangle triangles[V9X_I9XX_SCENE_MAX_TRIANGLES];
    /*
     * The pixels this scene reads back, carried WITH the scene rather than
     * held in a parallel table. A probe set that can drift from the geometry
     * it describes is how a capture comes to report fourteen confident values
     * about the wrong triangle.
     */
    v9x_u32 probe_count;
    struct v9x_i9xx_probe probes[V9X_I9XX_SCENE_MAX_PROBES];
    /*
     * WHAT this scene is, as one value rather than a set of flags.
     *
     * It was a `textured` flag until 2026-09-16, when modulation and depth
     * arrived and three independent booleans would have admitted combinations
     * that mean nothing - depth writes without a depth buffer, modulation
     * without a texture. One field cannot express those at all, which is
     * better than checking for them.
     *
     * Neither the texture nor the depth buffer is named here: both are placed
     * by the sandbox layout, which is the only thing that knows where the
     * reserve ends up, and a copy of either address in the scene table would
     * be a second place for it to drift.
     */
    v9x_u32 kind;
};

/*
 * Scenes this build executes, or ZERO if it defines more than the errata
 * decision authorises. Zero is a refusal, not an empty set: every caller
 * treats it as a build fault.
 */
v9x_u32 v9x_i9xx_scene_count(void);
/* The bound the 2026-09-16 amendment set. Five. */
v9x_u32 v9x_i9xx_scene_authorised_draws(void);
v9x_status v9x_i9xx_scene_at(v9x_u32 index, struct v9x_i9xx_scene *out);
v9x_u32 v9x_i9xx_scene_extent(const struct v9x_i9xx_scene *scene);
/*
 * Dwords before the scene's _3DPRIMITIVE - the boundary the executor stops at
 * between its two submissions. Zero if the scene cannot be built.
 *
 * Generated into the mini-VDD's tables rather than written there as a literal.
 * A literal is what carried the old 66-dword layout's boundary of 50 into a
 * 63-dword stream whose primitive is at 47.
 */
v9x_u32 v9x_i9xx_scene_primitive_offset(const struct v9x_i9xx_scene *scene);
v9x_status v9x_i9xx_build_scene_stream(
    const struct v9x_i9xx_scene *scene,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* Zero if the scene cannot be built, which no arm path accepts as a CRC. */
v9x_u32 v9x_i9xx_scene_crc(v9x_u32 index);
/* Over every scene's dwords in execution order, which is what the arm gate
 * compares - the same construction as the Phase 4/5 chain. */
v9x_u32 v9x_i9xx_scene_combined_crc(void);
/* Every scene's probes added up: the aperture-read budget for a whole boot. */
v9x_u32 v9x_i9xx_scene_total_probes(void);


/* src\chipsets\intel\i9xx_vertex.c */
/*
 * Dwords a run of `count` triangles occupies: the primitive command plus
 * count * 3 vertices of 5 dwords each. Zero if count is out of range.
 *
 * A function rather than an expression at each site, and it exists for a
 * LINK-TIME reason. count is a runtime value, so count * 15 in v9x_u32 is a
 * 32-bit multiply, which on 16-bit Watcom is a call to __U4M in the default
 * CODE segment - and this file is compiled into I9XXCODE, from which a near
 * call cannot reach it:
 *
 *     Error! E2052: ... relocation at 0003:21b9 not in the same segment
 *
 * which is what the first version produced, three times over. The same class
 * of fault as the 32-bit divide in the 565 conversion. Here the multiply is
 * done in 16 bits, where it is a single instruction: count is bounded by
 * V9X_I9XX_SCENE_MAX_TRIANGLES before it is used, so the product cannot leave
 * a 16-bit register.
 */
v9x_u32 v9x_i9xx_triangle_run_dwords(v9x_u32 count);

/*
 * A TEXTURED vertex is seven dwords: four of position, one packed colour,
 * then two coordinates. The order is Mesa's fixed attribute sequence, which
 * IS the layout - position, point size, colour, secondary colour, fog, then
 * texture coordinates. Audit section 7.
 *
 * S4 is unchanged: it has no texture-coordinate field, and S2 alone declares
 * that a set exists.
 */
#define V9X_I9XX_TEXTURED_VERTEX_DWORDS  ((v9x_u32)7ul)
v9x_u32 v9x_i9xx_textured_run_dwords(v9x_u32 count);

/*
 * A vertex run built from APPLICATION geometry.
 *
 * The scene builders take whole-pixel integers and one colour per triangle,
 * because that is what a diagnostic scene is. An application supplies floats
 * and a colour per vertex, so this takes the bit patterns directly and does
 * not convert: the caller already holds IEEE-754 floats and a converter here
 * would be a second opinion about numbers nobody needs one on.
 *
 * `xyzw` holds four bit patterns per vertex and `colors` one, for
 * `V9X_I9XX_VERTEX_COUNT * triangles` vertices. The layout it emits is the
 * untextured five-dword vertex, so the state block must be the untextured one.
 *
 * REFUSES rather than clips. The core clips before the engine is called, so a
 * vertex outside the drawing rectangle here means the core and the engine
 * disagree about the target - and drawing it anyway would put pixels outside
 * the surface, which on this part is a write to a page that may not be ours.
 * Every coordinate is checked against the rectangle it will be rasterised in,
 * and every one must be a finite float: a NaN or an infinity in a position is
 * a rasteriser walking an undefined span.
 */
/*
 * The TEXTURED runtime run: the same geometry with a coordinate pair per
 * vertex, seven dwords each instead of five.
 *
 * uv holds two float bit patterns per vertex, u then v, normalized exactly as
 * Direct3D's tu and tv are - the sampler selects SS3_NORMALIZED_COORDS, so a
 * coordinate of one is the far edge whatever size the texture turns out to be
 * and no conversion against the map's dimensions is needed or wanted.
 */
v9x_u32 v9x_i9xx_runtime_run_dwords(v9x_u32 triangles);
v9x_u32 v9x_i9xx_runtime_textured_run_dwords(v9x_u32 triangles);
v9x_status v9x_i9xx_build_textured_runtime_run(
    const v9x_u32 *xyzw, const v9x_u32 *colors, const v9x_u32 *uv,
    v9x_u32 triangles, v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

v9x_status v9x_i9xx_build_runtime_run(
    const v9x_u32 *xyzw, const v9x_u32 *colors, v9x_u32 triangles,
    v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* The guard band: the runtime run builders accept a vertex up to `band`
 * pixels off the target on every side. The HAL sets the measured 1,024
 * before each run; zero, the initial value, is on the target only.
 * docs\plans\intel-gen3-guard-band.md. */
void v9x_i9xx_vertex_set_band(v9x_u32 band);
/* The same band, for the two-unit runtime run builder. */
v9x_u32 v9x_i9xx_vertex_get_band(void);

/*
 * The guard band's vertex test, for the HAL's classifier (step 3 of
 * docs\plans\intel-gen3-guard-band.md): x and y, as bit patterns, finite
 * and inside [-band, width + band] x [-band, height + band] - the bounds
 * the run builders apply under the same band, so a triangle whose three
 * vertices hold is one they take. The bounds are converted once by
 * v9x_i9xx_band_init, which refuses a band past V9X_I9XX_GUARD_BAND_MAX.
 * The flat builds only, as the band is.
 */
struct v9x_i9xx_band {
    v9x_u32 right_bits;
    v9x_u32 bottom_bits;
    v9x_u32 band_bits;
};

v9x_status v9x_i9xx_band_init(struct v9x_i9xx_band *band, v9x_u32 width,
                              v9x_u32 height, v9x_u32 pixels);
v9x_u16 v9x_i9xx_band_holds(const struct v9x_i9xx_band *band,
                            v9x_u32 x_bits, v9x_u32 y_bits);

/*
 * Is this bit pattern a float the rasteriser can walk to, in [0, limit]?
 *
 * Positive, finite, and no greater than the limit. Exposed because the same
 * question is asked of a Z as of a coordinate, and because a caller that
 * wrote the comparison itself would be writing it against the wrong thing:
 * IEEE-754 magnitudes order as integers only while the sign bit is clear, so
 * a negative float compares as a very large one.
 */
/* A legal reciprocal homogeneous W: positive, finite, not zero. One
 * predicate for the builder and the decoder both, because they are the two
 * independent judgements of the same value. */
v9x_u16 v9x_i9xx_float_positive_finite(v9x_u32 bits);
/* A finite float of either sign: what a texture coordinate is. A negative one
 * is ordinary under a normalizing, wrapping sampler. */
v9x_u16 v9x_i9xx_float_finite(v9x_u32 bits);

v9x_u16 v9x_i9xx_float_in_range(v9x_u32 bits, v9x_u32 limit_bits);
/* Finite and in [-lower, upper], both bounds given as the bit patterns of
 * non-negative floats. lower_bits zero is v9x_i9xx_float_in_range: no
 * negative accepted, negative zero included. For the guard band
 * (docs\plans\intel-gen3-guard-band.md), in the flat builds
 * only (V9X_I9XX_TWO_UNITS, below); the 16-bit driver has no band. */
/* A depth within one Z16 step (2^-16) outside [0, 1] as the nearest edge
 * (negative zero as +0); any other bits, NaN and infinities included,
 * unchanged for the run builders to judge. The flat builds only, as
 * above. docs\decisions\2026-11-07-gen3-guard-band-merge.md. */
v9x_u32 v9x_i9xx_float_depth_edge(v9x_u32 bits);
v9x_u16 v9x_i9xx_float_in_span(v9x_u32 bits, v9x_u32 upper_bits,
                               v9x_u32 lower_bits);
/*
 * u_bits and v_bits are IEEE-754 bit patterns, one pair per vertex in
 * triangle-then-vertex order. Taken as bits because the integer converter
 * this driver uses cannot express a coordinate between 0 and 1, and hiding
 * that behind a converter that rounded would put the limit somewhere nobody
 * reads.
 */
v9x_status v9x_i9xx_build_textured_run(
    const struct v9x_i9xx_triangle *triangles, v9x_u32 count,
    const v9x_u32 *u_bits, const v9x_u32 *v_bits,
    v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
v9x_status v9x_i9xx_build_triangle_run(
    const struct v9x_i9xx_triangle *triangles, v9x_u32 count,
    v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/*
 * The same run, with a per-triangle Z.
 *
 * `z_bits[i]` is an IEEE-754 bit pattern applied to all three of triangle
 * i's vertices - flat depth per triangle, which is all an occlusion test
 * needs and which keeps interpolation out of the measurement. Bit patterns
 * because the driver's converter takes integers and the depths this needs
 * are fractions.
 *
 * Vertices are additionally refused at or below y = V9X_I9XX_DEPTH_HEIGHT:
 * the depth buffer is shorter than the render target, and a pixel below it
 * would have the hardware address depth memory past the allocation.
 */
v9x_status v9x_i9xx_build_depth_run(
    const struct v9x_i9xx_triangle *triangles, v9x_u32 count,
    const v9x_u32 *z_bits, v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/* src\chipsets\intel\i9xx_3d_stream.c */
struct v9x_i9xx_phase5_parameters {
    v9x_u32 target_offset;
    v9x_u32 target_pitch;
    v9x_u32 target_bytes;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 fill_word;
    v9x_u32 triangle_color;
    v9x_u32 stream_dwords;
};
void v9x_i9xx_phase5_parameters(struct v9x_i9xx_phase5_parameters *out);
v9x_status v9x_i9xx_build_phase5_stream(
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/*
 * The dword the Phase 5 _3DPRIMITIVE starts at, qword pad included. The
 * first VERTEX dword is one past it.
 *
 * Everything that needs this number calls this: the builder, the capture's
 * OffsetVertices, the capture's vertex-bit reader, and the generator that
 * stamps the mini-VDD's arm table. Four independent sums is what published a
 * primitive header as a vertex coordinate.
 */
v9x_u32 v9x_i9xx_phase5_primitive_offset(void);
v9x_u32 v9x_i9xx_phase5_execution_crc(void);

/*
 * VERTEX FOG, as Mesa's i915 driver does fog: in the fragment program, not
 * through the fixed-function fog unit, which its own context comment says
 * would conflict with fog code in the program (i915_context.c, mesa-20.3.5).
 *
 * The vertex carries the secondary colour after the primary - S4's
 * SPEC_FOG, Mesa's _TNL_ATTRIB_COLOR1 as BGRA bytes - and Direct3D puts the
 * fog factor in that dword's alpha, 1.0 meaning no fog. The program reads it
 * as T9.w and blends toward the fog colour held in constant C0:
 *
 *   mad R2, -T9.wwww, C0, C0       (1 - f) * fog colour
 *   mad oC.xyz, T9.wwww, colour, R2
 *   mov oC.w, alpha
 *
 * Gen3 has no LRP; Mesa lowers it to MADs the same way. One constant
 * register per instruction is the hardware's rule, and C0 read twice in one
 * instruction is one register (i915_reg.h, REG_TYPE_CONST). Every encoding
 * below is Mesa's i915_reg.h / intel_reg.h, and the constants packet layout
 * is corroborated by libdrm's intel_decode.c. DERIVED AND UNVALIDATED until
 * a capture on the netbook says otherwise.
 */
#define V9X_I9XX_S4_VFMT_SPEC_FOG        ((v9x_u32)0x00000800ul)
#define V9X_I9XX_FS_T_SPECULAR           ((v9x_u32)9ul)
#define V9X_I9XX_FS_REG_TYPE_CONST       ((v9x_u32)2ul)
#define V9X_I9XX_FS_A0_MAD               ((v9x_u32)0x04000000ul)
/* src0 = .wwww, and its negation: every channel's negate bit. */
#define V9X_I9XX_FS_A1_SWIZZLE_WWWW      ((v9x_u32)0x33330000ul)
#define V9X_I9XX_FS_A1_NEGATE_SRC0       ((v9x_u32)0x88880000ul)
#define V9X_I9XX_FS_A2_SRC2_TYPE_SHIFT   21u
#define V9X_I9XX_FS_A2_SRC2_NR_SHIFT     16u
#define V9X_I9XX_FS_A2_SRC2_SWIZZLE_XYZW ((v9x_u32)0x00000123ul)
/* _3DSTATE_PIXEL_SHADER_CONSTANTS: length (total - 2), a register mask,
 * then four floats per register named. C0 alone is six dwords. */
#define V9X_I9XX_3DSTATE_PS_CONSTANTS    ((v9x_u32)0x7d060000ul)
#define V9X_I9XX_FOG_CONSTANTS_DWORDS    ((v9x_u32)6ul)
/* The untextured program, as a fog program selector; textured programs
 * are named by V9X_I9XX_TEXPROG_*. */
#define V9X_I9XX_FOGPROG_UNTEXTURED      ((v9x_u32)0xfffffffful)

/* Extent and builder of a fog program; zero / INVALID for an unknown one. */
v9x_u32 v9x_i9xx_fog_program_extent(v9x_u32 program);
v9x_status v9x_i9xx_build_fog_program(
    v9x_u32 program, v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/*
 * SPECULARENABLE, 32-bit side only (i9xx_fog.c, i9xx_multitex.c): the fog
 * stream as it is - S4 SPEC_FOG, the specular dword after the primary
 * colour, C0 loaded - with one instruction more in the program, ahead of
 * the fog blend:
 *
 *   add_sat R1.xyz, colour, T9     colour + specular, clamped as Direct3D
 *                                  clamps it; R1 is then the colour
 *
 * Without FOGENABLE the caller sends each vertex a fog factor of 1 (alpha
 * FFh), and the blend that follows leaves the colour as it is: R2 is
 * -C0 + C0, and oC is the colour plus that. ADD and its saturate bit are
 * Mesa's i915_reg.h A0_ADD and A0_DEST_SATURATE, as the two-unit program's
 * ADD has used them. The flag goes in the `fog` argument of a stream's
 * builders and of the decoder's limits, beside any non-zero value meaning
 * the fog form; only the program builders and the decoder's length check
 * read it.
 */
#define V9X_I9XX_FOG_SPECULAR            ((v9x_u32)0x00000002ul)
v9x_u32 v9x_i9xx_fog_specular_program_extent(v9x_u32 program);
v9x_status v9x_i9xx_build_fog_specular_program(
    v9x_u32 program, v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* C0 = (r, g, b, 1) from three float bit patterns, each in [0, 1]. */
v9x_status v9x_i9xx_build_fog_constants(
    v9x_u32 red_bits, v9x_u32 green_bits, v9x_u32 blue_bits,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* The runtime state block with S4 declaring the secondary colour when fog
 * is non-zero; v9x_i9xx_build_runtime_state is this with fog zero. */
v9x_status v9x_i9xx_build_runtime_state_fog(
    v9x_u32 target_offset, v9x_u32 target_pitch,
    v9x_u32 width, v9x_u32 height,
    const struct v9x_i9xx_texture *texture,
    v9x_u32 depth_offset, v9x_u32 depth_pitch, v9x_u32 depth_writes,
    v9x_u32 depth_compare,
    v9x_u32 blend_src, v9x_u32 blend_dst,
    v9x_u32 cylinder, v9x_u32 alpha_test, v9x_u32 fog,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* A runtime run whose vertices carry the secondary colour after the
 * primary: six dwords untextured, eight textured (uv non-null). */
v9x_u32 v9x_i9xx_fogged_run_dwords(v9x_u32 triangles, v9x_u16 textured);
v9x_status v9x_i9xx_build_fogged_runtime_run(
    const v9x_u32 *xyzw, const v9x_u32 *colors, const v9x_u32 *speculars,
    const v9x_u32 *uv, v9x_u32 triangles, v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/*
 * TWO TEXTURE UNITS (docs\plans\gen3-sgis-multitexture.md), for the 32-bit
 * HAL and the host tests alone.
 *
 * The 16-bit driver links i9xx_3d.c and i9xx_3d_decode.c into I9XXCODE,
 * which stood at 57,305 of its 57,344 bytes on 2026-10-05. So the two-unit
 * state builder and the decoder's two-unit licence are compiled only where
 * the model is flat - Open Watcom's __386__, or a host compiler's - and the
 * 16-bit build's code is the same bytes as before. The program, constants
 * and vertex builders are in i9xx_multitex.c, which the 16-bit driver does
 * not link at all.
 *
 * The part: eight samplers and maps, a coordinate format nibble per set in
 * S2, the sets last in the vertex in set order, and MAP_STATE and
 * SAMPLER_STATE three dwords a unit
 * (docs\decisions\2026-09-16-intel-gen3-texture-packet-audit.md). Sampler n
 * reads map n and coordinate set n here, always. DERIVED AND UNVALIDATED
 * for a second unit until a capture on the netbook says otherwise.
 */
/* Open Watcom defines _M_IX86 for its 16-bit targets too, so for it only
 * __386__ says flat; the other macros are the host compilers'. */
#if defined(__WATCOMC__)
#if defined(__386__)
#define V9X_I9XX_TWO_UNITS 1
#else
#define V9X_I9XX_TWO_UNITS 0
#endif
#elif defined(_M_IX86) || defined(_M_X64) || defined(__i386__) || \
    defined(__x86_64__)
#define V9X_I9XX_TWO_UNITS 1
#else
#define V9X_I9XX_TWO_UNITS 0
#endif

#define V9X_I9XX_TEXTURE_UNITS_MAX        2ul
/* Sets 0 and 1 two-dimensional, the rest absent. */
#define V9X_I9XX_S2_TEXTURED_UNITS01      ((v9x_u32)0xffffff00ul)
/* XYZW, diffuse, then two coordinate pairs: nine dwords (ten with fog). */
#define V9X_I9XX_TWO_UNIT_VERTEX_DWORDS   ((v9x_u32)9ul)
#define V9X_I9XX_FS_A0_ADD                ((v9x_u32)0x01000000ul)
/* src1's negation, split as its swizzle is: X and Y in A1, Z and W in A2. */
#define V9X_I9XX_FS_A1_NEGATE_SRC1_XY     ((v9x_u32)0x00000088ul)
#define V9X_I9XX_FS_A2_NEGATE_SRC1_ZW     ((v9x_u32)0x88000000ul)

/*
 * One unit's combine, GL 1.1 table 3.18 with the previous unit's colour (or
 * the fragment's, for unit 0) as Cp/Ap. The colour ops: REPLACE Ct; MODULATE
 * Cp Ct; DECAL Cp (1 - At) + Ct At; BLEND Cp (1 - Ct) + Cc Ct. The alpha
 * ops: KEEP Ap; REPLACE At; MODULATE Ap At. Numbered as the render
 * interface numbers its colour and alpha ops, which d3d_i9xx.c asserts.
 *
 * ADD is Direct3D's D3DTOP_ADD, Cp + Ct clamped to [0, 1], which the
 * render interface carries as COLOROP 5 (r3d.h) and the core offers once
 * an engine draws two stages: without it here, Gen3 refused an ADD pass
 * and the core drew stage 0 alone (V9XD32 T12, netbook boot 320).
 */
#define V9X_I9XX_COMBINE_REPLACE   1ul
#define V9X_I9XX_COMBINE_MODULATE  2ul
#define V9X_I9XX_COMBINE_DECAL     3ul
#define V9X_I9XX_COMBINE_BLEND     4ul
#define V9X_I9XX_COMBINE_ADD       5ul
/* Direct3D's D3DTOP_MODULATE2X, 2 Cp Ct clamped to [0, 1]: COLOROP 6.
 * UT2004 draws its lightmaps so (the 4570, boot 236); without it the
 * core drew the base alone (the netbook, boot 328). A MUL and an ADD of
 * the product to itself, saturated. */
#define V9X_I9XX_COMBINE_MODULATE2X 6ul
#define V9X_I9XX_ALPHA_KEEP        0ul
#define V9X_I9XX_ALPHA_REPLACE     1ul
#define V9X_I9XX_ALPHA_MODULATE    2ul

struct v9x_i9xx_combine {
    v9x_u32 colour_op;
    v9x_u32 alpha_op;
};

#if V9X_I9XX_TWO_UNITS
/*
 * The two-unit program (i9xx_multitex.c): texld R0 from S0/T0 and R1 from
 * S1/T1, each unit's combine into R2 - Gen3 has no LRP, so DECAL and BLEND
 * are an ADD with a negated source into R3 and a MAD - then the fog form
 * (C0, as the fog programs) or a plain move to oC. A BLEND unit k reads its
 * environment colour from C(1 + k). Zero / INVALID for an op outside the
 * vocabulary.
 */
v9x_u32 v9x_i9xx_two_unit_program_extent(
    const struct v9x_i9xx_combine *units, v9x_u32 fog);
v9x_status v9x_i9xx_build_two_unit_program(
    const struct v9x_i9xx_combine *units, v9x_u32 fog,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/*
 * The constants such a program reads: C0 the fog colour when fog is set, C1
 * and C2 the environment colours of a BLEND unit 0 and unit 1. `rgb_bits`
 * holds three float bit patterns each for the fog colour and the two
 * environment colours, in that order, each in [0, 1]. Nothing is written
 * when no constant is read (*written zero, OK). The mask the packet carries
 * is v9x_i9xx_two_unit_constants_mask's.
 */
v9x_u32 v9x_i9xx_two_unit_constants_mask(
    const struct v9x_i9xx_combine *units, v9x_u32 fog);
v9x_status v9x_i9xx_build_two_unit_constants(
    const struct v9x_i9xx_combine *units, v9x_u32 fog,
    const v9x_u32 *rgb_bits,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/*
 * The vertex run with both coordinate sets: the runtime run's checks on
 * every vertex, and both pairs finite. `speculars` non-null is the fog form.
 */
v9x_u32 v9x_i9xx_two_unit_run_dwords(v9x_u32 triangles, v9x_u32 fog);
v9x_status v9x_i9xx_build_two_unit_run(
    const v9x_u32 *xyzw, const v9x_u32 *colors, const v9x_u32 *speculars,
    const v9x_u32 *uv0, const v9x_u32 *uv1,
    v9x_u32 triangles, v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/*
 * The runtime state block for two units (i9xx_3d.c): the one-unit block
 * with MAP_STATE and SAMPLER_STATE for maps[0] and maps[1], sampler n on map
 * n, and S2 declaring sets 0 and 1. No cylinder: GL has none.
 */
v9x_u32 v9x_i9xx_two_unit_state_extent(v9x_u32 depthed, v9x_u32 blend);
v9x_status v9x_i9xx_build_two_unit_state(
    v9x_u32 target_offset, v9x_u32 target_pitch,
    v9x_u32 width, v9x_u32 height,
    const struct v9x_i9xx_texture *maps,
    v9x_u32 depth_offset, v9x_u32 depth_pitch, v9x_u32 depth_writes,
    v9x_u32 depth_compare,
    v9x_u32 blend_src, v9x_u32 blend_dst,
    v9x_u32 alpha_test, v9x_u32 fog,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/*
 * An XRGB8888 target, for the 32-bit HAL alone, for I9XXCODE's reason
 * above (docs\plans\32bpp-acceleration-and-3d.md, Phase 3).
 *
 * Rewrites a block v9x_i9xx_build_runtime_state(_fog) or
 * v9x_i9xx_build_two_unit_state has just built, `written` dwords long: its
 * DST_BUF_VARS to `format` (COLR_BUF_* | DEPTH_FRMT_*, the biases kept)
 * and, for ARGB8888, its S5 to disable alpha writes. A rewrite rather than
 * a parameter because a parameter would grow the 16-bit copy of the
 * builders. Both builders put DST_BUF_VARS at the same place,
 * V9X_I9XX_DST_BUF_VARS_AT: after the fifteen invariant dwords and the
 * colour BUF_INFO. Takes ARGB8888 with 16- or 24-bit depth and 565 with
 * 24-bit; refuses anything else, a block whose packet is not there or is
 * not the 565 one, and a block with no S2..S6 load, writing nothing.
 */
#define V9X_I9XX_DST_BUF_VARS_AT          18ul
v9x_status v9x_i9xx_retarget_state(v9x_u32 *stream, v9x_u32 written,
                                   v9x_u32 format);
#if V9X_I9XX_TWO_UNITS
/* The same for a target that keeps its alpha (keep_alpha V9X_TRUE, an
 * A8R8G8B8 one): an ARGB8888 format with S5's alpha writes left on.
 * keep_alpha with 565 is refused. retarget_state is this at V9X_FALSE. */
v9x_status v9x_i9xx_retarget_state_alpha(v9x_u32 *stream, v9x_u32 written,
                                         v9x_u32 format, v9x_u16 keep_alpha);
#endif

/*
 * Stencil (docs\plans\stencil-buffers.md, step 2), the 32-bit HAL alone.
 *
 * v9x_i9xx_stencil_state ORs `s5_stencil` (v9x_i9xx_stencil_bits) into the
 * S5 of a block v9x_i9xx_retarget_state has already given 24-bit depth:
 * the stencil byte is the top of that 32-bit cell and a 16-bit depth
 * buffer has none. Refuses, writing nothing, a block without 24-bit depth
 * or whose S5 already carries stencil, and bits outside the stencil
 * fields or without the test enable.
 *
 * v9x_i9xx_emit_stencil_masks writes the batch head's pair: `modes4` (the
 * MODES_4 header with both mask enables and nothing else) and
 * BACKFACE_STENCIL_OPS with two-sided stencil off. Returns the two dwords
 * written, or zero having written nothing.
 */
#define V9X_I9XX_BACKFACE_STENCIL_OFF  ((v9x_u32)0x68000002ul)
v9x_status v9x_i9xx_stencil_state(v9x_u32 *stream, v9x_u32 written,
                                  v9x_u32 s5_stencil);
v9x_u32 v9x_i9xx_emit_stencil_masks(v9x_u32 *stream, v9x_u32 capacity,
                                    v9x_u32 modes4);
/* The only bits a MODES_4 this driver emits may carry. */
#define V9X_I9XX_MODES4_STENCIL_ONLY   ((v9x_u32)0x0003fffful)
/* A map format's bytes a texel: 4 for MAPSURF_32BIT, else 2. 32-bit side
 * only, so the 16-bit build keeps its two and its I9XXCODE bytes. */
v9x_u32 v9x_i9xx_map_texel_bytes(v9x_u32 format);
/* Whether a map format is MAPSURF_COMPRESSED (DXT). 32-bit side only. */
v9x_u16 v9x_i9xx_map_compressed(v9x_u32 format);
/* The bytes a row of `width` texels takes: texels times their size, or
 * for DXT whole 4 x 4 blocks across, 8 bytes each for DXT1 and 16 for
 * DXT3 and DXT5. 32-bit side only. */
v9x_u32 v9x_i9xx_map_row_bytes(v9x_u32 format, v9x_u32 width);

/*
 * THE SHADER STREAM (step 5c of docs\plans\gen3-ps11-pixel-shaders.md),
 * for a draw under a translated pixel shader (i9xx_ps11.h). Three
 * builders, the state block, the constants and the vertex run; the
 * program is v9x_i9xx_ps11_build's.
 *
 * MS4's cube-face enables, bits 15-20: Mesa and xf86 i915_reg.h
 * MS4_CUBE_FACE_ENA_MASK, (0x3f << 15). A cube's sampler is the clamp
 * form the sampler builder already writes (CLAMP_EDGE on all three
 * axes), which is Mesa's for a cube.
 */
#define V9X_I9XX_MS4_CUBE_FACE_ENA_ALL   ((v9x_u32)0x001f8000ul)
/* SS3's map index, four bits from bit 1 (Mesa SS3_TEXTURE_MAP_INDEX). */
#define V9X_I9XX_SS3_MAP_INDEX_MASK      ((v9x_u32)0x0000001eul)
/* S2's per-set nibble for four floats a set (both trees' TEXCOORDFMT_4D),
 * the form the wide vertex carries every set in. */
#define V9X_I9XX_TEXCOORDFMT_4D          ((v9x_u32)0x2ul)
/* Up to eight units, sampler and coordinate set N for unit N: Gen3's eight
 * texture units (i9xx_texture.c) and S2's eight sets. DirectX 8's 1.1
 * path uses four; PS 2.0 (docs\plans\gen3-ps20-pixel-shaders.md, G4)
 * eight. */
#define V9X_I9XX_SHADER_STAGES           8ul
/* The fragment program's constant registers. */
#define V9X_I9XX_SHADER_CONSTANTS_MAX    32ul

/*
 * The state block: the two-unit block's packets in its order, with
 * MAP_STATE and SAMPLER_STATE for the stages in `units` (bit N for stage
 * N, maps[N] its map; none at all when zero), each sampler naming its own
 * stage's map, and a stage in `cubes` (a subset of `units`) a cube: MS4
 * with the six face enables. S2 declares coordinate sets 0 to sets - 1
 * as four floats each, S4 position, diffuse and specular (the fog factor
 * in its alpha, which the program reads as T9.w).
 */
v9x_u32 v9x_i9xx_shader_state_extent(v9x_u32 units, v9x_u32 depthed,
                                     v9x_u32 blend);
v9x_status v9x_i9xx_build_shader_state(
    v9x_u32 target_offset, v9x_u32 target_pitch,
    v9x_u32 width, v9x_u32 height,
    const struct v9x_i9xx_texture *maps, v9x_u32 units, v9x_u32 cubes,
    v9x_u32 sets,
    v9x_u32 depth_offset, v9x_u32 depth_pitch, v9x_u32 depth_writes,
    v9x_u32 depth_compare,
    v9x_u32 blend_src, v9x_u32 blend_dst, v9x_u32 alpha_test,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/* The constants packet for C0 to count - 1, four float bit patterns a
 * register from `values`, as they are: the translator's block
 * (v9x_i9xx_ps11_constants) is already clamped where it must be. */
v9x_status v9x_i9xx_build_shader_constants(
    const v9x_u32 *values, v9x_u32 count,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);

/*
 * The vertex run: a triangle list of the core's wide vertices
 * (V9X_I9XX_WIDE_FLOATS floats each: x y z rhw, diffuse r g b a, specular
 * r g b a, then stage 0-3's x y z w; r3d.h's V9X_R3D_SHADER_FLOATS), each
 * emitted as position, diffuse and specular packed to ARGB bytes (each
 * clamped to [0, 1]), then sets 0 to sets - 1 as four floats. The
 * runtime run's checks on every position, and every coordinate finite;
 * anything else refuses the run.
 */
#define V9X_I9XX_WIDE_FLOATS             28ul
v9x_u32 v9x_i9xx_shader_run_dwords(v9x_u32 triangles, v9x_u32 sets);
v9x_status v9x_i9xx_build_shader_run(
    const float *wide, v9x_u32 triangles, v9x_u32 sets,
    v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
/* The same for wide vertices of `floats` floats each, the same fields
 * from x to the sets: V9X_I9XX_WIDE_FLOATS, or the PS 2.0 core's 48 (r3d.h
 * V9X_R3D_SHADER9_FLOATS, eight sets; Gen3 PS 2.0 step G4a). A set past
 * what the vertex holds is refused. */
v9x_status v9x_i9xx_build_shader_run_wide(
    const float *wide, v9x_u32 floats, v9x_u32 triangles, v9x_u32 sets,
    v9x_u32 width, v9x_u32 height,
    v9x_u32 *stream, v9x_u32 capacity, v9x_u32 *written);
#endif

/* src\chipsets\intel\i9xx_3d_decode.c */
/*
 * What a stream is allowed to touch, and what kind of stream it is.
 *
 * A struct rather than eight parameters. It was four, then six when the
 * texture arrived, and depth would have made it eight - at which point a
 * caller swapping two of them compiles cleanly and validates the wrong
 * memory.
 *
 * Each range is the ONLY memory of its sort the stream may name, and a zero
 * `*_bytes` means the stream has no buffer of that sort at all - which is what
 * lets an address be checked rather than trusted. `kind` is one of the
 * V9X_I9XX_SCENE_* values and selects the program length, S6 and the vertex
 * stride the decoder requires; a flag beside the ranges would have been a
 * second way to say the same thing and the two could disagree.
 */
struct v9x_i9xx_decode_limits {
    v9x_u32 target_offset;
    v9x_u32 target_bytes;
    /*
     * The target's shape, which the decoder checks the stream against.
     *
     * These were the build's own constants until 2026-09-16, when a runtime
     * stream started rendering into a surface the application chose. For every
     * scene the caller still passes those constants, so nothing about a scene
     * changed; for a runtime stream the caller passes what the surface said.
     *
     * Worth being precise about what that is worth. For a scene this is a
     * second opinion; for a runtime stream the decoder is checking the stream
     * against the ENGINE'S OWN BELIEF about the surface, which catches a
     * stream that does not match what the engine intended but cannot catch an
     * engine that was wrong about the surface. What bounds that is
     * v9x_d3d_i9xx_bind_target, which validates the surface against the
     * aperture before any of this - and that is the memory-safety check, not
     * this one.
     */
    v9x_u32 target_pitch;
    v9x_u32 target_width;
    v9x_u32 target_height;
    v9x_u32 texture_offset;
    v9x_u32 texture_bytes;
    v9x_u32 depth_offset;
    v9x_u32 depth_bytes;
    v9x_u32 kind;
    /*
     * Which depth comparison the engine says it emitted, for a RUNTIME
     * stream. A generated SCENE leaves this zero and is checked against
     * COMPAREFUNC_LESS, which is what its artefacts were audited with; the
     * two cannot be confused because the decoder reads it only for
     * V9X_I9XX_SCENE_RUNTIME.
     *
     * It is checked at all for the reason every other field here is: the
     * decoder and the builder are two opinions, and a stream that reaches
     * the ring has passed both. A depth comparison the builder got wrong
     * renders the wrong picture rather than faulting, which is exactly the
     * class of defect a second opinion is for.
     */
    v9x_u32 depth_compare;
    /*
     * APPEND ONLY past this point, and the reason is the two file-scope
     * initialisers in the host tests: they are positional, C89 has no
     * designated form, and a field inserted above silently reassigns every
     * value after it with no diagnostic. Appended fields simply read zero
     * there, which is what a scene wants.
     *
     * The application's texture and depth shapes, for a runtime stream. A
     * SCENE leaves these zero and the decoder uses this build's own constants,
     * which is what pins a generated stream to the one that was audited. A
     * runtime stream has no constants to be pinned to: the surfaces are the
     * application's, so the decoder checks the stream against what the engine
     * believed about them.
     *
     * Worth being exact about what that is worth, on the same terms as the
     * target fields above. This catches a stream that does not describe the
     * surface the engine intended; it cannot catch an engine that was wrong
     * about the surface. What bounds THAT is the footprint arithmetic in
     * v9x_d3d_i9xx.c, which runs in 32-bit code where a multiply is free, and
     * which refuses before any of this.
     */
    v9x_u32 texture_width;
    v9x_u32 texture_height;
    v9x_u32 texture_pitch;
    v9x_u32 depth_pitch;
    /*
     * Whether the runtime stream may enable depth WRITES. A scene's answer
     * comes from its kind, because the testing scene and the writing scene are
     * deliberately different streams; an application sets ZWRITEENABLE per
     * draw and the decoder has nothing else to compare against.
     */
    v9x_u32 depth_writes;
    /*
     * The MS3 format a runtime stream's MAP_STATE must carry. Zero means
     * RGB565, which is what every positional initialiser and every scene
     * gets for free and what the audited streams contain; a runtime stream
     * carries what the engine read off the application's surface.
     */
    v9x_u32 texture_format;
    /*
     * The sampler words a runtime stream must carry: non-zero wrap means
     * TEXCOORDMODE_WRAP on every axis, non-zero linear means bilinear MIN
     * and MAG. Zero is clamp-to-edge and nearest, which is what every scene
     * and every positional initialiser gets and what the audit licensed.
     */
    v9x_u32 texture_wrap;
    v9x_u32 texture_mag_linear;
    v9x_u32 texture_min_linear;
    /*
     * The runtime stream's blend factors as S6 codes, both zero for an opaque
     * draw (the positional default). Non-zero means the IAB disable is present
     * and S6 carries BLEND_ENABLE, ADD and these two codes. A scene's blending
     * is still decided by its kind.
     */
    v9x_u32 blend_src;
    v9x_u32 blend_dst;
    /*
     * Which textured program a runtime stream carries, a V9X_I9XX_TEXPROG_*
     * value; zero is the original modulate program, so every scene and every
     * positional initialiser keeps its meaning.
     */
    v9x_u32 texture_program;
    /*
     * Non-zero: the stream may end its drawing with one MI_STORE_DWORD_INDEX
     * to exactly this byte offset of the hardware status page, any data.
     * Zero (the scene default): no store of any kind is accepted.
     * Append-only, as above. (Held an MI_STORE_DWORD_IMM graphics address
     * for one build, intel81/82; that form never landed on this part.)
     */
    v9x_u32 breadcrumb_offset;
    /*
     * The cylinder request (V9X_I9XX_CYLINDER_*) a runtime stream's S3 must
     * encode, exactly. Zero - every scene, every positional initialiser -
     * means S3 is zero. Append-only, as above.
     */
    v9x_u32 texture_cylinder;
    /*
     * The mip filter (V9X_I9XX_MIPFILTER_*) and the levels below the top a
     * runtime stream's SS2 and MS4 must carry, exactly. Zero for both - every
     * scene, every positional initialiser - is a map with one level, as the
     * audited streams have. Append-only, as above.
     */
    v9x_u32 texture_mip_filter;
    v9x_u32 texture_max_lod;
    /*
     * The alpha-test bits (V9X_I9XX_S6_ALPHA_TEST_MASK) a runtime stream's S6
     * must carry, exactly: the enable, function and reference, or zero for no
     * test. A scene leaves it zero; the ALPHA_TEST scene is pinned by its
     * kind instead. Append-only, as above.
     */
    v9x_u32 alpha_test;
    /*
     * Non-zero: a runtime stream with vertex fog. S4 must add SPEC_FOG, each
     * vertex is one dword longer (the secondary colour after the primary),
     * the program must be the fog form of the declared one, and one
     * constants packet naming C0 alone, every component in [0, 1], must
     * precede the program. Zero - every scene, every positional initialiser
     * - forbids all four. Append-only, as above.
     */
    v9x_u32 fog;
    /*
     * The colour and depth format a runtime stream's DST_BUF_VARS carries,
     * as COLR_BUF_* | DEPTH_FRMT_*. Zero - every scene, every positional
     * initialiser - is RGB565 with 16-bit depth and S5 zero, as before.
     * Non-zero is read by the flat decoder alone (V9X_I9XX_TWO_UNITS): it
     * then requires exactly this format, for a runtime stream only, and S5
     * with the alpha writes disabled when the colour is ARGB8888. The
     * 16-bit decoder does not read it.
     */
    v9x_u32 target_format;
    /*
     * The guard band (docs\plans\intel-gen3-guard-band.md): a runtime
     * stream's vertices may lie up to guard_band pixels off the target on
     * every side; the HAL passes the measured 1,024. Its DRAW_RECT must be
     * the target less draw_inset pixels on every side; the inset is
     * measurement only, and zero in every shipped draw. Zero for both -
     * every scene, every caller that clears the limits - is vertices on
     * the target and the rectangle the whole target. Append-only, as above. The flat builds
     * only: the 16-bit driver has no band, and the eight bytes on its
     * callers' stacks were enough to push its code segment over budget.
     */
#if V9X_I9XX_TWO_UNITS
    v9x_u32 guard_band;
    v9x_u32 draw_inset;
    /*
     * Stencil (docs\plans\stencil-buffers.md): the S5 stencil fields the
     * stream carries beyond the base S5, and the MODES_4 dword it must
     * emit with BACKFACE_STENCIL_OPS two-sided off. Zero for both - every
     * caller that clears the limits - forbids the packets and the fields.
     * Non-zero only for a runtime stream with 24-bit depth and a depth
     * range declared. Append-only, as above.
     */
    v9x_u32 stencil_s5;
    v9x_u32 stencil_modes4;
    /*
     * Nonzero when an ARGB8888 target keeps its alpha (A8R8G8B8, framebuffer
     * alpha): S5 then leaves alpha writes on, and the block with them off is
     * refused. Zero, every other caller, keeps the X byte rule.
     * Append-only, as above.
     */
    v9x_u32 target_alpha;
    /*
     * Vertices from a buffer (i9xx_vbuf.h). Nonzero vertex_count: the
     * stream draws from vertex_count vertices at vertex_base, a region of
     * vertex_bytes that is this batch's alone. It must load S0 and S1 as
     * exactly that before it draws, and draw with an indirect primitive
     * that names no vertex past the count. Zero, every other caller,
     * forbids the load and both primitives. The vertices are not in the
     * stream, so their positions are the copy's to check.
     *
     * cull: S4's cull field, V9X_I9XX_S4_CULLMODE_CW or _CCW, or zero for
     * CULLMODE_NONE - not the field's own zero, which discards everything
     * and is always refused. A runtime stream's alone.
     * Append-only, as above.
     */
    v9x_u32 vertex_base;
    v9x_u32 vertex_bytes;
    v9x_u32 vertex_count;
    v9x_u32 cull;
    /*
     * DirectX 9's states (i9xx_dx9.h), a runtime stream's alone. dx9: the
     * blend function, constant colour, write disables and depth offset S5,
     * S6 and the packets before them must carry. dx9_samplers: eight, unit
     * N's at N, each `set` one the form its SS2, SS3, SS4 and MS4 depth
     * must have. Null, every other caller, forbids the packets and holds
     * S5, S6 and the samplers to the plain forms. Pointers, because the
     * HAL keeps these limits on its callers' small stacks. Append-only, as
     * above.
     */
    const struct v9x_i9xx_dx9_state *dx9;
    const struct v9x_i9xx_dx9_sampler *dx9_samplers;
#endif
};
/* The largest guard_band the decoder accepts: the engine's coordinate
 * limit, which the core already refuses vertices beyond. */
#define V9X_I9XX_GUARD_BAND_MAX ((v9x_u32)4096ul)

v9x_u16 v9x_i9xx_decode_phase5_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    const struct v9x_i9xx_decode_limits *limits,
    v9x_u32 *rejected_index);

#if V9X_I9XX_TWO_UNITS
/*
 * A RUNTIME stream with two texture units, licensed by the 32-bit decoder
 * alone. A struct of its own rather than fields appended above: the 16-bit
 * driver keeps a v9x_i9xx_decode_limits on its stack, and growing it grew
 * I9XXCODE by 24 bytes of longer frame offsets (2026-10-05).
 *
 * With one: MAP_STATE and SAMPLER_STATE carry two units, unit 0 described
 * by the limits' texture_* fields and unit 1 by these, sampler n on map n;
 * S2 declares sets 0 and 1; each vertex carries both pairs; the program
 * declares and reads only S0/S1 through T0/T1, the diffuse and fog colours,
 * temporaries and the constants in `constants_mask`, which one constants
 * packet before it must load, every component in [0, 1].
 * v9x_i9xx_decode_phase5_stream is this with none.
 */
struct v9x_i9xx_decode_unit1 {
    v9x_u32 offset;
    v9x_u32 bytes;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 pitch;
    v9x_u32 format;
    v9x_u32 wrap;
    v9x_u32 mag_linear;
    v9x_u32 min_linear;
    v9x_u32 mip_filter;
    v9x_u32 max_lod;
    v9x_u32 constants_mask;
};

v9x_u16 v9x_i9xx_decode_two_unit_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    const struct v9x_i9xx_decode_limits *limits,
    const struct v9x_i9xx_decode_unit1 *unit1,
    v9x_u32 *rejected_index);

/*
 * THE SHADER LICENCE (step 5d of docs\plans\gen3-ps11-pixel-shaders.md): a
 * runtime stream drawing under a translated pixel shader, as
 * v9x_i9xx_build_shader_state, _constants and _run build it. The limits
 * declare the target, depth, blend, alpha test and breadcrumb as for any
 * runtime stream, with no texture range, no fog and no cylinder: the maps
 * are declared here, stage N's in maps[N] for each bit N of `units`
 * (constants_mask unused), a stage in `cubes` a cube.
 *
 * MAP_STATE and SAMPLER_STATE must carry exactly those stages, each entry
 * equal to its declaration, a cube's MS4 with all six face enables, each
 * sampler naming its own stage's map (a cube's clamped). S2 declares
 * `sets` four-float sets, S4 position, diffuse and specular. One constants
 * packet loads C0 to `constants` - 1 before the program, values free. The
 * program is read for what names memory or state: declarations only of
 * T0 to sets - 1, T8, T9 and the sampled stages' samplers (CUBE for a
 * cube, VOLUME for a stage in `volumes`, 2D otherwise); texture instructions only through declared
 * samplers; every source a temporary, a declared T or a loaded constant;
 * destinations temporaries or oC, which something must write; the
 * fragment program's instruction limits. Every vertex coordinate finite.
 */
struct v9x_i9xx_decode_shader {
    v9x_u32 units;
    v9x_u32 cubes;
    v9x_u32 sets;
    v9x_u32 constants;
    struct v9x_i9xx_decode_unit1 maps[V9X_I9XX_SHADER_STAGES];
    /* Stages whose map is a volume; its depth is limits' dx9_samplers'. */
    v9x_u32 volumes;
};

v9x_u16 v9x_i9xx_decode_shader_stream(
    const v9x_u32 *stream, v9x_u32 dword_count,
    const struct v9x_i9xx_decode_limits *limits,
    const struct v9x_i9xx_decode_shader *shader,
    v9x_u32 *rejected_index);
#endif

#endif /* VELOCITY9X_INTEL_GEN3_3D_H */
