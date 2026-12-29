/*
 * Reading write-combined memory with SSE4.1's streaming load.
 *
 * An ordinary load from uncached or write-combined memory is one trip across
 * the bus for the 1 to 4 bytes it asks for. MOVNTDQA from write-combined
 * memory fetches the whole 64-byte line into a buffer and serves the next
 * three loads from it (Intel SDM vol. 1, 12.10.3). From uncached memory it is
 * an ordinary 16-byte load, which is still four times as wide.
 *
 * Only where the CPU has it and Windows has SSE on: the caller checks
 * (v9x_hal_stream_read, ddhal_core.c). Opcode bytes, as the assembler in
 * Open Watcom does not know the instruction.
 */
#ifndef VELOCITY9X_STREAM_READ_H
#define VELOCITY9X_STREAM_READ_H

#include "velocity9x/types.h"

/* CPUID.01h ECX[19]. */
#define V9X_CPUID1_ECX_SSE41 0x00080000ul

/*
 * `blocks` (at least 1) of 16 bytes; both ends on a 16-byte boundary.
 *   L: movntdqa xmm0,[esi] / movdqa [edi],xmm0
 *      add esi,16 / add edi,16 / dec ecx / jnz L
 */
static void v9x_stream_read_blocks(v9x_u8 *to, const v9x_u8 *from,
                                   v9x_u32 blocks);
#pragma aux v9x_stream_read_blocks = \
    0x66 0x0f 0x38 0x2a 0x06 \
    0x66 0x0f 0x7f 0x07 \
    0x83 0xc6 0x10 \
    0x83 0xc7 0x10 \
    0x49 \
    0x75 0xee \
    parm [edi] [esi] [ecx] modify exact [esi edi ecx];

/*
 * MFENCE. A line fetched by a streaming load may stay in its buffer, and a
 * later one may be served from it although the engine has written the memory
 * since (same section). This goes before the first load of a copy.
 */
static void v9x_stream_fence(void);
#pragma aux v9x_stream_fence = 0x0f 0xae 0xf0 modify exact [];

#endif
