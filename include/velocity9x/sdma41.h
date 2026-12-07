/*
 * SDMA 4.1 (the Cezanne's SDMA0) packets for Evergreen's DirectDraw
 * plans (src\chipsets\ati\soc15\sdma41.c, pure).
 *
 * SDMA 4's CONST_FILL and COPY_LINEAR are SDMA 3's (vi_sdma.h) with one
 * difference: the byte count is written minus one (Linux v6.12
 * sdma_v4_0_emit_fill_buffer and _emit_copy_buffer; sdma_v3_0 writes the
 * count itself). FENCE, NOP and the ring padding are unchanged, so
 * v9x_vi_sdma_fence and v9x_vi_sdma_pad serve SDMA 4.1 as they are.
 * V9XRNPS's SDMA0 test ran a 4 KiB fill, a 4 KiB copy and a fence of this
 * form byte-exact on M-VEYK4N at boot 62
 * (docs\decisions\2026-12-06-cezanne-psp-ring.md); its fill value was
 * byte-uniform, so the fill-size field is not yet measured on SDMA 4.1.
 */
#ifndef VELOCITY9X_SDMA41_H
#define VELOCITY9X_SDMA41_H

#include "velocity9x/vi_sdma.h"

/* One row of PLAN as SDMA 4.1 packets into OUT (room for
 * V9X_VI_SDMA_ROW_DWORDS_MAX). Returns the dwords written, 0 for a plan
 * v9x_vi_sdma_plan_check refuses or a row out of range. */
v9x_u32 v9x_sdma41_plan_row(const struct v9x_eg_dma_plan *plan,
                            v9x_u32 index, v9x_u32 address_high,
                            v9x_u32 *out);

#endif
