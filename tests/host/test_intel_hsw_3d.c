#include <stdio.h>
#include <string.h>

#include "velocity9x/intel_hsw_3d.h"

static unsigned int failures = 0u;

#define CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++failures; \
    } \
} while (0)

/* Expected headers are worked by hand from HSW PRM Vol 2b's DWord 0
 * tables: type 3 at 31:29, subtype 28:27, opcode 26:24, sub-opcode 23:16,
 * length 7:0. */
static void test_headers(void)
{
    v9x_u32 header;

    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_VS, 6ul, &header) ==
          V9X_STATUS_OK && header == 0x78100004ul);
    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_PIPE_CONTROL, 5ul, &header) ==
          V9X_STATUS_OK && header == 0x7a000003ul);
    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_3DPRIMITIVE, 7ul, &header) ==
          V9X_STATUS_OK && header == 0x7b000005ul);
    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_PIPELINE_SELECT, 1ul,
                                  &header) == V9X_STATUS_OK &&
          header == 0x69040000ul);
    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_STATE_BASE_ADDRESS, 10ul,
                                  &header) == V9X_STATUS_OK &&
          header == 0x61010008ul);
    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_PS, 2ul,
                                  &header) == V9X_STATUS_OK &&
          header == 0x79160000ul);
    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_SBE, 14ul, &header) ==
          V9X_STATUS_OK && header == 0x781f000cul);
    /* Fixed-length commands refuse any other length. */
    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_VS, 5ul, &header) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_3d_header(V9X_HSW_CMD_COUNT, 2ul, &header) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void test_state(void)
{
    v9x_u32 surface[8];
    v9x_u32 blend[2];
    v9x_u32 depth[3];
    v9x_u32 sampler_out[4];
    struct v9x_hsw_blend b;
    struct v9x_hsw_sampler s;

    /* A 640x480 B8G8R8A8 target at 1 MB, pitch 2560. */
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_B8G8R8A8_UNORM,
                                   0x00100000ul, 640u, 480u, 2560ul) ==
          V9X_STATUS_OK);
    CHECK(surface[0] == 0x23000000ul);
    CHECK(surface[1] == 0x00100000ul);
    CHECK(surface[2] == 0x01df027ful);
    CHECK(surface[3] == 0x000009fful);
    /* Identity channel selects, not the all-zero SCS_ZERO default. */
    CHECK(surface[7] == 0x09770000ul);
    /* The float formats Direct3D 9 reads missing channels of as 1: green
     * and blue ONE for R16F and R32F, blue ONE for the two-channel ones;
     * the four-channel ones identity. */
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_R16_FLOAT, 0ul, 4u,
                                   4u, 8ul) == V9X_STATUS_OK);
    CHECK(surface[7] == 0x084f0000ul);
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_R32_FLOAT, 0ul, 4u,
                                   4u, 16ul) == V9X_STATUS_OK);
    CHECK(surface[7] == 0x084f0000ul);
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_R16G16_FLOAT, 0ul,
                                   4u, 4u, 16ul) == V9X_STATUS_OK);
    CHECK(surface[7] == 0x094f0000ul);
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_R32G32_FLOAT, 0ul,
                                   4u, 4u, 32ul) == V9X_STATUS_OK);
    CHECK(surface[7] == 0x094f0000ul);
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_R16G16B16A16_FLOAT,
                                   0ul, 4u, 4u, 32ul) == V9X_STATUS_OK);
    CHECK(surface[7] == 0x09770000ul);
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_B5G6R5_UNORM,
                                   0ul, 0u, 480u, 1280ul) ==
          V9X_STATUS_INVALID_ARGUMENT);

    b.enable = 1u;
    b.color_function = 0u;
    b.src_factor = 0x14u;
    b.dst_factor = 0x15u;
    b.independent_alpha = 0u;
    b.alpha_function = 0u;
    b.src_alpha_factor = 0u;
    b.dst_alpha_factor = 0u;
    b.write_disable = 0u;
    b.alpha_test = 1u;
    b.alpha_function_test = 6u;
    CHECK(v9x_intel_hsw_blend(blend, &b) == V9X_STATUS_OK);
    CHECK(blend[0] == 0x80000295ul);
    CHECK(blend[1] == 0x0001c000ul);
    b.src_factor = 0x20u;
    CHECK(v9x_intel_hsw_blend(blend, &b) == V9X_STATUS_INVALID_ARGUMENT);

    /* COLOR_CALC_STATE: the reference in DW1, the constant in DW2-5. */
    {
        v9x_u32 cc[6];
        static const v9x_u32 constant[4] = {
            0x3f800000ul, 0ul, 0x3e4ccccdul, 0x3f008081ul
        };

        CHECK(v9x_intel_hsw_cc_state(cc, 0x40u, constant) == V9X_STATUS_OK);
        CHECK(cc[0] == 0ul && cc[1] == 0x40ul);
        CHECK(cc[2] == 0x3f800000ul && cc[3] == 0ul &&
              cc[4] == 0x3e4ccccdul && cc[5] == 0x3f008081ul);
        CHECK(v9x_intel_hsw_cc_state(cc, 0u, 0) == V9X_STATUS_OK);
        CHECK(cc[2] == 0ul && cc[5] == 0ul);
        /* H5f4: the stencil reference front and back in DW0, the alpha
         * test format bit kept. */
        cc[0] = 1ul;
        CHECK(v9x_intel_hsw_cc_stencil_ref(cc, 0x5au) == V9X_STATUS_OK);
        CHECK(cc[0] == 0x5a5a0001ul);
    }

    /* H5f4: the stencil words, worked by hand. EQUAL 3, fail KEEP 0,
     * depth fail INCRSAT 3, pass REPLACE 2, masks F0 and 0F; then two-sided
     * with the back NOTEQUAL 6 and DECR 6, INVERT 7, ZERO 1. */
    {
        struct v9x_hsw_stencil st;
        v9x_u32 ds[3];

        memset(&st, 0, sizeof(st));
        ds[2] = 0x12345678ul;
        CHECK(v9x_intel_hsw_depth_stencil_ops(ds, &st) == V9X_STATUS_OK);
        CHECK(ds[0] == 0ul && ds[1] == 0ul && ds[2] == 0x12345678ul);
        st.enable = 1u;
        st.function = 3u;
        st.depth_fail = 3u;
        st.pass = 2u;
        st.test_mask = 0xf0u;
        st.write_mask = 0x0fu;
        CHECK(v9x_intel_hsw_depth_stencil_ops(ds, &st) == V9X_STATUS_OK);
        CHECK(ds[0] == 0xb0d40000ul && ds[1] == 0xf00f0000ul);
        st.two_sided = 1u;
        st.back_function = 6u;
        st.back_fail = 6u;
        st.back_depth_fail = 7u;
        st.back_pass = 1u;
        CHECK(v9x_intel_hsw_depth_stencil_ops(ds, &st) == V9X_STATUS_OK);
        CHECK(ds[0] == 0xb0d4edc8ul && ds[1] == 0xf00ff00ful);
        /* No write mask, no buffer write enable. */
        st.write_mask = 0u;
        CHECK(v9x_intel_hsw_depth_stencil_ops(ds, &st) == V9X_STATUS_OK);
        CHECK((ds[0] & 0x00040000ul) == 0ul);
        st.pass = 8u;
        CHECK(v9x_intel_hsw_depth_stencil_ops(ds, &st) ==
              V9X_STATUS_INVALID_ARGUMENT);
    }

    CHECK(v9x_intel_hsw_depth_stencil(depth, 1u, 1u, 1u) == V9X_STATUS_OK);
    CHECK(depth[0] == 0ul && depth[1] == 0ul && depth[2] == 0x8c000000ul);

    s.mip_filter = 0u;
    s.mag_filter = 1u;
    s.min_filter = 1u;
    s.min_lod = 0u;
    s.max_lod = 0x100u;
    s.border_color_pointer = 0x40ul;
    s.dw3 = 0ul;
    s.lod_bias = 0u;
    CHECK(v9x_intel_hsw_sampler(sampler_out, &s) == V9X_STATUS_OK);
    CHECK(sampler_out[0] == 0x00024000ul);
    CHECK(sampler_out[1] == 0x00010000ul);
    /* H5f2: a bias of -1 (S4.8 1F00h) at 13:1. */
    s.lod_bias = 0x1f00u;
    CHECK(v9x_intel_hsw_sampler(sampler_out, &s) == V9X_STATUS_OK);
    CHECK(sampler_out[0] == 0x00027e00ul);
    s.lod_bias = 0x2000u;
    CHECK(v9x_intel_hsw_sampler(sampler_out, &s) ==
          V9X_STATUS_INVALID_ARGUMENT);
    s.lod_bias = 0u;
    s.border_color_pointer = 0x41ul;
    CHECK(v9x_intel_hsw_sampler(sampler_out, &s) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* H5f5: the 3D layout by hand. 4 x 4 x 4 at 4 bytes: level 0 four 4-row
 * slices down, rows 0-15; level 1 (2 x 2 aligned 4 x 2) two slices side
 * by side at row 16; level 2 (1 x 1 aligned 4 x 2) at row 18; 20 rows,
 * pitch 8 texels x 4 = 32, aligned to 64. Then 4 x 4 x 16 of three
 * levels: level 1's eight slices two a row, four rows of 2 from row 64;
 * level 2's four slices one row of four from row 72. */
static void test_voltree(void)
{
    struct v9x_hsw_voltree tree;
    v9x_u32 surface[8];

    CHECK(v9x_intel_hsw_voltree(4u, 4u, 4u, 3u, 4u, &tree) ==
          V9X_STATUS_OK);
    CHECK(tree.pitch == 64ul && tree.rows == 20ul);
    CHECK(tree.level_row[0] == 0ul && tree.level_row[1] == 16ul &&
          tree.level_row[2] == 18ul);
    CHECK(tree.level_width[1] == 4ul && tree.level_height[1] == 2ul);
    CHECK(v9x_intel_hsw_voltree_slice(&tree, 0u, 3ul, 4u) == 12ul * 64ul);
    CHECK(v9x_intel_hsw_voltree_slice(&tree, 1u, 1ul, 4u) ==
          16ul * 64ul + 16ul);
    CHECK(v9x_intel_hsw_voltree_slice(&tree, 2u, 0ul, 4u) == 18ul * 64ul);

    CHECK(v9x_intel_hsw_voltree(4u, 4u, 16u, 3u, 2u, &tree) ==
          V9X_STATUS_OK);
    CHECK(tree.level_row[1] == 64ul && tree.level_row[2] == 72ul &&
          tree.rows == 74ul);
    /* Level 2's widest row is four slices of 4: 16 texels, 32 bytes. */
    CHECK(tree.pitch == 64ul);
    CHECK(v9x_intel_hsw_voltree_slice(&tree, 1u, 5ul, 2u) ==
          (64ul + 2ul * 2ul) * 64ul + 4ul * 2ul);
    CHECK(v9x_intel_hsw_voltree_slice(&tree, 2u, 3ul, 2u) ==
          72ul * 64ul + 3ul * 4ul * 2ul);

    /* More levels than the longest edge halves to; no depth. */
    CHECK(v9x_intel_hsw_voltree(4u, 4u, 4u, 4u, 4u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_voltree(4u, 4u, 0u, 1u, 4u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* SURFTYPE_3D (2) at 31:29, 4 slices as 3 at DW3 31:21, MIP Count. */
    CHECK(v9x_intel_hsw_surface_3d(surface, V9X_HSW_FMT_B8G8R8A8_UNORM,
                                   0x00200000ul, 4u, 4u, 4u, 64ul, 3u) ==
          V9X_STATUS_OK);
    CHECK((surface[0] >> 29) == 2ul);
    CHECK((surface[3] >> 21) == 3ul && (surface[3] & 0x3fffful) == 63ul);
    CHECK((surface[5] & 0xful) == 2ul);
    CHECK(v9x_intel_hsw_surface_3d(surface, V9X_HSW_FMT_B8G8R8A8_UNORM,
                                   0x00200000ul, 4u, 4u, 0u, 64ul, 1u) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* The 2D mip layout, worked by hand from Vol 5's rule with HALIGN 4 and
 * VALIGN 2: level 1 below level 0, level 2 right of level 1, each later
 * level below the one before. */
static void test_miptree(void)
{
    struct v9x_hsw_miptree tree;
    v9x_u32 surface[8];

    /* 8x8, four levels: (0,0) (0,8) (4,8) (4,10); 8 texels wide (16
     * bytes, pitch 64), 12 rows (level 1 ends at 12, level 3 at 12). */
    CHECK(v9x_intel_hsw_miptree(8u, 8u, 4u, 2u, &tree) == V9X_STATUS_OK);
    CHECK(tree.pitch == 64ul && tree.rows == 12ul);
    CHECK(tree.level_offset[0] == 0ul && tree.level_offset[1] == 512ul &&
          tree.level_offset[2] == 520ul && tree.level_offset[3] == 648ul);

    /* 256x256, nine levels: level 1 at row 256, level 2 at (128,256),
     * then rows 320, 352, 368, 376, 380, 382; level 8's 1 row aligns to
     * 2, so 384 rows. Width max(256, 128 + 64) = 256: pitch 512. */
    CHECK(v9x_intel_hsw_miptree(256u, 256u, 9u, 2u, &tree) ==
          V9X_STATUS_OK);
    CHECK(tree.pitch == 512ul && tree.rows == 384ul);
    CHECK(tree.level_offset[1] == 131072ul);
    CHECK(tree.level_offset[2] == 131328ul);
    CHECK(tree.level_offset[3] == 164096ul);
    CHECK(tree.level_offset[8] == 195840ul);

    /* 4x4, three: level 1's 2 texels align to 4, so level 2 is at x 4
     * and the tree is 8 texels wide, wider than level 0. */
    CHECK(v9x_intel_hsw_miptree(4u, 4u, 3u, 2u, &tree) == V9X_STATUS_OK);
    CHECK(tree.pitch == 64ul && tree.rows == 6ul);
    CHECK(tree.level_offset[1] == 256ul && tree.level_offset[2] == 264ul);

    /* 8x2, four (8x2 4x1 2x1 1x1): every 1-row level takes 2. */
    CHECK(v9x_intel_hsw_miptree(8u, 2u, 4u, 2u, &tree) == V9X_STATUS_OK);
    CHECK(tree.pitch == 64ul && tree.rows == 6ul);
    CHECK(tree.level_offset[1] == 128ul && tree.level_offset[2] == 136ul &&
          tree.level_offset[3] == 264ul);

    /* One level is level 0 at its own row. */
    CHECK(v9x_intel_hsw_miptree(64u, 32u, 1u, 2u, &tree) == V9X_STATUS_OK);
    CHECK(tree.pitch == 128ul && tree.rows == 32ul);

    /* More levels than the larger edge halves to, none, a zero edge, or
     * more than the tree holds. */
    CHECK(v9x_intel_hsw_miptree(8u, 8u, 5u, 2u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_miptree(8u, 8u, 0u, 2u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_miptree(0u, 8u, 1u, 2u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* H5f3b: a 4096 edge to 1 is 13 levels: level 1 below level 0, the
     * rest down the right of it to row 6144; 14 levels are refused. */
    CHECK(v9x_intel_hsw_miptree(4096u, 4096u, 13u, 2u, &tree) ==
          V9X_STATUS_OK);
    CHECK(tree.pitch == 8192ul && tree.rows == 6144ul);
    CHECK(tree.level_offset[1] == 4096ul * 8192ul &&
          tree.level_offset[2] == 4096ul * 8192ul + 2048ul * 2ul);
    CHECK(v9x_intel_hsw_miptree(4096u, 4096u, 14u, 2u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* RENDER_SURFACE_STATE DW5 3:0, MIP Count: levels less one. */
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_B5G6R5_UNORM,
                                   0x00200000ul, 256u, 256u, 512ul) ==
          V9X_STATUS_OK);
    CHECK(surface[5] == 0ul);
    CHECK(v9x_intel_hsw_surface_mips(surface, 9u) == V9X_STATUS_OK);
    CHECK(surface[5] == 8ul);
    /* HALIGN 4 and VALIGN 2 are the zero encodings the layout assumes. */
    CHECK(surface[0] == 0x24000000ul);
    CHECK(v9x_intel_hsw_surface_mips(surface, 0u) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_surface_mips(surface, 17u) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* BC1-3 trees: the same rule at i = j = 4 (Vol 2d: the alignment fields
 * do not apply to compressed formats, which align to their 4x4 block),
 * offsets and pitch counted in blocks, rows in rows of blocks. */
static void test_miptree_bc(void)
{
    struct v9x_hsw_miptree tree;

    /* 256x256 BC1, nine levels, in pixels: level 1 at y 256, level 2 at
     * (128,256), then y 320, 352, 368, 376, 380, 384 (2 rows align to 4)
     * and 388; 64 blocks of 8 bytes a row. */
    CHECK(v9x_intel_hsw_miptree_bc(256u, 256u, 9u, 8u, &tree) ==
          V9X_STATUS_OK);
    CHECK(tree.pitch == 512ul && tree.rows == 97ul);
    CHECK(tree.level_offset[1] == 32768ul);
    CHECK(tree.level_offset[2] == 33024ul);
    CHECK(tree.level_offset[3] == 41216ul);
    CHECK(tree.level_offset[8] == 49408ul);

    /* 1024x256 BC2, one level: 256 blocks of 16 bytes, 64 block rows. */
    CHECK(v9x_intel_hsw_miptree_bc(1024u, 256u, 1u, 16u, &tree) ==
          V9X_STATUS_OK);
    CHECK(tree.pitch == 4096ul && tree.rows == 64ul);

    /* 8x8 BC3, four levels: (0,0) (0,8) (4,8) (4,12); 2 blocks wide,
     * pitch 64; the 2- and 1-pixel levels take a whole block. */
    CHECK(v9x_intel_hsw_miptree_bc(8u, 8u, 4u, 16u, &tree) ==
          V9X_STATUS_OK);
    CHECK(tree.pitch == 64ul && tree.rows == 4ul);
    CHECK(tree.level_offset[1] == 128ul && tree.level_offset[2] == 144ul &&
          tree.level_offset[3] == 208ul);

    /* A block is 8 or 16 bytes; the level rules are the uncompressed
     * tree's. */
    CHECK(v9x_intel_hsw_miptree_bc(8u, 8u, 1u, 4u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_miptree_bc(8u, 8u, 5u, 8u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* A whole minimal 3D batch: everything the builders emit must pass the
 * checker, and the checker must catch each kind of damage. */
static void test_batch_and_check(void)
{
    static v9x_u32 buffer[256];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_vertex_element elements[2];
    v9x_u32 saved;
    v9x_u32 used;

    v9x_intel_hsw_batch_init(&batch, buffer, 256ul);
    CHECK(v9x_intel_hsw_pipeline_select_3d(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_state_base_address(&batch, 0ul, 0x00100000ul,
              0x00200000ul, 0ul, 0x00300000ul, 0xfffff000ul,
              0xfffff000ul, 0xfffff000ul, 0xfffff000ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_push_constant_alloc(&batch,
              V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_PS, 0u, 8u) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_urb(&batch, V9X_HSW_CMD_URB_VS, 2u, 1u, 64u) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_stage_disabled(&batch, V9X_HSW_CMD_VS) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_stage_disabled(&batch, V9X_HSW_CMD_HS) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_stage_disabled(&batch, V9X_HSW_CMD_TE) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_stage_disabled(&batch, V9X_HSW_CMD_DS) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_stage_disabled(&batch, V9X_HSW_CMD_GS) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_stage_disabled(&batch, V9X_HSW_CMD_STREAMOUT) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_stage_disabled(&batch, V9X_HSW_CMD_PS) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_drawing_rectangle(&batch, 0u, 0u, 639u, 479u) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_state_pointer(&batch, V9X_HSW_CMD_BLEND_PTRS,
                                      0x41ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_vertex_buffer(&batch, 0u, 32u, 0x00400000ul,
                                      0x0040005ful) == V9X_STATUS_OK);
    elements[0].buffer = 0u;
    elements[0].format = V9X_HSW_FMT_R32G32B32A32_FLOAT;
    elements[0].offset = 0u;
    elements[0].component[0] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[0].component[1] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[0].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[0].component[3] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[1] = elements[0];
    elements[1].offset = 16u;
    CHECK(v9x_intel_hsw_vertex_elements(&batch, elements, 2u) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3dprimitive(&batch, V9X_HSW_PRIM_TRILIST, 3ul,
                                    0ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_pipe_control(&batch,
              V9X_HSW_PC_CS_STALL | V9X_HSW_PC_WRITE_IMMEDIATE |
              V9X_HSW_PC_GGTT, 0x00001000ul, 0x12345678ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_store_data_imm(&batch, 0x00001004ul, 1ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_batch_buffer_end(&batch) == V9X_STATUS_OK);
    if ((batch.used & 1ul) != 0ul) {
        CHECK(v9x_intel_hsw_mi_noop(&batch) == V9X_STATUS_OK);
    }
    CHECK(batch.overflow == 0u);

    /* Spot fields: VERTEX_BUFFER_STATE DW0, the first element, the
     * primitive's topology and instance count. */
    CHECK(buffer[1] == 0x61010008ul);
    CHECK(v9x_intel_hsw_3d_check(buffer, batch.used, &check) ==
          V9X_STATUS_OK);
    CHECK(check.result == V9X_HSW_CHECK_OK);
    /* 18 commands; a padding MI_NOOP after the end is not counted. */
    CHECK(check.commands == 18ul);

    used = batch.used;
    /* A wrong length on 3DSTATE_VS, which starts at dword 15:
     * PIPELINE_SELECT 1 + SBA 10 + push alloc 2 + URB 2. */
    saved = buffer[15];
    CHECK(saved == 0x78100004ul);
    buffer[15] = 0x78100005ul;
    CHECK(v9x_intel_hsw_3d_check(buffer, used, &check) ==
          V9X_STATUS_INVALID_STATE);
    CHECK(check.result == V9X_HSW_CHECK_BAD_LENGTH && check.at == 15ul);
    buffer[15] = 0x78ee0004ul; /* unknown sub-opcode */
    CHECK(v9x_intel_hsw_3d_check(buffer, used, &check) ==
          V9X_STATUS_INVALID_STATE);
    CHECK(check.result == V9X_HSW_CHECK_UNKNOWN_COMMAND);
    buffer[15] = saved;

    /* No end, odd count, truncated tail. */
    CHECK(v9x_intel_hsw_3d_check(buffer, 15ul, &check) ==
          V9X_STATUS_INVALID_STATE);
    CHECK(check.result == V9X_HSW_CHECK_NO_END);
    CHECK(v9x_intel_hsw_3d_check(buffer, 14ul, &check) ==
          V9X_STATUS_INVALID_STATE);
    CHECK(check.result == V9X_HSW_CHECK_TRUNCATED);

    /* Overflow leaves no half command behind. */
    v9x_intel_hsw_batch_init(&batch, buffer, 4ul);
    CHECK(v9x_intel_hsw_pipeline_select_3d(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3dprimitive(&batch, V9X_HSW_PRIM_TRILIST, 3ul,
                                    0ul) == V9X_STATUS_INSUFFICIENT_MEMORY);
    CHECK(batch.used == 1ul && batch.overflow == 1u);
}

static void test_qword_rule(void)
{
    v9x_u32 dw[4];
    struct v9x_hsw_check check;

    dw[0] = 0x69040000ul;   /* PIPELINE_SELECT */
    dw[1] = 0x05000000ul;   /* MI_BATCH_BUFFER_END */
    CHECK(v9x_intel_hsw_3d_check(dw, 2ul, &check) == V9X_STATUS_OK);
    dw[1] = 0ul;            /* MI_NOOP */
    dw[2] = 0x05000000ul;
    CHECK(v9x_intel_hsw_3d_check(dw, 3ul, &check) ==
          V9X_STATUS_INVALID_STATE);
    CHECK(check.result == V9X_HSW_CHECK_NOT_QWORD);
    dw[3] = 0ul;
    CHECK(v9x_intel_hsw_3d_check(dw, 4ul, &check) == V9X_STATUS_OK);
}

/* Phase B1's ring contents (docs\plans\intel-haswell-direct3d.md): a
 * store, then a 16x16 32 bpp fill at pitch field 256 and a second store,
 * padded to a qword. */
static void test_phase_b1_stream(void)
{
    v9x_u32 ring[24];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;

    v9x_intel_hsw_batch_init(&batch, ring, 22ul);
    CHECK(v9x_intel_hsw_mi_store_data_imm(&batch, 0x01801000ul,
                                          0xc0de0001ul) == V9X_STATUS_OK);
    CHECK(batch.used == 4ul);
    CHECK(ring[0] == 0x10400002ul && ring[2] == 0x01801000ul);
    CHECK(v9x_intel_hsw_xy_color_blt(&batch, 4u, 256u, 0u, 0u, 16u, 16u,
                                     0x01802000ul, 0x11223344ul) ==
          V9X_STATUS_OK);
    CHECK(ring[4] == 0x54300004ul);
    CHECK(ring[5] == 0x03f00100ul);
    CHECK(ring[6] == 0ul && ring[7] == 0x00100010ul);
    CHECK(ring[8] == 0x01802000ul && ring[9] == 0x11223344ul);
    CHECK(v9x_intel_hsw_mi_store_data_imm(&batch, 0x01801004ul,
                                          0xc0de0002ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_noop(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_noop(&batch) == V9X_STATUS_OK);
    CHECK(batch.used == 16ul && batch.overflow == 0u);

    /* The checker accepts it once terminated. */
    CHECK(v9x_intel_hsw_mi_batch_buffer_end(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_noop(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(ring, batch.used, &check) ==
          V9X_STATUS_OK);

    CHECK(v9x_intel_hsw_xy_color_blt(&batch, 4u, 256u, 16u, 0u, 16u, 16u,
                                     0ul, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * The blitter's sequence store as MI_FLUSH_DW's post-sync write (Vol 2b,
 * BlitterCS): opcode 26h in 28:23, post-sync 1h (write immediate) in
 * 15:14, DWord Length 1 for a DWord; DW1 the address in 31:3 with GGTT in
 * bit 2, DW2 the data, then a no-op to keep the qword. The address may
 * only be qword aligned. A store that does not flush first can say a blit
 * is done before its writes reach memory
 * (docs\issues\2026-10-21-haswell-gl-present-at-32-bpp-half-width.md).
 */
static void test_blitter_flush_store(void)
{
    v9x_u32 ring[16];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;

    v9x_intel_hsw_batch_init(&batch, ring, 16ul);
    CHECK(v9x_intel_hsw_xy_color_blt(&batch, 4u, 256u, 0u, 0u, 16u, 16u,
                                     0x01802000ul, 0x11223344ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_flush_dw_store(&batch, 0x01801000ul,
                                          0xc0de0003ul) == V9X_STATUS_OK);
    CHECK(batch.used == 10ul);
    CHECK(ring[6] == 0x13004001ul);
    CHECK(ring[7] == 0x01801004ul);
    CHECK(ring[8] == 0xc0de0003ul && ring[9] == 0ul);
    CHECK(v9x_intel_hsw_mi_batch_buffer_end(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_noop(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(ring, batch.used, &check) ==
          V9X_STATUS_OK);

    v9x_intel_hsw_batch_init(&batch, ring, 16ul);
    CHECK(v9x_intel_hsw_mi_flush_dw_store(&batch, 0x01801004ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(batch.used == 0ul);
}

/* Phase B2's blits: fills at each depth, and an 8 bpp copy. */
static void test_blits_by_depth(void)
{
    v9x_u32 ring[32];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;

    v9x_intel_hsw_batch_init(&batch, ring, 32ul);
    CHECK(v9x_intel_hsw_xy_color_blt(&batch, 1u, 640u, 8u, 4u, 24u, 12u,
                                     0x00000000ul, 0x000000abul) ==
          V9X_STATUS_OK);
    /* 8 bpp: no byte mask, depth 00b, ROP F0h. */
    CHECK(ring[0] == 0x54000004ul && ring[1] == 0x00f00280ul);
    CHECK(ring[2] == 0x00040008ul && ring[3] == 0x000c0018ul);
    CHECK(v9x_intel_hsw_xy_color_blt(&batch, 2u, 1280u, 0u, 0u, 1u, 1u,
                                     0ul, 0xf800ul) == V9X_STATUS_OK);
    CHECK(ring[6] == 0x54000004ul && ring[7] == 0x01f00500ul);
    CHECK(v9x_intel_hsw_xy_color_blt(&batch, 3u, 1920u, 0u, 0u, 1u, 1u,
                                     0ul, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* Copy 16x8 from (100,50) to (0,0), 8 bpp, both pitches 640. */
    CHECK(v9x_intel_hsw_xy_src_copy_blt(&batch, 1u, 640u, 0u, 0u, 16u, 8u,
                                        0x00000000ul, 640u, 100u, 50u,
                                        0x00000000ul) == V9X_STATUS_OK);
    CHECK(ring[12] == 0x54c00006ul && ring[13] == 0x00cc0280ul);
    CHECK(ring[14] == 0ul && ring[15] == 0x00080010ul);
    CHECK(ring[17] == 0x00320064ul && ring[18] == 0x00000280ul);
    CHECK(v9x_intel_hsw_xy_src_copy_blt(&batch, 4u, 2560u, 0u, 0u, 1u, 1u,
                                        0ul, 2560u, 0u, 0u, 0ul) ==
          V9X_STATUS_OK);
    CHECK(ring[20] == 0x54f00006ul && ring[21] == 0x03cc0a00ul);
    CHECK(batch.used == 28ul);
    CHECK(v9x_intel_hsw_mi_batch_buffer_end(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_noop(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(ring, batch.used, &check) ==
          V9X_STATUS_OK);
    CHECK(check.commands == 5ul);
}

/* Each init-state offset meets its pointer's alignment (Vol 2b). */
typedef char v9x_hsw_init_offsets_aligned[
    (V9X_HSW_INIT_SF_CLIP_VIEWPORT & 63ul) == 0ul &&
    (V9X_HSW_INIT_BLEND & 63ul) == 0ul &&
    (V9X_HSW_INIT_DEPTH_STENCIL & 63ul) == 0ul &&
    (V9X_HSW_INIT_CC & 63ul) == 0ul &&
    (V9X_HSW_INIT_CC_VIEWPORT & 31ul) == 0ul &&
    (V9X_HSW_INIT_SCISSOR & 31ul) == 0ul &&
    (V9X_HSW_INIT_SAMPLER & 31ul) == 0ul &&
    (V9X_HSW_INIT_BINDING_TABLE & 31ul) == 0ul &&
    (V9X_HSW_INIT_NULL_SURFACE & 31ul) == 0ul ? 1 : -1];

/*
 * Phase C: MI_BATCH_BUFFER_START and the render engine's initialising
 * batch (docs\plans\intel-haswell-direct3d.md). Expected values worked
 * from Vol 2b and Vol 2d by hand: the start is opcode 31h with length 0
 * and no flags; the NULL surface is SURFTYPE_NULL (7) at 31:29 with
 * B8G8R8A8_UNORM (0C0h) at 26:18.
 */
static void test_phase_c_init(void)
{
    v9x_u32 dw[512];
    v9x_u32 image[V9X_HSW_INIT_STATE_BYTES / 4ul];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    v9x_u32 at;
    v9x_u32 index;
    v9x_u32 primitives;

    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_mi_batch_buffer_start(&batch, 0x01822000ul) ==
          V9X_STATUS_OK);
    CHECK(batch.used == 2ul && dw[0] == 0x18800000ul &&
          dw[1] == 0x01822000ul);
    CHECK(v9x_intel_hsw_mi_batch_buffer_start(&batch, 0x01822002ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(batch.used == 2ul);
    CHECK(v9x_intel_hsw_mi_batch_buffer_end(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_mi_noop(&batch) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK &&
          check.commands == 2ul);
    /* Any flag (PPGTT 8, non-privileged 13, second level 22) is refused. */
    dw[0] = 0x18800100ul;
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) ==
              V9X_STATUS_INVALID_STATE &&
          check.result == V9X_HSW_CHECK_UNKNOWN_COMMAND);
    dw[0] = 0x18c00000ul;
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) ==
          V9X_STATUS_INVALID_STATE);

    CHECK(v9x_intel_hsw_init_state(image, V9X_HSW_INIT_STATE_BYTES / 4ul) ==
          V9X_STATUS_OK);
    CHECK(image[V9X_HSW_INIT_CC_VIEWPORT / 4ul] == 0ul &&
          image[V9X_HSW_INIT_CC_VIEWPORT / 4ul + 1ul] == 0x3f800000ul);
    CHECK(image[V9X_HSW_INIT_NULL_SURFACE / 4ul] == 0xe3000000ul);
    CHECK(image[V9X_HSW_INIT_BINDING_TABLE / 4ul] ==
          V9X_HSW_INIT_NULL_SURFACE);
    CHECK(image[V9X_HSW_INIT_BLEND / 4ul] == 0ul &&
          image[V9X_HSW_INIT_CC / 4ul] == 0ul);
    CHECK(v9x_intel_hsw_init_state(image, 8ul) ==
          V9X_STATUS_INVALID_ARGUMENT);

    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_init_workload(&batch, 0x01824000ul, 0x2000ul,
                                      0x01821010ul, 0xc0de0031ul) ==
          V9X_STATUS_OK);
    CHECK(batch.overflow == 0u);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    /* PIPELINE_SELECT 3D, one PIPE_CONTROL, then STATE_BASE_ADDRESS with
     * the state region as every base but the indirect one. */
    CHECK(dw[0] == 0x69040000ul);
    CHECK(dw[1] == 0x7a000003ul);
    CHECK(dw[6] == 0x61010008ul && dw[7] == 0x01824001ul &&
          dw[8] == 0x01824001ul && dw[9] == 0x01824001ul &&
          dw[10] == 0x00000001ul && dw[11] == 0x01824001ul);
    CHECK(dw[13] == 0x01826001ul && dw[15] == 0x01826001ul);
    /* It ends: breadcrumb PIPE_CONTROL, MI_BATCH_BUFFER_END, padding. */
    at = batch.used - 1ul;
    if (dw[at] == 0ul) {
        --at;
    }
    CHECK(dw[at] == 0x05000000ul);
    CHECK(at >= 5ul && dw[at - 5ul] == 0x7a000003ul &&
          dw[at - 4ul] == (V9X_HSW_PC_CS_STALL | V9X_HSW_PC_WRITE_IMMEDIATE |
                           V9X_HSW_PC_GGTT) &&
          dw[at - 3ul] == 0x01821010ul && dw[at - 2ul] == 0xc0de0031ul);
    /* No draw. */
    primitives = 0ul;
    for (index = 0ul; index < batch.used; ++index) {
        if (dw[index] == 0x7b000005ul) {
            ++primitives;
        }
    }
    CHECK(primitives == 0ul);
    /* The breadcrumb is a qword write; the bases are page aligned. */
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_init_workload(&batch, 0x01824000ul, 0x2000ul,
                                      0x01821014ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_init_workload(&batch, 0x01824800ul, 0x2000ul,
                                      0x01821010ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_init_workload(&batch, 0x01824000ul, 0x100ul,
                                      0x01821010ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    v9x_intel_hsw_batch_init(&batch, dw, 32ul);
    CHECK(v9x_intel_hsw_init_workload(&batch, 0x01824000ul, 0x2000ul,
                                      0x01821010ul, 1ul) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* The index of the first dword equal to header at a command boundary, as
 * the checker walks them, or count if there is none. */
static v9x_u32 v9x_find_command(const v9x_u32 *dw, v9x_u32 count,
                                v9x_u32 header)
{
    v9x_u32 at;
    v9x_u32 length;
    v9x_u32 type;

    at = 0ul;
    while (at < count) {
        if (dw[at] == header) {
            return at;
        }
        type = dw[at] >> 29;
        if (type == 3ul) {
            length = ((dw[at] >> 27) & 3ul) == 1ul ? 1ul :
                     (dw[at] & 0xfful) + 2ul;
        } else if (dw[at] == 0ul || dw[at] == 0x05000000ul) {
            length = 1ul;
        } else if ((dw[at] >> 23) == 0x31ul) {
            length = 2ul;
        } else {
            length = (dw[at] & 0xfful) + 2ul;
        }
        at += length;
    }
    return count;
}

/*
 * Phase D: the draw-state builders and the draw batch. Field positions
 * from Vol 2b, worked by hand: SF DW2 cull mode 30:29 (1 = NONE); SBE DW1
 * outputs 27:22, read length 15:11, read offset 9:4; WM DW1 thread
 * dispatch 29, barycentric mode 16:11; PS DW2 binding table count 25:18,
 * DW4 max threads 31:23, sample mask 19:12, attribute enable 10, SIMD8
 * enable 0, DW5 GRF start 22:16.
 */
static void test_phase_d_draw(void)
{
    v9x_u32 dw[512];
    v9x_u32 image[V9X_HSW_DRAW_STATE_BYTES / 4ul];
    v9x_u32 vertices[18];
    v9x_u32 rt[2];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    v9x_u32 at;
    v9x_u32 index;

    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_sf_screen(&batch) == V9X_STATUS_OK);
    CHECK(batch.used == 7ul && dw[0] == 0x78130005ul && dw[1] == 0ul &&
          dw[2] == 0x20000000ul && dw[3] == 0ul);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_sbe(&batch, 1u, 1u, 1u) == V9X_STATUS_OK);
    CHECK(batch.used == 14ul && dw[0] == 0x781f000cul &&
          dw[1] == 0x00400810ul && dw[13] == 0ul);
    CHECK(v9x_intel_hsw_sbe(&batch, 1u, 1u, 0u) ==
          V9X_STATUS_INVALID_ARGUMENT);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_wm(&batch, V9X_HSW_BARY_PERSPECTIVE_PIXEL) ==
          V9X_STATUS_OK);
    CHECK(batch.used == 3ul && dw[0] == 0x78140001ul &&
          dw[1] == 0x20000800ul && dw[2] == 0ul);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_ps_simd8(&batch, 0x400ul, 1u, 0u, 1u, 4u) ==
          V9X_STATUS_OK);
    CHECK(batch.used == 8ul && dw[0] == 0x78200006ul &&
          dw[1] == 0x400ul && dw[2] == 0x00040000ul && dw[3] == 0ul &&
          dw[4] == 0x1f801401ul && dw[5] == 0x00040000ul &&
          dw[6] == 0ul && dw[7] == 0ul);
    CHECK(v9x_intel_hsw_ps_simd8(&batch, 0x410ul, 1u, 0u, 1u, 4u) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* The state image: two targets, their binding tables, the vertices. */
    for (index = 0ul; index < 18ul; ++index) {
        vertices[index] = 0x40000000ul + index;
    }
    rt[0] = 0x01826000ul;
    rt[1] = 0x0182a000ul;
    for (index = 0ul; index < V9X_HSW_DRAW_STATE_BYTES / 4ul; ++index) {
        image[index] = 0xa5a5a5a5ul;
    }
    CHECK(v9x_intel_hsw_draw_state(image, V9X_HSW_DRAW_STATE_BYTES / 4ul,
                                   rt, 64u, 64u, 256ul, vertices) ==
          V9X_STATUS_OK);
    /* Init state untouched by the draw state. */
    CHECK(image[0] == 0xa5a5a5a5ul);
    CHECK(image[V9X_HSW_DRAW_RT_SURFACE(0) / 4ul] == 0x23000000ul &&
          image[V9X_HSW_DRAW_RT_SURFACE(0) / 4ul + 1ul] == 0x01826000ul &&
          image[V9X_HSW_DRAW_RT_SURFACE(0) / 4ul + 2ul] == 0x003f003ful &&
          image[V9X_HSW_DRAW_RT_SURFACE(0) / 4ul + 3ul] == 0x000000fful);
    CHECK(image[V9X_HSW_DRAW_RT_SURFACE(1) / 4ul + 1ul] == 0x0182a000ul);
    CHECK(image[V9X_HSW_DRAW_BINDING_TABLE(0) / 4ul] ==
              V9X_HSW_DRAW_RT_SURFACE(0) &&
          image[V9X_HSW_DRAW_BINDING_TABLE(1) / 4ul] ==
              V9X_HSW_DRAW_RT_SURFACE(1));
    CHECK(image[V9X_HSW_DRAW_VERTICES / 4ul] == 0x40000000ul &&
          image[V9X_HSW_DRAW_VERTICES / 4ul + 17ul] == 0x40000011ul);
    CHECK(v9x_intel_hsw_draw_state(image, 16ul, rt, 64u, 64u, 256ul,
                                   vertices) == V9X_STATUS_INVALID_ARGUMENT);

    /* The init batch is what Phase C measured: 172 dwords. */
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_init_workload(&batch, 0x01824000ul, 0x2000ul,
                                      0x01821010ul, 0xc0de0031ul) ==
          V9X_STATUS_OK && batch.used == 172ul);

    draw.binding_table = V9X_HSW_DRAW_BINDING_TABLE(0);
    draw.kernel = V9X_HSW_DRAW_KERNEL(0);
    draw.vertices = 0x01824000ul + V9X_HSW_DRAW_VERTICES;
    draw.width = 64u;
    draw.height = 64u;
    draw.attributes = 1u;
    draw.blend = 0ul;
    draw.cc = 0ul;
    draw.sampler = 0ul;
    draw.depth_buffer = 0ul;
    draw.depth_clear = 0ul;
    draw.depth_test = 0ul;
    draw.tl_vertices = 0u;
    draw.vertex_count = 0ul;
    draw.flat = 0u;
    draw.depth_format = 0u;
    draw.depth_pitch = 0ul;
    draw.depth_only = 0u;
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    draw.indices = 0ul;
    draw.index_count = 0ul;
    draw.strip = 0u;
    draw.cull = V9X_HSW_DRAW_CULL_NONE;
    draw.alpha_test = 0u;
    draw.depth_offset_constant = 0ul;
    draw.depth_offset_scale = 0ul;
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    draw.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul, &draw,
                                      0x01821028ul, 0xc0de0041ul) ==
          V9X_STATUS_OK);
    /* Phase D ran 190 dwords on the 4570; the first RT flush went on
     * 2026-10-28 (185, padded by the closing MI_NOOP). */
    CHECK(batch.used == 186ul);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    /* One TRILIST of three vertices, sequential, one instance. */
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 4ul && dw[at + 2ul] == 3ul &&
          dw[at + 3ul] == 0ul && dw[at + 4ul] == 1ul);
    /* SF culls nothing; PS names the kernel; the drawing rectangle is the
     * target's. */
    at = v9x_find_command(dw, batch.used, 0x78130005ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0x20000000ul);
    at = v9x_find_command(dw, batch.used, 0x78200006ul);
    CHECK(at < batch.used && dw[at + 1ul] == V9X_HSW_DRAW_KERNEL(0));
    at = v9x_find_command(dw, batch.used, 0x79000002ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0x003f003ful);
    /* Binding table pointer and vertex buffer. */
    at = v9x_find_command(dw, batch.used, 0x782a0000ul);
    CHECK(at < batch.used &&
          dw[at + 1ul] == V9X_HSW_DRAW_BINDING_TABLE(0));
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00004018ul &&
          dw[at + 2ul] == draw.vertices &&
          dw[at + 3ul] == draw.vertices + 71ul);
    /* Three vertex elements: header, position, colour. */
    at = v9x_find_command(dw, batch.used, 0x78090005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x02000000ul &&
          dw[at + 2ul] == 0x22220000ul &&
          dw[at + 3ul] == 0x02850000ul && dw[at + 4ul] == 0x11230000ul &&
          dw[at + 5ul] == 0x02000008ul && dw[at + 6ul] == 0x11110000ul);
    /* The breadcrumb ends it, after the primitive. */
    at = batch.used - 1ul;
    if (dw[at] == 0ul) {
        --at;
    }
    CHECK(dw[at] == 0x05000000ul && dw[at - 3ul] == 0x01821028ul &&
          dw[at - 2ul] == 0xc0de0041ul);

    /* The measurement-only omit mask (intel_hsw_3d.h). Each bit takes out
     * its packets and nothing else; the batch still checks and still ends
     * in the breadcrumb. PIPE_CONTROL is 5 dwords, CC_STATE_POINTERS 2. */
    {
        static const v9x_u32 masks[6] = {
            V9X_HSW_OMIT_ICACHE, V9X_HSW_OMIT_TEXTURE, V9X_HSW_OMIT_DEPTH,
            V9X_HSW_OMIT_RT2, V9X_HSW_OMIT_ALLOC, V9X_HSW_OMIT_LEAD
        };
        /* From the unpadded 185: no depth buffer in this draw, so DEPTH
         * changes nothing; RT2 is 7, the allocations five push-constant and
         * four URB packets of two, LEAD 5. An odd remainder takes the
         * closing MI_NOOP. */
        static const v9x_u32 used[6] = { 186ul, 186ul, 186ul, 178ul, 168ul,
                                          180ul };
        v9x_u32 lead;
        v9x_u32 m;

        for (m = 0ul; m < 6ul; ++m) {
            v9x_intel_hsw_set_omit(masks[m]);
            v9x_intel_hsw_batch_init(&batch, dw, 512ul);
            CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul,
                                              0x2000ul, &draw, 0x01821028ul,
                                              0xc0de0041ul) == V9X_STATUS_OK);
            CHECK(batch.used == used[m]);
            CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) ==
                  V9X_STATUS_OK);
            at = batch.used - 1ul;
            if (dw[at] == 0ul) {
                --at;
            }
            CHECK(dw[at] == 0x05000000ul && dw[at - 2ul] == 0xc0de0041ul);
            /* The invalidating PIPE_CONTROL: the second, or the first when
             * LEAD went; its DW1 loses exactly the omitted cache. */
            lead = v9x_find_command(dw, batch.used, 0x7a000003ul);
            if (masks[m] != V9X_HSW_OMIT_LEAD) {
                lead = lead + 5ul +
                       v9x_find_command(dw + lead + 5ul,
                                        batch.used - lead - 5ul,
                                        0x7a000003ul);
            }
            CHECK(lead < batch.used);
            CHECK(((dw[lead + 1ul] & V9X_HSW_PC_TEXTURE_CACHE_INVALIDATE) ==
                   0ul) == (masks[m] == V9X_HSW_OMIT_TEXTURE));
            CHECK(((dw[lead + 1ul] &
                    V9X_HSW_PC_INSTRUCTION_CACHE_INVALIDATE) == 0ul) ==
                  (masks[m] == V9X_HSW_OMIT_ICACHE));
        }
        /* The init workload ignores the mask: still Phase C's 172. */
        v9x_intel_hsw_set_omit(V9X_HSW_OMIT_LEAD | V9X_HSW_OMIT_ALLOC);
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_init_workload(&batch, 0x01824000ul, 0x2000ul,
                                          0x01821010ul, 0xc0de0031ul) ==
              V9X_STATUS_OK && batch.used == 172ul);
        v9x_intel_hsw_set_omit(0ul);
    }
    draw.kernel = 0x404ul;
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul, &draw,
                                      0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * Phase E: the shaded draw's state and batch. Worked by hand: SAMPLER_STATE
 * DW3 TCX/TCY/TCZ CLAMP (2) at 8:6, 5:3, 2:0 = 92h; BLEND_STATE DW1 alpha
 * test 16, GREATER (5) at 15:13; SBE four outputs, read length 2, offset
 * 1; the VS URB entry two rows (field 1 at 24:16); PS one sampler group
 * (29:27) and three binding table entries (25:18).
 */
static void test_phase_e_shade(void)
{
    v9x_u32 dw[512];
    v9x_u32 image[V9X_HSW_SHADE_STATE_BYTES / 4ul];
    v9x_u32 rt[2];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    v9x_u32 at;
    v9x_u32 index;

    for (index = 0ul; index < V9X_HSW_SHADE_STATE_BYTES / 4ul; ++index) {
        image[index] = 0ul;
    }
    rt[0] = 0x01826000ul;
    rt[1] = 0x0182a000ul;
    CHECK(v9x_intel_hsw_shade_state(image, V9X_HSW_SHADE_STATE_BYTES / 4ul,
                                    0x01824000ul, rt, 64u, 64u, 256ul,
                                    0x80u) == V9X_STATUS_OK);
    CHECK(image[V9X_HSW_SHADE_SAMPLER / 4ul] == 0ul &&
          image[V9X_HSW_SHADE_SAMPLER / 4ul + 2ul] ==
              V9X_HSW_SHADE_BORDER_COLOR &&
          image[V9X_HSW_SHADE_SAMPLER / 4ul + 3ul] == 0x92ul);
    CHECK(image[V9X_HSW_SHADE_BLEND_ALPHA_TEST / 4ul] == 0ul &&
          image[V9X_HSW_SHADE_BLEND_ALPHA_TEST / 4ul + 1ul] == 0x0001a000ul);
    CHECK(image[V9X_HSW_SHADE_CC / 4ul + 1ul] == 0x80ul);
    CHECK(image[V9X_HSW_SHADE_TEX_SURFACE(1) / 4ul] == 0x23000000ul &&
          image[V9X_HSW_SHADE_TEX_SURFACE(1) / 4ul + 1ul] == 0x01825100ul &&
          image[V9X_HSW_SHADE_TEX_SURFACE(1) / 4ul + 2ul] == 0x00070007ul &&
          image[V9X_HSW_SHADE_TEX_SURFACE(1) / 4ul + 3ul] == 31ul);
    CHECK(image[V9X_HSW_SHADE_BINDING_TABLE(1) / 4ul] ==
              V9X_HSW_DRAW_RT_SURFACE(1) &&
          image[V9X_HSW_SHADE_BINDING_TABLE(1) / 4ul + 1ul] ==
              V9X_HSW_SHADE_TEX_SURFACE(0) &&
          image[V9X_HSW_SHADE_BINDING_TABLE(1) / 4ul + 2ul] ==
              V9X_HSW_SHADE_TEX_SURFACE(1));
    CHECK(image[V9X_HSW_DRAW_RT_SURFACE(1) / 4ul + 1ul] == 0x0182a000ul);
    /* F1a: LINEAR mag and min (1 at 19:17 and 16:14); WRAP 0; MIRROR 1 in
     * each 3-bit field; blend enable 31, SRC_ALPHA (03h) at 9:5,
     * INV_SRC_ALPHA (13h) at 4:0, ADD. */
    CHECK(image[V9X_HSW_SHADE_SAMPLER_LINEAR / 4ul] == 0x00024000ul &&
          image[V9X_HSW_SHADE_SAMPLER_LINEAR / 4ul + 3ul] == 0x92ul);
    CHECK(image[V9X_HSW_SHADE_SAMPLER_WRAP / 4ul] == 0ul &&
          image[V9X_HSW_SHADE_SAMPLER_WRAP / 4ul + 2ul] ==
              V9X_HSW_SHADE_BORDER_COLOR &&
          image[V9X_HSW_SHADE_SAMPLER_WRAP / 4ul + 3ul] == 0ul);
    CHECK(image[V9X_HSW_SHADE_SAMPLER_MIRROR / 4ul + 3ul] == 0x49ul);
    CHECK(image[V9X_HSW_SHADE_BLEND_ALPHA / 4ul] == 0x80000073ul &&
          image[V9X_HSW_SHADE_BLEND_ALPHA / 4ul + 1ul] == 0ul);
    /* Phase F2b: blending off, all four channels' write disables 27:24. */
    CHECK(image[V9X_HSW_SHADE_BLEND_NO_COLOUR / 4ul] == 0ul &&
          image[V9X_HSW_SHADE_BLEND_NO_COLOUR / 4ul + 1ul] == 0x0f000000ul);
    /* Render interface step 4: texture 1 samples with sampler 1, the next
     * 16 bytes; each sampler set holds sampler 0 twice, so the probe's
     * two-stage draws sample as they were measured. */
    {
        static const v9x_u32 sets[4] = {
            V9X_HSW_SHADE_SAMPLER, V9X_HSW_SHADE_SAMPLER_LINEAR,
            V9X_HSW_SHADE_SAMPLER_WRAP, V9X_HSW_SHADE_SAMPLER_MIRROR
        };
        v9x_u32 set;
        v9x_u32 word;

        for (set = 0ul; set < 4ul; ++set) {
            for (word = 0ul; word < 4ul; ++word) {
                CHECK(image[(sets[set] + V9X_HSW_SAMPLER_BYTES) / 4ul + word] ==
                      image[sets[set] / 4ul + word]);
            }
        }
    }
    CHECK(v9x_intel_hsw_shade_state(image, 64ul, 0x01824000ul, rt, 64u, 64u,
                                    256ul, 0x80u) ==
          V9X_STATUS_INVALID_ARGUMENT);

    draw.binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    draw.kernel = V9X_HSW_SHADE_KERNEL(0);
    draw.vertices = 0x01824000ul + V9X_HSW_SHADE_VERTICES;
    draw.width = 64u;
    draw.height = 64u;
    draw.attributes = V9X_HSW_SHADE_ATTRIBUTES;
    draw.blend = V9X_HSW_SHADE_BLEND_ALPHA_TEST;
    draw.cc = V9X_HSW_SHADE_CC;
    draw.sampler = V9X_HSW_SHADE_SAMPLER;
    draw.depth_buffer = 0ul;
    draw.depth_clear = 0ul;
    draw.depth_test = 0ul;
    draw.tl_vertices = 0u;
    draw.vertex_count = 0ul;
    draw.flat = 0u;
    draw.depth_format = 0u;
    draw.depth_pitch = 0ul;
    draw.depth_only = 0u;
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    draw.indices = 0ul;
    draw.index_count = 0ul;
    draw.strip = 0u;
    draw.cull = V9X_HSW_DRAW_CULL_NONE;
    draw.alpha_test = 0u;
    draw.depth_offset_constant = 0ul;
    draw.depth_offset_scale = 0ul;
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    draw.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul, &draw,
                                      0x01821028ul, 0xc0de0041ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78300000ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x04010040ul);
    at = v9x_find_command(dw, batch.used, 0x781f000cul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x01001010ul);
    at = v9x_find_command(dw, batch.used, 0x78200006ul);
    CHECK(at < batch.used && dw[at + 1ul] == V9X_HSW_SHADE_KERNEL(0) &&
          dw[at + 2ul] == 0x080c0000ul);
    at = v9x_find_command(dw, batch.used, 0x78240000ul);
    CHECK(at < batch.used &&
          dw[at + 1ul] == (V9X_HSW_SHADE_BLEND_ALPHA_TEST | 1ul));
    at = v9x_find_command(dw, batch.used, 0x780e0000ul);
    CHECK(at < batch.used && dw[at + 1ul] == (V9X_HSW_SHADE_CC | 1ul));
    at = v9x_find_command(dw, batch.used, 0x782f0000ul);
    CHECK(at < batch.used && dw[at + 1ul] == V9X_HSW_SHADE_SAMPLER);
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00004038ul &&
          dw[at + 3ul] == draw.vertices + 167ul);
    /* Six elements: header, position, diffuse, specular, two (u, v). */
    at = v9x_find_command(dw, batch.used, 0x7809000bul);
    CHECK(at < batch.used && dw[at + 5ul] == 0x02000008ul &&
          dw[at + 7ul] == 0x02000018ul && dw[at + 9ul] == 0x02850028ul &&
          dw[at + 10ul] == 0x11230000ul && dw[at + 11ul] == 0x02850030ul);
}

/*
 * Phase F1b: the depth draw. Worked by hand from Vol 2b: DEPTH_BUFFER DW1
 * 2D (1) at 31:29, write 28, D32_FLOAT (1) at 20:18, pitch 256 - 1; DW3
 * height - 1 at 31:18, width - 1 at 17:4; HIER_DEPTH (07h), STENCIL
 * (06h), CLEAR_PARAMS (04h) three dwords each; SF depth format 14:12;
 * position R32G32B32_FLOAT (040h); the clear's 3 vertices then the
 * scene's 9 under the LESS state.
 */
static void test_phase_f1b_depth(void)
{
    v9x_u32 dw[512];
    v9x_u32 image[V9X_HSW_SHADE_STATE_BYTES / 4ul];
    v9x_u32 rt[2];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    v9x_u32 at;
    v9x_u32 index;

    for (index = 0ul; index < V9X_HSW_SHADE_STATE_BYTES / 4ul; ++index) {
        image[index] = 0ul;
    }
    rt[0] = 0x01826000ul;
    rt[1] = 0x0182a000ul;
    CHECK(v9x_intel_hsw_shade_state(image, V9X_HSW_SHADE_STATE_BYTES / 4ul,
                                    0x01824000ul, rt, 64u, 64u, 256ul,
                                    0x80u) == V9X_STATUS_OK);
    /* DEPTH_STENCIL_STATE DW2: test 31, function 29:27, write 26. */
    CHECK(image[V9X_HSW_SHADE_DS_ALWAYS / 4ul + 2ul] == 0x84000000ul);
    CHECK(image[V9X_HSW_SHADE_DS_LESS / 4ul + 2ul] == 0x94000000ul);
    CHECK(image[V9X_HSW_SHADE_DS_LEQUAL / 4ul + 2ul] == 0xa4000000ul);

    draw.binding_table = V9X_HSW_DRAW_BINDING_TABLE(0);
    draw.kernel = V9X_HSW_DRAW_KERNEL(1);
    draw.vertices = 0x01824000ul + V9X_HSW_SHADE_VERTICES;
    draw.width = 64u;
    draw.height = 64u;
    draw.attributes = 1u;
    draw.blend = 0ul;
    draw.cc = 0ul;
    draw.sampler = 0ul;
    draw.depth_buffer = 0x0182a000ul;
    draw.depth_clear = V9X_HSW_SHADE_DS_ALWAYS;
    draw.depth_test = V9X_HSW_SHADE_DS_LESS;
    draw.tl_vertices = 0u;
    draw.vertex_count = 0ul;
    draw.flat = 0u;
    draw.depth_format = 0u;
    draw.depth_pitch = 0ul;
    draw.depth_only = 0u;
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    draw.indices = 0ul;
    draw.index_count = 0ul;
    draw.strip = 0u;
    draw.cull = V9X_HSW_DRAW_CULL_NONE;
    draw.alpha_test = 0u;
    draw.depth_offset_constant = 0ul;
    draw.depth_offset_scale = 0ul;
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    draw.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul, &draw,
                                      0x01821028ul, 0xc0de0041ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78050005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x300400fful &&
          dw[at + 2ul] == 0x0182a000ul && dw[at + 3ul] == 0x00fc03f0ul);
    /* Preceded by depth stall, depth cache flush, depth stall. */
    CHECK(at >= 15ul && dw[at - 14ul] == V9X_HSW_PC_DEPTH_STALL &&
          dw[at - 9ul] == V9X_HSW_PC_DEPTH_CACHE_FLUSH &&
          dw[at - 4ul] == V9X_HSW_PC_DEPTH_STALL);
    CHECK(dw[at + 7ul] == 0x78070001ul && dw[at + 10ul] == 0x78060001ul &&
          dw[at + 13ul] == 0x78040001ul);
    /* V9X_HSW_OMIT_DEPTH takes out those three and nothing else: 15
     * dwords, with the closing MI_NOOP's parity. */
    {
        v9x_u32 whole = batch.used;
        /* Without the closing MI_NOOP, if the batch took one. */
        v9x_u32 raw = dw[whole - 1ul] == 0ul ? whole - 1ul : whole;
        v9x_u32 depth_at;

        v9x_intel_hsw_set_omit(V9X_HSW_OMIT_DEPTH);
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul,
                                          &draw, 0x01821028ul,
                                          0xc0de0041ul) == V9X_STATUS_OK);
        v9x_intel_hsw_set_omit(0ul);
        CHECK(batch.used == ((raw - 15ul + 1ul) & ~1ul));
        depth_at = v9x_find_command(dw, batch.used, 0x78050005ul);
        CHECK(depth_at < batch.used && dw[depth_at - 4ul] !=
                                           V9X_HSW_PC_DEPTH_STALL);
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul,
                                          &draw, 0x01821028ul,
                                          0xc0de0041ul) == V9X_STATUS_OK &&
              batch.used == whole);
    }
    at = v9x_find_command(dw, batch.used, 0x78130005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00001000ul);
    at = v9x_find_command(dw, batch.used, 0x78250000ul);
    CHECK(at < batch.used && dw[at + 1ul] == (V9X_HSW_SHADE_DS_ALWAYS | 1ul));
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x0000401cul &&
          dw[at + 3ul] == draw.vertices + 12ul * 28ul - 1ul);
    at = v9x_find_command(dw, batch.used, 0x78090005ul);
    CHECK(at < batch.used && dw[at + 3ul] == 0x02400000ul &&
          dw[at + 4ul] == 0x11130000ul && dw[at + 5ul] == 0x0200000cul);
    /* Clear primitive, the LESS state, the scene. */
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    CHECK(at < batch.used && dw[at + 2ul] == 3ul && dw[at + 3ul] == 0ul);
    CHECK(dw[at + 7ul] == 0x78250000ul &&
          dw[at + 8ul] == (V9X_HSW_SHADE_DS_LESS | 1ul) &&
          dw[at + 9ul] == 0x7b000005ul && dw[at + 11ul] == 9ul &&
          dw[at + 12ul] == 3ul);
}

/*
 * Phase F2: a draw of Direct3D TL vertices. Worked by hand: position
 * R32G32B32A32_FLOAT (000h) at 0, all four stored; diffuse and specular
 * B8G8R8A8_UNORM (0C0h) at 16 and 20; tu tv R32G32_FLOAT (085h) at 24,
 * twice, (u, v, 0, 1.0); pitch 32; a 12-vertex TRILIST; flat shading sets
 * SBE DW11 bits 0 and 1.
 */
static void test_phase_f2_tl(void)
{
    v9x_u32 dw[512];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    v9x_u32 at;

    draw.binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    draw.kernel = V9X_HSW_SHADE_KERNEL(0);
    draw.vertices = 0x01812000ul;
    draw.width = 640u;
    draw.height = 480u;
    draw.attributes = V9X_HSW_SHADE_ATTRIBUTES;
    draw.blend = 0ul;
    draw.cc = 0ul;
    draw.sampler = V9X_HSW_SHADE_SAMPLER;
    draw.depth_buffer = 0ul;
    draw.depth_clear = 0ul;
    draw.depth_test = 0ul;
    draw.tl_vertices = 1u;
    draw.vertex_count = 12ul;
    draw.flat = V9X_HSW_DRAW_FLAT_DIFFUSE | V9X_HSW_DRAW_FLAT_SPECULAR;
    draw.depth_format = 0u;
    draw.depth_pitch = 0ul;
    draw.depth_only = 0u;
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    draw.indices = 0ul;
    draw.index_count = 0ul;
    draw.strip = 0u;
    draw.cull = V9X_HSW_DRAW_CULL_NONE;
    draw.alpha_test = 0u;
    draw.depth_offset_constant = 0ul;
    draw.depth_offset_scale = 0ul;
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    draw.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x7809000bul);
    CHECK(at < batch.used && dw[at + 3ul] == 0x02000000ul &&
          dw[at + 4ul] == 0x11110000ul && dw[at + 5ul] == 0x02c00010ul &&
          dw[at + 6ul] == 0x11110000ul && dw[at + 7ul] == 0x02c00014ul &&
          dw[at + 9ul] == 0x02850018ul && dw[at + 10ul] == 0x11230000ul &&
          dw[at + 11ul] == 0x02850018ul);
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00004020ul &&
          dw[at + 3ul] == 0x01812000ul + 12ul * 32ul - 1ul);
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    CHECK(at < batch.used && dw[at + 2ul] == 12ul);
    at = v9x_find_command(dw, batch.used, 0x781f000cul);
    CHECK(at < batch.used && dw[at + 11ul] == 3ul);
    /* CLIP: enable 31, ACCEPT_ALL (4) at 15:13, divide disable 9. */
    at = v9x_find_command(dw, batch.used, 0x78120002ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0ul &&
          dw[at + 2ul] == 0x80008200ul && dw[at + 3ul] == 0ul);
    /* Without a scissor the drawing rectangle is the target, inclusive:
     * (639, 479). With one it is the scissor, worked by hand: x 16..319,
     * y 8..239 gives 00080010h and 00EF013Fh; the origin stays 0. A
     * scissor outside the target, or inverted, is refused. */
    at = v9x_find_command(dw, batch.used, 0x79000002ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0ul &&
          dw[at + 2ul] == 0x01df027ful && dw[at + 3ul] == 0ul);
    draw.scissor = 1u;
    draw.scissor_x0 = 16u;
    draw.scissor_y0 = 8u;
    draw.scissor_x1 = 319u;
    draw.scissor_y1 = 239u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x79000002ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00080010ul &&
          dw[at + 2ul] == 0x00ef013ful && dw[at + 3ul] == 0ul);
    draw.scissor_x1 = 640u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.scissor_x1 = 15u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    /* Two units (render interface step 4): the vertex is 40 bytes, pitch
     * 28h with Address Modify Enable (14), and the second texture
     * coordinate attribute reads R32G32_FLOAT at 32 (02850020h); the first
     * still at 24. tl_uv1 without TL vertices is refused. */
    draw.tl_uv1 = 1u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x7809000bul);
    CHECK(at < batch.used && dw[at + 9ul] == 0x02850018ul &&
          dw[at + 11ul] == 0x02850020ul);
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00004028ul &&
          dw[at + 3ul] == 0x01812000ul + 12ul * 40ul - 1ul);
    draw.tl_vertices = 0u;
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.tl_vertices = 1u;
    draw.tl_uv1 = 0u;
    /* A count that is not whole triangles, or TL without four
     * attributes, is refused. */
    draw.vertex_count = 10ul;
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.vertex_count = 12ul;
    draw.attributes = 1u;
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.attributes = V9X_HSW_SHADE_ATTRIBUTES;
    /* The application's own format (struct v9x_hsw_fvf): a 28-byte vertex,
     * diffuse at 16, no specular, stage 0's pair at 20, nothing for stage
     * 1. Pitch 1Ch; diffuse B8G8R8A8 (0C0h) at 16; the absent specular
     * R32_FLOAT (0D8h) stored 0, 0, 0, 1.0 (22230000h); the pair R32G32
     * (085h) at 20 (02850014h); the absent pair 0, 0, 0, 1.0. 3DSTATE_SF
     * turns the viewport transform on (DW1 bit 1), and off again once the
     * format is cleared. */
    {
        struct v9x_hsw_fvf fvf;

        fvf.stride = 28u;
        fvf.elements = 0;
        fvf.element_count = 0u;
        fvf.diffuse = 16u;
        fvf.specular = V9X_HSW_FVF_ABSENT;
        fvf.tex[0] = 20u;
        fvf.tex[1] = V9X_HSW_FVF_ABSENT;
        fvf.tex_floats[0] = 2u;
        fvf.tex_floats[1] = 0u;
        fvf.object = 0u;
        fvf.wide = 0u;
        fvf.points = 0u;
        fvf.psize = V9X_HSW_FVF_ABSENT;
        fvf.sprite = 0u;
        fvf.normal = V9X_HSW_FVF_ABSENT;
        v9x_intel_hsw_fvf_source(&fvf);
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul,
                                          &draw, 0x01801020ul, 7ul) ==
              V9X_STATUS_OK);
        v9x_intel_hsw_fvf_source(0);
        CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) ==
              V9X_STATUS_OK);
        at = v9x_find_command(dw, batch.used, 0x7809000bul);
        CHECK(at < batch.used && dw[at + 3ul] == 0x02000000ul &&
              dw[at + 5ul] == 0x02c00010ul && dw[at + 6ul] == 0x11110000ul &&
              dw[at + 7ul] == 0x02d80000ul && dw[at + 8ul] == 0x22230000ul &&
              dw[at + 9ul] == 0x02850014ul && dw[at + 10ul] == 0x11230000ul &&
              dw[at + 11ul] == 0x02d80000ul &&
              dw[at + 12ul] == 0x22230000ul);
        at = v9x_find_command(dw, batch.used, 0x78080003ul);
        CHECK(at < batch.used && dw[at + 1ul] == 0x0000401cul &&
              dw[at + 3ul] == 0x01812000ul + 12ul * 28ul - 1ul);
        at = v9x_find_command(dw, batch.used, 0x78130005ul);
        CHECK(at < batch.used && (dw[at + 1ul] & 2ul) != 0ul);
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul,
                                          &draw, 0x01801020ul, 7ul) ==
              V9X_STATUS_OK);
        at = v9x_find_command(dw, batch.used, 0x78130005ul);
        CHECK(at < batch.used && (dw[at + 1ul] & 2ul) == 0ul);
        at = v9x_find_command(dw, batch.used, 0x78080003ul);
        CHECK(at < batch.used && dw[at + 1ul] == 0x00004020ul);
    }
}

/*
 * Indexed TL draws with the hardware's cull. Worked by hand from Vol 2b:
 * 3DSTATE_INDEX_BUFFER is 780A0001h with INDEX_WORD (1) at 9:8, its end
 * the last byte of a cache line; a RANDOM 3DPRIMITIVE sets bit 8 of DW1
 * beside the topology and carries the base vertex in DW6; 3DSTATE_SF
 * culls the back face (3 at DW2 30:29) with the front winding at DW1 bit
 * 0 - CCW (1) to discard clockwise triangles, CW (0) to discard
 * counter-clockwise ones.
 */
static void test_indexed_cull(void)
{
    v9x_u32 dw[512];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    v9x_u32 at;

    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_index_buffer(&batch, 0x01813000ul, 0x0181303ful) ==
          V9X_STATUS_OK);
    CHECK(batch.used == 3ul && dw[0] == 0x780a0101ul &&
          dw[1] == 0x01813000ul && dw[2] == 0x0181303ful);
    CHECK(v9x_intel_hsw_index_buffer(&batch, 0x01813000ul, 0x0181303eul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_index_buffer(&batch, 0x01813001ul, 0x0181303ful) ==
          V9X_STATUS_INVALID_ARGUMENT);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_3dprimitive_indexed(&batch, V9X_HSW_PRIM_TRISTRIP,
                                            9ul, 4ul) == V9X_STATUS_OK);
    CHECK(batch.used == 7ul && dw[0] == 0x7b000005ul &&
          dw[1] == 0x00000105ul && dw[2] == 9ul && dw[3] == 0ul &&
          dw[4] == 1ul && dw[5] == 0ul && dw[6] == 4ul);
    CHECK(v9x_intel_hsw_3dprimitive_indexed(&batch, V9X_HSW_PRIM_TRILIST,
                                            0ul, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_sf_screen_cull(&batch, 5u, V9X_HSW_DRAW_CULL_CW, 0ul,
                                       0ul) == V9X_STATUS_OK);
    CHECK(batch.used == 7ul && dw[0] == 0x78130005ul &&
          dw[1] == 0x00005000ul && dw[2] == 0x40000000ul);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_sf_screen_cull(&batch, 0u, V9X_HSW_DRAW_CULL_CCW, 0ul,
                                       0ul) == V9X_STATUS_OK);
    CHECK(dw[1] == 0ul && dw[2] == 0x60000000ul);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_sf_screen_cull(&batch, 0u, V9X_HSW_DRAW_CULL_NONE, 0ul,
                                       0ul) == V9X_STATUS_OK);
    CHECK(dw[1] == 0ul && dw[2] == 0x20000000ul);
    CHECK(dw[4] == 0ul && dw[5] == 0ul && dw[6] == 0ul);
    /* H5f2: a depth offset turns on all three enables (DW1 9:7) and puts
     * the constant and the scale in DW4 and DW5; the clamp stays 0. */
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_sf_screen_cull(&batch, 2u, V9X_HSW_DRAW_CULL_NONE,
                                       0x41800000ul, 0x3f800000ul) ==
          V9X_STATUS_OK);
    CHECK(dw[1] == 0x00002380ul && dw[4] == 0x41800000ul &&
          dw[5] == 0x3f800000ul && dw[6] == 0ul);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_sf_screen_cull(&batch, 2u, V9X_HSW_DRAW_CULL_NONE,
                                       0ul, 0x3f000000ul) == V9X_STATUS_OK);
    CHECK(dw[1] == 0x00002380ul && dw[4] == 0ul && dw[5] == 0x3f000000ul);
    CHECK(v9x_intel_hsw_sf_screen_cull(&batch, 0u, 3u, 0ul, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* A whole draw: ten vertices, 21 indices at 01813000h, a list culling
     * counter-clockwise. The index buffer ends at 0181303Fh, the line
     * holding the 42nd byte; the vertex buffer covers the ten vertices;
     * the batch passes the checker. */
    draw.binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    draw.kernel = V9X_HSW_SHADE_KERNEL(0);
    draw.vertices = 0x01812000ul;
    draw.width = 640u;
    draw.height = 480u;
    draw.attributes = V9X_HSW_SHADE_ATTRIBUTES;
    draw.blend = 0ul;
    draw.cc = 0ul;
    draw.sampler = V9X_HSW_SHADE_SAMPLER;
    draw.depth_buffer = 0ul;
    draw.depth_clear = 0ul;
    draw.depth_test = 0ul;
    draw.tl_vertices = 1u;
    draw.vertex_count = 10ul;
    draw.flat = 0u;
    draw.depth_format = 0u;
    draw.depth_pitch = 0ul;
    draw.depth_only = 0u;
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    draw.indices = 0x01813000ul;
    draw.index_count = 21ul;
    draw.strip = 0u;
    draw.cull = V9X_HSW_DRAW_CULL_CCW;
    draw.alpha_test = 0u;
    draw.depth_offset_constant = 0ul;
    draw.depth_offset_scale = 0ul;
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    draw.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x780a0101ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x01813000ul &&
          dw[at + 2ul] == 0x0181303ful);
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used && dw[at + 3ul] == 0x01812000ul + 10ul * 32ul - 1ul);
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00000104ul &&
          dw[at + 2ul] == 21ul && dw[at + 6ul] == 0ul);
    at = v9x_find_command(dw, batch.used, 0x78130005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0ul &&
          dw[at + 2ul] == 0x60000000ul);
    /* A strip may be any length of three or more; a list must be whole
     * triangles; an odd address, no TL vertices or no vertex count is
     * refused. */
    draw.strip = 1u;
    draw.index_count = 5ul;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00000105ul &&
          dw[at + 2ul] == 5ul);
    draw.strip = 0u;
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.index_count = 21ul;
    draw.indices = 0x01813001ul;
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.indices = 0x01813000ul;
    draw.vertex_count = 0ul;
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.vertex_count = 10ul;
    draw.tl_vertices = 0u;
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * Hardware T&L step 3: the vertex stage on. Every dword worked by hand from
 * docs\specifications\haswell-vertex-stage-tnl.md, section 1 and 2.
 */
static void test_vs_builders(void)
{
    v9x_u32 dw[64];
    v9x_u32 viewport[16];
    struct v9x_hsw_batch batch;
    unsigned int index;

    /* 3DSTATE_VS: kernel 1B40h; DW4 dispatch GRF 1 at 24:20, read length
     * 3 at 16:11; DW5 279 threads-1 at 31:23, statistics 10, enable 0. */
    v9x_intel_hsw_batch_init(&batch, dw, 64ul);
    CHECK(v9x_intel_hsw_vs(&batch, 0x1b40ul, 3u) == V9X_STATUS_OK);
    CHECK(batch.used == 6ul && dw[0] == 0x78100004ul && dw[1] == 0x1b40ul &&
          dw[2] == 0ul && dw[3] == 0ul && dw[4] == 0x00101800ul &&
          dw[5] == 0x8b800401ul);
    CHECK(v9x_intel_hsw_vs(&batch, 0x1b48ul, 3u) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_vs(&batch, 0x1b40ul, 0u) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_vs(&batch, 0x1b40ul, 64u) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* The dummy POINTLIST of zero vertices and zero instances, as the PRM
     * spells it, then CONSTANT_VS with buffer 3 only: two GRFs at
     * 018045A0h, buffers 0-2 zero. */
    v9x_intel_hsw_batch_init(&batch, dw, 64ul);
    CHECK(v9x_intel_hsw_constant_vs(&batch, 2u, 0x018045a0ul) ==
          V9X_STATUS_OK);
    CHECK(batch.used == 14ul);
    CHECK(dw[0] == 0x7b000005ul && dw[1] == 0x00000001ul && dw[2] == 0ul &&
          dw[3] == 0ul && dw[4] == 0ul && dw[5] == 0ul && dw[6] == 0ul);
    CHECK(dw[7] == 0x78150005ul && dw[8] == 0ul && dw[9] == 0x00020000ul &&
          dw[10] == 0ul && dw[11] == 0ul && dw[12] == 0ul &&
          dw[13] == 0x018045a0ul);
    CHECK(v9x_intel_hsw_constant_vs(&batch, 2u, 0x018045b0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_constant_vs(&batch, 0u, 0x018045a0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_constant_vs(&batch, 65u, 0x018045a0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* CLIP: enable 31, D3D 30, XY 28, Z 27, guard band 26, NORMAL, divide
     * on, provoking 2 for lists (5:4) and fans (1:0); DW3 min width 1
     * (0.125) at 27:17, max 7FFh at 16:6, force zero RTA 5. */
    v9x_intel_hsw_batch_init(&batch, dw, 64ul);
    CHECK(v9x_intel_hsw_clip_vertex(&batch, 2u) == V9X_STATUS_OK);
    CHECK(batch.used == 4ul && dw[0] == 0x78120002ul && dw[1] == 0ul &&
          dw[2] == 0xdc000022ul && dw[3] == 0x0003ffe0ul);
    CHECK(v9x_intel_hsw_clip_vertex(&batch, 3u) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* SF: as the screen form, plus viewport transform (DW1 1) and the
     * provoking vertex in DW3 30:29 and 26:25. */
    v9x_intel_hsw_batch_init(&batch, dw, 64ul);
    CHECK(v9x_intel_hsw_sf_vertex(&batch, 5u, V9X_HSW_DRAW_CULL_CW, 2u, 0ul, 0ul) ==
          V9X_STATUS_OK);
    CHECK(batch.used == 7ul && dw[0] == 0x78130005ul &&
          dw[1] == 0x00005002ul && dw[2] == 0x40000000ul &&
          dw[3] == 0x44000000ul);
    CHECK(v9x_intel_hsw_sf_vertex(&batch, 0u, V9X_HSW_DRAW_CULL_NONE, 3u, 0ul,
                                  0ul) == V9X_STATUS_INVALID_ARGUMENT);
    batch.used = 0ul;
    CHECK(v9x_intel_hsw_sf_vertex(&batch, 5u, V9X_HSW_DRAW_CULL_NONE, 0u,
                                  0x41800000ul, 0ul) == V9X_STATUS_OK);
    CHECK((dw[1] & 0x380ul) == 0x380ul && dw[4] == 0x41800000ul &&
          dw[5] == 0ul);

    /* SF_CLIP_VIEWPORT: the six matrix words in order, two zero, the
     * guard band as -x, +x, -y, +y, four zero. */
    for (index = 0u; index < 16u; ++index) {
        viewport[index] = 0xfffffffful;
    }
    CHECK(v9x_intel_hsw_sf_clip_viewport(viewport, 1ul, 2ul, 3ul, 4ul, 5ul,
                                         6ul, 0x41000000ul, 0x41100000ul) ==
          V9X_STATUS_OK);
    CHECK(viewport[0] == 1ul && viewport[1] == 2ul && viewport[2] == 3ul &&
          viewport[3] == 4ul && viewport[4] == 5ul && viewport[5] == 6ul &&
          viewport[6] == 0ul && viewport[7] == 0ul);
    CHECK(viewport[8] == 0xc1000000ul && viewport[9] == 0x41000000ul &&
          viewport[10] == 0xc1100000ul && viewport[11] == 0x41100000ul);
    CHECK(viewport[12] == 0ul && viewport[15] == 0ul);
    /* A negative or non-finite guard band is refused. */
    CHECK(v9x_intel_hsw_sf_clip_viewport(viewport, 1ul, 2ul, 3ul, 4ul, 5ul,
                                         6ul, 0xc1000000ul, 0x41100000ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_sf_clip_viewport(viewport, 1ul, 2ul, 3ul, 4ul, 5ul,
                                         6ul, 0x41000000ul, 0x7f800000ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void v9x_vs_test_draw(struct v9x_hsw_draw *draw,
                             struct v9x_hsw_vs_draw *vs)
{
    draw->binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    draw->kernel = V9X_HSW_SHADE_KERNEL(0);
    draw->vertices = 0x01812000ul;
    draw->width = 640u;
    draw->height = 480u;
    draw->attributes = V9X_HSW_SHADE_ATTRIBUTES;
    draw->blend = 0ul;
    draw->cc = 0ul;
    draw->sampler = V9X_HSW_SHADE_SAMPLER;
    draw->depth_buffer = 0ul;
    draw->depth_clear = 0ul;
    draw->depth_test = 0ul;
    draw->tl_vertices = 1u;
    draw->vertex_count = 6ul;
    draw->flat = 0u;
    draw->depth_format = 0u;
    draw->depth_pitch = 0ul;
    draw->depth_only = 0u;
    draw->scissor = 0u;
    draw->tl_uv1 = 0u;
    draw->indices = 0ul;
    draw->index_count = 0ul;
    draw->strip = 0u;
    draw->cull = V9X_HSW_DRAW_CULL_NONE;
    draw->alpha_test = 0u;
    draw->depth_offset_constant = 0ul;
    draw->depth_offset_scale = 0ul;
    draw->stencil_buffer = 0ul;
    draw->stencil_pitch = 0ul;
    draw->stencil_write = 0u;
    vs->kernel = 0x1b40ul;
    vs->constants = 0x018055a0ul;
    vs->constant_grfs = 2u;
    vs->sf_clip_viewport = 0x1540ul;
    vs->cc_viewport = 0x1580ul;
    vs->provoking = 0u;
    vs->segments = 0;
    vs->segment_count = 0u;
    vs->normals = 0ul;
    vs->binding_table = 0ul;
}

/* The first index of the n-th RANDOM primitive with a non-zero count, or
 * the batch's length when there is none. */
static v9x_u32 v9x_nth_draw(const v9x_u32 *dw, v9x_u32 used, unsigned int n)
{
    v9x_u32 at = 0ul;

    while (at + 7ul <= used) {
        if (dw[at] == 0x7b000005ul && (dw[at + 1ul] & 0x100ul) != 0ul &&
            dw[at + 2ul] != 0ul) {
            if (n == 0u) {
                return at;
            }
            --n;
        }
        ++at;
    }
    return used;
}

/* How many times DW0 occurs at a command start: each search resumes past
 * the command found (a 3D command's length is its DW0 7:0 plus 2), so the
 * walk stays on command boundaries as v9x_find_command needs. */
static unsigned int v9x_count_command(const v9x_u32 *dw, v9x_u32 used,
                                      v9x_u32 header)
{
    unsigned int count = 0u;
    v9x_u32 at = 0ul;

    while (at < used) {
        at = at + v9x_find_command(dw + at, used - at, header);
        if (at >= used) {
            break;
        }
        ++count;
        at += (header & 0xfful) + 2ul;
    }
    return count;
}

/*
 * Step 3b: one batch, three draws. The draw's own (6 indices from 0) and
 * two segments (9 from 6, 3 from 15), each with its own PS kernel,
 * binding table, sampler, blend, CC and depth state and push constants;
 * the index buffer runs to the cache line holding the 18th index.
 */
static void test_vs_segments(void)
{
    v9x_u32 dw[1024];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    struct v9x_hsw_vs_draw vs;
    struct v9x_hsw_vs_segment seg[V9X_HSW_VS_SEGMENTS_MAX + 1u];
    unsigned int i;
    v9x_u32 at;

    v9x_vs_test_draw(&draw, &vs);
    draw.indices = 0x01813000ul;
    draw.index_count = 6ul;
    draw.vertex_count = 12ul;
    for (i = 0u; i <= V9X_HSW_VS_SEGMENTS_MAX; ++i) {
        seg[i].kernel = 0x8400ul + 0x300ul * i;
        seg[i].binding_table = 0x17c0ul + 0x20ul * i;
        seg[i].sampler = 0x13000ul + 0x100ul * i;
        seg[i].blend = 0x13040ul + 0x100ul * i;
        seg[i].cc = 0x13080ul + 0x100ul * i;
        seg[i].depth_test = 0x130c0ul + 0x100ul * i;
        seg[i].constants = 0x018055e0ul + 0x40ul * i;
        seg[i].first_index = 6ul + 3ul * i;
        seg[i].index_count = 3ul;
    }
    seg[0].index_count = 9ul;
    seg[1].first_index = 15ul;
    vs.segments = seg;
    vs.segment_count = 2u;
    v9x_intel_hsw_batch_init(&batch, dw, 1024ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);

    at = v9x_nth_draw(dw, batch.used, 0u);
    CHECK(at < batch.used && dw[at + 2ul] == 6ul && dw[at + 3ul] == 0ul);
    at = v9x_nth_draw(dw, batch.used, 1u);
    CHECK(at < batch.used && dw[at + 2ul] == 9ul && dw[at + 3ul] == 6ul);
    at = v9x_nth_draw(dw, batch.used, 2u);
    CHECK(at < batch.used && dw[at + 2ul] == 3ul && dw[at + 3ul] == 15ul);
    CHECK(v9x_nth_draw(dw, batch.used, 3u) == batch.used);

    /* Three CONSTANT_VS loads, the segments' after the draw's. */
    CHECK(v9x_count_command(dw, batch.used, 0x78150005ul) == 3u);
    at = v9x_nth_draw(dw, batch.used, 0u);
    at = at + v9x_find_command(dw + at, batch.used - at, 0x78150005ul);
    CHECK(at < batch.used && dw[at + 6ul] == 0x018055e0ul);
    /* Each segment's PS kernel and binding table. */
    CHECK(v9x_count_command(dw, batch.used, 0x78200006ul) == 3u);
    at = v9x_nth_draw(dw, batch.used, 0u);
    at = at + v9x_find_command(dw + at, batch.used - at, 0x78200006ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x8400ul);
    at = v9x_nth_draw(dw, batch.used, 0u);
    at = at + v9x_find_command(dw + at, batch.used - at, 0x782a0000ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x17c0ul);
    /* The index buffer covers all 18 indices: 36 bytes, one line. */
    at = v9x_find_command(dw, batch.used, 0x780a0101ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0x0181303ful);

    /* Refused: too many, a misaligned kernel, a partial triangle, and
     * segments without an index buffer. */
    vs.segment_count = (v9x_u8)(V9X_HSW_VS_SEGMENTS_MAX + 1u);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    vs.segment_count = 2u;
    seg[1].kernel = 0x8410ul;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    seg[1].kernel = 0x8700ul;
    seg[1].index_count = 4ul;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    seg[1].index_count = 3ul;
    draw.indices = 0ul;
    draw.vertex_count = 6ul;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * The most segments, every one with state of its own, fit the 4 KB the
 * HAL builds an indexed T&L batch in (d3d_hsw.c, V9X_D3D_HSW_TNL_BATCH):
 * the draw alone is 212 dwords and each segment adds 39, 797 for 16
 * (206 and 792 since draw batches lost their first RT flush, 2026-10-28).
 */
static void test_vs_segments_fit(void)
{
    v9x_u32 dw[2048];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    struct v9x_hsw_vs_draw vs;
    struct v9x_hsw_vs_segment seg[V9X_HSW_VS_SEGMENTS_MAX];
    v9x_u32 alone;
    v9x_u32 alone_raw;
    unsigned int i;

    v9x_vs_test_draw(&draw, &vs);
    draw.indices = 0x01813000ul;
    draw.index_count = 3ul;
    draw.vertex_count = 3ul;
    for (i = 0u; i < V9X_HSW_VS_SEGMENTS_MAX; ++i) {
        seg[i].kernel = 0x8400ul + 0x300ul * i;
        seg[i].binding_table = 0x17c0ul + 0x20ul * i;
        seg[i].sampler = 0x13000ul + 0x180ul * i;
        seg[i].blend = 0x13080ul + 0x180ul * i;
        seg[i].cc = 0x130c0ul + 0x180ul * i;
        seg[i].depth_test = 0x13100ul + 0x180ul * i;
        seg[i].constants = 0x01817140ul + 0x180ul * i;
        seg[i].first_index = 3ul + 3ul * i;
        seg[i].index_count = 3ul;
    }
    v9x_intel_hsw_batch_init(&batch, dw, 2048ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_OK);
    alone = batch.used;
    alone_raw = alone - (dw[alone - 1ul] == 0ul ? 1ul : 0ul);
    CHECK(alone <= 212ul);

    vs.segments = seg;
    vs.segment_count = (v9x_u8)V9X_HSW_VS_SEGMENTS_MAX;
    v9x_intel_hsw_batch_init(&batch, dw, 2048ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    /* Compared without either batch's closing MI_NOOP, which only says
     * whether a length came out odd. */
    CHECK((batch.used - (dw[batch.used - 1ul] == 0ul ? 1ul : 0ul)) -
              alone_raw <= 39ul * V9X_HSW_VS_SEGMENTS_MAX);
    CHECK(batch.used <= 0x1000ul / 4ul);
    CHECK(v9x_nth_draw(dw, batch.used, V9X_HSW_VS_SEGMENTS_MAX) <
          batch.used);

    /* Step 4's normals add a vertex buffer and an element, seven dwords,
     * and the batch still fits. */
    vs.normals = 0x01832000ul;
    v9x_intel_hsw_batch_init(&batch, dw, 2048ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_OK);
    CHECK(batch.used - alone <= 39ul * V9X_HSW_VS_SEGMENTS_MAX + 7ul);
    CHECK(batch.used <= 0x1000ul / 4ul);
}

/*
 * Step 4: a kernel that reads a normal gets a sixth element,
 * R32G32B32_FLOAT from buffer 1 with w stored as 0, and buffer 1 is the
 * normals at 12 bytes a vertex. A misaligned normals address is refused.
 */
static void test_vs_normals(void)
{
    v9x_u32 dw[512];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    struct v9x_hsw_vs_draw vs;
    v9x_u32 at;

    v9x_vs_test_draw(&draw, &vs);
    vs.normals = 0x01832000ul;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);

    /* Six elements: DW0 length 11; the sixth's first dword is buffer 1,
     * valid, R32G32B32_FLOAT (40h), offset 0; its components SRC SRC SRC
     * and STORE_0 (2). */
    at = v9x_find_command(dw, batch.used, 0x7809000bul);
    CHECK(at < batch.used &&
          dw[at + 11ul] == ((1ul << 26) | (1ul << 25) | (0x40ul << 16)) &&
          dw[at + 12ul] == 0x11120000ul);
    /* Buffer 1: pitch 12, from the normals to the sixth vertex's end. */
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used);
    at = at + 5ul + v9x_find_command(dw + at + 5ul, batch.used - at - 5ul,
                                     0x78080003ul);
    CHECK(at < batch.used && dw[at + 1ul] == ((1ul << 26) | 0x4000ul | 12ul) &&
          dw[at + 2ul] == 0x01832000ul &&
          dw[at + 3ul] == 0x01832000ul + 6ul * 12ul - 1ul);

    vs.normals = 0x01832002ul;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * A whole draw with the vertex stage on: it passes the checker; VS is on
 * with the step 3 read length; the dummy primitive sits right before
 * CONSTANT_VS, which follows the VS push-constant allocation; CLIP clips
 * and SF transforms; the viewport pointers name the draw's state; the VF
 * writes five elements with no STORE_0 header; and the TL form of the same
 * draw is untouched by any of it.
 */
static void test_vs_workload(void)
{
    v9x_u32 dw[512];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    struct v9x_hsw_vs_draw vs;
    v9x_u32 at;
    v9x_u32 alloc;

    v9x_vs_test_draw(&draw, &vs);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);

    /* No binding table for a kernel that pulls nothing; one before
     * 3DSTATE_VS for a kernel that pulls (2026-12-22). */
    CHECK(v9x_find_command(dw, batch.used, 0x78260000ul) >= batch.used);
    {
        struct v9x_hsw_batch pulled;
        struct v9x_hsw_vs_draw pvs = vs;
        static v9x_u32 pdw[512];
        v9x_u32 bt;

        pvs.binding_table = V9X_HSW_SHADE_VS_PULL_TABLE;
        v9x_intel_hsw_batch_init(&pulled, pdw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload_vs(&pulled, 0x01804000ul,
                                             0xc000ul, &draw, &pvs,
                                             0x01801020ul, 7ul) ==
              V9X_STATUS_OK);
        CHECK(v9x_intel_hsw_3d_check(pdw, pulled.used, &check) ==
              V9X_STATUS_OK);
        bt = v9x_find_command(pdw, pulled.used, 0x78260000ul);
        CHECK(bt < pulled.used && pdw[bt + 1ul] == 0x1f40ul &&
              v9x_find_command(pdw, pulled.used, 0x78100004ul) > bt);
    }
    at = v9x_find_command(dw, batch.used, 0x78100004ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x1b40ul &&
          dw[at + 4ul] == 0x00101800ul && dw[at + 5ul] == 0x8b800401ul);

    alloc = v9x_find_command(dw, batch.used, 0x79120000ul);
    at = v9x_find_command(dw, batch.used, 0x78150005ul);
    CHECK(alloc < at && at < batch.used && at >= 7ul);
    CHECK(dw[at - 7ul] == 0x7b000005ul && dw[at - 5ul] == 0ul);
    CHECK(dw[at + 2ul] == 0x00020000ul && dw[at + 6ul] == 0x018055a0ul);

    at = v9x_find_command(dw, batch.used, 0x78120002ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0xdc000000ul);
    at = v9x_find_command(dw, batch.used, 0x78130005ul);
    CHECK(at < batch.used && (dw[at + 1ul] & 2ul) == 2ul &&
          dw[at + 3ul] == 0ul);
    at = v9x_find_command(dw, batch.used, 0x78210000ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x1540ul);
    at = v9x_find_command(dw, batch.used, 0x78230000ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x1580ul);
    /* URB_VS: four 64-byte rows (field 3), as every batch with the vertex
     * stage on has since 2026-12-19: a vertex shader's sixteen inputs. */
    at = v9x_find_command(dw, batch.used, 0x78300000ul);
    CHECK(at < batch.used && ((dw[at + 1ul] >> 16) & 0x1fful) == 3ul);
    /* Five elements, two dwords each: DW0 length 9; the first is the
     * position, every component stored from the source (STORE_SRC 1 at
     * 30:28, 26:24, 22:20, 18:16 of its second dword). */
    at = v9x_find_command(dw, batch.used, 0x78090009ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0x11110000ul);
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    CHECK(at < batch.used);

    /* The same draw through the TL entry still disables the VS and sends no
     * CONSTANT_VS. */
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01804000ul, 0xc000ul, &draw,
                                      0x01801020ul, 7ul) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78100004ul);
    CHECK(at < batch.used && dw[at + 5ul] == 0ul);
    CHECK(v9x_find_command(dw, batch.used, 0x78150005ul) >= batch.used);

    /* Refused: no vs, a misaligned kernel, constants or viewport, indices,
     * a depth clear, no TL vertices. */
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, 0, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    vs.kernel = 0x1b44ul;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    v9x_vs_test_draw(&draw, &vs);
    vs.constants = 0x018055b0ul;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    v9x_vs_test_draw(&draw, &vs);
    vs.sf_clip_viewport = 0x1560ul;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* Indexed: accepted, a RANDOM TRILIST of the six indices; a partial
     * triangle or an odd address is refused. */
    v9x_vs_test_draw(&draw, &vs);
    draw.indices = 0x01813000ul;
    draw.index_count = 6ul;
    draw.vertex_count = 4ul;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    while (at < batch.used && dw[at + 2ul] == 0ul) {
        /* Past the dummy primitive before CONSTANT_VS. */
        at = at + 7ul + v9x_find_command(dw + at + 7ul, batch.used - at - 7ul,
                                         0x7b000005ul);
    }
    CHECK(at < batch.used && dw[at + 1ul] == 0x00000104ul &&
          dw[at + 2ul] == 6ul);
    draw.index_count = 5ul;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.index_count = 6ul;
    draw.indices = 0x01813001ul;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    v9x_vs_test_draw(&draw, &vs);
    draw.depth_buffer = 0x01900000ul;
    draw.depth_clear = V9X_HSW_SHADE_DS_ALWAYS;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    v9x_vs_test_draw(&draw, &vs);
    draw.tl_vertices = 0u;
    CHECK(v9x_intel_hsw_draw_workload_vs(&batch, 0x01804000ul, 0xc000ul,
                                         &draw, &vs, 0x01801020ul, 7ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * Phase F2b: a D16 depth-only fill. Worked by hand: DEPTH_BUFFER DW1 2D
 * (1) 31:29, write 28, D16_UNORM (5) 20:18, pitch 128 - 1; SF's depth
 * format 5 at 14:12; WM, PS and SBE those of the same draw with colour,
 * the blend pointer on the write-disabled state; one 12-vertex TRILIST
 * under the depth_test state, no clear primitive.
 */
static void test_phase_f2b_depth_only(void)
{
    v9x_u32 dw[512];
    v9x_u32 colour[512];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_batch colour_batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    v9x_u32 at;
    v9x_u32 colour_at;
    v9x_u32 primitives;
    v9x_u32 index;
    v9x_u32 n;
    static const v9x_u32 same[3] = { 0x781f000cul, 0x78140001ul, 0x78200006ul };

    draw.binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    draw.kernel = V9X_HSW_SHADE_KERNEL(0);
    draw.vertices = 0x01825000ul;
    draw.width = 64u;
    draw.height = 64u;
    draw.attributes = 1u;
    draw.blend = 0ul;
    draw.cc = 0ul;
    draw.sampler = 0ul;
    draw.depth_buffer = 0x0182a000ul;
    draw.depth_clear = 0ul;
    draw.depth_test = V9X_HSW_SHADE_DS_ALWAYS;
    draw.tl_vertices = 0u;
    draw.vertex_count = 12ul;
    draw.flat = 0u;
    draw.depth_format = V9X_HSW_DEPTH_D16_UNORM;
    draw.depth_pitch = 128ul;
    draw.depth_only = 1u;
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    draw.indices = 0ul;
    draw.index_count = 0ul;
    draw.strip = 0u;
    draw.cull = V9X_HSW_DRAW_CULL_NONE;
    draw.alpha_test = 0u;
    draw.depth_offset_constant = 0ul;
    draw.depth_offset_scale = 0ul;
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    draw.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul, &draw,
                                      0x01821028ul, 9ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78050005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x3014007ful &&
          dw[at + 3ul] == 0x00fc03f0ul);
    at = v9x_find_command(dw, batch.used, 0x78130005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00005000ul);
    /* No stencil: 3DSTATE_STENCIL_BUFFER zero. */
    at = v9x_find_command(dw, batch.used, 0x78060001ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0ul && dw[at + 2ul] == 0ul);
    /* H5f4: a stencil plane of pitch 640 at 01900000h, written: the
     * enable and twice the pitch less one, the address, and the depth
     * buffer's stencil write enable (27). */
    draw.stencil_buffer = 0x01900000ul;
    draw.stencil_pitch = 640ul;
    draw.stencil_write = 1u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul, &draw,
                                      0x01821028ul, 9ul) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78060001ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x800004fful &&
          dw[at + 2ul] == 0x01900000ul);
    at = v9x_find_command(dw, batch.used, 0x78050005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x3814007ful);
    draw.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul, &draw,
                                      0x01821028ul, 9ul) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78050005ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x3014007ful);
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, 0x01824000ul, 0x2000ul, &draw,
                                      0x01821028ul, 9ul) == V9X_STATUS_OK);
    /* A zero WM and PS hung the 4570 twice (Phase F2b, runs 1 and 2): the
     * fill dispatches the colour draw's shader and masks its writes. */
    draw.depth_only = 0u;
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    v9x_intel_hsw_batch_init(&colour_batch, colour, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&colour_batch, 0x01824000ul, 0x2000ul,
                                      &draw, 0x01821028ul, 9ul) ==
          V9X_STATUS_OK);
    for (n = 0ul; n < 3ul; ++n) {
        at = v9x_find_command(dw, batch.used, same[n]);
        colour_at = v9x_find_command(colour, colour_batch.used, same[n]);
        CHECK(at < batch.used && colour_at < colour_batch.used);
        for (index = 1ul; at < batch.used && colour_at < colour_batch.used &&
                          index <= (same[n] & 0xfful) + 1ul;
             ++index) {
            CHECK(dw[at + index] == colour[colour_at + index]);
        }
    }
    at = v9x_find_command(dw, batch.used, 0x78140001ul);
    CHECK(at < batch.used && dw[at + 1ul] != 0ul);
    at = v9x_find_command(dw, batch.used, 0x78240000ul);
    CHECK(at < batch.used &&
          dw[at + 1ul] == (V9X_HSW_SHADE_BLEND_NO_COLOUR | 1ul));
    at = v9x_find_command(dw, batch.used, 0x78250000ul);
    CHECK(at < batch.used && dw[at + 1ul] == (V9X_HSW_SHADE_DS_ALWAYS | 1ul));
    primitives = 0ul;
    for (index = 0ul; index < batch.used; ++index) {
        if (dw[index] == 0x7b000005ul) {
            ++primitives;
        }
    }
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    CHECK(primitives == 1ul && at < batch.used && dw[at + 2ul] == 12ul &&
          dw[at + 3ul] == 0ul);

    /* The alpha test in BLEND_STATE needs WM DW1's Pixel Shader Kill Pixel
     * (25), as a kernel's discard does: without it the depth test and
     * write may run before the test, and a discarded pixel still writes
     * depth (Minecraft's tall grass on the HD 2500, 2026-12-04). */
    /* Haswell makes the depth test after the shader for every draw with a
     * depth buffer (v9x_hsw_wm_kill): the colour draw has one. Without
     * one, and without an alpha test, the bit stays clear. */
    colour_at = v9x_find_command(colour, colour_batch.used, 0x78140001ul);
    CHECK(colour_at < colour_batch.used &&
          (colour[colour_at + 1ul] & 0x02000000ul) != 0ul);
    {
        v9x_u32 saved_depth = draw.depth_buffer;

        draw.depth_buffer = 0ul;
        v9x_intel_hsw_batch_init(&colour_batch, colour, 512ul);
        CHECK(v9x_intel_hsw_draw_workload(&colour_batch, 0x01824000ul,
                                          0x2000ul, &draw, 0x01821028ul,
                                          9ul) == V9X_STATUS_OK);
        colour_at = v9x_find_command(colour, colour_batch.used, 0x78140001ul);
        CHECK(colour_at < colour_batch.used &&
              (colour[colour_at + 1ul] & 0x02000000ul) == 0ul);
        draw.depth_buffer = saved_depth;
    }
    draw.alpha_test = 1u;
    draw.depth_offset_constant = 0ul;
    draw.depth_offset_scale = 0ul;
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    draw.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&colour_batch, colour, 512ul);
    CHECK(v9x_intel_hsw_draw_workload(&colour_batch, 0x01824000ul, 0x2000ul,
                                      &draw, 0x01821028ul, 9ul) ==
          V9X_STATUS_OK);
    colour_at = v9x_find_command(colour, colour_batch.used, 0x78140001ul);
    CHECK(colour_at < colour_batch.used &&
          (colour[colour_at + 1ul] & 0x02000000ul) != 0ul);
}

/*
 * Ivy Bridge (Gen7), worked from Mesa genxml gen7.xml against gen75.xml
 * and from crocus's IVB-only PIPE_CONTROLs. The chip is a static in
 * hsw_3d.c, so this sets it, checks, and puts Haswell back before any
 * other test sees it.
 */
static void test_ivb_variant(void)
{
    static v9x_u32 dw[512];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    v9x_u32 surface[8];
    v9x_u32 at;
    v9x_u32 index;
    v9x_u32 forced;
    const v9x_u32 wa = 0x01801040ul;

    /* A workaround dword is required, qword-aligned. */
    CHECK(v9x_intel_hsw_3d_set_chip(V9X_HSW_3D_CHIP_IVYBRIDGE, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_3d_set_chip(V9X_HSW_3D_CHIP_IVYBRIDGE,
                                    0x01801044ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_3d_set_chip((v9x_u8)2u, wa) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_3d_set_chip(V9X_HSW_3D_CHIP_IVYBRIDGE, wa) ==
          V9X_STATUS_OK);

    /* RENDER_SURFACE_STATE DW7: no channel selects on Gen7, so 0 where
     * Haswell writes 09770000h. The rest is Haswell's. */
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_B8G8R8A8_UNORM,
                                   0x00100000ul, 64u, 32u, 256ul) ==
          V9X_STATUS_OK);
    CHECK(surface[7] == 0ul && surface[1] == 0x00100000ul &&
          surface[2] == 0x001f003ful && surface[3] == 255ul);

    /* 3DSTATE_PS DW4: 63 threads at 31:24, no sample mask, SIMD8, with the
     * attribute enable: 3F000401h, where Haswell writes 1F801401h. */
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_ps_simd8(&batch, 0x00004000ul, 1u, 0u, 1u, 4u) ==
          V9X_STATUS_OK);
    CHECK(batch.used == 8ul && dw[4] == 0x3f000401ul);

    /* Ivy Bridge GT1 (HD 2500): 48 PS threads, 47 at 31:24, 2F000401h;
     * 36 VS threads, 35 at Gen7's 31:25 with statistics and enable,
     * 46000401h, where GT2's 128 write 127 there, FE000401h. Clearing
     * GT1 gives GT2's words back. */
    v9x_intel_hsw_3d_set_gt1(1);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_ps_simd8(&batch, 0x00004000ul, 1u, 0u, 1u, 4u) ==
          V9X_STATUS_OK);
    CHECK(batch.used == 8ul && dw[4] == 0x2f000401ul);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_vs(&batch, 0x1b40ul, 3u) == V9X_STATUS_OK);
    CHECK(batch.used == 6ul && dw[5] == 0x46000401ul);
    v9x_intel_hsw_3d_set_gt1(0);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_vs(&batch, 0x1b40ul, 3u) == V9X_STATUS_OK);
    CHECK(dw[5] == 0xfe000401ul);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_ps_simd8(&batch, 0x00004000ul, 1u, 0u, 1u, 4u) ==
          V9X_STATUS_OK);
    CHECK(dw[4] == 0x3f000401ul);

    /* Every fourth PIPE_CONTROL carries CS stall: with an allowed
     * companion (RT flush) only CS stall is added; with none, stall at
     * scoreboard too. A CS stall restarts the count. */
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    for (index = 0ul; index < 4ul; ++index) {
        v9x_intel_hsw_pipe_control(&batch, V9X_HSW_PC_RT_CACHE_FLUSH, 0ul,
                                   0ul);
    }
    CHECK(dw[1] == 0x00001000ul && dw[11] == 0x00001000ul &&
          dw[16] == 0x00101000ul);
    for (index = 0ul; index < 4ul; ++index) {
        v9x_intel_hsw_pipe_control(&batch,
                                   V9X_HSW_PC_TEXTURE_CACHE_INVALIDATE, 0ul,
                                   0ul);
    }
    CHECK(dw[21] == 0x00000400ul && dw[36] == 0x00100402ul);
    v9x_intel_hsw_pipe_control(&batch, V9X_HSW_PC_CS_STALL |
                               V9X_HSW_PC_STALL_AT_SCOREBOARD, 0ul, 0ul);
    for (index = 0ul; index < 3ul; ++index) {
        v9x_intel_hsw_pipe_control(&batch, V9X_HSW_PC_RT_CACHE_FLUSH, 0ul,
                                   0ul);
    }
    CHECK(dw[56] == 0x00001000ul);

    /* The init batch: PIPELINE_SELECT, then the CS stall with its write to
     * the workaround dword (CS stall 20, post-sync write 15:14 = 1, GGTT
     * 24) and the zero-vertex point list, then Haswell's sequence with the
     * CS stall after the push constant allocation and the VS workaround
     * (depth stall 13 with the same write) before URB_VS and before VS. */
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_init_workload(&batch, 0x01824000ul, 0x2000ul,
                                      0x01821010ul, 0xc0de0031ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    CHECK(dw[0] == 0x69040000ul);
    CHECK(dw[1] == 0x7a000003ul && dw[2] == 0x01104000ul && dw[3] == wa &&
          dw[4] == 0ul);
    CHECK(dw[6] == 0x7b000005ul && dw[7] == 1ul && dw[8] == 0ul &&
          dw[10] == 1ul);
    forced = 0ul;
    for (at = 0ul; at + 2ul < batch.used; ++at) {
        if (dw[at] == 0x7a000003ul && dw[at + 1ul] == 0x01006000ul &&
            dw[at + 2ul] == wa) {
            ++forced;
        }
    }
    CHECK(forced == 2ul);
    /* Phase C's 172 dwords on Haswell; 27 more here (a PIPE_CONTROL and
     * the primitive after the select, a CS stall after the allocation, two
     * VS workarounds), less the MI_NOOP that no longer pads the end to a
     * qword; and 3 for INSTPM's Constant Buffer Address Offset Disable
     * (bit 6 with its mask bit 22), which makes push constant buffer 0's
     * pointer an address, and the MI_NOOP that pads its odd end again. */
    CHECK(batch.used == 202ul);
    forced = 0ul;
    for (at = 0ul; at + 2ul < batch.used; ++at) {
        if (dw[at] == 0x11000001ul && dw[at + 1ul] == 0x000020c0ul &&
            dw[at + 2ul] == 0x00400040ul) {
            ++forced;
        }
    }
    CHECK(forced == 1ul);

    CHECK(v9x_intel_hsw_3d_set_chip(V9X_HSW_3D_CHIP_HASWELL, 0ul) ==
          V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_surface_2d(surface, V9X_HSW_FMT_B8G8R8A8_UNORM,
                                   0x00100000ul, 64u, 32u, 256ul) ==
              V9X_STATUS_OK &&
          surface[7] == 0x09770000ul);

    /* The tuned path requests 204 PS threads on GT2. GT1 keeps 64. */
    v9x_intel_hsw_set_omit(V9X_HSW_TUNED_HASWELL);
    v9x_intel_hsw_3d_set_gt1(1);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_ps_simd8(&batch, 0x00004000ul, 1u, 0u, 1u, 4u) ==
          V9X_STATUS_OK);
    CHECK(dw[4] == 0x1f801402ul);
    v9x_intel_hsw_3d_set_gt1(0);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_ps_simd8(&batch, 0x00004000ul, 1u, 0u, 1u, 4u) ==
          V9X_STATUS_OK);
    CHECK(dw[4] == 0x65801402ul);
    v9x_intel_hsw_set_omit(0ul);

    /* Haswell GT1 (0A0E): 70 VS threads (Vol 2b 3DSTATE_VS, "[0,69]
     * DevHSW:GT1"), 69 at 31:23, 22800401h. The PS word keeps its 64
     * threads, inside GT1's 102. Clearing GT1 gives GT2's 280 back. */
    v9x_intel_hsw_3d_set_gt1(1);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_ps_simd8(&batch, 0x00004000ul, 1u, 0u, 1u, 4u) ==
          V9X_STATUS_OK);
    CHECK(dw[4] == 0x1f801401ul);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_vs(&batch, 0x1b40ul, 3u) == V9X_STATUS_OK);
    CHECK(batch.used == 6ul && dw[5] == 0x22800401ul);
    v9x_intel_hsw_3d_set_gt1(0);
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_vs(&batch, 0x1b40ul, 3u) == V9X_STATUS_OK);
    CHECK(dw[5] == 0x8b800401ul);
}

/*
 * Pixel shaders, step 5a: a draw whose kernel came from the PS 1.1
 * translator. Worked by hand from Vol 2b: CONSTANT_PS buffer 3 after the
 * dummy primitive, seven GRFs; 3DSTATE_PS with five binding entries, one
 * group of samplers, Push Constant Enable (DW4 11) and attributes from
 * GRF 4; 3DSTATE_WM with Pixel Shader Kill Pixel (DW1 25); SBE reading six
 * attributes (offset 1, length 3); the 112-byte vertex as eight elements:
 * header, position sx sy sz rhw, six four-float attributes from offset 16;
 * and, as the TL form, CLIP's screen-space state (step 5b).
 */
static void test_ps11_workload(void)
{
    v9x_u32 dw[512];
    v9x_u32 surface[8];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw draw;
    struct v9x_hsw_ps11_draw ps;
    v9x_u32 at;
    v9x_u32 n;

    draw.binding_table = 0xce0ul;
    draw.kernel = 0x400ul;
    draw.vertices = 0x01825000ul;
    draw.width = 64u;
    draw.height = 64u;
    draw.attributes = V9X_HSW_WIDE_ATTRIBUTES;
    draw.blend = 0ul;
    draw.cc = 0ul;
    draw.sampler = 0xc00ul;
    draw.depth_buffer = 0ul;
    draw.depth_clear = 0ul;
    draw.depth_test = 0ul;
    draw.tl_vertices = 0u;
    draw.vertex_count = 0ul;
    draw.flat = 0u;
    draw.depth_format = 0u;
    draw.depth_pitch = 0ul;
    draw.depth_only = 0u;
    draw.scissor = 0u;
    draw.tl_uv1 = 0u;
    draw.indices = 0ul;
    draw.index_count = 0ul;
    draw.strip = 0u;
    draw.cull = V9X_HSW_DRAW_CULL_NONE;
    draw.alpha_test = 0u;
    draw.depth_offset_constant = 0ul;
    draw.depth_offset_scale = 0ul;
    draw.stencil_buffer = 0ul;
    draw.stencil_pitch = 0ul;
    draw.stencil_write = 0u;
    ps.fetch = 0;
    ps.constants = 0x01824d20ul;
    ps.constant_grfs = 7u;
    ps.stages = 4u;
    ps.kill = 1u;
    ps.wide9 = 0u;
    ps.depth = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul,
                                           0xc0de0041ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);

    at = v9x_find_command(dw, batch.used, 0x78170005ul);
    CHECK(at < batch.used && at >= 7ul);
    CHECK(dw[at - 7ul] == 0x7b000005ul && dw[at - 5ul] == 0ul);
    CHECK(dw[at + 1ul] == 0ul && dw[at + 2ul] == 0x00070000ul &&
          dw[at + 6ul] == 0x01824d20ul);
    at = v9x_find_command(dw, batch.used, 0x78200006ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x400ul &&
          dw[at + 2ul] == 0x08140000ul && dw[at + 4ul] == 0x1f801c01ul &&
          dw[at + 5ul] == 0x00040000ul);
    at = v9x_find_command(dw, batch.used, 0x78140001ul);
    CHECK(at < batch.used && (dw[at + 1ul] & 0x22000000ul) == 0x22000000ul);
    at = v9x_find_command(dw, batch.used, 0x781f000cul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x01801810ul);
    /* Header, position, attributes: two 64-byte rows (field 1). */
    at = v9x_find_command(dw, batch.used, 0x78300000ul);
    CHECK(at < batch.used && ((dw[at + 1ul] >> 16) & 0x1fful) == 1ul);
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00004070ul &&
          dw[at + 3ul] == draw.vertices + 335ul);
    at = v9x_find_command(dw, batch.used, 0x7809000ful);
    CHECK(at < batch.used && dw[at + 3ul] == 0x02000000ul &&
          dw[at + 4ul] == 0x11110000ul);
    for (n = 0ul; n < 6ul; ++n) {
        CHECK(dw[at + 5ul + 2ul * n] == 0x02000010ul + 16ul * n &&
              dw[at + 6ul + 2ul * n] == 0x11110000ul);
    }
    at = v9x_find_command(dw, batch.used, 0x78120002ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0x80008200ul);
    at = v9x_find_command(dw, batch.used, 0x7b000005ul);
    at = at + 7ul + v9x_find_command(dw + at + 7ul, batch.used - at - 7ul,
                                     0x7b000005ul);
    CHECK(at < batch.used && dw[at + 2ul] == 3ul);

    /* No kill: the WM bit stays clear. No stages: no samplers, one entry. */
    ps.kill = 0u;
    ps.stages = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul,
                                           0xc0de0041ul) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78140001ul);
    CHECK(at < batch.used && (dw[at + 1ul] & 0x02000000ul) == 0ul);
    at = v9x_find_command(dw, batch.used, 0x78200006ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0x00040000ul);

    /* The DirectX 9 wide form (H4 of docs\plans\haswell-ps20-ps30-pixel-
     * shaders.md): sixteen samplers in four groups and seventeen binding
     * entries; SBE eleven attributes in six units; four VUE rows (field
     * 3), so HS starts at unit 4; a 192-byte stride and thirteen
     * elements, the attributes 16 bytes apart from 16. */
    draw.attributes = V9X_HSW_WIDE9_ATTRIBUTES;
    ps.wide9 = 1u;
    ps.stages = 16u;
    ps.constant_grfs = 16u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul,
                                           0xc0de0041ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78200006ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0x20440000ul);
    at = v9x_find_command(dw, batch.used, 0x781f000cul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x02c03010ul);
    at = v9x_find_command(dw, batch.used, 0x78300000ul);
    CHECK(at < batch.used && ((dw[at + 1ul] >> 16) & 0x1fful) == 3ul);
    at = v9x_find_command(dw, batch.used, 0x78310000ul);
    CHECK(at < batch.used && (dw[at + 1ul] >> 25) == 4ul);
    at = v9x_find_command(dw, batch.used, 0x78080003ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x000040c0ul &&
          dw[at + 3ul] == draw.vertices + 575ul);
    at = v9x_find_command(dw, batch.used, 0x78090019ul);
    CHECK(at < batch.used);
    for (n = 0ul; n < 11ul && at < batch.used; ++n) {
        CHECK(dw[at + 5ul + 2ul * n] == 0x02000010ul + 16ul * n &&
              dw[at + 6ul + 2ul * n] == 0x11110000ul);
    }
    /* No oDepth: the WM's computed depth mode stays off. With it, PSCDEPTH
     * ON (24:23 = 1) beside kill. */
    at = v9x_find_command(dw, batch.used, 0x78140001ul);
    CHECK(at < batch.used && (dw[at + 1ul] & 0x01800000ul) == 0ul);
    ps.depth = 1u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul,
                                           0xc0de0041ul) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78140001ul);
    CHECK(at < batch.used && (dw[at + 1ul] & 0x01800000ul) == 0x00800000ul);
    ps.depth = 0u;

    /* The application's own vertices (ps.fetch): its stride and elements,
     * the index buffer to the end of its last cache line, and a strip as
     * an indexed one; then without indices, as a fan. */
    {
        struct v9x_hsw_fetch fetch;

        memset(&fetch, 0, sizeof(fetch));
        for (n = 0ul; n < 13ul; ++n) {
            fetch.elements[n].format = V9X_HSW_FMT_R32G32_FLOAT;
            fetch.elements[n].offset = (v9x_u16)(4ul * n);
        }
        fetch.stride = 32u;
        fetch.topology = V9X_HSW_PRIM_TRISTRIP;
        ps.fetch = &fetch;
        draw.vertex_count = 10ul;
        draw.indices = 0x03c00140ul;
        draw.index_count = 33ul;
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload_ps11(
                  &batch, 0x01824000ul, 0x2000ul, &draw, &ps, 0x01821028ul,
                  0xc0de0041ul) == V9X_STATUS_OK);
        CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) ==
              V9X_STATUS_OK);
        at = v9x_find_command(dw, batch.used, 0x78080003ul);
        CHECK(at < batch.used && dw[at + 1ul] == 0x00004020ul &&
              dw[at + 3ul] == draw.vertices + 319ul);
        at = v9x_find_command(dw, batch.used, 0x78090019ul);
        CHECK(at < batch.used && dw[at + 1ul + 24ul] == 0x02850030ul);
        at = v9x_find_command(dw, batch.used, 0x780a0101ul);
        CHECK(at < batch.used && dw[at + 1ul] == 0x03c00140ul &&
              dw[at + 2ul] == 0x03c001bful);
        CHECK(at + 4ul < batch.used && dw[at + 3ul] == 0x7b000005ul &&
              dw[at + 4ul] == 0x105ul && dw[at + 5ul] == 33ul);
        /* A slot's batch holds it. */
        CHECK(batch.used * 4ul <= 0x800ul);

        draw.indices = 0ul;
        draw.index_count = 0ul;
        fetch.topology = V9X_HSW_PRIM_TRIFAN;
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload_ps11(
                  &batch, 0x01824000ul, 0x2000ul, &draw, &ps, 0x01821028ul,
                  0xc0de0041ul) == V9X_STATUS_OK);
        CHECK(v9x_find_command(dw, batch.used, 0x780a0101ul) >= batch.used);

        /* A list of ten corners, a misplaced index buffer, a stride no
         * dword copy makes, and the 1.1 form are refused. */
        fetch.topology = V9X_HSW_PRIM_TRILIST;
        CHECK(v9x_intel_hsw_draw_workload_ps11(
                  &batch, 0x01824000ul, 0x2000ul, &draw, &ps, 0x01821028ul,
                  1ul) == V9X_STATUS_INVALID_ARGUMENT);
        draw.vertex_count = 9ul;
        fetch.stride = 30u;
        CHECK(v9x_intel_hsw_draw_workload_ps11(
                  &batch, 0x01824000ul, 0x2000ul, &draw, &ps, 0x01821028ul,
                  1ul) == V9X_STATUS_INVALID_ARGUMENT);
        fetch.stride = 32u;
        draw.indices = 0x03c00142ul;
        draw.index_count = 3ul;
        CHECK(v9x_intel_hsw_draw_workload_ps11(
                  &batch, 0x01824000ul, 0x2000ul, &draw, &ps, 0x01821028ul,
                  1ul) == V9X_STATUS_INVALID_ARGUMENT);
        draw.indices = 0ul;
        draw.index_count = 0ul;
        ps.wide9 = 0u;
        CHECK(v9x_intel_hsw_draw_workload_ps11(
                  &batch, 0x01824000ul, 0x2000ul, &draw, &ps, 0x01821028ul,
                  1ul) == V9X_STATUS_INVALID_ARGUMENT);
        ps.wide9 = 1u;
        ps.fetch = 0;
        draw.vertex_count = 0ul;
    }
    /* The same under a vertex shader (2026-12-21): its own elements and
     * stride, SBE's eleven attributes in six units, the VS on. */
    {
        struct v9x_hsw_vertex_element el[2];
        struct v9x_hsw_fvf fvf;
        struct v9x_hsw_vs_draw vs;
        struct v9x_hsw_draw vd = draw;

        memset(&fvf, 0, sizeof(fvf));
        memset(&vs, 0, sizeof(vs));
        memset(el, 0, sizeof(el));
        el[0].format = V9X_HSW_FMT_R32G32B32_FLOAT;
        el[1].format = V9X_HSW_FMT_R32G32_FLOAT;
        el[1].offset = 12u;
        fvf.stride = 20u;
        fvf.object = 1u;
        fvf.wide = 1u;
        fvf.elements = el;
        fvf.element_count = 2u;
        vs.kernel = 0x8000ul;
        vs.constants = 0x01829000ul;
        vs.constant_grfs = 4u;
        vs.sf_clip_viewport = 0x1cc0ul;
        vs.cc_viewport = 0x1d00ul;
        vd.vertex_count = 4ul;
        vd.indices = 0x01826000ul;
        vd.index_count = 6ul;
        v9x_intel_hsw_fvf_source(&fvf);
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload_vs_ps(
                  &batch, 0x01824000ul, 0x2000ul, &vd, &vs, &ps,
                  0x01821028ul, 0xc0de0041ul) == V9X_STATUS_OK);
        CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) ==
              V9X_STATUS_OK);
        at = v9x_find_command(dw, batch.used, 0x781f000cul);
        CHECK(at < batch.used && dw[at + 1ul] == 0x02c03010ul);
        at = v9x_find_command(dw, batch.used, 0x78100004ul);
        CHECK(at < batch.used && dw[at + 1ul] == 0x8000ul &&
              (dw[at + 5ul] & 1ul) == 1ul);
        at = v9x_find_command(dw, batch.used, 0x78080003ul);
        CHECK(at < batch.used && (dw[at + 1ul] & 0xffful) == 20ul);
        at = v9x_find_command(dw, batch.used, 0x78090003ul);
        CHECK(at < batch.used);
        /* User clip distances: the attributes read from the unit after
         * theirs (offset 2). */
        fvf.clip = 1u;
        v9x_intel_hsw_batch_init(&batch, dw, 512ul);
        CHECK(v9x_intel_hsw_draw_workload_vs_ps(
                  &batch, 0x01824000ul, 0x2000ul, &vd, &vs, &ps,
                  0x01821028ul, 0xc0de0041ul) == V9X_STATUS_OK);
        at = v9x_find_command(dw, batch.used, 0x781f000cul);
        CHECK(at < batch.used && dw[at + 1ul] == 0x02c03020ul);
        v9x_intel_hsw_fvf_source(0);
    }
    /* More than sixteen samplers and the wrong attribute count are
     * refused. */
    ps.stages = 17u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul,
                                           0xc0de0041ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps.stages = 16u;
    draw.attributes = V9X_HSW_WIDE_ATTRIBUTES;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul,
                                           0xc0de0041ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps.wide9 = 0u;
    ps.stages = 0u;
    ps.constant_grfs = 7u;

    /* A depth buffer under depth_test alone, and a scissor, are taken. */
    draw.depth_buffer = 0x01900000ul;
    draw.depth_test = 0x1480ul;
    draw.scissor = 1u;
    draw.scissor_x0 = 4u;
    draw.scissor_y0 = 4u;
    draw.scissor_x1 = 40u;
    draw.scissor_y1 = 40u;
    v9x_intel_hsw_batch_init(&batch, dw, 512ul);
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul,
                                           0xc0de0041ul) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_3d_check(dw, batch.used, &check) == V9X_STATUS_OK);
    at = v9x_find_command(dw, batch.used, 0x78050005ul);
    CHECK(at < batch.used && dw[at + 2ul] == 0x01900000ul);
    at = v9x_find_command(dw, batch.used, 0x79000002ul);
    CHECK(at < batch.used && dw[at + 1ul] == 0x00040004ul &&
          dw[at + 2ul] == 0x00280028ul);
    /* The depth-clear form stays the TL path's. */
    draw.depth_clear = 0x1440ul;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.depth_clear = 0ul;
    draw.depth_buffer = 0ul;
    draw.depth_test = 0ul;
    draw.scissor = 0u;

    /* Refused: no ps, misaligned constants, no or too many constant GRFs,
     * more than four stages, TL vertices, the wrong attribute count. */
    ps.stages = 4u;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, 0, 0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps.constants = 0x01824d30ul;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps.constants = 0x01824d20ul;
    ps.constant_grfs = 0u;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps.constant_grfs = 65u;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps.constant_grfs = 7u;
    ps.stages = 5u;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps.stages = 4u;
    draw.tl_vertices = 1u;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    draw.tl_vertices = 0u;
    draw.attributes = V9X_HSW_SHADE_ATTRIBUTES;
    CHECK(v9x_intel_hsw_draw_workload_ps11(&batch, 0x01824000ul, 0x2000ul,
                                           &draw, &ps, 0x01821028ul, 1ul) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* A linear cube: SURFTYPE_CUBE (3) at 31:29, B8G8R8A8 (0C0h) at 26:18,
     * Surface Array Spacing LOD0 (10) so the faces follow each other
     * side rows apart, all six Cube Face Enables (5:0); 8 x 8, pitch 32. */
    CHECK(v9x_intel_hsw_surface_cube(surface, V9X_HSW_FMT_B8G8R8A8_UNORM,
                                     0x01825400ul, 8u, 32ul) ==
          V9X_STATUS_OK);
    CHECK(surface[0] == 0x6300043ful && surface[1] == 0x01825400ul &&
          surface[2] == 0x00070007ul && surface[3] == 31ul &&
          surface[7] == 0x09770000ul);
    CHECK(v9x_intel_hsw_surface_cube(surface, V9X_HSW_FMT_B8G8R8A8_UNORM,
                                     0x01825400ul, 0u, 32ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* Cubes with mips (intel_hsw_3d.h): QPitch h0 + h1 + 12 j with j 2, the
 * single-level even cube at LOD0 spacing, each face a 2D tree. */
static void test_cubetree(void)
{
    struct v9x_hsw_cubetree tree;
    v9x_u32 surface[8];

    /* One level: the side. Two levels of 2: 2 + 2 + 24. 8 with four:
     * 8 + 4 + 24. 256 with nine: 256 + 128 + 24. A 4 cube's level 1 is
     * 2 rows; a level of 1 row aligns to 2. */
    CHECK(v9x_intel_hsw_cube_qpitch(8u, 1u) == 8ul);
    CHECK(v9x_intel_hsw_cube_qpitch(2u, 2u) == 28ul);
    CHECK(v9x_intel_hsw_cube_qpitch(8u, 4u) == 36ul);
    CHECK(v9x_intel_hsw_cube_qpitch(256u, 9u) == 408ul);
    CHECK(v9x_intel_hsw_cube_qpitch(4u, 3u) == 30ul);
    /* Refused: side 1 alone, an odd side, no levels, too many. */
    CHECK(v9x_intel_hsw_cube_qpitch(1u, 1u) == 0ul);
    CHECK(v9x_intel_hsw_cube_qpitch(3u, 1u) == 0ul);
    CHECK(v9x_intel_hsw_cube_qpitch(8u, 0u) == 0ul);
    CHECK(v9x_intel_hsw_cube_qpitch(8u, 5u) == 0ul);

    /* 8, four levels, 4 bytes: the face is test_miptree's 8x8 tree at 4
     * bytes (pitch 64, 12 rows; levels at 0, 512, 528, 656); five QPitches
     * of 36 and one tree, 192 rows. */
    CHECK(v9x_intel_hsw_cubetree(8u, 4u, 4u, &tree) == V9X_STATUS_OK);
    CHECK(tree.pitch == 64ul && tree.qpitch == 36ul && tree.rows == 192ul);
    CHECK(tree.level_offset[0] == 0ul && tree.level_offset[1] == 512ul &&
          tree.level_offset[2] == 528ul && tree.level_offset[3] == 656ul);

    /* 8, one level: LOD0 spacing, 48 rows. */
    CHECK(v9x_intel_hsw_cubetree(8u, 1u, 4u, &tree) == V9X_STATUS_OK);
    CHECK(tree.pitch == 64ul && tree.qpitch == 8ul && tree.rows == 48ul);
    CHECK(v9x_intel_hsw_cubetree(1u, 1u, 4u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* FULL spacing is DW0 bit 10 clear: SURFTYPE_CUBE, B8G8R8A8, six
     * faces; MIP Count 3 in DW5. One level is surface_cube's. */
    CHECK(v9x_intel_hsw_surface_cube_mips(surface,
                                          V9X_HSW_FMT_B8G8R8A8_UNORM,
                                          0x01825400ul, 8u, 64ul, 4u) ==
          V9X_STATUS_OK);
    CHECK(surface[0] == 0x6300003ful && surface[1] == 0x01825400ul &&
          surface[2] == 0x00070007ul && surface[3] == 63ul &&
          surface[5] == 3ul);
    CHECK(v9x_intel_hsw_surface_cube_mips(surface,
                                          V9X_HSW_FMT_B8G8R8A8_UNORM,
                                          0x01825400ul, 8u, 32ul, 1u) ==
          V9X_STATUS_OK);
    CHECK(surface[0] == 0x6300043ful && surface[5] == 0ul);
    CHECK(v9x_intel_hsw_surface_cube_mips(surface,
                                          V9X_HSW_FMT_B8G8R8A8_UNORM,
                                          0x01825400ul, 8u, 64ul, 5u) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* A BC1-3 cube (intel_hsw_3d.h): each face a block tree, QPitch the
 * uncompressed rule with j 4, counted in rows of blocks. */
static void test_cubetree_bc(void)
{
    struct v9x_hsw_cubetree tree;

    /* UT2004's cube, 128 with eight levels in DXT5: a face is 32 blocks of
     * 16 bytes wide (pitch 512) and 49 rows of blocks deep (levels 3 to 7
     * run down from pixel row 160 to 196); QPitch (128 + 64 + 48) / 4;
     * five of those and a face. Level 1 starts 32 rows of blocks down,
     * level 2 sixteen blocks to its right. */
    CHECK(v9x_intel_hsw_cubetree_bc(128u, 8u, 16u, &tree) == V9X_STATUS_OK);
    CHECK(tree.pitch == 512ul && tree.qpitch == 60ul && tree.rows == 349ul);
    CHECK(tree.level_offset[0] == 0ul && tree.level_offset[1] == 16384ul &&
          tree.level_offset[2] == 16640ul);

    /* One level of 8 in DXT1: LOD0 spacing, QPitch the side in blocks. */
    CHECK(v9x_intel_hsw_cubetree_bc(8u, 1u, 8u, &tree) == V9X_STATUS_OK);
    CHECK(tree.pitch == 64ul && tree.qpitch == 2ul && tree.rows == 12ul);

    /* Refused: a side that is not whole blocks, a block size that is not
     * BC1-3's, no levels, more levels than the side has. */
    CHECK(v9x_intel_hsw_cubetree_bc(2u, 1u, 8u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_cubetree_bc(8u, 1u, 4u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_cubetree_bc(8u, 0u, 8u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_cubetree_bc(8u, 5u, 8u, &tree) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

unsigned int v9x_run_intel_hsw_3d_tests(void)
{
    failures = 0u;
    test_ps11_workload();
    test_vs_builders();
    test_vs_workload();
    test_vs_segments();
    test_vs_segments_fit();
    test_vs_normals();
    test_ivb_variant();
    test_phase_f2b_depth_only();
    test_phase_f2_tl();
    test_indexed_cull();
    test_phase_f1b_depth();
    test_phase_e_shade();
    test_phase_c_init();
    test_phase_d_draw();
    test_headers();
    test_state();
    test_miptree();
    test_voltree();
    test_miptree_bc();
    test_cubetree();
    test_cubetree_bc();
    test_batch_and_check();
    test_qword_rule();
    test_phase_b1_stream();
    test_blitter_flush_store();
    test_blits_by_depth();
    return failures;
}
