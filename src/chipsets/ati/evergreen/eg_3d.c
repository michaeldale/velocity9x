/*
 * AMD Evergreen (Cedar) 3D command streams. See include\velocity9x\eg_3d.h
 * for the contract and the records each sequence ran in.
 */
#include "velocity9x/eg_3d.h"

/* evergreen_gpu_init's registers (evergreend.h) not named in the header. */
#define EG_HDP_MISC_CNTL        0x2f4cul
#define EG_CGTS_SYS_TCC_DISABLE 0x3f90ul
#define EG_CGTS_USER_SYS_TCC    0x3f94ul
#define EG_CP_QUEUE_THRESHOLDS  0x8760ul
#define EG_CP_MEQ_THRESHOLDS    0x8764ul
#define EG_CP_PERFMON_CNTL      0x87fcul
#define EG_VGT_CACHE_INVALIDATE 0x88c4ul
#define EG_VGT_GS_VERTEX_REUSE  0x88d4ul
#define EG_VGT_NUM_INSTANCES    0x8974ul
#define EG_PA_CL_ENHANCE        0x8a14ul
#define EG_PA_SU_LINE_STIPPLE   0x8a60ul
#define EG_PA_SC_LINE_STIPPLE   0x8b10ul
#define EG_PA_SC_FORCE_EOV      0x8b24ul
#define EG_PA_SC_FIFO_SIZE      0x8bccul
#define EG_SQ_GPR_MGMT_1        0x8c04ul
#define EG_SQ_GPR_MGMT_2        0x8c08ul
#define EG_SQ_GPR_MGMT_3        0x8c0cul
#define EG_SQ_THREAD_MGMT       0x8c18ul
#define EG_SQ_THREAD_MGMT_2     0x8c1cul
#define EG_SQ_STACK_MGMT_1      0x8c20ul
#define EG_SQ_STACK_MGMT_2      0x8c24ul
#define EG_SQ_STACK_MGMT_3      0x8c28ul
#define EG_SQ_MS_FIFO_SIZES     0x8cf0ul
#define EG_SX_EXPORT_SIZES      0x900cul
#define EG_SX_DEBUG_1           0x9058ul
#define EG_SPI_CONFIG_CNTL      0x9100ul
#define EG_SPI_CONFIG_CNTL_1    0x913cul
#define EG_CGTS_TCC_DISABLE     0x9148ul
#define EG_CGTS_USER_TCC        0x914cul
#define EG_TA_CNTL_AUX          0x9508ul
#define EG_GB_ADDR_CONFIG       0x98f8ul
#define EG_GB_BACKEND_MAP       0x98fcul
#define EG_CB_PERF_CTR0_SEL_0   0x9a20ul
#define EG_SMX_SAR_CTL0         0xa008ul
#define EG_SMX_DC_CTL0          0xa020ul

/*
 * Cedar's numbers in evergreen_gpu_init (1 SE, 2 pipes, 2 SIMDs, 1
 * backend, 256 GPRs, 192 threads, 256 stack entries, 4 SX sets, export
 * sizes 128/32/96, FIFOs 40h/30h/130h), worked through evergreend.h's
 * field macros. Each was written by V9XEG3D on M-BXMFA8.
 */
#define EG_CEDAR_GB_ADDR_CONFIG 0x02010001ul /* CEDAR_GB_ADDR_CONFIG_GOLDEN */
#define EG_GRBM_CNTL_VALUE      0x000000fful /* GRBM_READ_TIMEOUT(0xff) */
#define EG_CP_QUEUE_VALUE       0x00002b16ul /* ROQ_IB1_START(16h) | ROQ_IB2_START(2Bh) */
#define EG_CP_MEQ_VALUE         0x00000030ul /* STQ_SPLIT(30h) */
/* DISABLE_CUBE_ANISO | SYNC_GRADIENT | SYNC_WALKER | SYNC_ALIGNER */
#define EG_TA_CNTL_AUX_VALUE    0x07000002ul
#define EG_ENABLE_NEW_SMX       0x00010000ul
#define EG_SMX_SETS_KEEP        0xfffffc01ul /* NUMBER_OF_SETS cleared */
#define EG_SMX_SETS_CEDAR       0x00000008ul /* NUMBER_OF_SETS(4) */
#define EG_SMX_SAR_VALUE        0x00010000ul
/* COLOR (128/4-1) | POSITION (32/4-1) << 8 | SMX (96/4-1) << 16 */
#define EG_SX_EXPORT_VALUE      0x0017071ful
/* SC_PRIM 40h | SC_HIZ_TILE 30h << 12 | SC_EARLYZ_TILE 130h << 20 */
#define EG_PA_SC_FIFO_VALUE     0x13030040ul
#define EG_SPI_CNTL_1_VALUE     0x00000004ul /* VTX_DONE_DELAY(4) */
/* CACHE_FIFO_SIZE(16) | FETCH_FIFO_HIWATER(4) | DONE_FIFO_HIWATER(E0h) |
 * ALU_UPDATE_FIFO_HIWATER(8) */
#define EG_SQ_MS_FIFO_VALUE     0x08e00410ul
/* SQ_CONFIG: the priorities and VC_ENABLE cleared (Cedar has no vertex
 * cache), EXPORT_SRC_C | VS_PRIO(1) | GS_PRIO(2) | ES_PRIO(3) set. */
#define EG_SQ_CONFIG_KEEP       0x00fffffeul
#define EG_SQ_CONFIG_SET        0xe4000002ul
/* (256 - 8) * 12/32 = 93 PS, * 6/32 = 46 VS, 4 clause temporaries; * 4/32
 * = 31 GS and ES; * 3/32 = 23 HS and LS. */
#define EG_SQ_GPR_1_VALUE       0x402e005dul
#define EG_SQ_GPR_2_VALUE       0x001f001ful
#define EG_SQ_GPR_3_VALUE       0x00170017ul
/* 96 PS threads; ((192 - 96) / 6 / 8) * 8 = 16 for each other stage. */
#define EG_SQ_THREAD_VALUE      0x10101060ul
#define EG_SQ_THREAD_2_VALUE    0x00001010ul
/* Caicos: 128 PS threads. evergreen_gpu_init gives each other stage
 * ((192 - 128) / 6 / 8) * 8 = 8; Linux 3.9's set_default_state gives it
 * 10 (evergreen_blit_kms.c, CHIP_CAICOS). */
#define EG_SQ_THREAD_CAICOS_INIT     0x08080880ul
#define EG_SQ_THREAD_2_CAICOS_INIT   0x00000808ul
#define EG_SQ_THREAD_CAICOS_DEFAULT  0x0a0a0a80ul
#define EG_SQ_THREAD_2_CAICOS_DEFAULT 0x00000a0aul

/*
 * Juniper's numbers in evergreen_gpu_init (1 SE, 4 pipes, 4 tile pipes, 10
 * SIMDs, 4 backends, 256 GPRs, 248 threads, 512 stack entries, 4 SX sets,
 * export sizes 256/64/192, FIFOs 100h/30h/130h, 2 CF instructions, a vertex
 * cache) through the same field macros.
 */
/* JUNIPER_GB_ADDR_CONFIG_GOLDEN */
#define EG_JUNIPER_GB_ADDR_CONFIG 0x02010002ul
/* r6xx_remap_render_backend for 1 << (GB_ADDR_CONFIG & 0Fh) = 4 pipes and
 * 4 of 8 backends, none disabled: RB 3, 2, 1, 0 in 4-bit fields. The
 * disable mask Linux takes from the RCU fuse straps is not read here (an
 * index write); M-BXMFA8's CC_RB_BACKEND_DISABLE reads 0. */
#define EG_JUNIPER_BACKEND_MAP    0x00003210ul
/* COLOR (256/4-1) | POSITION (64/4-1) << 8 | SMX (192/4-1) << 16 */
#define EG_SX_EXPORT_JUNIPER      0x002f0f3ful
/* SC_PRIM 100h | SC_HIZ_TILE 30h << 12 | SC_EARLYZ_TILE 130h << 20 */
#define EG_PA_SC_FIFO_JUNIPER     0x13030100ul
/* CACHE_FIFO_SIZE(16 * 2), the other fields Cedar's. */
#define EG_SQ_MS_FIFO_JUNIPER     0x08e00420ul
/* Cedar's SQ_CONFIG with VC_ENABLE kept. */
#define EG_SQ_CONFIG_SET_JUNIPER  0xe4000003ul
/* 128 PS threads; ((248 - 128) / 6 / 8) * 8 = 16 for each other stage. */
#define EG_SQ_THREAD_JUNIPER_INIT   0x10101080ul
#define EG_SQ_THREAD_2_JUNIPER_INIT 0x00001010ul
/* 512 / 6 = 85 stack entries for every stage. */
#define EG_SQ_STACK_JUNIPER       0x00550055ul
/* CACHE_INVALIDATION(VC_AND_TC) | AUTO_INVLD_EN(ES_AND_GS_AUTO) */
#define EG_VGT_CACHE_JUNIPER      0x000000c2ul
/* Linux 3.9's set_default_state for CHIP_JUNIPER: 128 PS threads, 20 for
 * every other stage. */
#define EG_SQ_THREAD_JUNIPER_DEFAULT   0x14141480ul
#define EG_SQ_THREAD_2_JUNIPER_DEFAULT 0x00001414ul

/*
 * Redwood's numbers in evergreen_gpu_init are Juniper's (1 SE, 4 pipes, 4
 * tile pipes, 256 GPRs, 248 threads, 4 SX sets, export sizes 256/64/192,
 * FIFOs 100h/30h/130h, 2 CF instructions, 8 contexts, a vertex cache,
 * golden GB_ADDR_CONFIG 02010002) except 5 SIMDs, 2 backends and 256
 * stack entries. The SIMD count is written nowhere here. Linux 3.9's
 * set_default_state for CHIP_REDWOOD is Juniper's threads with 42 stack
 * entries a stage, Cedar's EG_SQ_STACK_VALUE.
 */
/* r6xx_remap_render_backend for 4 pipes and 2 of 8 backends: the six
 * absent ones masked off (FCh), each of RB 1 and RB 0 taking 4 / 2 = 2
 * pipes, in 4-bit fields. The fuse straps are not read, as for Juniper:
 * a harvested backend on some board would be drawn to regardless. */
#define EG_REDWOOD_BACKEND_MAP    0x00001100ul
/* 256 / 6 = 42 stack entries for every stage. */
#define EG_SQ_STACK_VALUE       0x002a002aul
/* FORCE_EOV_MAX_CLK_CNT(4095) | FORCE_EOV_MAX_REZ_CNT(255) */
#define EG_PA_SC_EOV_VALUE      0x00ff0ffful
/* CACHE_INVALIDATION(TC_ONLY) | AUTO_INVLD_EN(ES_AND_GS_AUTO) */
#define EG_VGT_CACHE_VALUE      0x000000c1ul
#define EG_HDP_FLUSH_INVALIDATE 0x00000001ul
/* CLIP_VTX_REORDER_ENA | NUM_CLIP_SEQ(3) */
#define EG_PA_CL_ENHANCE_VALUE  0x00000007ul

const struct v9x_eg_reg_update
    v9x_eg_cedar_gpu_init[V9X_EG_CEDAR_GPU_INIT_COUNT] = {
    { V9X_EG_GRBM_CNTL, 0ul, EG_GRBM_CNTL_VALUE },
    { EG_GB_ADDR_CONFIG, 0ul, EG_CEDAR_GB_ADDR_CONFIG },
    { EG_GB_BACKEND_MAP, 0ul, 0ul },
    { EG_CGTS_SYS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_USER_SYS_TCC, 0ul, 0ul },
    { EG_CGTS_USER_TCC, 0ul, 0ul },
    { EG_CP_QUEUE_THRESHOLDS, 0ul, EG_CP_QUEUE_VALUE },
    { EG_CP_MEQ_THRESHOLDS, 0ul, EG_CP_MEQ_VALUE },
    { EG_TA_CNTL_AUX, 0ul, EG_TA_CNTL_AUX_VALUE },
    { EG_SX_DEBUG_1, 0xfffffffful, EG_ENABLE_NEW_SMX },
    { EG_SMX_DC_CTL0, EG_SMX_SETS_KEEP, EG_SMX_SETS_CEDAR },
    { EG_SMX_SAR_CTL0, 0ul, EG_SMX_SAR_VALUE },
    { EG_SX_EXPORT_SIZES, 0ul, EG_SX_EXPORT_VALUE },
    { EG_PA_SC_FIFO_SIZE, 0ul, EG_PA_SC_FIFO_VALUE },
    { EG_VGT_NUM_INSTANCES, 0ul, 1ul },
    { EG_SPI_CONFIG_CNTL, 0ul, 0ul },
    { EG_SPI_CONFIG_CNTL_1, 0ul, EG_SPI_CNTL_1_VALUE },
    { EG_CP_PERFMON_CNTL, 0ul, 0ul },
    { EG_SQ_MS_FIFO_SIZES, 0ul, EG_SQ_MS_FIFO_VALUE },
    { V9X_EG_SQ_CONFIG, EG_SQ_CONFIG_KEEP, EG_SQ_CONFIG_SET },
    { EG_SQ_GPR_MGMT_1, 0ul, EG_SQ_GPR_1_VALUE },
    { EG_SQ_GPR_MGMT_2, 0ul, EG_SQ_GPR_2_VALUE },
    { EG_SQ_GPR_MGMT_3, 0ul, EG_SQ_GPR_3_VALUE },
    { EG_SQ_THREAD_MGMT, 0ul, EG_SQ_THREAD_VALUE },
    { EG_SQ_THREAD_MGMT_2, 0ul, EG_SQ_THREAD_2_VALUE },
    { EG_SQ_STACK_MGMT_1, 0ul, EG_SQ_STACK_VALUE },
    { EG_SQ_STACK_MGMT_2, 0ul, EG_SQ_STACK_VALUE },
    { EG_SQ_STACK_MGMT_3, 0ul, EG_SQ_STACK_VALUE },
    { V9X_EG_SQ_DYN_GPR_FLUSH, 0ul, 0ul },
    { EG_PA_SC_FORCE_EOV, 0ul, EG_PA_SC_EOV_VALUE },
    { EG_VGT_CACHE_INVALIDATE, 0ul, EG_VGT_CACHE_VALUE },
    { EG_VGT_GS_VERTEX_REUSE, 0ul, 16ul },
    { EG_PA_SU_LINE_STIPPLE, 0ul, 0ul },
    { EG_PA_SC_LINE_STIPPLE, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x00ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x04ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x08ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x0cul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x10ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x14ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x18ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x1cul, 0ul, 0ul },
    { EG_HDP_MISC_CNTL, 0xfffffffful, EG_HDP_FLUSH_INVALIDATE },
    { EG_PA_CL_ENHANCE, 0ul, EG_PA_CL_ENHANCE_VALUE }
};

/*
 * Caicos's numbers in evergreen_gpu_init are Cedar's (1 SE, 2 pipes, 2
 * SIMDs, 1 backend, 256 GPRs, 192 threads, 256 stack entries, the same
 * SX and FIFO sizes, no vertex cache, golden GB_ADDR_CONFIG 02010001), but
 * Linux writes SMX_SAR_CTL0 only up to SUMO2 and gives Caicos 128 PS
 * threads. Cedar's table otherwise, in its order.
 */
const struct v9x_eg_reg_update
    v9x_eg_caicos_gpu_init[V9X_EG_CAICOS_GPU_INIT_COUNT] = {
    { V9X_EG_GRBM_CNTL, 0ul, EG_GRBM_CNTL_VALUE },
    { EG_GB_ADDR_CONFIG, 0ul, EG_CEDAR_GB_ADDR_CONFIG },
    { EG_GB_BACKEND_MAP, 0ul, 0ul },
    { EG_CGTS_SYS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_USER_SYS_TCC, 0ul, 0ul },
    { EG_CGTS_USER_TCC, 0ul, 0ul },
    { EG_CP_QUEUE_THRESHOLDS, 0ul, EG_CP_QUEUE_VALUE },
    { EG_CP_MEQ_THRESHOLDS, 0ul, EG_CP_MEQ_VALUE },
    { EG_TA_CNTL_AUX, 0ul, EG_TA_CNTL_AUX_VALUE },
    { EG_SX_DEBUG_1, 0xfffffffful, EG_ENABLE_NEW_SMX },
    { EG_SMX_DC_CTL0, EG_SMX_SETS_KEEP, EG_SMX_SETS_CEDAR },
    { EG_SX_EXPORT_SIZES, 0ul, EG_SX_EXPORT_VALUE },
    { EG_PA_SC_FIFO_SIZE, 0ul, EG_PA_SC_FIFO_VALUE },
    { EG_VGT_NUM_INSTANCES, 0ul, 1ul },
    { EG_SPI_CONFIG_CNTL, 0ul, 0ul },
    { EG_SPI_CONFIG_CNTL_1, 0ul, EG_SPI_CNTL_1_VALUE },
    { EG_CP_PERFMON_CNTL, 0ul, 0ul },
    { EG_SQ_MS_FIFO_SIZES, 0ul, EG_SQ_MS_FIFO_VALUE },
    { V9X_EG_SQ_CONFIG, EG_SQ_CONFIG_KEEP, EG_SQ_CONFIG_SET },
    { EG_SQ_GPR_MGMT_1, 0ul, EG_SQ_GPR_1_VALUE },
    { EG_SQ_GPR_MGMT_2, 0ul, EG_SQ_GPR_2_VALUE },
    { EG_SQ_GPR_MGMT_3, 0ul, EG_SQ_GPR_3_VALUE },
    { EG_SQ_THREAD_MGMT, 0ul, EG_SQ_THREAD_CAICOS_INIT },
    { EG_SQ_THREAD_MGMT_2, 0ul, EG_SQ_THREAD_2_CAICOS_INIT },
    { EG_SQ_STACK_MGMT_1, 0ul, EG_SQ_STACK_VALUE },
    { EG_SQ_STACK_MGMT_2, 0ul, EG_SQ_STACK_VALUE },
    { EG_SQ_STACK_MGMT_3, 0ul, EG_SQ_STACK_VALUE },
    { V9X_EG_SQ_DYN_GPR_FLUSH, 0ul, 0ul },
    { EG_PA_SC_FORCE_EOV, 0ul, EG_PA_SC_EOV_VALUE },
    { EG_VGT_CACHE_INVALIDATE, 0ul, EG_VGT_CACHE_VALUE },
    { EG_VGT_GS_VERTEX_REUSE, 0ul, 16ul },
    { EG_PA_SU_LINE_STIPPLE, 0ul, 0ul },
    { EG_PA_SC_LINE_STIPPLE, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x00ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x04ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x08ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x0cul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x10ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x14ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x18ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x1cul, 0ul, 0ul },
    { EG_HDP_MISC_CNTL, 0xfffffffful, EG_HDP_FLUSH_INVALIDATE },
    { EG_PA_CL_ENHANCE, 0ul, EG_PA_CL_ENHANCE_VALUE }
};

/* Juniper's: Cedar's table, entry for entry, with Juniper's numbers. */
const struct v9x_eg_reg_update
    v9x_eg_juniper_gpu_init[V9X_EG_JUNIPER_GPU_INIT_COUNT] = {
    { V9X_EG_GRBM_CNTL, 0ul, EG_GRBM_CNTL_VALUE },
    { EG_GB_ADDR_CONFIG, 0ul, EG_JUNIPER_GB_ADDR_CONFIG },
    { EG_GB_BACKEND_MAP, 0ul, EG_JUNIPER_BACKEND_MAP },
    { EG_CGTS_SYS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_USER_SYS_TCC, 0ul, 0ul },
    { EG_CGTS_USER_TCC, 0ul, 0ul },
    { EG_CP_QUEUE_THRESHOLDS, 0ul, EG_CP_QUEUE_VALUE },
    { EG_CP_MEQ_THRESHOLDS, 0ul, EG_CP_MEQ_VALUE },
    { EG_TA_CNTL_AUX, 0ul, EG_TA_CNTL_AUX_VALUE },
    { EG_SX_DEBUG_1, 0xfffffffful, EG_ENABLE_NEW_SMX },
    { EG_SMX_DC_CTL0, EG_SMX_SETS_KEEP, EG_SMX_SETS_CEDAR },
    { EG_SMX_SAR_CTL0, 0ul, EG_SMX_SAR_VALUE },
    { EG_SX_EXPORT_SIZES, 0ul, EG_SX_EXPORT_JUNIPER },
    { EG_PA_SC_FIFO_SIZE, 0ul, EG_PA_SC_FIFO_JUNIPER },
    { EG_VGT_NUM_INSTANCES, 0ul, 1ul },
    { EG_SPI_CONFIG_CNTL, 0ul, 0ul },
    { EG_SPI_CONFIG_CNTL_1, 0ul, EG_SPI_CNTL_1_VALUE },
    { EG_CP_PERFMON_CNTL, 0ul, 0ul },
    { EG_SQ_MS_FIFO_SIZES, 0ul, EG_SQ_MS_FIFO_JUNIPER },
    { V9X_EG_SQ_CONFIG, EG_SQ_CONFIG_KEEP, EG_SQ_CONFIG_SET_JUNIPER },
    { EG_SQ_GPR_MGMT_1, 0ul, EG_SQ_GPR_1_VALUE },
    { EG_SQ_GPR_MGMT_2, 0ul, EG_SQ_GPR_2_VALUE },
    { EG_SQ_GPR_MGMT_3, 0ul, EG_SQ_GPR_3_VALUE },
    { EG_SQ_THREAD_MGMT, 0ul, EG_SQ_THREAD_JUNIPER_INIT },
    { EG_SQ_THREAD_MGMT_2, 0ul, EG_SQ_THREAD_2_JUNIPER_INIT },
    { EG_SQ_STACK_MGMT_1, 0ul, EG_SQ_STACK_JUNIPER },
    { EG_SQ_STACK_MGMT_2, 0ul, EG_SQ_STACK_JUNIPER },
    { EG_SQ_STACK_MGMT_3, 0ul, EG_SQ_STACK_JUNIPER },
    { V9X_EG_SQ_DYN_GPR_FLUSH, 0ul, 0ul },
    { EG_PA_SC_FORCE_EOV, 0ul, EG_PA_SC_EOV_VALUE },
    { EG_VGT_CACHE_INVALIDATE, 0ul, EG_VGT_CACHE_JUNIPER },
    { EG_VGT_GS_VERTEX_REUSE, 0ul, 16ul },
    { EG_PA_SU_LINE_STIPPLE, 0ul, 0ul },
    { EG_PA_SC_LINE_STIPPLE, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x00ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x04ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x08ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x0cul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x10ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x14ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x18ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x1cul, 0ul, 0ul },
    { EG_HDP_MISC_CNTL, 0xfffffffful, EG_HDP_FLUSH_INVALIDATE },
    { EG_PA_CL_ENHANCE, 0ul, EG_PA_CL_ENHANCE_VALUE }
};

/* Redwood's: Juniper's table, entry for entry, with Redwood's backend map
 * and stack entries. */
const struct v9x_eg_reg_update
    v9x_eg_redwood_gpu_init[V9X_EG_REDWOOD_GPU_INIT_COUNT] = {
    { V9X_EG_GRBM_CNTL, 0ul, EG_GRBM_CNTL_VALUE },
    { EG_GB_ADDR_CONFIG, 0ul, EG_JUNIPER_GB_ADDR_CONFIG },
    { EG_GB_BACKEND_MAP, 0ul, EG_REDWOOD_BACKEND_MAP },
    { EG_CGTS_SYS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_USER_SYS_TCC, 0ul, 0ul },
    { EG_CGTS_USER_TCC, 0ul, 0ul },
    { EG_CP_QUEUE_THRESHOLDS, 0ul, EG_CP_QUEUE_VALUE },
    { EG_CP_MEQ_THRESHOLDS, 0ul, EG_CP_MEQ_VALUE },
    { EG_TA_CNTL_AUX, 0ul, EG_TA_CNTL_AUX_VALUE },
    { EG_SX_DEBUG_1, 0xfffffffful, EG_ENABLE_NEW_SMX },
    { EG_SMX_DC_CTL0, EG_SMX_SETS_KEEP, EG_SMX_SETS_CEDAR },
    { EG_SMX_SAR_CTL0, 0ul, EG_SMX_SAR_VALUE },
    { EG_SX_EXPORT_SIZES, 0ul, EG_SX_EXPORT_JUNIPER },
    { EG_PA_SC_FIFO_SIZE, 0ul, EG_PA_SC_FIFO_JUNIPER },
    { EG_VGT_NUM_INSTANCES, 0ul, 1ul },
    { EG_SPI_CONFIG_CNTL, 0ul, 0ul },
    { EG_SPI_CONFIG_CNTL_1, 0ul, EG_SPI_CNTL_1_VALUE },
    { EG_CP_PERFMON_CNTL, 0ul, 0ul },
    { EG_SQ_MS_FIFO_SIZES, 0ul, EG_SQ_MS_FIFO_JUNIPER },
    { V9X_EG_SQ_CONFIG, EG_SQ_CONFIG_KEEP, EG_SQ_CONFIG_SET_JUNIPER },
    { EG_SQ_GPR_MGMT_1, 0ul, EG_SQ_GPR_1_VALUE },
    { EG_SQ_GPR_MGMT_2, 0ul, EG_SQ_GPR_2_VALUE },
    { EG_SQ_GPR_MGMT_3, 0ul, EG_SQ_GPR_3_VALUE },
    { EG_SQ_THREAD_MGMT, 0ul, EG_SQ_THREAD_JUNIPER_INIT },
    { EG_SQ_THREAD_MGMT_2, 0ul, EG_SQ_THREAD_2_JUNIPER_INIT },
    { EG_SQ_STACK_MGMT_1, 0ul, EG_SQ_STACK_VALUE },
    { EG_SQ_STACK_MGMT_2, 0ul, EG_SQ_STACK_VALUE },
    { EG_SQ_STACK_MGMT_3, 0ul, EG_SQ_STACK_VALUE },
    { V9X_EG_SQ_DYN_GPR_FLUSH, 0ul, 0ul },
    { EG_PA_SC_FORCE_EOV, 0ul, EG_PA_SC_EOV_VALUE },
    { EG_VGT_CACHE_INVALIDATE, 0ul, EG_VGT_CACHE_JUNIPER },
    { EG_VGT_GS_VERTEX_REUSE, 0ul, 16ul },
    { EG_PA_SU_LINE_STIPPLE, 0ul, 0ul },
    { EG_PA_SC_LINE_STIPPLE, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x00ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x04ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x08ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x0cul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x10ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x14ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x18ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x1cul, 0ul, 0ul },
    { EG_HDP_MISC_CNTL, 0xfffffffful, EG_HDP_FLUSH_INVALIDATE },
    { EG_PA_CL_ENHANCE, 0ul, EG_PA_CL_ENHANCE_VALUE }
};

/*
 * Turks's: Redwood's table, entry for entry, without SMX_SAR_CTL0.
 * evergreen_gpu_init's CHIP_TURKS case is CHIP_REDWOOD's (1 SE, 4 pipes, 4
 * tile pipes, 2 backends, 256 GPRs, 248 threads, 256 stack entries, export
 * sizes 256/64/192, FIFOs 100h/30h/130h, 2 CF instructions, 8 contexts,
 * golden GB_ADDR_CONFIG 02010002) but for 6 SIMDs, which nothing here
 * writes. Turks is not in the no-vertex-cache list, so VC_ENABLE and
 * VC_AND_TC; not in the 96-PS-thread list, so Juniper's 128 / 16 split.
 * The backend map is Redwood's arithmetic: 4 pipes, 2 of 8 backends. On
 * BTC Linux takes the disabled backends from CC_RB_BACKEND_DISABLE rather
 * than the RCU fuse straps; neither is read here, as for every Evergreen
 * row. Not yet run on a card.
 */
const struct v9x_eg_reg_update
    v9x_eg_turks_gpu_init[V9X_EG_TURKS_GPU_INIT_COUNT] = {
    { V9X_EG_GRBM_CNTL, 0ul, EG_GRBM_CNTL_VALUE },
    { EG_GB_ADDR_CONFIG, 0ul, EG_JUNIPER_GB_ADDR_CONFIG },
    { EG_GB_BACKEND_MAP, 0ul, EG_REDWOOD_BACKEND_MAP },
    { EG_CGTS_SYS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_TCC_DISABLE, 0ul, 0ul },
    { EG_CGTS_USER_SYS_TCC, 0ul, 0ul },
    { EG_CGTS_USER_TCC, 0ul, 0ul },
    { EG_CP_QUEUE_THRESHOLDS, 0ul, EG_CP_QUEUE_VALUE },
    { EG_CP_MEQ_THRESHOLDS, 0ul, EG_CP_MEQ_VALUE },
    { EG_TA_CNTL_AUX, 0ul, EG_TA_CNTL_AUX_VALUE },
    { EG_SX_DEBUG_1, 0xfffffffful, EG_ENABLE_NEW_SMX },
    { EG_SMX_DC_CTL0, EG_SMX_SETS_KEEP, EG_SMX_SETS_CEDAR },
    { EG_SX_EXPORT_SIZES, 0ul, EG_SX_EXPORT_JUNIPER },
    { EG_PA_SC_FIFO_SIZE, 0ul, EG_PA_SC_FIFO_JUNIPER },
    { EG_VGT_NUM_INSTANCES, 0ul, 1ul },
    { EG_SPI_CONFIG_CNTL, 0ul, 0ul },
    { EG_SPI_CONFIG_CNTL_1, 0ul, EG_SPI_CNTL_1_VALUE },
    { EG_CP_PERFMON_CNTL, 0ul, 0ul },
    { EG_SQ_MS_FIFO_SIZES, 0ul, EG_SQ_MS_FIFO_JUNIPER },
    { V9X_EG_SQ_CONFIG, EG_SQ_CONFIG_KEEP, EG_SQ_CONFIG_SET_JUNIPER },
    { EG_SQ_GPR_MGMT_1, 0ul, EG_SQ_GPR_1_VALUE },
    { EG_SQ_GPR_MGMT_2, 0ul, EG_SQ_GPR_2_VALUE },
    { EG_SQ_GPR_MGMT_3, 0ul, EG_SQ_GPR_3_VALUE },
    { EG_SQ_THREAD_MGMT, 0ul, EG_SQ_THREAD_JUNIPER_INIT },
    { EG_SQ_THREAD_MGMT_2, 0ul, EG_SQ_THREAD_2_JUNIPER_INIT },
    { EG_SQ_STACK_MGMT_1, 0ul, EG_SQ_STACK_VALUE },
    { EG_SQ_STACK_MGMT_2, 0ul, EG_SQ_STACK_VALUE },
    { EG_SQ_STACK_MGMT_3, 0ul, EG_SQ_STACK_VALUE },
    { V9X_EG_SQ_DYN_GPR_FLUSH, 0ul, 0ul },
    { EG_PA_SC_FORCE_EOV, 0ul, EG_PA_SC_EOV_VALUE },
    { EG_VGT_CACHE_INVALIDATE, 0ul, EG_VGT_CACHE_JUNIPER },
    { EG_VGT_GS_VERTEX_REUSE, 0ul, 16ul },
    { EG_PA_SU_LINE_STIPPLE, 0ul, 0ul },
    { EG_PA_SC_LINE_STIPPLE, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x00ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x04ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x08ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x0cul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x10ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x14ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x18ul, 0ul, 0ul },
    { EG_CB_PERF_CTR0_SEL_0 + 0x1cul, 0ul, 0ul },
    { EG_HDP_MISC_CNTL, 0xfffffffful, EG_HDP_FLUSH_INVALIDATE },
    { EG_PA_CL_ENHANCE, 0ul, EG_PA_CL_ENHANCE_VALUE }
};

/* A 256-byte-aligned GPU address field: the 40-bit address shifted right by
 * 8, bits 39:32 landing in 31:24 (evergreen_cs.c reads every such base as
 * value << 8). */
#define EG_ADDRESS_HIGH_MASK  0xfful
#define EG_ADDRESS_HIGH_SHIFT 24
static v9x_u32 v9x_eg_3d_base256(v9x_u32 high, v9x_u32 low)
{
    return ((high & EG_ADDRESS_HIGH_MASK) << EG_ADDRESS_HIGH_SHIFT) |
           (low >> 8);
}

/*
 * evergreen_blit_shaders.c (Linux v3.9; Copyright 2010 Advanced Micro
 * Devices, Inc.; MIT licence, reproduced in that file): Evergreen's
 * default context state, little-endian, as V9XEG3D sends it. The notice
 * in full is in packaging\win98se\NOTICES.TXT.
 */
static const v9x_u32 v9x_eg_default_context[] = {
    0xc0016900ul, 0x0000023bul, 0x00000000ul,
    0xc0066900ul, 0x00000240ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul,
    0xc0046900ul, 0x00000247ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul,
    0xc0026900ul, 0x00000010ul, 0x00000000ul, 0x00000000ul,
    0xc0016900ul, 0x00000200ul, 0x00000000ul,
    0xc0066900ul, 0x00000000ul, 0x00000060ul, 0x00000000ul, 0x00000000ul,
    0x0000002aul, 0x00000000ul, 0x00000000ul,
    0xc0026900ul, 0x0000000aul, 0x00000000ul, 0x00000000ul,
    0xc0016900ul, 0x000002dcul, 0x0000aa00ul,
    0xc0016900ul, 0x00000080ul, 0x00000000ul,
    0xc00d6900ul, 0x00000083ul, 0x0000fffful, 0x00000000ul, 0x20002000ul,
    0x00000000ul, 0x20002000ul, 0x00000000ul, 0x20002000ul, 0x00000000ul,
    0x20002000ul, 0xaaaaaaaaul, 0x00000000ul, 0x0000000ful, 0x0000000ful,
    0xc0226900ul, 0x00000094ul,
    0x80000000ul, 0x20002000ul, 0x80000000ul, 0x20002000ul,
    0x80000000ul, 0x20002000ul, 0x80000000ul, 0x20002000ul,
    0x80000000ul, 0x20002000ul, 0x80000000ul, 0x20002000ul,
    0x80000000ul, 0x20002000ul, 0x80000000ul, 0x20002000ul,
    0x80000000ul, 0x20002000ul, 0x80000000ul, 0x20002000ul,
    0x80000000ul, 0x20002000ul, 0x80000000ul, 0x20002000ul,
    0x80000000ul, 0x20002000ul, 0x80000000ul, 0x20002000ul,
    0x80000000ul, 0x20002000ul, 0x80000000ul, 0x20002000ul,
    0x00000000ul, 0x3f800000ul,
    0xc0016900ul, 0x000000d4ul, 0x00000000ul,
    0xc0026900ul, 0x00000292ul, 0x00000000ul, 0x00000000ul,
    0xc0106900ul, 0x00000300ul, 0x00000000ul, 0x00000000ul, 0x00000005ul,
    0x3f800000ul, 0x3f800000ul, 0x3f800000ul, 0x3f800000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0xfffffffful,
    0xc00d6900ul, 0x00000202ul, 0x00cc0010ul, 0x00000210ul, 0x00010000ul,
    0x00000004ul, 0x00000100ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0xc0066900ul, 0x000002deul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul,
    0xc0016900ul, 0x00000229ul, 0x00000000ul,
    0xc0016900ul, 0x0000022aul, 0x00000000ul,
    0xc0096900ul, 0x00000100ul, 0x00fffffful, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul,
    0xc0026900ul, 0x000002a8ul, 0x00000000ul, 0x00000000ul,
    0xc0026900ul, 0x000002adul, 0x00000000ul, 0x00000000ul,
    0xc0116900ul, 0x00000280ul, 0x00000000ul, 0x00000000ul, 0x00000008ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul, 0x00000000ul,
    0xc0016900ul, 0x000002a1ul, 0x00000000ul,
    0xc0016900ul, 0x000002a5ul, 0x00000000ul,
    0xc0016900ul, 0x000002d5ul, 0x00000000ul,
    0xc0026900ul, 0x000002e5ul, 0x00000000ul, 0x00000000ul,
    0xc0016900ul, 0x000001e0ul, 0x00000000ul,
    0xc0016900ul, 0x000001b1ul, 0x00000000ul,
    0xc0016900ul, 0x00000187ul, 0x00000000ul,
    0xc0016900ul, 0x00000191ul, 0x00000100ul,
    0xc00b6900ul, 0x000001b3ul, 0x20000001ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00100000ul, 0x00000000ul, 0x00000000ul,
    0x00000000ul, 0x00000000ul, 0x00000000ul,
    0xc0026900ul, 0x00000316ul, 0x0000000eul, 0x00000010ul
};
#define EG_DEFAULT_CONTEXT_DWORDS \
    (sizeof(v9x_eg_default_context) / sizeof(v9x_eg_default_context[0]))

/* Context registers a batch writes (evergreend.h). */
#define EG_PA_SC_SCREEN_SCISSOR_TL  0x28030ul
#define EG_DB_Z_INFO                0x28040ul
#define EG_PA_SC_WINDOW_SCISSOR_TL  0x28204ul
#define EG_PA_SC_GENERIC_SCISSOR_TL 0x28240ul
#define EG_SX_ALPHA_TEST_CONTROL    0x28410ul
#define EG_CB_BLEND_RED             0x28414ul
#define EG_DB_STENCILREFMASK        0x28430ul
#define EG_PA_SU_SC_MODE_CNTL       0x28814ul
#define EG_PA_SU_POLY_OFFSET_DB_FMT_CNTL 0x28b78ul
#define EG_SPI_PS_IN_CONTROL_1      0x286d0ul
#define EG_SPI_INPUT_Z              0x286d8ul
/* PA_SU_SC_MODE_CNTL: the default state's FACE (bit 2), a clockwise
 * triangle the front one, as Direct3D has it; then the offset on front and
 * back faces (bits 11 and 12). */
#define EG_SC_MODE_POLY_OFFSET      0x00001804ul
/* SPI_PS_IN_CONTROL_0's POSITION_ENA and POSITION_ADDR, _1's
 * FRONT_FACE_ENA and FRONT_FACE_ADDR, SPI_INPUT_Z's PROVIDE_Z_TO_SPI. */
#define EG_SPI_POSITION_ENA         0x00000100ul
#define EG_SPI_POSITION_ADDR_SHIFT  10
#define EG_SPI_FRONT_FACE_ENA       0x00000100ul
#define EG_SPI_FRONT_FACE_ADDR_SHIFT 12
#define EG_SPI_PROVIDE_Z            1ul
#define EG_SPI_LOADED_REGISTERS     32ul    /* ..._ADDR is five bits */
#define EG_PGM_STACK_SHIFT          8
/* SQ_LOOP_CONST_0, the pixel shader's first: 4095 turns, from 0 by 1, as
 * Mesa's evergreen_init_atom_start_cs. LOOP_START_DX10 is given no constant
 * and is said to need none, but with this never written every loop on the HD
 * 5450 ran no turns (docs\decisions\2026-12-29-terascale-ps30.md). */
#define EG_SQ_LOOP_CONST_PS         0ul
#define EG_SQ_LOOP_CONST_VALUE      0x01000ffful
/* TD_PS_SAMPLER0_BORDER_INDEX, then its red, green, blue and alpha: the
 * colour of the sampler the index names. */
#define EG_TD_PS_BORDER_INDEX       0xa400ul
#define EG_P3_EVENT_WRITE           0x46ul
#define EG_EVENT_PS_PARTIAL_FLUSH   0x00000410ul /* type 10h, index 4 */
#define EG_SX_ALPHA_REF             0x28438ul
#define EG_SPI_VS_OUT_ID_0          0x2861cul
#define EG_SPI_PS_INPUT_CNTL_0      0x28644ul
#define EG_SPI_VS_OUT_CONFIG        0x286c4ul
#define EG_SPI_PS_IN_CONTROL_0      0x286ccul
#define EG_SPI_BARYC_CNTL           0x286e0ul
#define EG_CB_TARGET_MASK           0x28238ul
#define EG_DB_SHADER_CONTROL        0x2880cul
/* The default state's 210h (Z_ORDER early then late, bit 9 as Linux's);
 * with KILL_ENABLE (bit 6) Z_ORDER is LATE_Z (0). */
#define EG_DB_SHADER_DEFAULT        0x00000210ul
#define EG_DB_SHADER_KILL           0x00000240ul
#define EG_DB_SHADER_Z_EXPORT       0x00000001ul
#define EG_DB_SHADER_KILL_ENABLE    0x00000040ul
#define EG_CB_BLEND0_CONTROL        0x28780ul
#define EG_DB_DEPTH_CONTROL         0x28800ul
#define EG_PA_CL_VTE_CNTL           0x28818ul
#define EG_SQ_PGM_START_PS          0x28840ul
#define EG_SQ_PGM_START_VS          0x2885cul
#define EG_PA_SU_VTX_CNTL           0x28c08ul
#define EG_CB_COLOR0_BASE           0x28c60ul

/* Fields. */
#define EG_WINDOW_OFFSET_DISABLE    0x80000000ul
#define EG_SCISSOR_MAX              16384ul
#define EG_CB_SOURCE_FORMAT_NORM    0x01000000ul /* SOURCE_FORMAT(1) << 24 */
#define EG_CB_NON_DISP_TILING_ORDER 0x00000010ul
#define EG_CB_COLOR0_DWORDS         15ul
/* CB_TARGET_MASK's target-0 nibble: x, y, z and w are B, G, R and A in
 * the memory order the PS exports (eg_shader.c). */
#define EG_CB_WRITE_RGBA            0x0000000ful
#define EG_CB_WRITE_RGB             0x00000007ul
#define EG_DB_Z_INFO_DWORDS         8ul
#define EG_DB_FORMAT_Z_16           1ul
#define EG_DB_FORMAT_Z_24           2ul
#define EG_DB_STENCIL_8             1ul
#define EG_PS_EXPORTS_COLOR         2ul
#define EG_PS_EXPORTS_DEPTH         1ul
#define EG_SPI_SEMANTIC_BITS        8ul          /* SEMANTIC_n per byte */
#define EG_SPI_PS_INPUT_DEFAULT_1   0x00000100ul /* DEFAULT_VAL(1) */
#define EG_SPI_PERSP_GRADIENT_ENA   0x10000000ul
#define EG_SPI_LINEAR_GRADIENT_ENA  0x20000000ul
#define EG_SPI_PERSP_CENTER_ENA     0x00000001ul
#define EG_SPI_LINEAR_CENTER_ENA    0x00010000ul
/* VTX_XY_FMT and VTX_Z_FMT: x, y and z already divided. VTX_W0_FMT stays
 * clear: with it clear the position's w, Direct3D's rhw, weights the
 * perspective barycentrics correctly, every texel of V9XEG3D /d3dpersp
 * exact; set, the weighting came out inverted (M-BXMFA8, 2026-10-27,
 * docs\decisions\2026-10-27-cedar-d3d-streams.md). */
#define EG_VTE_XY_Z_DIVIDED         0x00000300ul
/* PIX_CENTER_HALF and ROUND_MODE(2), the default state's 5. */
#define EG_VTX_CNTL_ROUND           0x00000004ul
#define EG_VTX_CNTL_CENTRE_HALF     0x00000001ul
#define EG_TEX_DIM_2D               1ul
#define EG_TEX_DIM_3D               2ul
#define EG_TEX_DIM_CUBEMAP          3ul
#define EG_TEX_DEPTH_SHIFT          14
/* WORD5's LAST_ARRAY (29:17): a cube's faces are array slices 0 to 5. */
#define EG_TEX_LAST_ARRAY_SHIFT     17
#define EG_TEX_PITCH_SHIFT          6
#define EG_TEX_WIDTH_SHIFT          18
#define EG_TEX_ARRAY_MODE_SHIFT     28
#define EG_TEX_SWIZZLE_XYZW         ((0ul << 16) | (1ul << 19) | (2ul << 22) | (3ul << 25))
/* DST_SEL Z Y X W: red, the third byte in memory, into x. */
#define EG_TEX_SWIZZLE_ZYXW         ((2ul << 16) | (1ul << 19) | (0ul << 22) | (3ul << 25))
/* DST_SEL_W 5: the constant 1 (SQ_SEL_1). */
#define EG_TEX_SWIZZLE_XYZ1         ((0ul << 16) | (1ul << 19) | (2ul << 22) | (5ul << 25))
/* L16: luminance in all three colours, alpha 1, in either order. */
#define EG_TEX_SWIZZLE_XXX1         (5ul << 25)
#define EG_TEX_VALID_TEXTURE        0x80000000ul /* TYPE(2) << 30 */
#define EG_VTX_VALID_BUFFER         0xc0000000ul /* TYPE(3) << 30 */
#define EG_VTX_SWIZZLE_XYZW         ((0ul << 3) | (1ul << 6) | (2ul << 9) | (3ul << 12))
#define EG_VTX_STRIDE_SHIFT         8
/* The first VS fetch resource, as Linux 3.9's set_vtx_resource names it. */
#define EG_VTX_RESOURCE_SLOT        0x580ul
#define EG_SAMPLER_CLAMP_Z_SHIFT    6
#define EG_SAMPLER_MAG_SHIFT        9
#define EG_SAMPLER_MIN_SHIFT        11
#define EG_SAMPLER_MIP_SHIFT        15
#define EG_SAMPLER_ANISO_SHIFT      17
#define EG_SAMPLER_BORDER_SHIFT     20
/* XY_MAG_FILTER and XY_MIN_FILTER 2 and 3, the anisotropic ones: this bit
 * beside point or bilinear. */
#define EG_SAMPLER_FILTER_ANISO     2ul
#define EG_SAMPLER_LOD_BIAS_MASK    0x3ffful
#define EG_SAMPLER_MAX_LOD_SHIFT    12
#define EG_LOD_ONE                  256ul /* 4.8 fixed point */
#define EG_BLEND_ENABLE             0x40000000ul
#define EG_DEPTH_Z_ENABLE           0x00000002ul
#define EG_DEPTH_Z_WRITE            0x00000004ul
#define EG_ALPHA_TEST_ENABLE        0x00000008ul
#define EG_DI_PT_TRILIST            4ul
#define EG_DI_INDEX_SIZE_16_BIT     0ul
#define EG_DI_SRC_SEL_AUTO_INDEX    2ul
#define EG_SYNC_POLL_INTERVAL       10ul
#define EG_SYNC_ALL                 0xfffffffful
#define EG_ALIGN_256                0xfful

static v9x_u32 v9x_eg_packet3(v9x_u32 op, v9x_u32 body_dwords)
{
    return (3ul << 30) | ((op & 0xfful) << 8) |
           (((body_dwords - 1ul) & V9X_EG_PACKET3_BODY_MAX) << 16);
}

void v9x_eg_pm4_begin(struct v9x_eg_pm4 *stream, v9x_u32 *buffer,
                      v9x_u32 capacity)
{
    stream->dwords = buffer;
    stream->count = 0ul;
    stream->capacity = capacity;
    stream->overflow = 0ul;
    stream->shadow = 0;
}

void v9x_eg_pm4_shadow_forget(struct v9x_eg_pm4_shadow *shadow)
{
    shadow->known = 0ul;
}

/* A new draw's registers are gathered from here: the last one's are in
 * last. What a draw that was never put left in now is gone with the shadow. */
static void v9x_eg_shadow_next(struct v9x_eg_pm4_shadow *shadow)
{
    v9x_u32 block;

    for (block = 0ul; block < V9X_EG_SHADOW_WORDS; ++block) {
        shadow->dirty[block] = 0ul;
    }
}

/* The default context, SET_CONTEXT_REG packets, as registers' values. */
static void v9x_eg_shadow_defaults(struct v9x_eg_pm4_shadow *shadow,
                                   const v9x_u32 *context, v9x_u32 dwords)
{
    v9x_u32 at = 0ul;
    v9x_u32 count;
    v9x_u32 reg;

    while (at + 1ul < dwords) {
        count = (context[at] >> 16) & V9X_EG_PACKET3_BODY_MAX;
        reg = context[at + 1ul];
        at += 2ul;
        for (; count != 0ul && at < dwords; --count, ++at, ++reg) {
            if (reg < V9X_EG_SHADOW_REGS) {
                shadow->has_default[reg] = 1ul;
                shadow->value[reg] = context[at];
            }
        }
    }
    shadow->defaults = 1ul;
}

/* After a clear and the default context: the card holds that, and nothing
 * else is known of it. */
static void v9x_eg_shadow_cleared(struct v9x_eg_pm4_shadow *shadow,
                                  const v9x_u32 *context, v9x_u32 dwords)
{
    v9x_u32 reg;

    if (shadow->defaults == 0ul) {
        v9x_eg_shadow_defaults(shadow, context, dwords);
    }
    /* 0 is every stamp's value at first: never an epoch. */
    if (++shadow->epoch == 0ul) {
        shadow->epoch = 1ul;
    }
    for (reg = 0ul; reg < V9X_EG_SHADOW_REGS; ++reg) {
        if (shadow->has_default[reg] != 0ul) {
            shadow->have_stamp[reg] = shadow->epoch;
            shadow->have[reg] = shadow->value[reg];
        }
    }
    v9x_eg_shadow_next(shadow);
    for (reg = 0ul; reg < V9X_EG_SHADOW_WORDS; ++reg) {
        shadow->before[reg] = 0ul;
    }
    for (reg = 0ul; reg < V9X_EG_SHADOW_BLOCKS; ++reg) {
        shadow->now[reg] = 0u;
        shadow->last[reg] = 0u;
        shadow->differ[reg] = 0u;
    }
    shadow->known = 1ul;
}

static void v9x_eg_shadow_want(struct v9x_eg_pm4_shadow *shadow, v9x_u32 reg,
                               const v9x_u32 *values, v9x_u32 count)
{
    v9x_u32 block;
    v9x_u8 bit;

    for (; count != 0ul; --count, ++reg, ++values) {
        block = reg >> 3;
        bit = (v9x_u8)(1u << (reg & 7ul));
        shadow->now[block] |= bit;
        shadow->dirty[block >> 5] |= 1ul << (block & 31ul);
        if (shadow->have[reg] == *values &&
            shadow->have_stamp[reg] == shadow->epoch) {
            shadow->differ[block] &= (v9x_u8)~bit;
        } else {
            shadow->differ[block] |= bit;
            shadow->want[reg] = *values;
        }
    }
}

/* The registers that differ into the stream, neighbours in one packet. */
static void v9x_eg_shadow_commit(struct v9x_eg_pm4 *stream)
{
    struct v9x_eg_pm4_shadow *shadow = stream->shadow;
    v9x_u32 end = 0xfffffffful;     /* the register a packet goes on with */
    v9x_u32 at = 0ul;               /* its header */
    v9x_u32 word;
    v9x_u32 bits;
    v9x_u32 block;
    v9x_u32 look;
    v9x_u32 reg;
    v9x_u32 value;

    for (word = 0ul; word < V9X_EG_SHADOW_WORDS; ++word) {
        bits = shadow->dirty[word] | shadow->before[word];
        for (block = word * 32ul; bits != 0ul; ++block, bits >>= 1) {
            if ((bits & 1ul) == 0ul) {
                continue;
            }
            /* What this draw changes, and what the last one set and this
             * one leaves. */
            look = shadow->differ[block] |
                   (shadow->last[block] & ~(v9x_u32)shadow->now[block]);
            for (reg = block * 8ul; look != 0ul; ++reg, look >>= 1) {
                if ((look & 1ul) == 0ul) {
                    continue;
                }
                if ((shadow->differ[block] & (1u << (reg & 7ul))) != 0u) {
                    value = shadow->want[reg];
                } else if (shadow->has_default[reg] != 0ul) {
                    value = shadow->value[reg];
                    if (shadow->have_stamp[reg] == shadow->epoch &&
                        shadow->have[reg] == value) {
                        continue;
                    }
                } else {
                    continue;
                }
                shadow->have_stamp[reg] = shadow->epoch;
                shadow->have[reg] = value;
                if (reg != end) {
                    at = stream->count;
                    v9x_eg_pm4_put(stream, 0ul);
                    v9x_eg_pm4_put(stream, reg);
                }
                v9x_eg_pm4_put(stream, value);
                if (stream->overflow != 0ul) {
                    return;
                }
                stream->dwords[at] = v9x_eg_packet3(
                    V9X_EG_P3_SET_CONTEXT_REG, stream->count - at - 1ul);
                end = reg + 1ul;
            }
            shadow->last[block] = shadow->now[block];
            shadow->now[block] = 0u;
            shadow->differ[block] = 0u;
        }
        shadow->before[word] = shadow->dirty[word];
    }
}

/* The packet from at, of count values at words after its two, taken back
 * when the card holds them; kept in the shadow otherwise. */
static void v9x_eg_shadow_slot(struct v9x_eg_pm4 *stream, v9x_u32 at,
                               v9x_u32 *stamp, v9x_u32 *held, v9x_u32 count)
{
    const v9x_u32 *words = stream->dwords + at + 2ul;
    v9x_u32 same = *stamp == stream->shadow->epoch ? 1ul : 0ul;
    v9x_u32 n;

    if (stream->overflow != 0ul) {
        return;
    }
    for (n = 0ul; n < count; ++n) {
        if (held[n] != words[n]) {
            held[n] = words[n];
            same = 0ul;
        }
    }
    *stamp = stream->shadow->epoch;
    if (same != 0ul) {
        stream->count = at;
    }
}

static void v9x_eg_shadow_resource(struct v9x_eg_pm4 *stream, v9x_u32 at,
                                   v9x_u32 n)
{
    if (stream->shadow != 0 && n < V9X_EG_SHADOW_SLOTS) {
        v9x_eg_shadow_slot(stream, at, &stream->shadow->resource_stamp[n],
                           &stream->shadow->resource[
                               n * V9X_EG_SHADOW_RESOURCE],
                           V9X_EG_SHADOW_RESOURCE);
    }
}

static void v9x_eg_shadow_sampler(struct v9x_eg_pm4 *stream, v9x_u32 at,
                                  v9x_u32 n)
{
    if (stream->shadow != 0 && n < V9X_EG_SHADOW_SLOTS) {
        v9x_eg_shadow_slot(stream, at, &stream->shadow->sampler_stamp[n],
                           &stream->shadow->sampler[
                               n * V9X_EG_SHADOW_SAMPLER],
                           V9X_EG_SHADOW_SAMPLER);
    }
}

void v9x_eg_pm4_put(struct v9x_eg_pm4 *stream, v9x_u32 value)
{
    if (stream->count >= stream->capacity) {
        stream->overflow = 1ul;
        return;
    }
    stream->dwords[stream->count++] = value;
}

static void v9x_eg_pm4_set_range(struct v9x_eg_pm4 *stream, v9x_u32 op,
                                 v9x_u32 start, v9x_u32 end, v9x_u32 offset,
                                 const v9x_u32 *values, v9x_u32 count)
{
    v9x_u32 index;

    if (count == 0ul || count >= V9X_EG_PACKET3_BODY_MAX ||
        offset < start || (offset & 3ul) != 0ul ||
        offset + count * 4ul > end) {
        stream->overflow = 1ul;
        return;
    }
    if (stream->shadow != 0 && op == V9X_EG_P3_SET_CONTEXT_REG) {
        v9x_eg_shadow_want(stream->shadow, (offset - start) >> 2, values,
                           count);
        return;
    }
    v9x_eg_pm4_put(stream, v9x_eg_packet3(op, count + 1ul));
    v9x_eg_pm4_put(stream, (offset - start) >> 2);
    for (index = 0ul; index < count; ++index) {
        v9x_eg_pm4_put(stream, values[index]);
    }
}

void v9x_eg_pm4_set_config(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                           const v9x_u32 *values, v9x_u32 count)
{
    v9x_eg_pm4_set_range(stream, V9X_EG_P3_SET_CONFIG_REG,
                         V9X_EG_SET_CONFIG_START, V9X_EG_SET_CONFIG_END,
                         offset, values, count);
}

void v9x_eg_pm4_set_context(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                            const v9x_u32 *values, v9x_u32 count)
{
    v9x_eg_pm4_set_range(stream, V9X_EG_P3_SET_CONTEXT_REG,
                         V9X_EG_SET_CONTEXT_START, V9X_EG_SET_CONTEXT_END,
                         offset, values, count);
}

void v9x_eg_pm4_set_config1(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                            v9x_u32 value)
{
    v9x_eg_pm4_set_config(stream, offset, &value, 1ul);
}

void v9x_eg_pm4_set_context1(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                             v9x_u32 value)
{
    v9x_eg_pm4_set_context(stream, offset, &value, 1ul);
}

void v9x_eg_pm4_surface_sync(struct v9x_eg_pm4 *stream, v9x_u32 actions,
                             v9x_u32 size, v9x_u32 address_high,
                             v9x_u32 address)
{
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SURFACE_SYNC, 4ul));
    v9x_eg_pm4_put(stream, actions);
    if (size == EG_SYNC_ALL) {
        v9x_eg_pm4_put(stream, EG_SYNC_ALL);
        v9x_eg_pm4_put(stream, 0ul);
    } else {
        v9x_eg_pm4_put(stream, (size + EG_ALIGN_256) >> 8);
        v9x_eg_pm4_put(stream, v9x_eg_3d_base256(address_high, address));
    }
    v9x_eg_pm4_put(stream, EG_SYNC_POLL_INTERVAL);
}

void v9x_eg_pm4_pad(struct v9x_eg_pm4 *stream)
{
    while ((stream->count % V9X_EG_CP_ALIGN_DWORDS) != 0ul &&
           stream->overflow == 0ul) {
        v9x_eg_pm4_put(stream, V9X_EG_PACKET2);
    }
}

void v9x_eg_3d_me_initialize(struct v9x_eg_pm4 *stream, v9x_u32 chip)
{
    /* evergreen_cp_start: MAX_HW_CONTEXTS - 1 (3; Juniper's, Redwood's and
     * Turks's 8 give 7), DEVICE_ID(1). */
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_ME_INITIALIZE, 6ul));
    v9x_eg_pm4_put(stream, 0x1ul);
    v9x_eg_pm4_put(stream, 0x0ul);
    v9x_eg_pm4_put(stream, chip == V9X_EG_CHIP_JUNIPER ||
                           chip == V9X_EG_CHIP_REDWOOD ||
                           chip == V9X_EG_CHIP_TURKS ? 7ul : 3ul);
    v9x_eg_pm4_put(stream, 1ul << 16);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, 0ul);
}

#define EG_PREAMBLE_BEGIN_CLEAR 0x20000000ul
#define EG_PREAMBLE_END_CLEAR   0x30000000ul
/* SET_CTL_CONST at offset 0: SQ_VTX_BASE_VTX_LOC and SQ_VTX_START_INST_LOC. */
#define EG_CTL_CONST_VTX_BASE   0ul
/* SET_ALU_CONST's slot Linux clears (0xbc4), and its value. */
#define EG_ALU_CONST_CLEAR_OP   0x6ful
#define EG_ALU_CONST_CLEAR_SLOT 0x00000bc4ul
#define EG_VGT_REUSE_BLOCK      0x00000316ul
#define EG_VGT_REUSE_VALUE      0x0000000eul
#define EG_VGT_DEALLOC_VALUE    0x00000010ul

void v9x_eg_3d_preamble(struct v9x_eg_pm4 *stream)
{
    v9x_eg_3d_preamble_context(stream, v9x_eg_default_context,
                               EG_DEFAULT_CONTEXT_DWORDS);
}

void v9x_eg_3d_preamble_context(struct v9x_eg_pm4 *stream,
                                const v9x_u32 *context, v9x_u32 dwords)
{
    v9x_u32 index;
    v9x_u32 values[2];

    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_PREAMBLE_CNTL, 1ul));
    v9x_eg_pm4_put(stream, EG_PREAMBLE_BEGIN_CLEAR);
    for (index = 0ul; index < dwords; ++index) {
        v9x_eg_pm4_put(stream, context[index]);
    }
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_PREAMBLE_CNTL, 1ul));
    v9x_eg_pm4_put(stream, EG_PREAMBLE_END_CLEAR);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_CLEAR_STATE, 1ul));
    v9x_eg_pm4_put(stream, 0ul);
    /* SQ_VTX_BASE_VTX_LOC */
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_CTL_CONST, 3ul));
    v9x_eg_pm4_put(stream, EG_CTL_CONST_VTX_BASE);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, 0ul);
    /* Clear consts: Linux's 0xc0036f00 packet, SET_CTL_CONST of three
     * words at 0xbc4. */
    v9x_eg_pm4_put(stream, v9x_eg_packet3(EG_ALU_CONST_CLEAR_OP, 4ul));
    v9x_eg_pm4_put(stream, EG_ALU_CONST_CLEAR_SLOT);
    v9x_eg_pm4_put(stream, 0xfffffffful);
    v9x_eg_pm4_put(stream, 0xfffffffful);
    v9x_eg_pm4_put(stream, 0xfffffffful);
    /* VGT_VERTEX_REUSE_BLOCK_CNTL, VGT_OUT_DEALLOC_CNTL */
    values[0] = EG_VGT_REUSE_VALUE;
    values[1] = EG_VGT_DEALLOC_VALUE;
    v9x_eg_pm4_set_context(stream,
                           V9X_EG_SET_CONTEXT_START + EG_VGT_REUSE_BLOCK * 4ul,
                           values, 2ul);
}

/* CONTEXT_CONTROL's LOAD_ENABLE and SHADOW_ENABLE words. */
#define EG_CONTEXT_CONTROL_LOAD   0x80000000ul
#define EG_CONTEXT_CONTROL_SHADOW 0x80000000ul
/* SQ_LDS_RESOURCE_MGMT for Cedar's set_default_state. */
#define EG_SQ_LDS_VALUE           0x10001000ul
/* Sampler 0 as Linux leaves it: CLAMP_X and CLAMP_Y CLAMP_LAST_TEXEL. */
#define EG_SAMPLER_DEFAULT_WORD0  0x00000012ul
#define EG_MODE_CONTROL_DX10      1ul

void v9x_eg_3d_default_state(struct v9x_eg_pm4 *stream, v9x_u32 chip)
{
    v9x_u32 sq[11];

    /* The card holds this already but for what the last draw set, which
     * the next one's commit puts back (eg_3d.h). */
    if (stream->shadow != 0 && stream->shadow->known != 0ul) {
        v9x_eg_shadow_next(stream->shadow);
        return;
    }
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_CLEAR_STATE, 1ul));
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_set_config1(stream, V9X_EG_SQ_DYN_GPR_FLUSH, 0ul);
    v9x_eg_pm4_set_config1(stream, V9X_EG_SQ_LDS_RESOURCE_MGMT,
                           EG_SQ_LDS_VALUE);
    sq[0] = EG_SQ_CONFIG_SET;
    sq[1] = EG_SQ_GPR_1_VALUE;
    sq[2] = EG_SQ_GPR_2_VALUE;
    sq[3] = EG_SQ_GPR_3_VALUE;
    sq[4] = 0ul;
    sq[5] = 0ul;
    sq[6] = EG_SQ_THREAD_VALUE;
    sq[7] = EG_SQ_THREAD_2_VALUE;
    sq[8] = EG_SQ_STACK_VALUE;
    sq[9] = EG_SQ_STACK_VALUE;
    sq[10] = EG_SQ_STACK_VALUE;
    if (chip == V9X_EG_CHIP_CAICOS) {
        sq[6] = EG_SQ_THREAD_CAICOS_DEFAULT;
        sq[7] = EG_SQ_THREAD_2_CAICOS_DEFAULT;
    } else if (chip == V9X_EG_CHIP_JUNIPER) {
        sq[0] = EG_SQ_CONFIG_SET_JUNIPER;
        sq[6] = EG_SQ_THREAD_JUNIPER_DEFAULT;
        sq[7] = EG_SQ_THREAD_2_JUNIPER_DEFAULT;
        sq[8] = EG_SQ_STACK_JUNIPER;
        sq[9] = EG_SQ_STACK_JUNIPER;
        sq[10] = EG_SQ_STACK_JUNIPER;
    } else if (chip == V9X_EG_CHIP_REDWOOD || chip == V9X_EG_CHIP_TURKS) {
        /* Juniper's vertex cache and threads, Cedar's 42 stack entries:
         * Linux 3.9's CHIP_TURKS case is CHIP_REDWOOD's value for value. */
        sq[0] = EG_SQ_CONFIG_SET_JUNIPER;
        sq[6] = EG_SQ_THREAD_JUNIPER_DEFAULT;
        sq[7] = EG_SQ_THREAD_2_JUNIPER_DEFAULT;
    }
    v9x_eg_pm4_set_config(stream, V9X_EG_SQ_CONFIG, sq, 11ul);
    v9x_eg_3d_default_state_tail(stream, v9x_eg_default_context,
                                 EG_DEFAULT_CONTEXT_DWORDS);
    if (stream->shadow != 0) {
        v9x_eg_shadow_cleared(stream->shadow, v9x_eg_default_context,
                              EG_DEFAULT_CONTEXT_DWORDS);
    }
}

void v9x_eg_3d_default_state_tail(struct v9x_eg_pm4 *stream,
                                  const v9x_u32 *context, v9x_u32 dwords)
{
    v9x_u32 index;

    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_CONTEXT_CONTROL, 2ul));
    v9x_eg_pm4_put(stream, EG_CONTEXT_CONTROL_LOAD);
    v9x_eg_pm4_put(stream, EG_CONTEXT_CONTROL_SHADOW);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_CTL_CONST, 3ul));
    v9x_eg_pm4_put(stream, EG_CTL_CONST_VTX_BASE);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_SAMPLER, 4ul));
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, EG_SAMPLER_DEFAULT_WORD0);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_MODE_CONTROL, 1ul));
    v9x_eg_pm4_put(stream, EG_MODE_CONTROL_DX10);
    for (index = 0ul; index < dwords; ++index) {
        v9x_eg_pm4_put(stream, context[index]);
    }
}

v9x_u32 v9x_eg_3d_depth_control(v9x_u32 enable, v9x_u32 write, v9x_u32 func)
{
    return (enable != 0ul ? EG_DEPTH_Z_ENABLE : 0ul) |
           (write != 0ul ? EG_DEPTH_Z_WRITE : 0ul) | ((func & 7ul) << 4);
}

/* One pair of factors for colour and alpha, added. Disabled, the word
 * still says ONE, ZERO: what the CB does with blending off. */
v9x_u32 v9x_eg_3d_blend(v9x_u32 enable, v9x_u32 src, v9x_u32 dst)
{
    if (enable == 0ul) {
        src = V9X_EG_BLEND_ONE;
        dst = V9X_EG_BLEND_ZERO;
    }
    return (src & 0x1ful) | ((dst & 0x1ful) << 8) |
           ((src & 0x1ful) << 16) | ((dst & 0x1ful) << 24) |
           (enable != 0ul ? EG_BLEND_ENABLE : 0ul);
}

v9x_u32 v9x_eg_3d_blend_comb(v9x_u32 comb)
{
    return ((comb & 7ul) << 5) | ((comb & 7ul) << 21);
}

/* STENCILFUNC, _FAIL, _ZPASS and _ZFAIL from bit 8, STENCIL_ENABLE bit 0;
 * the _BF ones from bit 20, BACKFACE_ENABLE bit 7. */
v9x_u32 v9x_eg_3d_stencil(v9x_u32 back, v9x_u32 func, v9x_u32 fail,
                          v9x_u32 zfail, v9x_u32 pass)
{
    v9x_u32 fields = (func & 7ul) | ((fail & 7ul) << 3) |
                     ((pass & 7ul) << 6) | ((zfail & 7ul) << 9);

    return back != 0ul ? (fields << 20) | 0x80ul : (fields << 8) | 1ul;
}

v9x_u32 v9x_eg_3d_sampler_aniso(v9x_u32 ratio)
{
    if (ratio == 0ul) {
        return 0ul;
    }
    return (EG_SAMPLER_FILTER_ANISO << EG_SAMPLER_MAG_SHIFT) |
           (EG_SAMPLER_FILTER_ANISO << EG_SAMPLER_MIN_SHIFT) |
           ((ratio & 7ul) << EG_SAMPLER_ANISO_SHIFT);
}

v9x_u32 v9x_eg_3d_sampler_border(v9x_u32 type)
{
    return (type & 3ul) << EG_SAMPLER_BORDER_SHIFT;
}

v9x_u32 v9x_eg_3d_alpha_test(v9x_u32 enable, v9x_u32 func)
{
    return (func & 7ul) | (enable != 0ul ? EG_ALPHA_TEST_ENABLE : 0ul);
}

/* No mip filter and CLAMP_Z at the last texel, Linux's choice for a 2D
 * texture. A nonzero filter argument is bilinear, zero point. */
v9x_u32 v9x_eg_3d_sampler(v9x_u32 mag_bilinear, v9x_u32 min_bilinear,
                          v9x_u32 clamp_u, v9x_u32 clamp_v)
{
    return (clamp_u & 7ul) | ((clamp_v & 7ul) << 3) |
           (V9X_EG_TEX_CLAMP_LAST_TEXEL << EG_SAMPLER_CLAMP_Z_SHIFT) |
           ((mag_bilinear != 0ul ? 1ul : 0ul) << EG_SAMPLER_MAG_SHIFT) |
           ((min_bilinear != 0ul ? 1ul : 0ul) << EG_SAMPLER_MIN_SHIFT);
}

/* Bytes a texel of a sampled format takes, or 0. */
static v9x_u32 v9x_eg_3d_texel_bytes(v9x_u32 format)
{
    if (format == V9X_EG_COLOR_5_6_5 || format == V9X_EG_COLOR_1_5_5_5 ||
        format == V9X_EG_COLOR_4_4_4_4 || format == V9X_EG_COLOR_8_8 ||
        format == V9X_EG_FORMAT_16) {
        return 2ul;
    }
    return format == V9X_EG_COLOR_8_8_8_8 ? 4ul : 0ul;
}

/* Bytes a 4 x 4 block of a DXT format takes. */
static v9x_u32 v9x_eg_3d_block_bytes(v9x_u32 format)
{
    return format == V9X_EG_FORMAT_BC1 ? 8ul : 16ul;
}

static v9x_u32 v9x_eg_3d_bc_pitch(v9x_u32 width)
{
    return (width + V9X_EG_BC_TILE_TEXELS - 1ul) &
           ~(V9X_EG_BC_TILE_TEXELS - 1ul);
}

/* Bytes of one DXT level, or one face of it: whole tiles both ways. */
static v9x_u32 v9x_eg_3d_bc_level_bytes(v9x_u32 format, v9x_u32 width,
                                        v9x_u32 height)
{
    return (v9x_eg_3d_bc_pitch(width) / 4ul) *
           (v9x_eg_3d_bc_pitch(height) / 4ul) * v9x_eg_3d_block_bytes(format);
}

v9x_u32 v9x_eg_3d_bc_block_offset(v9x_u32 block_bytes, v9x_u32 pitch_blocks,
                                  v9x_u32 bx, v9x_u32 by)
{
    v9x_u32 tile = (by / V9X_EG_BC_TILE_BLOCKS) *
                       (pitch_blocks / V9X_EG_BC_TILE_BLOCKS) +
                   bx / V9X_EG_BC_TILE_BLOCKS;
    v9x_u32 x = bx % V9X_EG_BC_TILE_BLOCKS;
    v9x_u32 y = by % V9X_EG_BC_TILE_BLOCKS;
    v9x_u32 inside = ((x >> 1) << 2) | ((y >> 1) << 4);

    if (block_bytes == 8ul) {
        inside |= (x & 1ul) | ((y & 1ul) << 1);
    } else {
        inside |= (y & 1ul) | ((x & 1ul) << 1);
    }
    return (tile * V9X_EG_BC_TILE_BLOCKS * V9X_EG_BC_TILE_BLOCKS + inside) *
           block_bytes;
}

void v9x_eg_3d_bc_copy(v9x_u32 *tiled, v9x_u32 *linear, v9x_u32 linear_pitch,
                       v9x_u32 block_bytes, v9x_u32 pitch_blocks, v9x_u32 bx,
                       v9x_u32 by, v9x_u32 across, v9x_u32 down,
                       v9x_u32 to_tiled)
{
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 n;

    /* Dwords, since the tiles are uncached and a read there is slow. */
    for (y = 0ul; y < down; ++y) {
        for (x = 0ul; x < across; ++x) {
            v9x_u32 *t = tiled + v9x_eg_3d_bc_block_offset(
                block_bytes, pitch_blocks, bx + x, by + y) / 4ul;
            v9x_u32 *l = (v9x_u32 *)((v9x_u8 *)linear + y * linear_pitch +
                                     x * block_bytes);

            for (n = 0ul; n < block_bytes / 4ul; ++n) {
                if (to_tiled != 0ul) {
                    t[n] = l[n];
                } else {
                    l[n] = t[n];
                }
            }
        }
    }
}

v9x_u32 v9x_eg_3d_texture_pitch(v9x_u32 format, v9x_u32 width)
{
    v9x_u32 bytes = v9x_eg_3d_texel_bytes(format);
    v9x_u32 row;

    if (V9X_EG_FORMAT_IS_BC(format)) {
        return v9x_eg_3d_bc_pitch(width);
    }
    if (bytes == 0ul) {
        return 0ul;
    }
    row = (width * bytes + V9X_EG_TEXTURE_ROW_ALIGN - 1ul) &
          ~(V9X_EG_TEXTURE_ROW_ALIGN - 1ul);
    return row / bytes;
}

/* A chain's pitch alignment in texels: MAX(64, row bytes / bytes per
 * texel), the row bytes 256 on Evergreen. */
#define EG_MIP_PITCH_BYTES 256ul
#define EG_MIP_PITCH_MIN   64ul

static v9x_u32 v9x_eg_3d_mip_palign(v9x_u32 row_bytes, v9x_u32 bytes)
{
    v9x_u32 palign = row_bytes / bytes;

    return palign > EG_MIP_PITCH_MIN ? palign : EG_MIP_PITCH_MIN;
}

/* v9x_eg_3d_mip_layout for a DXT format. */
static int v9x_eg_3d_bc_layout(v9x_u32 format, v9x_u32 width, v9x_u32 height,
                               v9x_u32 levels, v9x_u32 *offsets,
                               v9x_u32 *pitches, v9x_u32 *total_bytes)
{
    v9x_u32 longest = width > height ? width : height;
    v9x_u32 offset = 0ul;
    v9x_u32 level;

    if (width == 0ul || height == 0ul || (width & (width - 1ul)) != 0ul ||
        (height & (height - 1ul)) != 0ul || levels == 0ul ||
        levels > V9X_EG_MIP_LEVELS_MAX || (longest >> (levels - 1ul)) == 0ul) {
        return 0;
    }
    for (level = 0ul; level < levels; ++level) {
        offsets[level] = offset;
        pitches[level] = v9x_eg_3d_bc_pitch(width);
        offset += v9x_eg_3d_bc_level_bytes(format, width, height);
        width = width > 1ul ? width >> 1 : 1ul;
        height = height > 1ul ? height >> 1 : 1ul;
    }
    *total_bytes = offset;
    return 1;
}

int v9x_eg_3d_mip_layout(v9x_u32 format, v9x_u32 width, v9x_u32 height,
                         v9x_u32 levels, v9x_u32 *offsets,
                         v9x_u32 *pitches, v9x_u32 *total_bytes)
{
    if (V9X_EG_FORMAT_IS_BC(format)) {
        return v9x_eg_3d_bc_layout(format, width, height, levels, offsets,
                                   pitches, total_bytes);
    }
    return v9x_eg_3d_mip_layout_rows(EG_MIP_PITCH_BYTES, format, width,
                                     height, levels, offsets, pitches,
                                     total_bytes);
}

int v9x_eg_3d_mip_layout_rows(v9x_u32 row_bytes, v9x_u32 format,
                              v9x_u32 width, v9x_u32 height, v9x_u32 levels,
                              v9x_u32 *offsets, v9x_u32 *pitches,
                              v9x_u32 *total_bytes)
{
    v9x_u32 bytes = v9x_eg_3d_texel_bytes(format);
    v9x_u32 palign;
    v9x_u32 offset = 0ul;
    v9x_u32 level;
    v9x_u32 w = width;
    v9x_u32 h = height;
    v9x_u32 longest = width > height ? width : height;
    v9x_u32 possible = 1ul;

    if (bytes == 0ul || width == 0ul || height == 0ul || levels == 0ul ||
        levels > V9X_EG_MIP_LEVELS_MAX) {
        return 0;
    }
    while (longest > 1ul) {
        longest >>= 1;
        ++possible;
    }
    if (levels > possible) {
        return 0;
    }
    palign = v9x_eg_3d_mip_palign(row_bytes, bytes);
    for (level = 0ul; level < levels; ++level) {
        offsets[level] = offset;
        pitches[level] = (w + palign - 1ul) & ~(palign - 1ul);
        offset += pitches[level] * bytes * h;
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
    }
    *total_bytes = offset;
    return 1;
}

/* Face slots a level takes once a cube has levels: six rounded up to a
 * power of two. */
#define EG_CUBE_PADDED_SLOTS 8ul

int v9x_eg_3d_cube_layout(v9x_u32 format, v9x_u32 side, v9x_u32 levels,
                          v9x_u32 *offsets, v9x_u32 *slices,
                          v9x_u32 *pitches, v9x_u32 *total_bytes)
{
    v9x_u32 bytes = v9x_eg_3d_texel_bytes(format);
    v9x_u32 slots = levels > 1ul ? EG_CUBE_PADDED_SLOTS : V9X_EG_CUBE_FACES;
    v9x_u32 edge = side;
    v9x_u32 offset = 0ul;
    v9x_u32 level;

    /* One face's chain gives the pitches; its offsets are replaced. */
    if (!v9x_eg_3d_mip_layout(format, side, side, levels, offsets, pitches,
                              total_bytes)) {
        return 0;
    }
    for (level = 0ul; level < levels; ++level) {
        slices[level] = V9X_EG_FORMAT_IS_BC(format) ?
                        v9x_eg_3d_bc_level_bytes(format, edge, edge) :
                        pitches[level] * bytes * edge;
        offsets[level] = offset;
        offset += slices[level] * slots;
        edge = edge > 1ul ? edge >> 1 : 1ul;
    }
    *total_bytes = offset;
    return 1;
}

int v9x_eg_3d_volume_layout(v9x_u32 format, v9x_u32 width, v9x_u32 height,
                            v9x_u32 depth, v9x_u32 levels, v9x_u32 *offsets,
                            v9x_u32 *slices, v9x_u32 *pitches,
                            v9x_u32 *total_bytes)
{
    v9x_u32 bytes = v9x_eg_3d_texel_bytes(format);
    v9x_u32 longest = width > height ? width : height;
    v9x_u32 palign;
    v9x_u32 offset = 0ul;
    v9x_u32 level;

    if (depth > longest) {
        longest = depth;
    }
    if (bytes == 0ul || width == 0ul || height == 0ul || depth == 0ul ||
        (width & (width - 1ul)) != 0ul || (height & (height - 1ul)) != 0ul ||
        (depth & (depth - 1ul)) != 0ul || levels == 0ul ||
        levels > V9X_EG_MIP_LEVELS_MAX || (longest >> (levels - 1ul)) == 0ul) {
        return 0;
    }
    palign = v9x_eg_3d_mip_palign(EG_MIP_PITCH_BYTES, bytes);
    for (level = 0ul; level < levels; ++level) {
        offsets[level] = offset;
        pitches[level] = (width + palign - 1ul) & ~(palign - 1ul);
        slices[level] = pitches[level] * bytes * height;
        offset += slices[level] * depth;
        width = width > 1ul ? width >> 1 : 1ul;
        height = height > 1ul ? height >> 1 : 1ul;
        depth = depth > 1ul ? depth >> 1 : 1ul;
    }
    *total_bytes = offset;
    return 1;
}

static int v9x_eg_3d_aligned(v9x_u32 gpu)
{
    return (gpu & EG_ALIGN_256) == 0ul;
}

/* A texture's array mode and whether its pitch is one that mode takes:
 * DXT 1D tiled, one level linear general, a chain or a cube (aligned)
 * linear aligned. */
static v9x_u32 v9x_eg_3d_array_mode(v9x_u32 format, v9x_u32 aligned)
{
    if (V9X_EG_FORMAT_IS_BC(format)) {
        return V9X_EG_ARRAY_1D_TILED_THIN1;
    }
    return aligned != 0ul ? V9X_EG_ARRAY_LINEAR_ALIGNED
                          : V9X_EG_ARRAY_LINEAR_GENERAL;
}

static int v9x_eg_3d_pitch_valid(v9x_u32 format, v9x_u32 pitch,
                                 v9x_u32 aligned)
{
    v9x_u32 bytes = v9x_eg_3d_texel_bytes(format);

    if (V9X_EG_FORMAT_IS_BC(format)) {
        return (pitch % V9X_EG_BC_TILE_TEXELS) == 0ul;
    }
    if (bytes == 0ul) {
        return 0;
    }
    if (aligned != 0ul) {
        return (pitch %
                v9x_eg_3d_mip_palign(EG_MIP_PITCH_BYTES, bytes)) == 0ul;
    }
    return ((pitch * bytes) % V9X_EG_TEXTURE_ROW_ALIGN) == 0ul;
}

static int v9x_eg_3d_state_valid(const struct v9x_eg_3d_state *state)
{
    if (!v9x_eg_3d_aligned(state->target_gpu) ||
        state->target_pitch == 0ul || (state->target_pitch & 7ul) != 0ul ||
        state->target_height == 0ul ||
        state->target_pitch > EG_SCISSOR_MAX ||
        state->target_height > EG_SCISSOR_MAX ||
        (state->target_format != V9X_EG_COLOR_5_6_5 &&
         state->target_format != V9X_EG_COLOR_8_8_8_8)) {
        return 0;
    }
    if (state->scissor_left >= state->scissor_right ||
        state->scissor_top >= state->scissor_bottom ||
        state->scissor_right > state->target_pitch ||
        state->scissor_bottom > state->target_height) {
        return 0;
    }
    if (state->has_depth != 0ul &&
        (!v9x_eg_3d_aligned(state->depth_gpu) || state->depth_pitch == 0ul ||
         (state->depth_pitch & 7ul) != 0ul || state->depth_height == 0ul ||
         (state->depth_height & 7ul) != 0ul ||
         state->depth_pitch < state->scissor_right ||
         state->depth_height < state->scissor_bottom)) {
        return 0;
    }
    if (state->has_stencil != 0ul &&
        (state->has_depth == 0ul || state->depth_32 == 0ul ||
         !v9x_eg_3d_aligned(state->stencil_gpu))) {
        return 0;
    }
    if (!v9x_eg_3d_aligned(state->vs_gpu) ||
        !v9x_eg_3d_aligned(state->ps_gpu) ||
        state->vs_gprs == 0ul || state->ps_gprs == 0ul ||
        state->interpolants == 0ul ||
        state->interpolants > V9X_EG_INTERPOLANTS_MAX) {
        return 0;
    }
    if (state->has_texture != 0ul &&
        (!v9x_eg_3d_aligned(state->texture_gpu) ||
         state->texture_width == 0ul || state->texture_height == 0ul ||
         state->texture_pitch < state->texture_width ||
         state->texture_levels == 0ul ||
         state->texture_levels > V9X_EG_MIP_LEVELS_MAX ||
         !v9x_eg_3d_pitch_valid(state->texture_format, state->texture_pitch,
                                state->texture_levels > 1ul ? 1ul : 0ul) ||
         (state->texture_levels > 1ul &&
          !v9x_eg_3d_aligned(state->texture_mip_gpu)) ||
         state->texture_width > EG_SCISSOR_MAX ||
         state->texture_height > EG_SCISSOR_MAX ||
         (state->texture_format != V9X_EG_COLOR_5_6_5 &&
          state->texture_format != V9X_EG_COLOR_1_5_5_5 &&
          state->texture_format != V9X_EG_COLOR_4_4_4_4 &&
          state->texture_format != V9X_EG_COLOR_8_8_8_8 &&
          state->texture_format != V9X_EG_FORMAT_16 &&
          !V9X_EG_FORMAT_IS_BC(state->texture_format)))) {
        return 0;
    }
    return state->own_vertices != 0ul ||
           (state->vertex_stride != 0ul &&
            state->vertex_bytes >= state->vertex_stride);
}

/* set_vtx_resource: vertex buffer n of the vertex shader. Word 2 has
 * BASE_ADDRESS_HI in bits 7:0 beside the stride (evergreen_cs.c's
 * SET_RESOURCE vertex check). */
static void v9x_eg_3d_vertex_buffer(struct v9x_eg_pm4 *stream, v9x_u32 n,
                                    v9x_u32 gpu_high, v9x_u32 gpu,
                                    v9x_u32 bytes, v9x_u32 stride)
{
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_RESOURCE, 9ul));
    v9x_eg_pm4_put(stream, EG_VTX_RESOURCE_SLOT + 8ul * n);
    v9x_eg_pm4_put(stream, gpu);
    v9x_eg_pm4_put(stream, bytes - 1ul);
    v9x_eg_pm4_put(stream, (stride << EG_VTX_STRIDE_SHIFT) |
                           (gpu_high & EG_ADDRESS_HIGH_MASK));
    v9x_eg_pm4_put(stream, EG_VTX_SWIZZLE_XYZW);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, 0ul);
    v9x_eg_pm4_put(stream, EG_VTX_VALID_BUFFER);
}

/* sampler's own border colour, when word0 says it has one. The registers
 * are not a context's, so the pixels of the batches before go first. */
static void v9x_eg_3d_border(struct v9x_eg_pm4 *stream, v9x_u32 sampler,
                             v9x_u32 word0, const v9x_u32 *border)
{
    v9x_u32 values[5];
    v9x_u32 index;

    if (((word0 >> EG_SAMPLER_BORDER_SHIFT) & 3ul) != V9X_EG_BORDER_REGISTER) {
        return;
    }
    v9x_eg_pm4_put(stream, v9x_eg_packet3(EG_P3_EVENT_WRITE, 1ul));
    v9x_eg_pm4_put(stream, EG_EVENT_PS_PARTIAL_FLUSH);
    values[0] = sampler;
    for (index = 0ul; index < 4ul; ++index) {
        values[1ul + index] = border[index];
    }
    v9x_eg_pm4_set_config(stream, EG_TD_PS_BORDER_INDEX, values, 5ul);
}

static void v9x_eg_3d_scissor(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                              v9x_u32 tl, v9x_u32 br)
{
    v9x_u32 values[2];

    values[0] = tl;
    values[1] = br;
    v9x_eg_pm4_set_context(stream, offset, values, 2ul);
}

v9x_status v9x_eg_3d_build_state(const struct v9x_eg_3d_state *state,
                                 struct v9x_eg_pm4 *stream)
{
    v9x_u32 words[EG_CB_COLOR0_DWORDS];
    v9x_u32 index;
    v9x_u32 tl;
    v9x_u32 br;
    v9x_u32 slices;
    v9x_u32 packet;

    if (state == 0 || stream == 0 || !v9x_eg_3d_state_valid(state)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* set_shaders: NUM_GPRS, and the PS exporting one colour. The shader
     * cache is flushed over everything: the VS and PS may lie apart. */
    words[0] = v9x_eg_3d_base256(state->gpu_high, state->vs_gpu);
    words[1] = state->vs_gprs;
    words[2] = 0ul;
    v9x_eg_pm4_set_context(stream, EG_SQ_PGM_START_VS, words, 3ul);
    words[0] = v9x_eg_3d_base256(state->gpu_high, state->ps_gpu);
    words[1] = state->ps_gprs | (state->ps_stack << EG_PGM_STACK_SHIFT);
    words[2] = 0ul;
    words[3] = EG_PS_EXPORTS_COLOR |
               (state->ps_depth != 0ul ? EG_PS_EXPORTS_DEPTH : 0ul);
    v9x_eg_pm4_set_context(stream, EG_SQ_PGM_START_PS, words, 4ul);
    if (state->ps_stack != 0ul) {
        v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_LOOP_CONST,
                                              2ul));
        v9x_eg_pm4_put(stream, EG_SQ_LOOP_CONST_PS);
        v9x_eg_pm4_put(stream, EG_SQ_LOOP_CONST_VALUE);
    }
    v9x_eg_pm4_surface_sync(stream, V9X_EG_SYNC_SH_ACTION, EG_SYNC_ALL, 0ul,
                            0ul);

    /* The interpolants: export n carries semantic n and PS input n reads
     * it (input 0 keeps its reset value, semantic 0); linear or
     * perspective barycentrics, which INTERP reads from R0. */
    tl = 0ul;
    for (index = 1ul; index < state->interpolants; ++index) {
        tl |= index << (EG_SPI_SEMANTIC_BITS * index);
        v9x_eg_pm4_set_context1(stream,
                                EG_SPI_PS_INPUT_CNTL_0 + 4ul * index,
                                index | EG_SPI_PS_INPUT_DEFAULT_1);
    }
    v9x_eg_pm4_set_context1(stream, EG_SPI_VS_OUT_ID_0, tl);
    v9x_eg_pm4_set_context1(stream, EG_SPI_VS_OUT_CONFIG,
                            (state->interpolants - 1ul) << 1);
    v9x_eg_pm4_set_context1(stream, EG_SPI_PS_IN_CONTROL_0,
                            state->interpolants |
                            (state->perspective != 0ul ?
                             EG_SPI_PERSP_GRADIENT_ENA :
                             EG_SPI_LINEAR_GRADIENT_ENA));
    v9x_eg_pm4_set_context1(stream, EG_SPI_BARYC_CNTL,
                            state->perspective != 0ul ?
                            EG_SPI_PERSP_CENTER_ENA :
                            EG_SPI_LINEAR_CENTER_ENA);
    v9x_eg_pm4_set_context1(stream, EG_PA_CL_VTE_CNTL, EG_VTE_XY_Z_DIVIDED);
    v9x_eg_pm4_set_context1(stream, EG_PA_SU_VTX_CNTL,
                            EG_VTX_CNTL_ROUND |
                            (state->pixel_centre_half != 0ul ?
                             EG_VTX_CNTL_CENTRE_HALF : 0ul));

    /* set_tex_resource and sampler 0, the texture linear general: pitch a
     * multiple of 8 texels, swizzle XYZW, one level. The texture cache is
     * invalidated first: the CPU may have written the texels. */
    if (state->has_texture != 0ul) {
        v9x_eg_pm4_surface_sync(stream, V9X_EG_SYNC_TC_ACTION, EG_SYNC_ALL,
                                0ul, 0ul);
        packet = stream->count;
        v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_RESOURCE, 9ul));
        v9x_eg_pm4_put(stream, 0ul);
        v9x_eg_pm4_put(stream, EG_TEX_DIM_2D |
                       (((state->texture_pitch >> 3) - 1ul) <<
                        EG_TEX_PITCH_SHIFT) |
                       ((state->texture_width - 1ul) << EG_TEX_WIDTH_SHIFT));
        /* A chain is linear aligned, its levels where
         * v9x_eg_3d_mip_layout puts them; one level stays linear
         * general, whose 64-byte rows were measured; DXT is 1D tiled. */
        v9x_eg_pm4_put(stream, (state->texture_height - 1ul) |
                       (v9x_eg_3d_array_mode(
                            state->texture_format,
                            state->texture_levels > 1ul ? 1ul : 0ul) <<
                        EG_TEX_ARRAY_MODE_SHIFT));
        v9x_eg_pm4_put(stream, v9x_eg_3d_base256(state->gpu_high,
                                                 state->texture_gpu));
        v9x_eg_pm4_put(stream, v9x_eg_3d_base256(state->gpu_high,
                                                 state->texture_levels > 1ul ?
                                                 state->texture_mip_gpu :
                                                 state->texture_gpu));
        /* A 565 texture has no fourth component, which samples as 0: its
         * W is the constant 1, so it is opaque, as Direct3D reads a
         * texture without alpha (V9XDDP's untagged texture blended away
         * under SRCALPHA, boot 21). An XRGB8888 texture's top byte is not
         * alpha either. A DXT block decodes red into x, where these
         * shaders have blue. */
        v9x_eg_pm4_put(stream, state->texture_format == V9X_EG_FORMAT_16 ?
                               EG_TEX_SWIZZLE_XXX1 :
                               V9X_EG_FORMAT_IS_BC(state->texture_format) ?
                               EG_TEX_SWIZZLE_ZYXW :
                               state->texture_format == V9X_EG_COLOR_5_6_5 ||
                               state->texture_opaque != 0ul ?
                               EG_TEX_SWIZZLE_XYZ1 : EG_TEX_SWIZZLE_XYZW);
        /* LAST_LEVEL, the chain's last; BASE_LEVEL 0. */
        v9x_eg_pm4_put(stream, state->texture_levels - 1ul);
        v9x_eg_pm4_put(stream, 0ul);
        v9x_eg_pm4_put(stream, state->texture_format | EG_TEX_VALID_TEXTURE);
        v9x_eg_shadow_resource(stream, packet, 0ul);
        /* The sampler, its mip filter and its LOD range: MIN_LOD 0 and
         * MAX_LOD the last level, 4.8 fixed point (with 4.6 the sampler
         * read a quarter of the LOD, V9XEG3D /d3dmip, boot 23). */
        packet = stream->count;
        v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_SAMPLER, 4ul));
        v9x_eg_pm4_put(stream, 0ul);
        v9x_eg_pm4_put(stream, state->sampler_word0 |
                               (state->texture_levels > 1ul ?
                                (state->mip_filter & 3ul) <<
                                EG_SAMPLER_MIP_SHIFT : 0ul));
        v9x_eg_pm4_put(stream, ((state->texture_levels - 1ul) *
                                EG_LOD_ONE) << EG_SAMPLER_MAX_LOD_SHIFT);
        v9x_eg_pm4_put(stream, state->lod_bias & EG_SAMPLER_LOD_BIAS_MASK);
        v9x_eg_shadow_sampler(stream, packet, 0ul);
        v9x_eg_3d_border(stream, 0ul, state->sampler_word0, state->border);
    }

    /* set_render_target, linear general with NON_DISP_TILING_ORDER, which
     * every linear colour buffer needs. SLICE_TILE_MAX counts 64-pixel
     * tiles, rounded up for a height that is not a multiple of 8. */
    slices = (state->target_pitch * state->target_height + 63ul) / 64ul;
    words[0] = v9x_eg_3d_base256(state->gpu_high, state->target_gpu);
    words[1] = (state->target_pitch >> 3) - 1ul;
    words[2] = slices - 1ul;
    words[3] = 0ul;
    words[4] = (state->target_format << 2) |
               (V9X_EG_ARRAY_LINEAR_GENERAL << 8) | EG_CB_SOURCE_FORMAT_NORM;
    words[5] = EG_CB_NON_DISP_TILING_ORDER;
    words[6] = (state->target_pitch - 1ul) |
               ((state->target_height - 1ul) << 16);
    for (index = 7ul; index < EG_CB_COLOR0_DWORDS; ++index) {
        words[index] = 0ul;
    }
    v9x_eg_pm4_set_context(stream, EG_CB_COLOR0_BASE, words,
                           EG_CB_COLOR0_DWORDS);
    v9x_eg_pm4_set_context1(stream, EG_CB_TARGET_MASK,
                            (state->write_alpha != 0ul ? EG_CB_WRITE_RGBA
                                                       : EG_CB_WRITE_RGB) &
                            ~state->masked_channels);
    v9x_eg_pm4_set_context1(stream, EG_CB_BLEND0_CONTROL,
                            state->blend_control);
    if (state->blend_constant != 0ul) {
        v9x_eg_pm4_set_context(stream, EG_CB_BLEND_RED, state->blend_color,
                               4ul);
    }
    /* A PS that kills needs KILL_ENABLE, and Z after the shader, as Mesa's
     * evergreen_update_db_shader_control sets them; otherwise the default
     * state's value, early Z then late. */
    if (state->ps_depth != 0ul) {
        /* A depth the shader makes: tested after it, and one export at a
         * time, as the same function has it. */
        words[0] = EG_DB_SHADER_Z_EXPORT |
                   (state->kill != 0ul ? EG_DB_SHADER_KILL_ENABLE : 0ul);
    } else {
        words[0] = state->kill != 0ul ? EG_DB_SHADER_KILL
                                      : EG_DB_SHADER_DEFAULT;
    }
    v9x_eg_pm4_set_context1(stream, EG_DB_SHADER_CONTROL, words[0]);

    /* The depth buffer: Z16 or Z24 1D tiled, its stencil plane beside it or
     * none, with the stencil bases on the Z base. Without a depth buffer, DB_Z_INFO keeps the default state's
     * INVALID format and the test is off. */
    if (state->has_depth != 0ul) {
        words[0] = (state->depth_32 != 0ul ? EG_DB_FORMAT_Z_24
                                           : EG_DB_FORMAT_Z_16) |
                   (V9X_EG_ARRAY_1D_TILED_THIN1 << 4);
        words[1] = 0ul;
        words[2] = v9x_eg_3d_base256(state->gpu_high, state->depth_gpu);
        words[3] = words[2];
        if (state->has_stencil != 0ul) {
            words[1] = EG_DB_STENCIL_8;
            words[3] = v9x_eg_3d_base256(state->gpu_high,
                                         state->stencil_gpu);
        }
        words[4] = words[2];
        words[5] = words[3];
        words[6] = ((state->depth_pitch >> 3) - 1ul) |
                   (((state->depth_height >> 3) - 1ul) << 11);
        words[7] = ((state->depth_pitch * state->depth_height) >> 6) - 1ul;
        v9x_eg_pm4_set_context(stream, EG_DB_Z_INFO, words,
                               EG_DB_Z_INFO_DWORDS);
    }
    v9x_eg_pm4_set_context1(stream, EG_DB_DEPTH_CONTROL,
                            state->has_depth != 0ul ?
                            state->depth_control : 0ul);
    if (state->has_stencil != 0ul) {
        /* The reference, the mask read and the mask written; _BF's alike. */
        words[0] = (state->stencil_ref & 0xfful) |
                   ((state->stencil_mask & 0xfful) << 8) |
                   ((state->stencil_write_mask & 0xfful) << 16);
        words[1] = words[0];
        v9x_eg_pm4_set_context(stream, EG_DB_STENCILREFMASK, words, 2ul);
    }
    if (state->poly_offset != 0ul) {
        /* CLAMP 0 is no clamp; then the front's scale and offset, and the
         * back's. */
        words[0] = state->poly_db_bits & 0xfful;
        words[1] = 0ul;
        words[2] = state->poly_scale;
        words[3] = state->poly_units;
        words[4] = state->poly_scale;
        words[5] = state->poly_units;
        v9x_eg_pm4_set_context(stream, EG_PA_SU_POLY_OFFSET_DB_FMT_CNTL,
                               words, 6ul);
        v9x_eg_pm4_set_context1(stream, EG_PA_SU_SC_MODE_CNTL,
                                EG_SC_MODE_POLY_OFFSET);
    }
    v9x_eg_pm4_set_context1(stream, EG_SX_ALPHA_TEST_CONTROL,
                            state->alpha_test_control);
    v9x_eg_pm4_set_context1(stream, EG_SX_ALPHA_REF, state->alpha_ref);

    /* set_scissors: the screen scissor at the target, the generic and
     * window scissors at the draw's rectangle. */
    v9x_eg_3d_scissor(stream, EG_PA_SC_SCREEN_SCISSOR_TL, 0ul,
                      state->target_pitch | (state->target_height << 16));
    tl = state->scissor_left | (state->scissor_top << 16);
    br = state->scissor_right | (state->scissor_bottom << 16);
    v9x_eg_3d_scissor(stream, EG_PA_SC_GENERIC_SCISSOR_TL,
                      tl | EG_WINDOW_OFFSET_DISABLE, br);
    v9x_eg_3d_scissor(stream, EG_PA_SC_WINDOW_SCISSOR_TL,
                      tl | EG_WINDOW_OFFSET_DISABLE, br);

    /* set_vtx_resource, then the texture cache (Cedar has no vertex
     * cache) invalidated over the vertices. */
    if (state->own_vertices == 0ul) {
        v9x_eg_3d_vertex_buffer(stream, 0ul, state->gpu_high,
                                state->vertex_gpu, state->vertex_bytes,
                                state->vertex_stride);
        v9x_eg_pm4_surface_sync(stream, state->vertex_cache != 0ul ?
                                        V9X_EG_SYNC_VC_ACTION :
                                        V9X_EG_SYNC_TC_ACTION,
                                state->vertex_bytes, state->gpu_high,
                                state->vertex_gpu);
    }
    return stream->overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY
                                   : V9X_STATUS_OK;
}

/* evergreend.h, and evergreen_emit_constant_buffers for the units: both the
 * size and the address count 256 bytes. */
#define EG_SQ_ALU_CONST_BUFFER_SIZE_PS_0 0x28140ul
#define EG_SQ_ALU_CONST_CACHE_PS_0       0x28940ul
#define EG_CB_COLOR0_INFO           0x28c70ul
#define EG_CB_COMP_SWAP_ALT         0x00008000ul /* COMP_SWAP(1) << 15 */
#define EG_CB_COMP_SWAP_STD_REV     0x00010000ul /* COMP_SWAP(2) << 15 */
#define EG_PS11_EXPORTS_MAX         11ul
#define EG_SEMANTICS_PER_ID         4ul
#define EG_PS11_IDS                 3ul
#define EG_RESOURCE_DWORDS          8ul
#define EG_SAMPLER_DWORDS           3ul
/* WORD4 for signed texels: every FORMAT_COMP signed, NUM_FORMAT_ALL NORM
 * and SRF_MODE_ALL zero (ZERO_CLAMP_MINUS_ONE, so -128 is -1 as in
 * Direct3D; linux evergreend.h, SQ_TEX_RESOURCE_WORD4). An 8_8 has 0 for
 * blue and 1 for alpha, as vi_3d.c's. */
#define EG_TEX_SIGNED               0x00000055ul
#define EG_TEX_SWIZZLE_XY01         ((0ul << 16) | (1ul << 19) | (4ul << 22) | (5ul << 25))
#define EG_TEX_SWIZZLE_ZYX1         ((2ul << 16) | (1ul << 19) | (0ul << 22) | (5ul << 25))

static int v9x_eg_3d_ps11_valid(const struct v9x_eg_3d_ps11 *ps11)
{
    const struct v9x_eg_3d_texture *texture;
    v9x_u32 n;

    if (ps11->export_count == 0ul ||
        ps11->export_count > EG_PS11_EXPORTS_MAX ||
        ps11->input_count == 0ul ||
        ps11->input_count > V9X_EG_PS11_INPUTS_MAX ||
        ps11->constants_bytes == 0ul ||
        (ps11->constants_gpu & (V9X_EG_CONSTANTS_ALIGN - 1ul)) != 0ul ||
        ps11->position > EG_SPI_LOADED_REGISTERS ||
        ps11->face > EG_SPI_LOADED_REGISTERS) {
        return 0;
    }
    for (n = 0ul; n < ps11->input_count; ++n) {
        if (ps11->input[n] >= ps11->export_count) {
            return 0;
        }
    }
    for (n = 0ul; n < V9X_EG_PS11_STAGES; ++n) {
        if ((ps11->textures & (1ul << n)) == 0ul) {
            continue;
        }
        texture = &ps11->texture[n];
        if (!v9x_eg_3d_aligned(texture->gpu) ||
            texture->width == 0ul || texture->height == 0ul ||
            texture->width > EG_SCISSOR_MAX ||
            texture->height > EG_SCISSOR_MAX ||
            (texture->format == V9X_EG_COLOR_8_8 && texture->snorm == 0ul) ||
            (texture->snorm != 0ul && texture->format != V9X_EG_COLOR_8_8 &&
             texture->format != V9X_EG_COLOR_8_8_8_8) ||
            texture->pitch < texture->width || texture->levels == 0ul ||
            texture->levels > V9X_EG_MIP_LEVELS_MAX) {
            return 0;
        }
        if ((texture->cube != 0ul && (texture->width != texture->height ||
                                      texture->depth != 0ul)) ||
            (texture->depth != 0ul &&
             V9X_EG_FORMAT_IS_BC(texture->format))) {
            return 0;
        }
        if (!v9x_eg_3d_pitch_valid(texture->format, texture->pitch,
                                   texture->levels > 1ul ||
                                   texture->cube != 0ul ||
                                   texture->depth != 0ul ? 1ul : 0ul) ||
            (texture->levels > 1ul &&
             !v9x_eg_3d_aligned(texture->mip_gpu))) {
            return 0;
        }
    }
    return 1;
}

/*
 * A shader stage's constant buffer 0: its size and its address, always the
 * two of them and always here, ahead of the sync that drops the constant
 * cache, whatever a shadow knows. Filtered as the other registers are, so
 * that the size is left out when it is the last draw's and both come after
 * that sync, the HD 5450 drew Far Cry with other constants: hills gone, the
 * gun white. Of seven groups of registers put whether known or not, this one
 * alone cured it. Why is not known; V9XD9's ConstRun does not show it (docs\
 * decisions\2026-12-30-hd5450-far-cry-frame-time.md).
 */
static void v9x_eg_3d_constants(struct v9x_eg_pm4 *stream, v9x_u32 size_reg,
                                v9x_u32 address_reg, v9x_u32 bytes,
                                v9x_u32 gpu_high, v9x_u32 gpu)
{
    struct v9x_eg_pm4_shadow *shadow = stream->shadow;

    stream->shadow = 0;
    v9x_eg_pm4_set_context1(stream, size_reg,
                            (bytes + V9X_EG_CONSTANTS_ALIGN - 1ul) /
                            V9X_EG_CONSTANTS_ALIGN);
    v9x_eg_pm4_set_context1(stream, address_reg,
                            v9x_eg_3d_base256(gpu_high, gpu));
    stream->shadow = shadow;
}

v9x_status v9x_eg_3d_build_ps11(const struct v9x_eg_3d_state *state,
                                const struct v9x_eg_3d_ps11 *ps11,
                                struct v9x_eg_pm4 *stream)
{
    const struct v9x_eg_3d_texture *texture;
    v9x_u32 id[EG_PS11_IDS];
    v9x_u32 values[4];
    v9x_u32 packet;
    v9x_u32 n;

    if (state == 0 || ps11 == 0 || stream == 0 ||
        !v9x_eg_3d_ps11_valid(ps11)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* Export n carries semantic n, whether the program reads it or not,
     * and input n takes the semantic the program names. */
    for (n = 0ul; n < EG_PS11_IDS; ++n) {
        id[n] = 0ul;
    }
    for (n = 0ul; n < ps11->export_count; ++n) {
        id[n / EG_SEMANTICS_PER_ID] |=
            n << (EG_SPI_SEMANTIC_BITS * (n % EG_SEMANTICS_PER_ID));
    }
    v9x_eg_pm4_set_context(stream, EG_SPI_VS_OUT_ID_0, id, EG_PS11_IDS);
    v9x_eg_pm4_set_context1(stream, EG_SPI_VS_OUT_CONFIG,
                            (ps11->export_count - 1ul) << 1);
    for (n = 0ul; n < ps11->input_count; ++n) {
        v9x_eg_pm4_set_context1(stream, EG_SPI_PS_INPUT_CNTL_0 + 4ul * n,
                                ps11->input[n] | EG_SPI_PS_INPUT_DEFAULT_1);
    }
    v9x_eg_pm4_set_context1(stream, EG_SPI_PS_IN_CONTROL_0,
                            ps11->input_count |
                            (ps11->position != 0ul ?
                             EG_SPI_POSITION_ENA |
                             ((ps11->position - 1ul) <<
                              EG_SPI_POSITION_ADDR_SHIFT) : 0ul) |
                            (state->perspective != 0ul ?
                             EG_SPI_PERSP_GRADIENT_ENA :
                             EG_SPI_LINEAR_GRADIENT_ENA));
    if (ps11->position != 0ul) {
        v9x_eg_pm4_set_context1(stream, EG_SPI_INPUT_Z, EG_SPI_PROVIDE_Z);
    }
    if (ps11->face != 0ul) {
        v9x_eg_pm4_set_context1(stream, EG_SPI_PS_IN_CONTROL_1,
                                EG_SPI_FRONT_FACE_ENA |
                                ((ps11->face - 1ul) <<
                                 EG_SPI_FRONT_FACE_ADDR_SHIFT));
    }
    /* The constant colour as this shader exports, red first. */
    if (state->blend_constant != 0ul) {
        values[0] = state->blend_color[2];
        values[1] = state->blend_color[1];
        values[2] = state->blend_color[0];
        values[3] = state->blend_color[3];
        v9x_eg_pm4_set_context(stream, EG_CB_BLEND_RED, values, 4ul);
    }

    v9x_eg_pm4_set_context1(stream, EG_CB_COLOR0_INFO,
                            (state->target_format << 2) |
                            (V9X_EG_ARRAY_LINEAR_GENERAL << 8) |
                            (state->target_format == V9X_EG_COLOR_5_6_5 ?
                             EG_CB_COMP_SWAP_STD_REV : EG_CB_COMP_SWAP_ALT) |
                            EG_CB_SOURCE_FORMAT_NORM);

    /* The mask is of the shader's channels, before COMP_SWAP: red and blue
     * the other way round from v9x_eg_3d_build_state's. */
    if (state->masked_channels != 0ul) {
        v9x_eg_pm4_set_context1(
            stream, EG_CB_TARGET_MASK,
            (state->write_alpha != 0ul ? EG_CB_WRITE_RGBA : EG_CB_WRITE_RGB) &
            ~((state->masked_channels & V9X_EG_CHANNEL_GREEN) |
              ((state->masked_channels & V9X_EG_CHANNEL_RED) != 0ul ?
               V9X_EG_CHANNEL_BLUE : 0ul) |
              ((state->masked_channels & V9X_EG_CHANNEL_BLUE) != 0ul ?
               V9X_EG_CHANNEL_RED : 0ul)));
    }

    /* The table, then the shader caches, which hold constants too. */
    v9x_eg_3d_constants(stream, EG_SQ_ALU_CONST_BUFFER_SIZE_PS_0,
                        EG_SQ_ALU_CONST_CACHE_PS_0, ps11->constants_bytes,
                        state->gpu_high, ps11->constants_gpu);
    v9x_eg_pm4_surface_sync(stream, V9X_EG_SYNC_SH_ACTION |
                                    V9X_EG_SYNC_TC_ACTION,
                            EG_SYNC_ALL, 0ul, 0ul);

    for (n = 0ul; n < V9X_EG_PS11_STAGES; ++n) {
        if ((ps11->textures & (1ul << n)) == 0ul) {
            continue;
        }
        texture = &ps11->texture[n];
        packet = stream->count;
        v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_RESOURCE,
                                              EG_RESOURCE_DWORDS + 1ul));
        v9x_eg_pm4_put(stream, n * EG_RESOURCE_DWORDS);
        v9x_eg_pm4_put(stream, (texture->cube != 0ul ? EG_TEX_DIM_CUBEMAP :
                                texture->depth != 0ul ? EG_TEX_DIM_3D :
                                                        EG_TEX_DIM_2D) |
                       (((texture->pitch >> 3) - 1ul) <<
                        EG_TEX_PITCH_SHIFT) |
                       ((texture->width - 1ul) << EG_TEX_WIDTH_SHIFT));
        v9x_eg_pm4_put(stream, (texture->height - 1ul) |
                       (texture->depth != 0ul ?
                        (texture->depth - 1ul) << EG_TEX_DEPTH_SHIFT : 0ul) |
                       (v9x_eg_3d_array_mode(
                            texture->format,
                            texture->levels > 1ul || texture->cube != 0ul ||
                            texture->depth != 0ul ? 1ul : 0ul) <<
                        EG_TEX_ARRAY_MODE_SHIFT));
        v9x_eg_pm4_put(stream, v9x_eg_3d_base256(state->gpu_high,
                                                 texture->gpu));
        v9x_eg_pm4_put(stream, v9x_eg_3d_base256(state->gpu_high,
                                                 texture->levels > 1ul ?
                                                 texture->mip_gpu :
                                                 texture->gpu));
        v9x_eg_pm4_put(stream, texture->snorm != 0ul ?
                               EG_TEX_SIGNED |
                               (texture->format == V9X_EG_COLOR_8_8 ?
                                EG_TEX_SWIZZLE_XY01 : EG_TEX_SWIZZLE_XYZW) :
                               texture->format == V9X_EG_FORMAT_16 ?
                               EG_TEX_SWIZZLE_XXX1 :
                               V9X_EG_FORMAT_IS_BC(texture->format) ?
                               EG_TEX_SWIZZLE_XYZW :
                               texture->format == V9X_EG_COLOR_5_6_5 ||
                               texture->opaque != 0ul ?
                               EG_TEX_SWIZZLE_ZYX1 : EG_TEX_SWIZZLE_ZYXW);
        v9x_eg_pm4_put(stream, (texture->levels - 1ul) |
                               (texture->cube != 0ul ?
                                (V9X_EG_CUBE_FACES - 1ul) <<
                                EG_TEX_LAST_ARRAY_SHIFT : 0ul));
        v9x_eg_pm4_put(stream, 0ul);
        v9x_eg_pm4_put(stream, texture->format | EG_TEX_VALID_TEXTURE);
        v9x_eg_shadow_resource(stream, packet, n);
        packet = stream->count;
        v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_SET_SAMPLER,
                                              EG_SAMPLER_DWORDS + 1ul));
        v9x_eg_pm4_put(stream, n * EG_SAMPLER_DWORDS);
        v9x_eg_pm4_put(stream, texture->sampler_word0 |
                               (texture->levels > 1ul ?
                                (texture->mip_filter & 3ul) <<
                                EG_SAMPLER_MIP_SHIFT : 0ul));
        v9x_eg_pm4_put(stream, ((texture->levels - 1ul) * EG_LOD_ONE) <<
                               EG_SAMPLER_MAX_LOD_SHIFT);
        v9x_eg_pm4_put(stream, texture->lod_bias & EG_SAMPLER_LOD_BIAS_MASK);
        v9x_eg_shadow_sampler(stream, packet, n);
        v9x_eg_3d_border(stream, n, texture->sampler_word0, texture->border);
    }
    return stream->overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY
                                   : V9X_STATUS_OK;
}

/* evergreend.h's again, and Mesa's evergreen_state.c for their use. */
#define EG_SQ_ALU_CONST_BUFFER_SIZE_VS_0 0x28180ul
#define EG_SQ_ALU_CONST_CACHE_VS_0       0x28980ul
#define EG_PA_SC_VPORT_ZMIN_0       0x282d0ul
#define EG_PA_CL_VPORT_XSCALE       0x2843cul
#define EG_SPI_INTERP_CONTROL_0     0x286d4ul
#define EG_SPI_FLAT_SHADE_ENA       0x00000001ul
#define EG_SPI_PS_INPUT_FLAT        0x00000400ul
#define EG_PA_CL_CLIP_CNTL          0x28810ul
/* DX_CLIP_SPACE_DEF (z from 0 to w) and DX_LINEAR_ATTR_CLIP_ENA; then
 * ZCLIP_NEAR_DISABLE and _FAR_DISABLE. CLIP_DISABLE, which the default
 * state sets, is clear. */
#define EG_CLIP_DIRECT3D            0x01080000ul
#define EG_CLIP_NO_Z                0x0c000000ul
/* The user clip planes, X Y Z W each, and UCP_ENA_n (PA_CL_CLIP_CNTL bit
 * n): the card cuts where the position times the plane is below 0. Linux's
 * reg_srcs/evergreen; r600g uses them so (evergreen_state.c). */
#define EG_PA_CL_UCP_0_X            0x285bcul
#define EG_CLIP_PLANES              6ul
/* PA_CL_VTE_CNTL: the six scales and offsets, and VTX_W0_FMT, the
 * position's w being w and not one over it. */
#define EG_VTE_VIEWPORT             0x0000043ful
/* PA_SU_SC_MODE_CNTL's culls: the default state's FACE makes a clockwise
 * triangle the front. */
#define EG_SC_MODE_DEFAULT          0x00000004ul
#define EG_SC_MODE_CULL_FRONT       0x00000001ul
#define EG_SC_MODE_CULL_BACK        0x00000002ul
#define EG_D3DCULL_CW               2ul
#define EG_D3DCULL_CCW              3ul
#define EG_FLAT_EXPORTS             2ul
#define EG_DI_SRC_SEL_DMA           0ul

v9x_status v9x_eg_3d_build_vertex(const struct v9x_eg_3d_state *state,
                                  const struct v9x_eg_3d_ps11 *ps11,
                                  const struct v9x_eg_3d_vertex *vertex,
                                  struct v9x_eg_pm4 *stream)
{
    v9x_u32 n;

    if (state == 0 || ps11 == 0 || vertex == 0 || stream == 0 ||
        state->own_vertices == 0ul || state->perspective == 0ul ||
        vertex->count == 0ul ||
        vertex->primitive < V9X_EG_PRIM_LINE_LIST ||
        vertex->primitive > V9X_EG_PRIM_TRIANGLE_STRIP ||
        (vertex->indexed != 0ul && (vertex->index_gpu & 1ul) != 0ul) ||
        (vertex->constants_gpu & (V9X_EG_CONSTANTS_ALIGN - 1ul)) != 0ul ||
        vertex->planes > EG_CLIP_PLANES) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (n = 0ul; n < V9X_EG_VERTEX_BUFFERS; ++n) {
        if ((vertex->buffers & (1ul << n)) != 0ul &&
            ((vertex->buffer[n].gpu & 3ul) != 0ul ||
             vertex->buffer[n].bytes == 0ul ||
             vertex->buffer[n].stride > V9X_EG_VERTEX_STRIDE_MAX)) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
    }

    for (n = 0ul; n < V9X_EG_VERTEX_BUFFERS; ++n) {
        if ((vertex->buffers & (1ul << n)) != 0ul) {
            v9x_eg_3d_vertex_buffer(stream, n, state->gpu_high,
                                    vertex->buffer[n].gpu,
                                    vertex->buffer[n].bytes,
                                    vertex->buffer[n].stride);
        }
    }
    if (vertex->constants_bytes != 0ul) {
        v9x_eg_3d_constants(stream, EG_SQ_ALU_CONST_BUFFER_SIZE_VS_0,
                            EG_SQ_ALU_CONST_CACHE_VS_0,
                            vertex->constants_bytes, state->gpu_high,
                            vertex->constants_gpu);
    }
    v9x_eg_pm4_surface_sync(stream, V9X_EG_SYNC_SH_ACTION |
                                    V9X_EG_SYNC_TC_ACTION |
                                    (state->vertex_cache != 0ul ?
                                     V9X_EG_SYNC_VC_ACTION : 0ul),
                            EG_SYNC_ALL, 0ul, 0ul);

    v9x_eg_pm4_set_context(stream, EG_PA_CL_VPORT_XSCALE, vertex->viewport,
                           6ul);
    v9x_eg_pm4_set_context(stream, EG_PA_SC_VPORT_ZMIN_0, vertex->z_range,
                           2ul);
    v9x_eg_pm4_set_context1(stream, EG_PA_CL_VTE_CNTL, EG_VTE_VIEWPORT);
    if (vertex->planes != 0ul) {
        v9x_eg_pm4_set_context(stream, EG_PA_CL_UCP_0_X, vertex->plane[0],
                               vertex->planes * 4ul);
    }
    v9x_eg_pm4_set_context1(stream, EG_PA_CL_CLIP_CNTL, EG_CLIP_DIRECT3D |
                            (vertex->z_clip != 0ul ? 0ul : EG_CLIP_NO_Z) |
                            ((1ul << vertex->planes) - 1ul));
    v9x_eg_pm4_set_context1(stream, EG_PA_SU_SC_MODE_CNTL,
                            (state->poly_offset != 0ul ?
                             EG_SC_MODE_POLY_OFFSET : EG_SC_MODE_DEFAULT) |
                            (vertex->cull == EG_D3DCULL_CW ?
                             EG_SC_MODE_CULL_FRONT :
                             vertex->cull == EG_D3DCULL_CCW ?
                             EG_SC_MODE_CULL_BACK : 0ul));
    if (vertex->flat != 0ul) {
        v9x_eg_pm4_set_context1(stream, EG_SPI_INTERP_CONTROL_0,
                                EG_SPI_FLAT_SHADE_ENA);
        for (n = 0ul; n < ps11->input_count; ++n) {
            if (ps11->input[n] < EG_FLAT_EXPORTS) {
                v9x_eg_pm4_set_context1(
                    stream, EG_SPI_PS_INPUT_CNTL_0 + 4ul * n,
                    ps11->input[n] | EG_SPI_PS_INPUT_DEFAULT_1 |
                    EG_SPI_PS_INPUT_FLAT);
            }
        }
    }
    return stream->overflow != 0ul ? V9X_STATUS_INSUFFICIENT_MEMORY
                                   : V9X_STATUS_OK;
}

void v9x_eg_3d_draw_vertex(struct v9x_eg_pm4 *stream,
                           const struct v9x_eg_3d_vertex *vertex,
                           v9x_u32 gpu_high)
{
    if (stream->shadow != 0) {
        v9x_eg_shadow_commit(stream);
    }
    v9x_eg_pm4_set_config1(stream, V9X_EG_VGT_PRIMITIVE_TYPE,
                           vertex->primitive);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_INDEX_TYPE, 1ul));
    v9x_eg_pm4_put(stream, EG_DI_INDEX_SIZE_16_BIT);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_NUM_INSTANCES, 1ul));
    v9x_eg_pm4_put(stream, 1ul);
    if (vertex->indexed != 0ul) {
        v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_DRAW_INDEX, 4ul));
        v9x_eg_pm4_put(stream, vertex->index_gpu);
        v9x_eg_pm4_put(stream, gpu_high & EG_ADDRESS_HIGH_MASK);
        v9x_eg_pm4_put(stream, vertex->count);
        v9x_eg_pm4_put(stream, EG_DI_SRC_SEL_DMA);
        return;
    }
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_DRAW_INDEX_AUTO, 2ul));
    v9x_eg_pm4_put(stream, vertex->count);
    v9x_eg_pm4_put(stream, EG_DI_SRC_SEL_AUTO_INDEX);
}

void v9x_eg_3d_draw(struct v9x_eg_pm4 *stream, v9x_u32 vertex_count)
{
    if (stream->shadow != 0) {
        v9x_eg_shadow_commit(stream);
    }
    v9x_eg_pm4_set_config1(stream, V9X_EG_VGT_PRIMITIVE_TYPE,
                           EG_DI_PT_TRILIST);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_INDEX_TYPE, 1ul));
    v9x_eg_pm4_put(stream, EG_DI_INDEX_SIZE_16_BIT);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_NUM_INSTANCES, 1ul));
    v9x_eg_pm4_put(stream, 1ul);
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_DRAW_INDEX_AUTO, 2ul));
    v9x_eg_pm4_put(stream, vertex_count);
    v9x_eg_pm4_put(stream, EG_DI_SRC_SEL_AUTO_INDEX);
}

void v9x_eg_3d_flush(struct v9x_eg_pm4 *stream)
{
    v9x_eg_pm4_surface_sync(stream,
                            V9X_EG_SYNC_CB_ACTION | V9X_EG_SYNC_CB0_DEST_BASE |
                            V9X_EG_SYNC_DB_ACTION | V9X_EG_SYNC_DB_DEST_BASE |
                            V9X_EG_SYNC_TC_ACTION,
                            EG_SYNC_ALL, 0ul, 0ul);
}

void v9x_eg_3d_fence(struct v9x_eg_pm4 *stream, v9x_u32 value)
{
    v9x_eg_pm4_set_config1(stream, V9X_EG_SCRATCH_REG0, value);
}

void v9x_eg_3d_fence_memory(struct v9x_eg_pm4 *stream, v9x_u32 gpu_high,
                            v9x_u32 gpu_low, v9x_u32 value)
{
    v9x_eg_pm4_put(stream, v9x_eg_packet3(V9X_EG_P3_EVENT_WRITE_EOP, 5ul));
    v9x_eg_pm4_put(stream, V9X_EG_EOP_CACHE_FLUSH_AND_INV_TS);
    v9x_eg_pm4_put(stream, gpu_low & ~3ul);
    v9x_eg_pm4_put(stream, (gpu_high & 0xfful) | V9X_EG_EOP_DATA_SEL_LOW);
    v9x_eg_pm4_put(stream, value);
    v9x_eg_pm4_put(stream, 0ul);
}
