/*
 * Intel Gen7.5 (Haswell): the arithmetic of pipelined render submission.
 *
 * Phase 1 of docs\plans\intel-haswell-pipelined-submission.md. Pure: no
 * DDHAL header, so scripts\build-host.ps1 compiles it and
 * tests\host\test_intel_hsw_pipe.c holds it to the plan. d3d_hsw.c reads
 * the status page and the reserve and applies the answers, as enable16.c
 * applies src\common\mtrr.c's.
 *
 * The reserve (velocity9x\intel_hsw.h) keeps its 128 KB and its place; its
 * per-draw state, batch and vertex areas are cut in two, so the CPU can
 * fill one slot while the render engine reads the other. The slot is the
 * sequence's low bit. The sequence lives in the shared status page, so two
 * Direct3D processes alternate slots with no state of their own.
 *
 * The ring itself needs nothing new: Gen3's v9x_i9xx_ring_plan (i9xx_ring.c)
 * plans a submission against a fresh HEAD with the same rules this ring has,
 * and the host tests hold it to the Haswell case.
 */
#ifndef VELOCITY9X_INTEL_HSW_PIPE_H
#define VELOCITY9X_INTEL_HSW_PIPE_H

#include "velocity9x/types.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_hsw_eu.h"

/*
 * Sixteen slots, each a region of its own after the PS kernel cache, so up
 * to fifteen batches can be queued (2026-12-17: eight, then sixteen once
 * the frame's drains were gone and the CPU still waited on a full queue in
 * 3DMark 2001 SE's GPU-bound tests; with one, the render engine was found
 * idle at a quarter of the 4.8 M batch starts of a run). A power of two:
 * the slot is the sequence's low bits.
 */
#define V9X_HSW_PIPE_SLOTS 16ul
#define V9X_HSW_PIPE_EXTRA_OFF          ((v9x_u32)0x00050000ul)
/* Each of slots 2-7: a state area of 20 KB, a 12 KB batch and 64 KB of
 * vertices, so several draws can share one batch (d3d_hsw.c, the open
 * batch), then the slot's T&L data. */
#define V9X_HSW_PIPE_EXTRA_REGION       ((v9x_u32)0x00020000ul)
#define V9X_HSW_PIPE_EXTRA_BATCH        ((v9x_u32)0x00005000ul)
#define V9X_HSW_PIPE_EXTRA_BATCH_BYTES  ((v9x_u32)0x00003000ul)
#define V9X_HSW_PIPE_EXTRA_VERTEX       ((v9x_u32)0x00008000ul)
#define V9X_HSW_PIPE_EXTRA_VERTEX_AREA  ((v9x_u32)0x00010000ul)
#define V9X_HSW_PIPE_EXTRA_TNL          ((v9x_u32)0x00018000ul)

/*
 * Each slot's share of the reserve, as reserve offsets. The per-draw state
 * blocks sit below the kernel slots (state + 4000h, V9X_INTEL_HSW_KERNEL_OFF),
 * each 8 KB against the 1540h V9X_HSW_SHADE_STATE_BYTES uses; the batch area
 * and the vertex area are halved.
 */
#define V9X_HSW_PIPE_STATE_BLOCK_BYTES  ((v9x_u32)0x00002000ul)
#define V9X_HSW_PIPE_BATCH_BYTES        ((v9x_u32)0x00000800ul)
#define V9X_HSW_PIPE_VERTEX_BYTES       ((v9x_u32)0x00010000ul)

struct v9x_hsw_pipe_slot {
    v9x_u32 index;
    /* The block the batch names as its state base: its per-draw state at
     * the V9X_HSW_SHADE_* offsets from here. */
    v9x_u32 state_off;
    /* Bytes from state_off to the end of the state area, kernels included:
     * the state size the workload is given. */
    v9x_u32 state_span;
    /* The kernel area, as an offset from the reserve's start, which every
     * batch names as its instruction base (2026-12-17; it was the slot's
     * state base): a kernel in kernel slot k is at kernel_base + k *
     * V9X_INTEL_HSW_KERNEL_SLOT. */
    v9x_u32 kernel_base;
    v9x_u32 batch_off;
    v9x_u32 batch_bytes;
    v9x_u32 vertex_off;
    v9x_u32 vertex_bytes;
    /* Hardware T&L step 4: the slot's half of V9X_INTEL_HSW_TNL_OFF, a
     * reserve offset - the normals stream from tnl_off, the segments' push
     * constants from tnl_off + V9X_HSW_PIPE_TNL_NORMAL_BYTES. */
    v9x_u32 tnl_off;
    v9x_u32 tnl_bytes;
    /* 2026-12-17: the bytes from state_off, and from vertex_off, that
     * draws sharing the slot's batch may use; a slot of the first two has
     * room for one draw's, its state block and vertex_bytes. */
    v9x_u32 state_area;
    v9x_u32 vertex_area;
};

#define V9X_HSW_PIPE_TNL_BYTES        ((v9x_u32)0x00008000ul)
/* 480 normals of three floats (r3d_abi.h's vertex limit), whole pages'
 * worth of cache lines. */
#define V9X_HSW_PIPE_TNL_NORMAL_BYTES ((v9x_u32)0x00001800ul)

/* The slot sequence `sequence` is submitted from: its low bit. */
v9x_status v9x_intel_hsw_pipe_slot(v9x_u32 sequence,
                                   struct v9x_hsw_pipe_slot *slot);

/*
 * Whether the next sequence, sent + 1, may write its slot: the sequence
 * that last used that slot, sent + 1 - V9X_HSW_PIPE_SLOTS, has been stored
 * back. Equivalently, at most V9X_HSW_PIPE_SLOTS - 1 submissions are
 * outstanding. Wrapping 32-bit arithmetic; a
 * `done` ahead of `sent`, which only a corrupted status page can produce,
 * is never free.
 */
v9x_u16 v9x_intel_hsw_pipe_may_write(v9x_u32 sent, v9x_u32 done);

/* Every submitted sequence stored back: the render engine is idle. */
v9x_u16 v9x_intel_hsw_pipe_idle(v9x_u32 sent, v9x_u32 done);

/*
 * Whether a draw waits for its own sequence before returning (the plan's
 * decision 3). The 16-bit driver writes GDI and the software cursor into
 * the GDI primary with the CPU and no drain hook, so a draw into it must be
 * done before the call returns while GDI may draw. Every other target is
 * reached by the CPU only through Lock, Blt, the render interface's clear,
 * fallback and finish, all of which drain. The primary is
 * `primary_bytes` from offset 0; zero means unknown, and every draw waits.
 * The target's extent is pitch * height from its offset.
 */
v9x_u16 v9x_intel_hsw_pipe_draw_waits(v9x_u16 gdi_may_draw,
                                      v9x_u32 target_offset,
                                      v9x_u32 target_pitch,
                                      v9x_u32 target_height,
                                      v9x_u32 primary_bytes);

/*
 * Kernel-slot signatures, one per V9X_INTEL_HSW_KERNEL_SLOTS slot, in the
 * status page from dword V9X_HSW_PIPE_SIG_STATUS_DWORD. The slot index is a
 * function of the stages, specular and fog but not of the fog colour
 * (d3d_hsw.c, v9x_d3d_hsw_kernel_slot), so the same slot can hold different
 * words; a slot whose signature differs from the draw's must not be
 * rewritten while a batch that may execute it is outstanding.
 *
 * Word 0 packs the description with a valid bit, so the zeroed page a
 * ring open leaves never matches; words 1 to 3 are the fog colour, and zero
 * without fog, because the builder reads it only with fog (hsw_eu.c); word
 * 4 is the colour key. The fifth word (2026-12-27) grew the table down, to
 * end where the vertex-kernel tags start (d3d_hsw.c).
 */
#define V9X_HSW_PIPE_SIG_DWORDS        5ul
#define V9X_HSW_PIPE_SIG_VALID         ((v9x_u32)0x80000000ul)
#define V9X_HSW_PIPE_SIG_STATUS_DWORD  ((v9x_u32)0x0d0ul)

/*
 * The kernel slot a description's kernel lives in: a fixed function of the
 * stages, specular and fog, distinct for every description the builder
 * accepts (6 x 2 x 2 x 2 = 48), so no two descriptions share a slot and only
 * the fog colour can differ within one. The general combines and a colour
 * key do share (hsw_pipe.c); the signature tells them apart.
 */
v9x_u32 v9x_intel_hsw_pipe_kernel_slot(const struct v9x_hsw_ps_desc *desc);

/*
 * Dwords a kernel may occupy in its slot: the slot less the 128 bytes kept
 * clear for the EU's instruction prefetch past a kernel's end (Vol 7).
 */
#define V9X_HSW_PIPE_KERNEL_DWORDS \
    ((V9X_INTEL_HSW_KERNEL_SLOT - 128ul) / 4ul)

void v9x_intel_hsw_pipe_kernel_sig(const struct v9x_hsw_ps_desc *desc,
                                   v9x_u32 *sig);
v9x_u16 v9x_intel_hsw_pipe_kernel_sig_equal(const v9x_u32 *a,
                                            const v9x_u32 *b);

#endif
