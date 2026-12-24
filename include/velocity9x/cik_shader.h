/*
 * GCN 3 to GCN 2 shader translation for AMD Mullins (Radeon R3E, CIK).
 *
 * The bring-up and Direct3D shaders are written once, as GCN 3 words, by
 * src\chipsets\ati\vi\vi_shader.c. CIK runs the same programs with
 * different encodings for a few formats and opcodes, and every one of
 * those instructions is the same length on both, so the program can be
 * rewritten in place word by word, the way Trinity's shaders are relocated
 * from Evergreen's (cm_shader.c). What changes, from LLVM's AMDGPU
 * instruction tables (VOP1/VOP2/VOPC/VOP3/SOP/FLAT/MIMG/EXP Instructions.td,
 * the gfx6_gfx7 and vi opcodes) and its assembler tests' SI/CI and VI
 * encodings:
 *
 *   EXP     prefix 110001 (C4h) becomes 111110 (F8h); fields unchanged.
 *   VINTRP  prefix 110101 (D4h) becomes 110010 (C8h); fields unchanged.
 *   VOP2    opcodes renumbered (bits 30:25).
 *   VOPC    opcodes renumbered (bits 24:17).
 *   VOP3    opcode in 25:17 (9 bits) rather than 25:16, clamp at 11 rather
 *           than 15; abs, vdst and the second dword (neg, omod, sources)
 *           unchanged. A promoted VOP1 opcode sits at 180h + op rather
 *           than 140h + op; VOPC and VOP2 ones keep their bases.
 *   VOP1    v_fract_f32 and v_rcp_f32 renumbered (bits 16:9).
 *   SOP1    s_mov_b32, s_mov_b64 and s_wqm_b64 renumbered (bits 15:8).
 *   FLAT    flat_load_dwordx4 is 0Eh, not 17h (bits 24:18).
 *   SMEM    s_load_dwordx2/x4/x8, two dwords, becomes the one-dword SMRD
 *           (byte offset to dwords) and an s_nop, so lengths still hold.
 *           An offset SMRD cannot hold, or GLC, is refused.
 *   MUBUF   buffer_load_dword and _dwordx4 renumbered (bits 24:18);
 *           buffer_load_format_xyzw, the address modes and the second
 *           dword unchanged. GLC, SLC, LDS and TFE are refused.
 *   VOP1    v_movrels_b32 renumbered too (37h to 43h).
 *   DS      ds_swizzle_b32 only: op 3Dh at 24:17 becomes 35h at 25:18,
 *           GDS 16 becomes 17; offset and the second word unchanged.
 *   SOPP and MIMG's image_sample, _b, _l and _d: unchanged.
 *
 * Only the opcodes the shaders use are mapped. Anything else, and any
 * other format, refuses the whole program, so a shader can never reach
 * the chip half translated.
 */
#ifndef VELOCITY9X_CIK_SHADER_H
#define VELOCITY9X_CIK_SHADER_H

#include "velocity9x/status.h"

/*
 * Rewrites count GCN 3 words at words into GCN 2, in place. Returns
 * V9X_STATUS_OK, or V9X_STATUS_UNSUPPORTED with *failed_at (if non-null)
 * the index of the first word it could not translate; the words are then
 * partly rewritten and must not be used. A literal constant's dword is
 * left alone.
 */
v9x_status v9x_cik_shader_from_vi(v9x_u32 *words, v9x_u32 count,
                                  v9x_u32 *failed_at);

/*
 * The same translation for Oland (GFX6, Southern Islands). Every encoding
 * and opcode above is LLVM's shared gfx6_gfx7 one, so SI takes CI's words,
 * with one exception: FLAT is CI's, and SI has no such format. A program
 * with a FLAT instruction is refused (V9X_STATUS_UNSUPPORTED at its index).
 */
v9x_status v9x_si_shader_from_vi(v9x_u32 *words, v9x_u32 count,
                                 v9x_u32 *failed_at);

/*
 * The same for a vertex program, whose constant loads reach past the 1020
 * bytes SMRD's immediate holds (vi_vs.c reads c0-c255, 4080 bytes). Such a
 * load becomes s_movk_i32 scratch, offset and an SMRD with that SGPR for
 * its byte offset: two dwords, as SMEM was. scratch is an SGPR below 104
 * the program does not use and its allocation covers; another value is
 * V9X_STATUS_INVALID_ARGUMENT.
 */
v9x_status v9x_si_vertex_from_vi(v9x_u32 *words, v9x_u32 count,
                                 v9x_u32 scratch, v9x_u32 *failed_at);

#endif
