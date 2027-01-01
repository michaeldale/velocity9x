/*
 * GF108 (GeForce GT 630, Fermi) Direct3D: the GeForce RTX 3080's sources
 * compiled a second time, under GF108 names. Phase 5 of docs\plans\
 * nvidia-gf108-gt630.md.
 *
 * The RTX 3080's 3D class, C797h, descends from this chip's, 9197h: of the
 * methods ga102_3d.c and ga102_d3d.c send, all but five are the same in
 * NVIDIA's class header cl9097.h, with the same fields. What differs is the
 * shader instruction set (gf108_shader.c), the texture table's layout, how
 * programs and textures are bound, and the memory the driver keeps. So one
 * source serves both, and a fix to the drawing is a fix for both:
 *
 *   gf108_3d.c     ga102_3d.c      the shader header and the setup
 *   gf108_d3d.c    ga102_d3d.c     surfaces, tables, programs, draws
 *   gf108_ps11.c   ga102_ps11.c    DirectX 8's pixel shaders
 *   gf108_vs.c     ga102_ps20.c    vertex programs, and DirectX 9's pixel
 *                                  shaders but for 3.0, by way of its own
 *                                  registers
 *   d3d_gf108.c    d3d_ga102.c     the DirectDraw side
 *   d3d_gf108_map.c d3d_ga102_map.c the neutral draw to state
 *
 * Each of the left column includes this header and then the right one's
 * source. V9X_GA102_AS_GF108 marks, in the sources, what is not the same.
 * Types and constants keep the GA102's names. A file that includes this
 * header sees GF108 functions only. The three of the 2D class are named 3d_ as
 * well: gf108_gr.h has the plain names.
 *
 * Unmeasured on the card unless a record says so.
 */
#ifndef VELOCITY9X_GF108_D3D_H
#define VELOCITY9X_GF108_D3D_H

#define V9X_GA102_AS_GF108

#define v9x_d3d_engine_ga102 v9x_d3d_engine_gf108
#define v9x_d3d_ga102_clear_colour v9x_d3d_gf108_clear_colour
#define v9x_d3d_ga102_colour_fill v9x_d3d_gf108_colour_fill
#define v9x_d3d_ga102_depth_bits v9x_d3d_gf108_depth_bits
#define v9x_d3d_ga102_depth_fill v9x_d3d_gf108_depth_fill
#define v9x_d3d_ga102_fill_parts v9x_d3d_gf108_fill_parts
#define v9x_d3d_ga102_map_draw v9x_d3d_gf108_map_draw
#define v9x_d3d_ga102_map_texture v9x_d3d_gf108_map_texture
#define v9x_d3d_ga102_resolve v9x_d3d_gf108_resolve
#define v9x_d3d_ga102_screen_triangle v9x_d3d_gf108_screen_triangle
#define v9x_d3d_ga102_target_format v9x_d3d_gf108_target_format
#define v9x_d3d_ga102_target_written v9x_d3d_gf108_target_written
#define v9x_ga102_3d_code v9x_gf108_3d_code
#define v9x_ga102_3d_idle v9x_gf108_3d_idle
#define v9x_ga102_3d_last v9x_gf108_3d_last
#define v9x_ga102_3d_possible v9x_gf108_3d_possible
#define v9x_ga102_3d_reached v9x_gf108_3d_reached
#define v9x_ga102_3d_ready v9x_gf108_3d_ready
#define v9x_ga102_3d_reports v9x_gf108_3d_reports
#define v9x_ga102_3d_submit v9x_gf108_3d_submit
#define v9x_ga102_3d_take v9x_gf108_3d_take
#define v9x_ga102_attribute_bytes v9x_gf108_attribute_bytes
#define v9x_ga102_buffer_list v9x_gf108_buffer_list
#define v9x_ga102_channel_graphics v9x_gf108_channel_graphics
#define v9x_ga102_copies_done v9x_gf108_copies_done
#define v9x_ga102_d3d_attribute v9x_gf108_d3d_attribute
#define v9x_ga102_d3d_chain v9x_gf108_d3d_chain
#define v9x_ga102_d3d_combine_key v9x_gf108_d3d_combine_key
#define v9x_ga102_d3d_cube v9x_gf108_d3d_cube
#define v9x_ga102_d3d_header v9x_gf108_d3d_header
#define v9x_ga102_d3d_pixel_program v9x_gf108_d3d_pixel_program
#define v9x_ga102_d3d_push_clear_colour v9x_gf108_d3d_push_clear_colour
#define v9x_ga102_d3d_push_clear_zeta v9x_gf108_d3d_push_clear_zeta
#define v9x_ga102_d3d_push_copy v9x_gf108_d3d_push_copy
#define v9x_ga102_d3d_push_draw v9x_gf108_d3d_push_draw
#define v9x_ga102_d3d_push_draw_fetched v9x_gf108_d3d_push_draw_fetched
#define v9x_ga102_d3d_push_wait v9x_gf108_d3d_push_wait
#define v9x_ga102_d3d_sampler_words v9x_gf108_d3d_sampler_words
#define v9x_ga102_d3d_slots_pick v9x_gf108_d3d_slots_pick
#define v9x_ga102_d3d_store_reset v9x_gf108_d3d_store_reset
#define v9x_ga102_d3d_store_take v9x_gf108_d3d_store_take
#define v9x_ga102_d3d_texel_bytes v9x_gf108_d3d_texel_bytes
#define v9x_ga102_d3d_tiled v9x_gf108_d3d_tiled
#define v9x_ga102_d3d_vertex_constants v9x_gf108_d3d_vertex_constants
#define v9x_ga102_d3d_vertex_program v9x_gf108_d3d_vertex_program
#define v9x_ga102_d3d_vertex_program_wide v9x_gf108_d3d_vertex_program_wide
#define v9x_ga102_d3d_volume v9x_gf108_d3d_volume
#define v9x_ga102_program_pixel v9x_gf108_program_pixel
#define v9x_ga102_program_pixel_texture v9x_gf108_program_pixel_texture
#define v9x_ga102_program_vertex v9x_gf108_program_vertex
#define v9x_ga102_ps11_build v9x_gf108_ps11_build
#define v9x_ga102_ps11_constants v9x_gf108_ps11_constants
#define v9x_ga102_ps20_build v9x_gf108_ps20_build
#define v9x_ga102_ps20_constants v9x_gf108_ps20_constants
#define v9x_ga102_ps20_scan v9x_gf108_ps20_scan
#define v9x_ga102_push_2d_copy v9x_gf108_3d_push_2d_copy
#define v9x_ga102_push_2d_fill v9x_gf108_3d_push_2d_fill
#define v9x_ga102_push_2d_setup v9x_gf108_3d_push_2d_setup
#define v9x_ga102_push_3d_release v9x_gf108_push_3d_release
#define v9x_ga102_push_pixel_count v9x_gf108_push_pixel_count
#define v9x_ga102_push_pixel_report v9x_gf108_push_pixel_report
#define v9x_ga102_push_3d_setup v9x_gf108_push_3d_setup
#define v9x_ga102_push_clear v9x_gf108_push_clear
#define v9x_ga102_push_clear_depth v9x_gf108_push_clear_depth
#define v9x_ga102_push_clear_rect v9x_gf108_push_clear_rect
#define v9x_ga102_push_constants v9x_gf108_push_constants
#define v9x_ga102_push_depth_state v9x_gf108_push_depth_state
#define v9x_ga102_push_depth_target v9x_gf108_push_depth_target
#define v9x_ga102_push_init v9x_gf108_push_init
#define v9x_ga102_push_programs v9x_gf108_push_programs
#define v9x_ga102_push_release v9x_gf108_push_release
#define v9x_ga102_push_target v9x_gf108_push_target
#define v9x_ga102_push_textures v9x_gf108_push_textures
#define v9x_ga102_push_triangles v9x_gf108_push_triangles
#define v9x_ga102_sampler_point v9x_gf108_sampler_point
#define v9x_ga102_sh_ald v9x_gf108_sh_ald
#define v9x_ga102_sh_any v9x_gf108_sh_any
#define v9x_ga102_sh_ast v9x_gf108_sh_ast
#define v9x_ga102_sh_branch v9x_gf108_sh_branch
#define v9x_ga102_sh_constants v9x_gf108_sh_constants
#define v9x_ga102_sh_difference v9x_gf108_sh_difference
#define v9x_ga102_sh_exit v9x_gf108_sh_exit
#define v9x_ga102_sh_fadd v9x_gf108_sh_fadd
#define v9x_ga102_sh_floor v9x_gf108_sh_floor
#define v9x_ga102_sh_fmad v9x_gf108_sh_fmad
#define v9x_ga102_sh_fmax v9x_gf108_sh_fmax
#define v9x_ga102_sh_fmin v9x_gf108_sh_fmin
#define v9x_ga102_sh_fmul v9x_gf108_sh_fmul
#define v9x_ga102_sh_fmul_dnz v9x_gf108_sh_fmul_dnz
#define v9x_ga102_sh_fmul_rz v9x_gf108_sh_fmul_rz
#define v9x_ga102_sh_fsetp v9x_gf108_sh_fsetp
#define v9x_ga102_sh_imm v9x_gf108_sh_imm
#define v9x_ga102_sh_init v9x_gf108_sh_init
#define v9x_ga102_sh_ipa v9x_gf108_sh_ipa
#define v9x_ga102_sh_kill v9x_gf108_sh_kill
#define v9x_ga102_sh_label v9x_gf108_sh_label
#define v9x_ga102_sh_mov v9x_gf108_sh_mov
#define v9x_ga102_sh_mufu v9x_gf108_sh_mufu
#define v9x_ga102_sh_neighbour v9x_gf108_sh_neighbour
#define v9x_ga102_sh_predicate v9x_gf108_sh_predicate
#define v9x_ga102_sh_sel v9x_gf108_sh_sel
#define v9x_ga102_sh_target v9x_gf108_sh_target
#define v9x_ga102_sh_tex v9x_gf108_sh_tex
#define v9x_ga102_sh_tex_gradients v9x_gf108_sh_tex_gradients
#define v9x_ga102_sh_whole v9x_gf108_sh_whole
#define v9x_ga102_sph_init v9x_gf108_sph_init
#define v9x_ga102_sph_pixel_colour v9x_gf108_sph_pixel_colour
#define v9x_ga102_sph_pixel_depth v9x_gf108_sph_pixel_depth
#define v9x_ga102_sph_pixel_in v9x_gf108_sph_pixel_in
#define v9x_ga102_sph_pixel_kill v9x_gf108_sph_pixel_kill
#define v9x_ga102_sph_pixel_position v9x_gf108_sph_pixel_position
#define v9x_ga102_sph_vertex_in v9x_gf108_sph_vertex_in
#define v9x_ga102_sph_vertex_out v9x_gf108_sph_vertex_out
#define v9x_ga102_state_bind v9x_gf108_state_bind
#define v9x_ga102_stream_done v9x_gf108_stream_done
#define v9x_ga102_stream_note v9x_gf108_stream_note
#define v9x_ga102_stream_reset v9x_gf108_stream_reset
#define v9x_ga102_stream_take v9x_gf108_stream_take
#define v9x_ga102_texture_header v9x_gf108_texture_header
#define v9x_ga102_tiled_offset v9x_gf108_tiled_offset
#define v9x_ga102_vs_build v9x_gf108_vs_build
#define v9x_ga102_vs_constants v9x_gf108_vs_constants

#include "velocity9x/ga102_shader.h"
#include "velocity9x/ga102_3d.h"
#include "velocity9x/ga102_d3d.h"
#include "velocity9x/ga102_ps11.h"

/* A program's header is 20 words here (Mesa's GF100_SHADER_HEADER_SIZE). */
#undef V9X_GA102_SPH_WORDS
#define V9X_GA102_SPH_WORDS          20ul
/* The GF108's own class; the GF100's is 9097h. */
#undef V9X_GA102_3D_CLASS
#define V9X_GA102_3D_CLASS           0x9197ul
/* A constant buffer is whole 256 bytes: at one of 16 the class stops (error
 * 4, M-WR8B90 boot 52). What lies between is never read. */
#undef V9X_GA102_CONSTANT_SIZE
#define V9X_GA102_CONSTANT_SIZE(bytes) (((bytes) + 255ul) & ~255ul)
/* An instruction is two words and names 63 registers, R0 to R62; 63 reads
 * as zero. The encoder takes V9X_GA102_SH_RZ for that one. */
#undef V9X_GA102_SH_WORDS
#define V9X_GA102_SH_WORDS           2ul
#undef V9X_GA102_SH_REGS
#define V9X_GA102_SH_REGS            63ul
/* ga102_ps11.c keeps its depth in R63 and counts two registers the later
 * chip has for itself. R51 is the second of the matrix rows' dot products,
 * and no program has both a depth and a three-row matrix: those need more
 * stages than there are. */
#define V9X_GA102_PS11_R_DEPTH       51ul
/* A depth is the word after one colour; the later chips leave one out
 * (Mesa's nvc0_program.c). Not seen on the card. */
#define V9X_GA102_PS11_R_DEPTH_OUT   4ul
#define V9X_GA102_PS11_REGS_KEPT     0ul

/*
 * The channel's addresses. The first 64 MiB are DirectDraw's heap and the
 * driver's region (gf108_fb.h), at their own offsets. Past them, where the
 * CPU does not reach, is the graphics engine's alone, each address also the
 * video memory's: the tiled textures, the tiled targets and Z buffers, and a
 * buffer of the engine's.
 */
#define V9X_GF108_VM_WINDOW          0x00000000ul
#define V9X_GF108_VM_POOL            0x04000000ul
#define V9X_GF108_VM_POOL_BYTES      0x08000000ul
#define V9X_GF108_VM_ZETA16          0x0c000000ul
#define V9X_GF108_VM_ZETA16_BYTES    0x00600000ul
#define V9X_GF108_VM_VERTEX_CACHE    0x0f000000ul
#define V9X_GF108_VM_VERTEX_CACHE_BYTES 0x00100000ul
#define V9X_GF108_VM_COLOUR          0x10000000ul
#define V9X_GF108_VM_ZETA            0x18000000ul
#define V9X_GF108_VM_SLOT_BYTES      0x01000000ul
#define V9X_GF108_VM_SLOTS           8ul
#define V9X_GF108_VM_END             0x20000000ul

/* Page kinds (Mesa's nvc0_miptree.c, nvc0_choose_tiled_storage_type), none
 * compressed: colour, 16-bit Z, and depth with stencil above it. */
#define V9X_GF108_KIND_COLOUR        0xfeul
#define V9X_GF108_KIND_Z16           0x01ul
#define V9X_GF108_KIND_S8Z24         0x11ul

/* dst = the word of c<buffer> at offset plus register index, a count of
 * bytes. ga102_sh_constants' place, a word at a time. */
void v9x_gf108_sh_indexed(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 index,
                          v9x_u32 buffer, v9x_u32 offset);

/*
 * What the 3D class is told once, after v9x_ga102_push_3d_setup: where the
 * programs are, code_base, which v9x_gf108_push_programs' addresses are then
 * counted from, and the vertex cache's buffer, of
 * V9X_GF108_VM_VERTEX_CACHE_BYTES on 128 KiB.
 */
void v9x_gf108_push_3d_memory(struct v9x_ga102_push *push,
                              v9x_u32 code_base, v9x_u32 vertex_cache);

#endif
