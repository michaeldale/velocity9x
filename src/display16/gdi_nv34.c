/*
 * GDI fills and copies on the GeForce FX 5200's engine (NV34): the channel
 * test and the submission for gdi_accel.c's NV34 arm.
 *
 * The HAL builds the channel (engines\eng_nv34.c) and this side only draws
 * on it, as the GT218's arm does. Both sides wait for idle, then write at
 * PFIFO's PUT and wait for PUT to show the kick, so neither keeps a
 * position of its own; both run under the Win16 mutex, as the GT218's and
 * Gen3's producers do (gdi_gen3.c).
 *
 * NV34CODE, with nv34_2d.c's builders: _TEXT has no room (the nvidia
 * driver's went 1,007 bytes past its budget with the arm in gdi_accel.c).
 * Nothing here calls into _TEXT, only runtime.asm's far entries, and
 * nothing multiplies or divides 32-bit values (no clibc helper).
 */
#include "gdi_nv34.h"

/* runtime.asm, nvidia family only (gdi_accel.c says what they reach). */
extern DWORD FAR PASCAL V9xNv3Read(DWORD offset);
extern void FAR PASCAL V9xNv3Write(DWORD offset, DWORD value);
extern void FAR PASCAL V9xNv3FbWrite(DWORD offset, DWORD value);
extern void FAR PASCAL V9xWcDrain(void);

/* A kick shows in PFIFO's PUT at once on the GT218 (gdi_accel.c), and the
 * wrap's idle wait is one jump and eight zero words; these only have to
 * end. */
#define V9X_GDI_NV34_PUT_SPINS  0x00010000ul
#define V9X_GDI_NV34_IDLE_SPINS 0x00100000ul

WORD V9X_NV34_FAR v9x_gdi_nv34_prepare(DWORD base, DWORD pitch,
                                       DWORD surface_bytes,
                                       WORD bytes_per_pixel, WORD copy,
                                       WORD source_x, WORD source_y,
                                       WORD destination_x,
                                       WORD destination_y, WORD width,
                                       WORD height, DWORD color,
                                       struct v9x_nv34_op *op)
{
    if (copy != 0u) {
        struct v9x_nv34_copy request;

        request.limit_bytes = surface_bytes;
        request.source_offset = base;
        request.source_pitch_bytes = pitch;
        request.destination_offset = base;
        request.destination_pitch_bytes = pitch;
        request.bytes_per_pixel = bytes_per_pixel;
        request.source_left = source_x;
        request.source_top = source_y;
        request.destination_left = destination_x;
        request.destination_top = destination_y;
        request.width = width;
        request.height = height;
        return v9x_nv34_build_copy(&request, op) == V9X_STATUS_OK ? 1u : 0u;
    } else {
        struct v9x_nv34_fill request;

        request.limit_bytes = surface_bytes;
        request.target_offset = base;
        request.pitch_bytes = pitch;
        request.bytes_per_pixel = bytes_per_pixel;
        request.left = destination_x;
        request.top = destination_y;
        request.width = width;
        request.height = height;
        request.color = color;
        return v9x_nv34_build_fill(&request, op) == V9X_STATUS_OK ? 1u : 0u;
    }
}

WORD V9X_NV34_FAR v9x_gdi_nv34_live(DWORD reserve)
{
    if (reserve == 0ul) {
        return 0u;
    }
    return V9xNv3Read(V9X_NV34_PRAMIN + V9X_NV34_RAMHT_INSTANCE) ==
               V9X_NV34_RAMHT_FIRST &&
           V9xNv3Read(V9X_NV34_PRAMIN + V9X_NV34_PUSH_DMA_INSTANCE) ==
               V9X_NV34_PUSH_DMA_CLASS &&
           V9xNv3Read(V9X_NV34_PRAMIN + V9X_NV34_PUSH_DMA_INSTANCE + 8ul) ==
               (reserve | 2ul) &&
           V9xNv3Read(V9X_NV34_PFIFO_RAMHT) == V9X_NV34_RAMHT_VALUE &&
           V9xNv3Read(V9X_NV34_CACHE1_PUSH1) == V9X_NV34_PUSH1_VALUE &&
           V9xNv3Read(V9X_NV34_CACHE1_DMA_INST) == V9X_NV34_DMA_INST_VALUE &&
           (V9xNv3Read(V9X_NV34_PMC_ENABLE) & V9X_NV34_ENABLE_ENGINES) ==
               V9X_NV34_ENABLE_ENGINES;
}

/* USER PUT, after the write-combining buffers have emptied, then a wait
 * for PFIFO's PUT to show it. put is in dwords. */
static WORD v9x_gdi_nv34_kick(DWORD put)
{
    DWORD bytes = put << 2;
    DWORD spins = V9X_GDI_NV34_PUT_SPINS;

    V9xWcDrain();
    V9xNv3Write(V9X_NV34_USER_PUT, bytes);
    while (V9xNv3Read(V9X_NV34_CACHE1_DMA_PUT) != bytes) {
        if (spins-- == 0ul) {
            return 0u;
        }
    }
    return 1u;
}

/* eng_nv34.c's idle test, bounded. */
static WORD v9x_gdi_nv34_wait_idle(void)
{
    DWORD spins = V9X_GDI_NV34_IDLE_SPINS;

    while (spins-- != 0ul) {
        if (V9xNv3Read(V9X_NV34_USER_GET) ==
                V9xNv3Read(V9X_NV34_CACHE1_DMA_PUT) &&
            V9xNv3Read(V9X_NV34_PGRAPH_STATUS) == 0ul) {
            return 1u;
        }
    }
    return 0u;
}

WORD V9X_NV34_FAR v9x_gdi_nv34_submit(DWORD reserve,
                                      const struct v9x_nv34_op *op)
{
    DWORD put = V9xNv3Read(V9X_NV34_CACHE1_DMA_PUT) >> 2;
    DWORD index;

    if (put < V9X_NV34_PUSH_SKIPS || put >= V9X_NV34_PUSH_DWORDS) {
        return V9X_GDI_NV34_FAILED;
    }
    if (put + op->count + 1ul >= V9X_NV34_PUSH_DWORDS) {
        V9xNv3FbWrite(reserve + (put << 2), V9X_NV34_PUSH_JUMP_0);
        if (v9x_gdi_nv34_kick(V9X_NV34_PUSH_SKIPS) == 0u ||
            v9x_gdi_nv34_wait_idle() == 0u) {
            return V9X_GDI_NV34_FAILED;
        }
        put = V9X_NV34_PUSH_SKIPS;
    }
    for (index = 0ul; index < op->count; ++index) {
        V9xNv3FbWrite(reserve + ((put + index) << 2), op->words[index]);
    }
    return v9x_gdi_nv34_kick(put + op->count) != 0u ? V9X_GDI_NV34_DONE
                                                    : V9X_GDI_NV34_FAILED;
}
