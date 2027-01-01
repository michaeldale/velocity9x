/*
 * GA102 (GeForce RTX 3080) 3D: the shader header, the first two programs,
 * the graphics channel and its state buffers, and the method words of a
 * first draw on class C797h. Pure policy, integer only, no I/O. Step 0 of
 * docs\plans\nvidia-ga102-3d.md; docs\decisions says which of it has run
 * on the card.
 *
 * Sources: Mesa's nvc0_program.c and NAK's sph.rs (header), nvk_draw.c and
 * nvc0_screen.c (state), Linux nouveau's nvkm/engine/gr/ctx*.c and
 * nvkm/engine/fifo/gv100.c (channel and buffers), all MIT-licensed, and
 * NVIDIA's class header clc797.h for every method and field.
 */
#ifndef VELOCITY9X_GA102_3D_H
#define VELOCITY9X_GA102_3D_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"

/* ---- The shader header: 32 words in front of a program's code. ---- */

#define V9X_GA102_SPH_WORDS          32ul
#define V9X_GA102_SPH_VERTEX         1ul
#define V9X_GA102_SPH_PIXEL          5ul
/* A program's address is a multiple of this. */
#define V9X_GA102_PROGRAM_ALIGN      0x80ul

/* Attribute byte addresses, as ald, ast and ipa take them. */
#define V9X_GA102_ATTR_POSITION      0x070ul
/* Vertex inputs, and the varyings between the two programs. */
#define V9X_GA102_ATTR_GENERIC(n)    (0x080ul + (n) * 0x10ul)

/* How a varying is interpolated. */
#define V9X_GA102_INTERP_FLAT        1ul
#define V9X_GA102_INTERP_PERSPECTIVE 2ul
#define V9X_GA102_INTERP_LINEAR      3ul

/* type is V9X_GA102_SPH_VERTEX or _PIXEL. */
void v9x_ga102_sph_init(v9x_u32 *header, v9x_u32 type);
/* A vertex program reads or writes count words from an address. */
void v9x_ga102_sph_vertex_in(v9x_u32 *header, v9x_u32 address,
                             v9x_u32 count);
void v9x_ga102_sph_vertex_out(v9x_u32 *header, v9x_u32 address,
                              v9x_u32 count);
/* A pixel program reads count words of a varying from an address. */
void v9x_ga102_sph_pixel_in(v9x_u32 *header, v9x_u32 address,
                            v9x_u32 count, v9x_u32 interpolation);
/* It writes colour target 0 (R0 to R3), writes depth (R5), discards. */
void v9x_ga102_sph_pixel_colour(v9x_u32 *header);
void v9x_ga102_sph_pixel_depth(v9x_u32 *header);
/* That the program reads its position's x and y. */
void v9x_ga102_sph_pixel_position(v9x_u32 *header);
void v9x_ga102_sph_pixel_kill(v9x_u32 *header);

/* A program: header, then code. */
struct v9x_ga102_program {
    v9x_u32 words;
    /* What SET_PIPELINE_REGISTER_COUNT wants, which counts two registers
     * the hardware keeps for itself. */
    v9x_u32 registers;
};

/* Position and colour from generic attributes 0 and 1 to the position and
 * varying 0; and varying 0 to the colour. V9X_STATUS_INSUFFICIENT_MEMORY
 * when max words do not hold it. */
v9x_status v9x_ga102_program_vertex(v9x_u32 *words, v9x_u32 max,
                                    struct v9x_ga102_program *program);
v9x_status v9x_ga102_program_pixel(v9x_u32 *words, v9x_u32 max,
                                   struct v9x_ga102_program *program);
/* The texel at varying 0's first two words, u and v, to the colour. The
 * texture is the handle at the start of constant buffer 0. */
v9x_status v9x_ga102_program_pixel_texture(v9x_u32 *words, v9x_u32 max,
                                           struct v9x_ga102_program *program);

/* ---- The graphics channel. ---- */

/*
 * Turns the channel region v9x_ga102_chan_build filled for the copy engine
 * into one for the graphics runlist: context is the 4 KiB aligned address
 * of the saved drawing state, as the page directory maps it.
 */
v9x_status v9x_ga102_channel_graphics(v9x_u32 *region, v9x_u32 region_words,
                                      v9x_u32 context);

/* ---- The state buffers. ---- */

#define V9X_GA102_MAX_GPCS           7ul
#define V9X_GA102_PPCS_PER_GPC       3ul
#define V9X_GA102_BUNDLE_BYTES       0x03000ul
#define V9X_GA102_PAGEPOOL_BYTES     0x20000ul
#define V9X_GA102_UNKNOWN_BYTES      0x80000ul

/* The units present: TPCs behind each PPC, 0 where there is no PPC. */
struct v9x_ga102_units {
    v9x_u32 gpcs;
    v9x_u32 tpcs[V9X_GA102_MAX_GPCS][V9X_GA102_PPCS_PER_GPC];
};

/* Addresses, 4 KiB aligned. */
struct v9x_ga102_buffers {
    v9x_u32 pagepool;
    v9x_u32 bundle;
    v9x_u32 attribute;
    v9x_u32 unknown;
};

/* The attribute buffer's size, or 0 for units the chip cannot have. */
v9x_u32 v9x_ga102_attribute_bytes(const struct v9x_ga102_units *units);

/*
 * The registers that point the engine at the buffers, as address and value
 * pairs. The same list goes into the registers when the first drawing
 * state is made and into every later channel's own list. *pairs is how
 * many were written.
 */
#define V9X_GA102_BUFFER_MAX_PAIRS   (23ul + V9X_GA102_MAX_GPCS * \
                                      V9X_GA102_PPCS_PER_GPC * 6ul)
v9x_status v9x_ga102_buffer_list(const struct v9x_ga102_units *units,
                                 const struct v9x_ga102_buffers *buffers,
                                 v9x_u32 *list, v9x_u32 max_pairs,
                                 v9x_u32 *pairs);

/*
 * Makes a copy of the saved drawing state one channel's own: state is the
 * start of the copy, list the 256-byte aligned address of the pairs that
 * v9x_ga102_buffer_list wrote, as the page directory maps it. FECS plays
 * them when it first loads the state.
 */
#define V9X_GA102_STATE_HEAD_WORDS   0x40ul
v9x_status v9x_ga102_state_bind(v9x_u32 *state, v9x_u32 state_words,
                                v9x_u32 list, v9x_u32 pairs);

/* ---- Method words. ---- */

#define V9X_GA102_3D_CLASS           0xc797ul
#define V9X_GA102_2D_CLASS           0x902dul

struct v9x_ga102_push {
    v9x_u32 *words;
    v9x_u32 max;
    v9x_u32 count;
    /* Set by a write past max; the words are then unusable. */
    v9x_u32 overflow;
};

/*
 * An A8R8G8B8 surface. Linear: address and pitch multiples of 128 bytes.
 * Tiled: 64-byte by 8-line tiles in blocks 16 tiles tall, the address a
 * multiple of a block, 8 KiB, the pitch of 64 bytes, the memory whole
 * blocks, mapped with V9X_GA102_KIND_GENERIC.
 */
struct v9x_ga102_target {
    v9x_u32 address;
    v9x_u32 pitch;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 tiled;
};

/* Where the CPU finds a tiled surface's 32-bit pixel, from its start. */
v9x_u32 v9x_ga102_tiled_offset(v9x_u32 pitch, v9x_u32 x, v9x_u32 y);

/* A rectangle of a target, in pixels; x1 and y1 are the first ones past
 * it. */
struct v9x_ga102_rect {
    v9x_u32 x0;
    v9x_u32 y0;
    v9x_u32 x1;
    v9x_u32 y1;
};

/* A vertex as the first vertex program reads it: clip-space position, then
 * red, green, blue and alpha, all floats. Clip y = -1 is the top line. */
#define V9X_GA102_VERTEX_BYTES       32ul

void v9x_ga102_push_init(struct v9x_ga102_push *push, v9x_u32 *words,
                         v9x_u32 max);
/* Names the class and sets every state a flat 2D-aligned draw depends on:
 * no depth, stencil, blending, culling, multisampling or clip rectangles. */
void v9x_ga102_push_3d_setup(struct v9x_ga102_push *push);
v9x_status v9x_ga102_push_target(struct v9x_ga102_push *push,
                                 const struct v9x_ga102_target *target);
/* The two programs; every other stage goes off. */
v9x_status v9x_ga102_push_programs(struct v9x_ga102_push *push,
                                   v9x_u32 vertex_address,
                                   const struct v9x_ga102_program *vertex,
                                   v9x_u32 pixel_address,
                                   const struct v9x_ga102_program *pixel);
/* Clears the target; rgba is four floats' bits. */
void v9x_ga102_push_clear(struct v9x_ga102_push *push,
                          const v9x_u32 rgba[4]);
/* Clears one rectangle of the target already set. */
v9x_status v9x_ga102_push_clear_rect(struct v9x_ga102_push *push,
                                     const struct v9x_ga102_target *target,
                                     const struct v9x_ga102_rect *rect,
                                     const v9x_u32 rgba[4]);
/* A 32-bit float Z buffer beside a tiled target, tiled the same way and of
 * the same pitch and size: a linear one can have none. */
v9x_status v9x_ga102_push_depth_target(struct v9x_ga102_push *push,
                                       const struct v9x_ga102_target *target,
                                       v9x_u32 address);
/* Clears it; z is a float's bits. */
void v9x_ga102_push_clear_depth(struct v9x_ga102_push *push, v9x_u32 z);
/* The compare, by Direct3D's numbers (D3DCMP_*), and whether a pixel that
 * passes writes its Z. */
#define V9X_GA102_DEPTH_OFF          0ul
#define V9X_GA102_DEPTH_LESS         2ul
#define V9X_GA102_DEPTH_ALWAYS       8ul
v9x_status v9x_ga102_push_depth_state(struct v9x_ga102_push *push,
                                      v9x_u32 func, v9x_u32 write);

/* The 8-word tables a texture fetch reads. A linear texture without
 * mipmaps, sampled at the nearest texel and wrapped; both tables 32-byte
 * aligned in memory, one entry after the other. */
#define V9X_GA102_TABLE_WORDS        8ul
v9x_status v9x_ga102_texture_header(v9x_u32 *header,
                                    const struct v9x_ga102_target *texture);
void v9x_ga102_sampler_point(v9x_u32 *sampler);
#define V9X_GA102_TEXTURE_HANDLE(header, sampler) \
    (((v9x_u32)(sampler) << 20) | (v9x_u32)(header))
/* Points the engine at the tables, count entries each, and forgets what it
 * read from them and from textures before. */
v9x_status v9x_ga102_push_textures(struct v9x_ga102_push *push,
                                   v9x_u32 headers, v9x_u32 samplers,
                                   v9x_u32 count);
/* The pixel program's constant buffer 0: 256-byte aligned, 16 bytes to
 * 64 KiB. The class is told V9X_GA102_CONSTANT_SIZE of it. */
#define V9X_GA102_CONSTANT_SIZE(bytes) (bytes)
v9x_status v9x_ga102_push_constants(struct v9x_ga102_push *push,
                                    v9x_u32 address, v9x_u32 bytes);
/* Draws count vertices, a multiple of three, as a triangle list. */
v9x_status v9x_ga102_push_triangles(struct v9x_ga102_push *push,
                                    v9x_u32 vertices, v9x_u32 count);
/* Writes payload at address once everything before is in memory. */
/* The count of pixels that passed the depth, stencil and alpha tests: on or
 * off; and written at address as four words, payload, the count, and the
 * time. It is never set back, so a use takes the difference of two. */
void v9x_ga102_push_pixel_count(struct v9x_ga102_push *push, v9x_u32 on);
void v9x_ga102_push_pixel_report(struct v9x_ga102_push *push,
                                 v9x_u32 address, v9x_u32 payload);
void v9x_ga102_push_3d_release(struct v9x_ga102_push *push, v9x_u32 address,
                               v9x_u32 payload);

/* The 2D class, on a subchannel of its own: its name and the state a plain
 * fill depends on, then one rectangle in one A8R8G8B8 colour. */
void v9x_ga102_push_2d_setup(struct v9x_ga102_push *push);
v9x_status v9x_ga102_push_2d_fill(struct v9x_ga102_push *push,
                                  const struct v9x_ga102_target *target,
                                  const struct v9x_ga102_rect *rect,
                                  v9x_u32 colour);
/* Copies a rectangle to the same place in another surface, once everything
 * before is drawn: how a tiled picture reaches a linear screen. */
v9x_status v9x_ga102_push_2d_copy(struct v9x_ga102_push *push,
                                  const struct v9x_ga102_target *source,
                                  const struct v9x_ga102_target *dest,
                                  const struct v9x_ga102_rect *rect);
/* The host writes payload at address once the engine is idle. The 2D class
 * has no release of its own. */
void v9x_ga102_push_release(struct v9x_ga102_push *push, v9x_u32 address,
                            v9x_u32 payload);

#endif
