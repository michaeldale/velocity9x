/*
 * Private header for the flat 32-bit DirectDraw HAL (V9XHAL.DLL).
 *
 * The HAL is one DLL built from several translation units - the DirectDraw
 * core, the CPU blit fallbacks, one module per drawing engine, and the ViRGE
 * Direct3D block. This header is what they share and nothing outside
 * src\display32 includes it: the S3 register vocabulary, the engine ops table,
 * and the handful of cross-module functions.
 *
 * Every declaration here was a file-scope static in the single-file ddhal.c.
 * A symbol only appears in this header if a second translation unit genuinely
 * needs it; anything used by one module stays static in that module.
 */
#ifndef VELOCITY9X_DDHAL_INTERNAL_H
#define VELOCITY9X_DDHAL_INTERNAL_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/debug_switch.h"
#include "velocity9x/win9x_ddraw_abi.h"

/* C3 negotiation experiment. Stage 1 publishes GetDriverInfo but declines
 * every GUID; stage 2 changes this to 1 to serve only D3DCallbacks2. */
#define V9X_C3_SERVE_D3D_CALLBACKS2 1

#define V9X_HAL_BASE            0xb0400000ul

/*
 * The 2D engine register map is shared with the 16-bit driver, which needs the
 * same registers for GDI acceleration and cannot depend on this DLL. Constants
 * only; the 3D windows below stay private to Direct3D.
 */
#include "velocity9x/s3_engine_regs.h"

/* Bounded vblank polling so a broken timing source cannot hang a caller. Stays
 * here rather than in the shared header: vblank waits are a DirectDraw service
 * and the 16-bit GDI path has no business polling for one. */
#define V9X_VBLANK_SPIN_LIMIT   0x00200000ul

/* ViRGE S3D setup and triangle register windows (new MMIO). */
#define V9X_VIRGE_3D_Z_BASE           0x0000b4d4ul
#define V9X_VIRGE_3D_DEST_BASE        0x0000b4d8ul
#define V9X_VIRGE_3D_CLIP_L_R         0x0000b4dcul
#define V9X_VIRGE_3D_CLIP_T_B         0x0000b4e0ul
#define V9X_VIRGE_3D_DEST_SRC_STRIDE  0x0000b4e4ul
#define V9X_VIRGE_3D_Z_STRIDE         0x0000b4e8ul
#define V9X_VIRGE_3D_TEX_BASE         0x0000b4ecul
#define V9X_VIRGE_3D_TEX_BORDER       0x0000b4f0ul
#define V9X_VIRGE_3D_FADE_COLOR       0x0000b4f4ul
#define V9X_VIRGE_3D_COMMAND          0x0000b500ul
#define V9X_VIRGE_3D_TBV              0x0000b504ul
#define V9X_VIRGE_3D_TBU              0x0000b508ul
/*
 * The perspective divisor: W's two per-axis steps and its start value, 13.19.
 * Read only under the perspective command types. Offsets from VIRGE1.H:246-248
 * (TRI_3D_dWdX/dWdY/WS, relative to the 0xb504 triangle-data base),
 * cross-checked against 86Box's register decode in
 * build\reference-vid_s3_virge.c:1820-1828.
 */
#define V9X_VIRGE_3D_DWDX             0x0000b50cul
#define V9X_VIRGE_3D_DWDY             0x0000b510ul
#define V9X_VIRGE_3D_WS               0x0000b514ul
/*
 * The mip-level gradients. D is interpolated across the triangle like U and V
 * are, from a start value in DS and these two per-axis steps - and until
 * 2026-09-03 the driver wrote DS and never these, so the level index drifted
 * across every textured triangle by whatever the registers last held: zero
 * after power-on, another driver's leftovers after a game, and different on
 * every boot. That is what "the Trio3D fetches the wrong mip level" and "the
 * emulated ViRGE returns a colour the texture does not contain" both were.
 * An affine triangle takes one level for the whole triangle, so both steps are
 * written as zero; a perspective one interpolates a level computed at each
 * vertex, as S3's driver does (98DDK s3v\GENTRI.C:210-296).
 */
#define V9X_VIRGE_3D_DDDX             0x0000b518ul
#define V9X_VIRGE_3D_DVDX             0x0000b51cul
#define V9X_VIRGE_3D_DUDX             0x0000b520ul
#define V9X_VIRGE_3D_DVDY             0x0000b528ul
#define V9X_VIRGE_3D_DDDY             0x0000b524ul
#define V9X_VIRGE_3D_DUDY             0x0000b52cul
#define V9X_VIRGE_3D_DS               0x0000b530ul
#define V9X_VIRGE_3D_VS               0x0000b534ul
#define V9X_VIRGE_3D_US               0x0000b538ul
#define V9X_VIRGE_3D_DGDX_DBDX        0x0000b53cul
#define V9X_VIRGE_3D_DADX_DRDX        0x0000b540ul
#define V9X_VIRGE_3D_DGDY_DBDY        0x0000b544ul
#define V9X_VIRGE_3D_DADY_DRDY        0x0000b548ul
#define V9X_VIRGE_3D_GS_BS            0x0000b54cul
#define V9X_VIRGE_3D_AS_RS            0x0000b550ul
/* The depth gradients and start value, filling what used to be a gap in this
 * table. Offsets from VIRGE1.H:264-266 (TRI_3D_dZdX/dZdY/ZS02, relative to the
 * 0xb504 triangle-data base), cross-checked against 86Box's register decode in
 * build\reference-vid_s3_virge.c:1881-1888. */
#define V9X_VIRGE_3D_DZDX             0x0000b554ul
#define V9X_VIRGE_3D_DZDY             0x0000b558ul
#define V9X_VIRGE_3D_ZS02             0x0000b55cul
#define V9X_VIRGE_3D_DXDY12           0x0000b560ul
#define V9X_VIRGE_3D_XEND12           0x0000b564ul
#define V9X_VIRGE_3D_DXDY01           0x0000b568ul
#define V9X_VIRGE_3D_XEND01           0x0000b56cul
#define V9X_VIRGE_3D_DXDY02           0x0000b570ul
#define V9X_VIRGE_3D_XSTART02         0x0000b574ul
#define V9X_VIRGE_3D_YSTART           0x0000b578ul
#define V9X_VIRGE_3D_Y01_Y12          0x0000b57cul

/*
 * The command word, with the Z-buffer mode field no longer baked in.
 *
 * The historic constant was 0x83000007, which decomposes (VIRGE1.H:126-178) as
 * cmd3D_CMD 0x80000000 | cmdZ_BUF_OFF 0x03000000 | cmdDEST_FMT_ZRGB1555 0x4 |
 * cmdHWCLIP_EN 0x2 | cmdAE_ENABLE 0x1 - that is, Z was explicitly switched off
 * by two bits sitting inside what looked like an opaque base value.
 */
#define V9X_VIRGE_3D_CMD_GOURAUD_16    0x80000007ul

/*
 * Z-buffer mode, bits 25:24. 00 is active; 11 is off. The two MUX modes are
 * never emitted - 86Box treats any non-zero value as off
 * (build\reference-vid_s3_virge.c:4220, use_z = !(cmd_set & CMD_SET_ZB_MODE)),
 * but they are documented hardware modes and silicon need not agree, so this
 * driver stays on the two it understands.
 */
#define V9X_VIRGE_3D_CMD_Z_BUF_OFF     0x03000000ul

/* Bit 23: write the passing depth back to the Z buffer (cmdZ_UP_EN). */
#define V9X_VIRGE_3D_CMD_Z_UPDATE      0x00800000ul

/*
 * Z compare function, bits 22:20. NOT in the D3DCMP order - LESS is 4 and
 * GREATER is 1, and six of the eight differ from (D3DCMP value - 1), so this
 * must be a table rather than arithmetic. Confirmed twice over: VIRGE1.H:161-169
 * and 86Box's Z_CLIP macro, which switches on (cmd_set >> 20) & 7.
 *
 * Note NEVER is zero. A command word that reaches the hardware with this field
 * unset therefore discards every pixel, which is why the mapping's default arm
 * is ALWAYS rather than a fallthrough to zero.
 */
#define V9X_VIRGE_3D_CMD_Z_CMP_NEVER        0x00000000ul
#define V9X_VIRGE_3D_CMD_Z_CMP_GREATER      0x00100000ul
#define V9X_VIRGE_3D_CMD_Z_CMP_EQUAL        0x00200000ul
#define V9X_VIRGE_3D_CMD_Z_CMP_GREATEREQUAL 0x00300000ul
#define V9X_VIRGE_3D_CMD_Z_CMP_LESS         0x00400000ul
#define V9X_VIRGE_3D_CMD_Z_CMP_NOTEQUAL     0x00500000ul
#define V9X_VIRGE_3D_CMD_Z_CMP_LESSEQUAL    0x00600000ul
#define V9X_VIRGE_3D_CMD_Z_CMP_ALWAYS       0x00700000ul

/* The Z-disabled command word, unchanged in value from the single constant
 * this replaced. */
#define V9X_VIRGE_3D_CMD_GOURAUD_16_AE \
    (V9X_VIRGE_3D_CMD_GOURAUD_16 | V9X_VIRGE_3D_CMD_Z_BUF_OFF)

/*
 * The regression-safety property, as a build failure rather than a review
 * note: a triangle drawn with Z disabled must emit exactly the command word
 * it emitted before the Z path existed.
 */
typedef char v9x_assert_cmd_base_unchanged
    [(V9X_VIRGE_3D_CMD_GOURAUD_16_AE == 0x83000007ul) ? 1 : -1];
#define V9X_VIRGE_3D_CMD_ALPHA_SOURCE   0x00040000ul
#define V9X_VIRGE_3D_CMD_ALPHA_ENABLE   0x00080000ul
#define V9X_VIRGE_3D_CMD_TEXTURE_UNLIT  0x10000000ul
#define V9X_VIRGE_3D_CMD_TEXTURE_LIT    0x08000000ul
/*
 * Added to either texture type above, the perspective-corrected form of it:
 * LitTex 0x08000000 becomes LitTexPersp 0x28000000 and UnlitTex 0x10000000
 * becomes UnlitTexPersp 0x30000000 (98DDK s3v\VIRGE1.H:179-182; 86Box selects
 * its tex_sample_persp_* on command-type bit 3, reference-vid_s3_virge.c:4530).
 */
#define V9X_VIRGE_3D_CMD_TEX_PERSPECTIVE 0x20000000ul
#define V9X_VIRGE_3D_CMD_TEX_ARGB1555   0x00000040ul
#define V9X_VIRGE_3D_CMD_TEX_ARGB4444   0x00000020ul
#define V9X_VIRGE_3D_CMD_FILTER_NEAREST 0x00004000ul
#define V9X_VIRGE_3D_CMD_FILTER_LINEAR  0x00006000ul
/* The mipmapped filter modes, Command Set bits 14-12, by S3's own names
 * (ViRGE data book DB019-B, 15.4.8.1, p. 15-27): 001 is M2TPP
 * (LINEAR_MIP_NEAREST), the nearest texel of two levels blended; 010 is
 * M4TPP (MIP_LINEAR), four texels of one level, bilinear. They match
 * Direct3D 5's D3DFILTER_ names. Until 2026-11-04 these two values were
 * swapped here, so MIPLINEAR drew point-sampled within its level. */
#define V9X_VIRGE_3D_CMD_MIP_NEAREST    0x00000000ul
#define V9X_VIRGE_3D_CMD_LINEAR_MIP_NEAREST 0x00001000ul
#define V9X_VIRGE_3D_CMD_MIP_LINEAR     0x00002000ul
#define V9X_VIRGE_3D_CMD_LINEAR_MIP_LINEAR  0x00003000ul
#define V9X_VIRGE_3D_CMD_TEX_MODULATE   0x00008000ul
#define V9X_VIRGE_3D_CMD_TEXTURE_WRAP   0x04000000ul

/*
 * Bounded 32-bit engine waits. Deliberately NOT in the shared header: these
 * are the flat HAL's own calibration, measured against a flat-model spin, and
 * the 16-bit GDI path keeps its own limits in src\display16\gdi_accel.c.
 * Sharing one number between two loops that do not cost the same would make
 * one of them wrong without saying so.
 */
#define V9X_VIRGE_FIFO_SPIN_LIMIT        0x00200000ul
#define V9X_VIRGE_IDLE_SPIN_LIMIT        0x00400000ul

/*
 * Port I/O and FPU primitives.
 *
 * These are #pragma aux inline definitions, not linked functions, so each
 * translation unit that uses one gets the instruction inline exactly as the
 * single-file build did. That is why they can be static in a shared header.
 */
static unsigned char v9x_inp(unsigned short port);
#pragma aux v9x_inp = "in al,dx" parm [dx] value [al] modify exact [al];

static void v9x_outp(unsigned short port, unsigned char value);
#pragma aux v9x_outp = "out dx,al" parm [dx] [al] modify exact [];

static unsigned short v9x_inpw(unsigned short port);
#pragma aux v9x_inpw = "in ax,dx" parm [dx] value [ax] modify exact [ax];

static void v9x_outpw(unsigned short port, unsigned short value);
#pragma aux v9x_outpw = "out dx,ax" parm [dx] [ax] modify exact [];

static void v9x_fpu_save(void *area);
#pragma aux v9x_fpu_save = "fnsave [eax]" parm [eax] modify exact [];

/*
 * PAUSE (F3 90; REP NOP, a plain no-op before the Pentium 4), and the wait a
 * status poll that found the engine busy takes before the next read
 * (2026-12-19). The status page is read through the aperture, uncached:
 * polled back to back, those reads took memory from the GPU sharing it,
 * and on the HD 4600 3DMark2000's High Polygon Count lost 23 % when a
 * faster draw path only reached its waits sooner (98 M triangles a second
 * to 75 M); at 64 PAUSEs, 5 % once it was faster again (93 M), at 256
 * none (98.9 M).
 */
static void v9x_cpu_pause(void);
#pragma aux v9x_cpu_pause = 0xf3 0x90 modify exact [];

#define V9X_POLL_BACKOFF_PAUSES 256u
#define V9X_POLL_BACKOFF()                                              \
    do {                                                                \
        unsigned int v9x_poll_k_;                                       \
        for (v9x_poll_k_ = 0u; v9x_poll_k_ < V9X_POLL_BACKOFF_PAUSES;   \
             ++v9x_poll_k_) {                                           \
            v9x_cpu_pause();                                            \
        }                                                               \
    } while (0)

static void v9x_fpu_restore(void *area);
#pragma aux v9x_fpu_restore = "frstor [eax]" parm [eax] modify exact [];

static LONG v9x_float_to_long(float value);
#pragma aux v9x_float_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];

/* 32-bit protected-mode FNSAVE area is 108 bytes. */
typedef struct v9x_fpu_area {
    char bytes[112];
} V9X_FPU_AREA;

/* The shared block, published by DriverInit and read by every module. */
extern V9X_DD_SHARED *v9x_hal;

/*
 * The HAL's timing buckets (2026-09-25), counted into
 * V9X_D3D_DIAGNOSTICS.time_cycles / time_calls.
 *
 * RDTSC, emitted as its opcode bytes (0F 31) so no assembler level is
 * assumed; the pair form stores EDX:EAX through ECX (89 01, 89 51 04). A
 * bucket is timed only on the Gen3 engine: every host of a GMA 950 has a
 * TSC, and the 486s this HAL also serves would take an invalid-opcode fault
 * on the instruction. Macros rather than functions, so the instrument adds
 * no symbol. A bucket's delta is taken from the low dword, which is safe for
 * any interval under 2^32 cycles - seconds on this part, and every bucket
 * below is a single call.
 *
 * Nested buckets overlap by design: ENGINE_DRAW contains DECODE, RING_WRITE
 * and any RING_SPACE_WAIT, while D3D_CALLS contains ENGINE_DRAW. A render
 * drain is charged to the callback containing it. The
 * remainders are the reader's arithmetic, not a bucket.
 */
static DWORD v9x_rdtsc_low(void);
#pragma aux v9x_rdtsc_low = 0x0f 0x31 value [eax] modify exact [eax edx];

static void v9x_rdtsc_pair(DWORD *pair);
#pragma aux v9x_rdtsc_pair = 0x0f 0x31 0x89 0x01 0x89 0x51 0x04 \
    parm [ecx] modify exact [eax edx];

/*
 * `lock or dword ptr [esp], 0`: drains the CPU's write-combining buffers
 * (Intel SDM vol. 3, 11.3.1; every P6, where SFENCE exists only from the
 * Pentium III). Where the frame buffer is write-combined (Stage B,
 * docs\plans\write-combining-stage-b.md), CPU stores to it can sit in
 * those buffers; this goes between the CPU's writes and anything that
 * makes the engine read them. A few cycles; harmless where nothing is
 * write-combined.
 */
/* DirectDraw's own mapping of the frame buffer (ddhal_alias.c): typed
 * write-combining where the driver's is, before a program is given an
 * address in it; and forgotten at DriverInit. */
void v9x_alias_cover(DWORD direct_draw);
void v9x_alias_new_session(void);

static void v9x_wc_drain(void);
#pragma aux v9x_wc_drain = 0xf0 0x83 0x0c 0x24 0x00 modify exact [];

/*
 * Whether this CPU has a TSC: CPUID exists when EFLAGS.ID (bit 21) can be
 * toggled, and leaf 1 reports the TSC in EDX bit 4. Opcode bytes, as the
 * RDTSC above: PUSHFD/POP EAX, PUSH EAX/POPFD, and MOV EAX,n with CPUID
 * (0F A2), which writes EBX too. v9x_hal_tsc holds the answer, taken once
 * by DriverInit (ddhal_core.c).
 */
static DWORD v9x_read_eflags(void);
#pragma aux v9x_read_eflags = 0x9c 0x58 value [eax] modify exact [eax];

static void v9x_write_eflags(DWORD flags);
#pragma aux v9x_write_eflags = 0x50 0x9d parm [eax] modify exact [];

static DWORD v9x_cpuid0_eax(void);
#pragma aux v9x_cpuid0_eax = 0xb8 0x00 0x00 0x00 0x00 0x0f 0xa2 \
    value [eax] modify exact [eax ebx ecx edx];

static DWORD v9x_cpuid1_edx(void);
#pragma aux v9x_cpuid1_edx = 0xb8 0x01 0x00 0x00 0x00 0x0f 0xa2 \
    value [edx] modify exact [eax ebx ecx edx];

static DWORD v9x_cpuid1_ecx(void);
#pragma aux v9x_cpuid1_ecx = 0xb8 0x01 0x00 0x00 0x00 0x0f 0xa2 \
    value [ecx] modify exact [eax ebx ecx edx];

extern int v9x_hal_tsc;
/* Nonzero where MOVNTDQA may be used (stream_read.h). */
extern int v9x_hal_stream_read;

#define V9X_TIME_D3D_CALLS     0u   /* the four D3D draw entry points   */
#define V9X_TIME_ENGINE_DRAW   1u   /* Gen3 draw_triangles, whole       */
#define V9X_TIME_DECODE        2u   /* the allowlist over one stream    */
#define V9X_TIME_RING_WRITE    3u   /* stream into the ring, and TAIL   */
#define V9X_TIME_RING_SPACE_WAIT 4u /* until HEAD leaves enough room    */
#define V9X_TIME_RENDER_DRAIN    5u /* explicit breadcrumb drain        */
#define V9X_TIME_FLIP          6u   /* V9xHalFlip                       */
#define V9X_TIME_LOCK          7u   /* V9xHalLock                       */
#define V9X_TIME_BLT_COPY      8u   /* V9xHalBlt with a source          */
#define V9X_TIME_BLT_FILL      9u   /* V9xHalBlt without one            */
#define V9X_TIME_CREATESURFACE 10u  /* V9xHalCreateSurface              */
/* From a successful Lock to the next Unlock: the application's own access
 * through the aperture. Nested or interleaved locks are measured from the
 * latest Lock, so this is an approximation where they occur. */
#define V9X_TIME_LOCK_HELD     11u

/* And on the Rage Pro class's Mach64 engine since 2026-10-07: its setup
 * engine is a PCI 2.1 or AGP part, in a Pentium-class host or later, as
 * the Rage IIC's always-on cost split already assumes (d3d_rage2.c). */
/* And on the Millennium since 2026-10-11, only where the CPU has a TSC:
 * the 2064W and 2164W are PCI parts a 486 board can carry. */
/* And on Haswell since 2026-10-17, to split 3DMark 99's Game 2 between
 * texture churn and the synchronous render submit (docs\issues\
 * 2026-10-17-haswell-3dmark99-flicker-and-game2.md). */
/* And on the Rage 128 since 2026-10-24, an AGP part, to find where
 * 3DMark 2000's time goes against ATI's driver (docs\plans\
 * d3d-core-throughput.md). */
#define V9X_TIME_ENABLED() \
    (v9x_hal != 0 && \
     (v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3 || \
      v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75 || \
      v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_MACH64 || \
      v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RAGE128 || \
      (v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_MGA && \
       v9x_hal_tsc)))
#define V9X_TIME_BEGIN() (V9X_TIME_ENABLED() ? v9x_rdtsc_low() : 0ul)
#define V9X_TIME_END(bucket, start) \
    { \
        if (V9X_TIME_ENABLED()) { \
            DWORD v9x_time_delta_ = v9x_rdtsc_low() - (start); \
            DWORD *v9x_time_sum_ = \
                &v9x_hal->d3d_diagnostics.time_cycles[(bucket) * 2u]; \
            v9x_time_sum_[0] += v9x_time_delta_; \
            if (v9x_time_sum_[0] < v9x_time_delta_) { \
                ++v9x_time_sum_[1]; \
            } \
            ++v9x_hal->d3d_diagnostics.time_calls[(bucket)]; \
        } \
    }

/*
 * The Win16 mutex measurement, in win16lock.c. resolve walks KERNEL32 once
 * (DriverInit, before v9x_hal may be read by anyone), publish writes the
 * outcome into the shared block once v9x_hal is set, and sample records
 * _ConfirmWin16Lock's answer under one of the V9X_WIN16_SITE_* slots.
 */
void v9x_win16_resolve(void);
void v9x_win16_publish(void);
void v9x_win16_sample(DWORD site);
/* Take and release the mutex for a caller DirectDraw does not wrap - the
 * render interface. enter answers zero, taking nothing, unless all three
 * of #93/#97/#98 resolved; every successful enter is paired with a leave. */
int v9x_win16_enter(void);
void v9x_win16_leave(void);

/* Whether a new DriverInit - a mode change - has begun a new session, which
 * makes every render interface request carrying an older generation STALE.
 * In d3d_core.c; DriverInit calls it. */
void v9x_d3d_render_new_session(void);

/* Under DirectDraw's lock, after the game's pending batches have flushed.
 * Only a live Direct3D target can opt an exclusive primary flip in. */
DWORD v9x_d3d_logo_format(V9X_DD_SURFACE_LCL *target);
int v9x_d3d_logo_draw(DWORD offset, DWORD format, DWORD elapsed);

/* Drops the records of flip buffers an engine placed (d3d_place.c): the
 * mode change rebuilt the heap their blocks came from. DriverInit calls it. */
void v9x_d3d_place_flip_forget(void);

/* Bounded callback trace, in ddhal.c. */
void v9x_trace_push(WORD id, DWORD detail);
void v9x_trace_count(WORD id, DWORD detail);
void v9x_trace_enter(WORD id, DWORD detail);
void v9x_trace_exit(WORD id, DWORD result);
void v9x_trace_flush_fault(DWORD code, DWORD address);
/* Registers, stack words and EBP frames of a fault, after the dump above. */
/* A program's second and later faults, added below its first. */
void v9x_trace_flush_later(DWORD code, DWORD address);
void v9x_trace_flush_context(const CONTEXT *context);
/* One key of an engine's own section appended to that dump: `name`, then
 * `index` in hex when `indexed`, then the value. */
/* The debug output switch (velocity9x\debug_switch.h). v9x_debug_file opens
 * a debug file for writing, or returns INVALID_HANDLE_VALUE with the switch
 * off; scripts\check-tree.ps1 holds the HAL to it. */
int v9x_debug_on(void);
HANDLE v9x_debug_file(const char *path, DWORD share, DWORD disposition,
                      DWORD attributes);

typedef struct v9x_trace_key {
    const char *name;
    DWORD index;
    int indexed;
    DWORD value;
} V9X_TRACE_KEY;
/* A [section] of keys appended after the fault dump, as
 * v9x_trace_flush_context appends its own: fixed storage and KERNEL32 only,
 * so an engine can record its state at the timeout that wrote the dump. A
 * null section appends keys to the last one; null keys write the header. */
void v9x_trace_flush_keys(const char *section, const V9X_TRACE_KEY *keys,
                          DWORD count);
/* Gen6-7.5 (eng_hsw.c): both rings' registers, the status sequences and
 * the batch words at the render engine's ACTHD, after a timeout's dump. */
void v9x_hsw_trace_hang(void);

/*
 * How each program using the HAL ends, in ddhal_watch.c (V9X_WATCH in
 * win9x_ddraw_abi.h). attach and detach run from the DLL entry in each
 * process that loads the HAL; note, from the first CreateSurface, Direct3D
 * context or render-interface describe, loads it into a program that only
 * calls it. DriverInit calls install_filter where it used to set the fault
 * filter itself, and publish once v9x_hal is set, for a process that
 * attached before any DriverInit had run.
 */
void v9x_watch_attach(HINSTANCE instance);
void v9x_watch_detach(int terminating);
void v9x_watch_note(void);
/* ddhal_core.c: a program holds the full screen. */
int v9x_present_is_exclusive(void);
/* ddhal_window.c: the inside of a full screen Direct3D 9 window. */
void v9x_window_frame_refresh(void);
/* d3d_core.c: whether the HAL has been seen loaded in the calling process;
 * seen records that it is. */
int v9x_d3d_program_hal_loaded(int seen);
void v9x_watch_install_filter(void);
void v9x_watch_publish(void);

/* ViRGE engine access, in ddhal.c. */
void v9x_mmio_write(DWORD offset, DWORD value);
int v9x_engine_status_validated(void);
int v9x_engine_validate_status(void);
int v9x_wait_fifo(DWORD entries, int wait);
int v9x_wait_idle(int wait);
/* The 3D engine has been given a triangle: v9x_wait_idle must now also see
 * SUBSYS_STAT's 3D-done bit before it reports idle. The caller clears that
 * bit before launching. */
void v9x_engine_3d_launched(void);

/*
 * Completion before the CPU reuses engine-owned memory. DONE is the only
 * state that permits access. BUSY means a non-blocking poll or bounded wait
 * has not completed yet; ABANDONED means the completion channel or engine
 * was lost and correctness can no longer be established.
 *
 * Values deliberately are not booleans: treating ABANDONED as success was
 * the Gen3 bug this contract closes.
 */
#define V9X_RENDER_DRAIN_DONE       0
#define V9X_RENDER_DRAIN_BUSY       1
#define V9X_RENDER_DRAIN_ABANDONED  2
int v9x_render_drain(int wait);

/* Byte offset of a surface within the framebuffer, or 0xffffffff. */
DWORD v9x_surface_offset(const V9X_DD_SURFACE_LCL *surface);

/* The same for a surface an engine only samples: also accepts the texture
 * pool, past stolen memory (engine.pool_offset, pool_bytes). For texture
 * binds and placement records only; blits, flips and targets keep
 * v9x_surface_offset, which ends at fb.vram_bytes. */
DWORD v9x_surface_sample_offset(const V9X_DD_SURFACE_LCL *surface);

/* Outcome of an attempt to express a blit on a particular engine. */
#define V9X_BLT_DONE      0   /* the engine has been programmed          */
#define V9X_BLT_BUSY      1   /* engine busy and the caller asked not to wait */
#define V9X_BLT_DECLINED  2   /* this engine cannot express the request  */

/*
 * Runtime engine dispatch.
 *
 * Each engine entry point used to be reached through a
 * `v9x_trio_engine_ready() ? trio : virge` test inlined at the call site.
 * That is a branch per chip per site, and it hid the fact that the tests are
 * not all asking the same question:
 *
 *   ready            - is this engine present and addressable at all
 *   validate_status  - may a command be issued right now? Latching on the
 *                      ViRGE, where the first use of a mode has to confirm
 *                      the status register reads sensibly before any MMIO
 *                      command is written to it
 *   status_validated - has that already happened? A passive test, used by
 *                      the drain before the CPU touches engine-owned memory
 *   can_blt          - the DDGBS_CANBLT answer
 *
 * On the Trio64 the first three collapse onto one flag test and CANBLT is a
 * non-blocking idle poll, because its 8514/A engine has no status latch. On
 * the ViRGE they are four different things, and conflating them is exactly
 * what V9X_DD_ENGINE_STATUS_VALIDATED was separated out to prevent.
 *
 * There is deliberately no `recover` member. Recovery is never dispatched
 * across engines: it is called only from within the bounded wait that expired,
 * and the Trio64 has no recovery at all - forced timeouts there raise
 * idle_timeouts and leave reset_count flat, which is the measured per-target
 * baseline in docs\decisions\2026-08-16-engine-fault-injection.md. A member no
 * caller reads would only invite the assumption that every engine has one.
 */
typedef struct v9x_engine32_ops {
    int (*ready)(void);
    int (*validate_status)(void);
    int (*status_validated)(void);
    int (*can_blt)(void);
    int (*wait_idle)(int wait);
    int (*fill)(V9X_DDHAL_BLTDATA *data, DWORD offset,
                DWORD bytes_per_pixel, int wait);
    int (*copy)(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                DWORD destination_offset, DWORD bytes_per_pixel, int wait);
    /*
     * The byte alignment the engine needs of a surface's start, published
     * as DirectDraw's offscreen, overlay and alpha alignment when above
     * the core's 8. APPENDED 2026-11-15: tables that stop short leave it
     * zero, the core's 8. The GT218's 502D addresses surfaces from 256
     * bytes (docs\decisions\2026-11-14-gt218-3d-d3d-builders.md).
     */
    DWORD surface_align;
    /*
     * A 32-bpp fill of `mask`'s bits only, the value in
     * bltFX.dwFillColor: a D24S8 cell's depth (00FFFFFFh) or stencil
     * (FF000000h) alone (docs\plans\stencil-buffers.md, step 6). Returns
     * as fill does; an engine may decline any mask, and the CPU's masked
     * fill serves it. APPENDED 2026-11-29: tables that stop short leave
     * it null, and the CPU serves every masked fill.
     */
    int (*fill_masked)(V9X_DDHAL_BLTDATA *data, DWORD offset, DWORD mask,
                       int wait);
    /*
     * A program is about to get a Direct3D context, whoever will draw for
     * it. For an engine whose 3D half is started only then: the GA102's
     * needs its owner's files and some seconds. APPENDED 2026-12-28:
     * tables that stop short leave it null.
     */
    void (*direct3d_used)(void);
    /* The V9X_DD_ENGINE_CAP_* bits the 16-bit side stamped that this
     * machine cannot use (win9x_ddraw_abi.h, caps_withheld). APPENDED
     * 2026-12-28: tables that stop short leave it null. */
    DWORD (*caps_withheld)(void);
} V9X_ENGINE32_OPS;

/* One table per engine, each in its own module under engines\. */
extern const V9X_ENGINE32_OPS v9x_engine32_virge;
extern const V9X_ENGINE32_OPS v9x_engine32_trio;
extern const V9X_ENGINE32_OPS v9x_engine32_i9xx;
extern const V9X_ENGINE32_OPS v9x_engine32_mach64;
extern const V9X_ENGINE32_OPS v9x_engine32_sis6326;
extern const V9X_ENGINE32_OPS v9x_engine32_mga;
extern const V9X_ENGINE32_OPS v9x_engine32_tdfx;
extern const V9X_ENGINE32_OPS v9x_engine32_hsw;
extern const V9X_ENGINE32_OPS v9x_engine32_r128;
extern const V9X_ENGINE32_OPS v9x_engine32_eg;
extern const V9X_ENGINE32_OPS v9x_engine32_vi;
extern const V9X_ENGINE32_OPS v9x_engine32_soc15;
extern const V9X_ENGINE32_OPS v9x_engine32_nv3;
extern const V9X_ENGINE32_OPS v9x_engine32_rs690;
extern const V9X_ENGINE32_OPS v9x_engine32_rv280;
extern const V9X_ENGINE32_OPS v9x_engine32_r6;
extern const V9X_ENGINE32_OPS v9x_engine32_nv50;
extern const V9X_ENGINE32_OPS v9x_engine32_ga102;
extern const V9X_ENGINE32_OPS v9x_engine32_gf108;
/* engines\eng_gf108.c: 0 where the GT 630 has no 2D engine to use, or it
 * failed. v9x_engine32 then answers none and its page flips, which need
 * none, go on. */
int v9x_gf108_offered(void);
/* Only the latter. */
int v9x_gf108_failed(void);
/* Its 3D half, for d3d\d3d_gf108.c: the RTX 3080's functions below, by this
 * chip's name, on the one channel its fills and copies use too. possible:
 * there is an engine, and memory past DirectDraw's for tiled surfaces. A
 * segment is taken, filled and submitted in turn, with nothing between. */
struct v9x_ga102_push;
int v9x_gf108_3d_possible(void);
int v9x_gf108_3d_ready(DWORD *generation);
int v9x_gf108_3d_take(DWORD bytes, volatile DWORD **memory, DWORD *address);
int v9x_gf108_3d_submit(volatile DWORD *memory, DWORD address,
                        struct v9x_ga102_push *push, int settle);
int v9x_gf108_3d_idle(void);
volatile DWORD *v9x_gf108_3d_code(DWORD *address);
DWORD v9x_gf108_3d_last(void);
int v9x_gf108_3d_reached(DWORD number);
volatile DWORD *v9x_gf108_3d_reports(DWORD *address);
int v9x_gf108_copies_done(void);
/* d3d\d3d_gf108.c, for eng_gf108.c and d3d_core.c, likewise. resolve
 * leaves its copies queued. */
int v9x_d3d_gf108_resolve(void);
void v9x_d3d_gf108_target_written(DWORD offset);
int v9x_d3d_gf108_colour_fill(const V9X_DD_SURFACE_LCL *surface, DWORD layout,
                              LONG x1, LONG y1, LONG x2, LONG y2,
                              DWORD pixel);
int v9x_d3d_gf108_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                             DWORD value, DWORD mask);
/* engines\eng_ga102_3d.c: starts the RTX 3080's graphics engine, once in a
 * Windows start, or checks that it still draws. For eng_ga102.c, whose
 * ready() must have said yes. */
void v9x_ga102_3d_use(void);
/* Whether it could be: it is running, or the owner's twelve files are there
 * by name and size and no start has failed. Touches nothing. */
int v9x_ga102_3d_possible(void);
/*
 * Its channel, for d3d\d3d_ga102.c. ready: it runs, and this load of the
 * DLL, this mode and this DirectDraw memory are known to it; *generation
 * changes when what was put on the channel before no longer holds (its
 * setup and the programs). take: room for one submission, as the CPU
 * writes it and as the channel sees it, at most a segment
 * (V9X_GA102_STREAM_SEGMENT); it may wait. submit: push's words, copied to
 * the start of the piece just taken, after a release is added to them; the
 * push needs V9X_GA102_3D_RELEASE_WORDS to spare. settle ends it with the
 * host's own release, which waits for both classes to be idle. idle:
 * everything submitted is done. Each is 0 when the engine has stopped,
 * which it then has until Windows restarts.
 */
struct v9x_ga102_push;
#define V9X_GA102_3D_RELEASE_WORDS 16ul
int v9x_ga102_3d_ready(DWORD *generation);
int v9x_ga102_3d_take(DWORD bytes, volatile DWORD **memory, DWORD *address);
int v9x_ga102_3d_submit(volatile DWORD *memory, DWORD address,
                        struct v9x_ga102_push *push, int settle);
int v9x_ga102_3d_idle(void);
/* Once a frame, behind its drawing: waits until the frame before is drawn,
 * so the CPU is never more than one ahead. */
int v9x_ga102_3d_pace(void);
/* The number of what was submitted last, and whether one is done, without
 * waiting; a stopped engine has done them all. */
DWORD v9x_ga102_3d_last(void);
int v9x_ga102_3d_reached(DWORD number);
/* Where pixel counts are written, V9X_GA102_3D_REPORTS_BYTES. */
#define V9X_GA102_3D_REPORTS_BYTES   0x00008000ul
volatile DWORD *v9x_ga102_3d_reports(DWORD *address);
/* The memory shader programs are kept in, V9X_GA102_3D_CODE_BYTES. */
volatile DWORD *v9x_ga102_3d_code(DWORD *address);
/* Where the channel sees DirectDraw's surfaces, the pool for tiled
 * textures, and the slots for tiled targets and Z buffers
 * (docs\plans\nvidia-ga102-3d.md, Step 5). */
/* The window holds video memory, up to V9X_GA102_MAP_BYTES of it, or the
 * block of system memory of a copied or converted mode, up to
 * V9X_GA102_VM_BLOCK_BYTES, which is what its tables of small pages reach.
 * Beside a block its end shows the card's own first 16 MiB, where such a
 * mode's screen is. The window and the pool have a directory of 512 MiB each
 * (eng_ga102_3d.c); the pool is video memory at its own address, so the card
 * has to have 1.25 GiB, which every one has eight times over. */
#define V9X_GA102_VM_WINDOW        0x20000000ul
#define V9X_GA102_VM_WINDOW_BYTES  0x11000000ul
#define V9X_GA102_VM_BLOCK_BYTES   0x10000000ul
#define V9X_GA102_VM_SCREEN        0x30000000ul
#define V9X_GA102_VM_SCREEN_BYTES  0x01000000ul
#define V9X_GA102_VM_POOL          0x40000000ul
#define V9X_GA102_VM_POOL_BYTES    0x10000000ul
/* A slot of 16-bit Z, mapped with that format's own page kind: 2048x1536
 * fills one. */
#define V9X_GA102_VM_ZETA16        0x0d000000ul
#define V9X_GA102_VM_ZETA16_BYTES  0x00600000ul
#define V9X_GA102_VM_COLOUR        0x10000000ul
#define V9X_GA102_VM_ZETA          0x18000000ul
#define V9X_GA102_VM_SLOT_BYTES    0x01000000ul
#define V9X_GA102_VM_SLOTS         8ul
#define V9X_GA102_3D_CODE_BYTES    0x00080000ul
/* engines\eng_ga102.c, for d3d\d3d_ga102.c: the copy channel has finished
 * what it was given, so a surface may be read or drawn by the other. */
int v9x_ga102_copies_done(void);
/* d3d\d3d_ga102.c, for eng_ga102.c: what was drawn is in the surfaces it
 * was drawn for, done; and a Z buffer's fill, a V9X_BLT_* outcome. */
int v9x_d3d_ga102_resolve(void);
/* The surface at offset is about to change by other hands: what was drawn
 * for it goes back, and it is loaded again before the next draw. */
void v9x_d3d_ga102_target_written(DWORD offset);
/* A converted or copied mode's page at `offset`, shown by the graphics
 * engine behind the frame's drawing, for ddhal_core.c. can: it drew that
 * page and could. show: that page into the one at `front` (itself, for a
 * flip) and the screen are on their way, unwaited; 0 when they are not, and
 * the caller drains and converts. */
int v9x_d3d_ga102_can_show(DWORD offset);
int v9x_d3d_ga102_show(DWORD offset, DWORD front);
/* mask is fill_masked's, 0 for the whole cell. */
/* A Direct3D clear's rectangle of the target, of a V9X_D3D_TARGET_FORMAT_*
 * layout, to a pixel of it (a float one's as A8R8G8B8), drawn behind the
 * draws before it; 0 when it was not, and the caller fills the surface. For
 * d3d_core.c. */
int v9x_d3d_ga102_colour_fill(const V9X_DD_SURFACE_LCL *surface, DWORD layout,
                              LONG x1, LONG y1, LONG x2, LONG y2,
                              DWORD pixel);
int v9x_d3d_ga102_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                             DWORD value, DWORD mask);
extern const V9X_ENGINE32_OPS v9x_engine32_nv34;
extern const V9X_ENGINE32_OPS v9x_engine32_svga;
/* engines\eng_svga.c: a flip to the page at `offset`, already drained, shown
 * by copying it to the visible one. 0 for any other engine. */
int v9x_svga_present(DWORD offset);
/* Haswell's Y-tiled Z buffers are filled by the render engine, not the
 * blitter: eng_hsw.c's fill hands a depth destination to d3d\d3d_hsw.c.
 * rect is rDest's left, top, right, bottom; value is on the surface's full
 * scale, 16 bits or, for a 32-bit Z buffer, 24. Returns a V9X_BLT_*
 * outcome. mask (H5f4) is fill_masked's, 0 for the whole cell; on a D24S8
 * the stencil is the value's top byte, written to its own plane through
 * the stencil test, as the Oland's is. */
int v9x_d3d_hsw_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                           DWORD value, DWORD mask, int wait);
/* The GM965's Gen4 Z buffers are Y-tiled as Haswell's are, and filled the
 * same way: eng_i9xx.c's fill hands a depth destination on a Gen4 part to
 * d3d\d3d_g4.c. Arguments and outcome as v9x_d3d_hsw_depth_fill. */
int v9x_d3d_g4_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                          DWORD value, int wait);
/* Evergreen's Z16 is 1D tiled: eng_eg.c's DMA fill takes a whole depth
 * surface and hands any smaller rectangle to d3d\d3d_eg.c, which draws it
 * on the CP, as it does every fill of a D24S8. Arguments and outcome as
 * v9x_d3d_hsw_depth_fill; mask is fill_masked's, 0 for the whole cell. */
int v9x_d3d_eg_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                          DWORD value, DWORD mask, int wait);
/* GCN's go to the CP whole or in part: eng_vi.c's fill hands every Z16
 * fill to d3d\d3d_vi.c, which draws it, and the SDMA fill takes one only
 * when the CP declines. mask (slice 5f4) is fill_masked's, 0 for the
 * whole cell; on a D24S8 the stencil is the value's top byte, written to
 * its own plane, and a D24S8 fill the CP declines is not the SDMA's. */
int v9x_d3d_vi_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                          DWORD value, DWORD mask, int wait);
/* And a 3D device's colour fills the same way, value in the surface's
 * own format; V9X_BLT_DONE or V9X_BLT_DECLINED for the SDMA fill. */
int v9x_d3d_vi_color_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                          DWORD value);

/* The Mach64 core eng_mach64.c owns, once the chip is validated, or null:
 * shared with d3d_mach64.c so 2D and 3D keep one FIFO account. */
struct v9x_m64_engine;
struct v9x_m64_engine *v9x_m64_shared_core(void);

/* Selects one of them from engine.engine_type, or null. In ddhal_core.c. */
const V9X_ENGINE32_OPS *v9x_engine32(void);

/* Consume one armed fault injection, if any. In ddhal_core.c. */
int v9x_fault_injected(void);

/* Shared S3 scanout controls, in engines/vga_scanout.c. */
unsigned char v9x_read_crtc(unsigned char index);
void v9x_write_crtc(unsigned char index, unsigned char value);
int v9x_vga_in_vblank(void);
/* Non-zero when the scanout was programmed; 0 when the offset is not a whole
 * number of doublewords and the registers cannot express it. */
int v9x_vga_set_display_start(DWORD byte_offset);
/* The Rage IIC's CRTC scanout controls, in engines/m64_scanout.c: active
 * only for ATI_RAGE2 stamped with V9X_DD_ENGINE_CAP_FLIP. */
int v9x_m64_scanout_active(void);
int v9x_m64_in_vblank(void);
int v9x_m64_flip_window_open(void);
int v9x_m64_set_display_start(DWORD byte_offset);
/* The SiS 6326's start address (CR0D, CR0C, SR27 D[3:0]), in
 * engines/eng_sis6326.c: active only for SIS_6326 stamped with
 * V9X_DD_ENGINE_CAP_FLIP. */
int v9x_sis_scanout_active(void);
int v9x_sis_set_display_start(DWORD byte_offset);
/* A virtual adapter's Bochs DISPI (X_OFFSET, Y_OFFSET), in
 * engines/vm_scanout.c: active only for VM_DISPI stamped with
 * V9X_DD_ENGINE_CAP_FLIP. Its retrace is the VGA status port's. */
int v9x_vm_scanout_active(void);
int v9x_vm_set_display_start(DWORD byte_offset);
/* The Millennium's start address (CRTC0D, CRTC0C, CRTCEXT0<3:0>), in
 * engines/eng_mga.c: active only for MGA stamped with
 * V9X_DD_ENGINE_CAP_FLIP. Applied at the next line, so written in the
 * blank. */
int v9x_mga_scanout_active(void);
int v9x_mga_set_display_start(DWORD byte_offset);
/* The RIVA 128's start address (CR0D, CR0C, CR19<4:0> behind SR06), in
 * engines/eng_nv3.c: active only for NV3 stamped with
 * V9X_DD_ENGINE_CAP_FLIP. */
int v9x_nv3_scanout_active(void);
int v9x_nv3_set_display_start(DWORD byte_offset);
/* The GT218's start address through its VGA CRTC emulation (CR0D, CR0C,
 * CR35, CR34<5:0> behind CR3F), in engines/eng_nv50.c: active only for
 * NV50, GF100 and GA102 stamped with V9X_DD_ENGINE_CAP_FLIP. */
int v9x_nv50_scanout_active(void);
int v9x_nv50_in_vblank(void);
int v9x_nv50_set_display_start(DWORD byte_offset);
/* The FX 5200's start address (PCRTC 600800h, in bytes), in
 * engines/eng_nv34.c: active only for NV34 stamped with
 * V9X_DD_ENGINE_CAP_FLIP. */
int v9x_nv34_scanout_active(void);
int v9x_nv34_set_display_start(DWORD byte_offset);
/*
 * engines/eng_nv34.c's 3D side, for d3d_nv34.c: begin validates the
 * channel, waits for idle and, once per bring-up, writes the 3D objects
 * and loads the default PGRAPH context; submit writes words at PFIFO's
 * PUT (wrapping as 2D emits do) and kicks; finish waits for idle. Each
 * returns 1, or 0 with the engine given up for the mode.
 */
int v9x_nv34_3d_begin(void);
int v9x_nv34_3d_submit(const unsigned long *words, DWORD count);
int v9x_nv34_3d_finish(void);
/* For the RIVA 128's D3D engine (d3d\d3d_nv3.c), in engines/eng_nv3.c:
 * the engine brought up at any depth, with the D3D object, and idle; and
 * an idle wait that is real at 16 bpp, where the 2D side's returns at
 * once. Zero when the engine is gone. */
int v9x_nv3_3d_begin(void);
int v9x_nv3_3d_idle(void);
/* All of its video memory, RAMIN included, which fb.vram_bytes is not. */
DWORD v9x_nv3_3d_vram_bytes(void);
/* Haswell's plane A, in engines/hsw_scanout.c: active only for
 * INTEL_GEN75 stamped with V9X_DD_ENGINE_CAP_FLIP. A flip is written at
 * any line and pending until DSPASURFLIVE reads the base written. */
int v9x_hsw_scanout_active(void);
int v9x_hsw_scanout_live(void);
int v9x_hsw_in_vblank(void);
int v9x_hsw_set_display_start(DWORD byte_offset);
/* An unsynced flip: the frame copied into the vsync-off copy target, which
 * the plane scans (engines\hsw_scanout.c); failing that, the base written
 * with DSPACNTR's async-flip bit set. */
int v9x_hsw_set_display_start_now(DWORD byte_offset);
/* The whole visible frame copied on the blitter, in engines\eng_hsw.c.
 * render_too: wait for the render engine as well as the blitter first, as
 * every blit does; 0 when the caller knows the frame's draws are done. */
int v9x_hsw_present_copy(DWORD source_offset, DWORD destination_offset);
int v9x_hsw_present_copy_after(DWORD source_offset,
                               DWORD destination_offset);
int v9x_hsw_tiled_present_after(DWORD source_offset, DWORD source_pitch,
                                DWORD destination_offset,
                                DWORD destination_pitch, DWORD width,
                                DWORD height, DWORD bytes_per_pixel);
/* hsw_scanout.c's queued vsync-off present: whether a flip need not drain
 * first; a present still waiting for its frame's draws, made now when they
 * are done (poll) or with the engine idle (flush, which waits for its copy
 * too). d3d_hsw.c: the render sequence that ends what is submitted, the
 * open shared batch closed, and whether it is done. */
int v9x_hsw_flip_queues(void);
/* eng_hsw.c: whether the blitter's last submission, `sent`, is a queued
 * present's copy; and a wait for the blitter's own work. */
int v9x_hsw_blitter_presenting(DWORD sent);
int v9x_hsw_blitter_settle(void);
/* And, without reading the status page (2026-12-19): whether nothing this
 * DLL sent the blitter can still be running but a queued present's copy -
 * the 16-bit driver's blits finish before it returns - and the note that
 * the page showed every sequence stored. */
int v9x_hsw_blitter_quiet(void);
void v9x_hsw_blitter_caught_up(DWORD sent);
void v9x_hsw_present_poll(void);
void v9x_hsw_present_flush(void);
DWORD v9x_d3d_hsw_render_mark(void);
int v9x_d3d_hsw_render_reached(DWORD sequence);
/* Haswell's tiled render-target copies (d3d_hsw.c): a whole surface between
 * linear rows and X tiles on the blitter, waited for (eng_hsw.c); whether a
 * fill at a surface offset goes to its tiled copy, and where, and that it
 * did; the DirectDraw object the last flip named (hsw_scanout.c). */
int v9x_hsw_tiled_copy(DWORD source_offset, DWORD source_pitch,
                       int source_tiled, DWORD destination_offset,
                       DWORD destination_pitch, int destination_tiled,
                       DWORD width, DWORD height, DWORD bytes_per_pixel,
                       int wait_after);
void v9x_d3d_hsw_shadow_present(DWORD offset);
int v9x_d3d_hsw_shadow_source(DWORD offset, DWORD *shadow_offset,
                              DWORD *shadow_pitch);
int v9x_d3d_hsw_shadow_fill(DWORD offset,
                            const V9X_DD_SURFACE_LCL *surface,
                            DWORD *shadow_offset, DWORD *shadow_pitch);
void v9x_d3d_hsw_shadow_filled(DWORD offset);
DWORD v9x_hsw_scanout_dd(void);
/* d3d_hsw.c: submit the draws gathered in a shared render batch. */
void v9x_d3d_hsw_close_open(void);
/* d3d_hsw.c: every tiled target shadow forgotten, unread. */
void v9x_d3d_hsw_shadow_forget_all(void);
/* d3d_hsw.c: a Direct3D colour clear queued on the render engine; 0 for
 * the blitter's fill. */
int v9x_d3d_hsw_color_fill(const V9X_DD_SURFACE_LCL *surface, DWORD format,
                           LONG x1, LONG y1, LONG x2, LONG y2, DWORD color);
/* d3d_hsw.c: the calling process's shadows forgotten, unread. */
void v9x_d3d_hsw_shadow_forget_process(void);
/* d3d_hsw.c: the ring's initialising mark read again at the next draw. */
void v9x_d3d_hsw_mark_forget(void);
/* hsw_scanout.c: the page a frame grab reads for a flip to offset. */
DWORD v9x_hsw_scanout_grab_offset(DWORD offset);
/* The DirectDraw object the next unsynced flip may take its copy target
 * from. */
void v9x_hsw_scanout_note_dd(DWORD lpDD);
/* A block of DirectDraw's stolen-memory heap with no surface attached, in
 * d3d\d3d_place.c: rows x row_bytes from an `align`-rounded offset. */
int v9x_d3d_place_raw(DWORD lpDD, DWORD row_bytes, DWORD rows, DWORD align,
                      DWORD *block_out, DWORD *offset_out);
void v9x_d3d_place_raw_free(DWORD lpDD, DWORD block);
int v9x_d3d_place_pool_raw(DWORD lpDD, DWORD bytes, DWORD *block_out,
                           DWORD *offset_out);
void v9x_d3d_place_pool_raw_free(DWORD lpDD, DWORD block);
int v9x_hsw_flip_pending(void);
void v9x_hsw_note_flip_done(void);
DWORD v9x_hsw_displayed_offset(void);
void v9x_hsw_scanout_reset(void);
/* The Rage 128's CRTC, in engines/r128_scanout.c: active only for
 * ATI_RAGE128 stamped with V9X_DD_ENGINE_CAP_FLIP. A flip is written at
 * any line, taken at the blank, and pending while CRTC_GUI_TRIG_OFFSET
 * reads 1. */
int v9x_r128_scanout_active(void);
int v9x_r128_scanout_live(void);
int v9x_r128_in_vblank(void);
int v9x_r128_set_display_start(DWORD byte_offset);
int v9x_r128_flip_pending(void);
void v9x_r128_note_flip_done(void);
void v9x_r128_scanout_reset(void);
/* The HD 5450's and Carrizo's display controller D1, in
 * engines/eg_scanout.c: active only for ATI_EVERGREEN or ATI_VI stamped
 * with V9X_DD_ENGINE_CAP_FLIP. A flip is
 * written at any line and taken at the vertical blank; pending until
 * GRPH_UPDATE's update-pending bit clears. */
int v9x_eg_scanout_active(void);
int v9x_eg_scanout_live(void);
int v9x_eg_in_vblank(void);
int v9x_eg_set_display_start(DWORD byte_offset);
int v9x_eg_flip_pending(void);
/* The GCN parts queue flips behind the frame (eg_scanout.c): flip_queues
 * says so, set_display_start_now is the unsynced flip, done once written,
 * and flip_advance writes a queued flip whose frame has finished. */
int v9x_eg_flip_queues(void);
int v9x_eg_set_display_start_now(DWORD byte_offset);
void v9x_eg_flip_advance(void);
/* The core's word for the page a queued flip is about to show, drawn: GDI's
 * pointer goes into it (ddhal_core.c). */
void v9x_flip_cursor_before_show(void);
void v9x_eg_note_flip_done(void);
void v9x_eg_scanout_reset(void);
/* The Cezanne's DCN 2.1 HUBP0 and OTG0, in engines/soc15_scanout.c:
 * active only for ATI_SOC15 stamped with V9X_DD_ENGINE_CAP_FLIP. The
 * address is taken at the vertical update; pending until HUBP0 uses it. */
int v9x_dcn21_scanout_active(void);
int v9x_dcn21_scanout_live(void);
int v9x_dcn21_in_vblank(void);
int v9x_dcn21_set_display_start(DWORD byte_offset);
int v9x_dcn21_flip_pending(void);
void v9x_dcn21_note_flip_done(void);
void v9x_dcn21_scanout_reset(void);
/* The DirectDraw overlay on DCN 2.1's pipe 1, in engines/soc15_scanout.c
 * (the placement is velocity9x/dcn21_overlay.h). geometry gives pipe 0's
 * desktop and panel sizes, zero when the overlay cannot be placed; show
 * brings the plane up or moves it; flip changes its address alone. */
struct v9x_soc15_addr;
struct v9x_dcn21_overlay_place;
int v9x_dcn21_overlay_geometry(DWORD *desktop_w, DWORD *desktop_h,
                               DWORD *panel_w, DWORD *panel_h);
int v9x_dcn21_overlay_show(const struct v9x_soc15_addr *address,
                           const struct v9x_dcn21_overlay_place *place);
int v9x_dcn21_overlay_flip(const struct v9x_soc15_addr *address);
int v9x_dcn21_overlay_is_shown(void);
void v9x_dcn21_overlay_hide(void);
/* DirectDraw's side of the overlay, in ddhal_overlay.c: the callbacks,
 * and the hooks ddhal_core.c calls on surface creation, destruction and
 * flips. Every one declines or does nothing unless the engine has the
 * Cezanne's DCN 2.1. */
int v9x_overlay_available(void);
DWORD __stdcall V9xHalUpdateOverlay(V9X_DDHAL_UPDATEOVERLAYDATA *data);
DWORD __stdcall V9xHalSetOverlayPosition(
    V9X_DDHAL_SETOVERLAYPOSITIONDATA *data);
DWORD v9x_overlay_can_create(DWORD caps, DWORD different_format);
void v9x_overlay_request_blocks(V9X_DDHAL_CREATESURFACEDATA *data);
void v9x_overlay_forget(const V9X_DD_SURFACE_LCL *surface);
DWORD v9x_overlay_flip(const V9X_DD_SURFACE_LCL *current,
                       const V9X_DD_SURFACE_LCL *target);
void v9x_overlay_reset(void);
/* engines/eng_soc15.c, for soc15_scanout.c: the heap's GPU address and
 * size once SDMA0 is validated and idle; zero when it cannot be given. */
struct v9x_soc15_addr;
int v9x_soc15_flip_heap(struct v9x_soc15_addr *heap, DWORD *bytes);
/*
 * engines/eng_soc15.c, for vi_cp.c's SOC15 mode (Phase 5 of
 * docs\plans\ati-cezanne-gfx9-3d.md): the graphics CP the ring test left
 * running. cp_ready: the engine is up with the CP running. cp_addresses:
 * the GPU address high byte and the window's and heap's low halves, once
 * validated. cp_put: count dwords (under half the 8 KiB ring) in once
 * there is room, HDP flushed, the write pointer moved; zero on failure.
 * hdp_invalidate: before the CPU reads what the CP wrote. cp_give_up:
 * the CP halted for the session. dma_settle: SDMA's queued work done.
 */
int v9x_soc15_cp_ready(void);
int v9x_soc15_cp_addresses(DWORD *high, DWORD *window_low, DWORD *heap_low);
int v9x_soc15_cp_put(const v9x_u32 *dwords, DWORD count);
void v9x_soc15_hdp_invalidate(void);
void v9x_soc15_cp_give_up(void);
int v9x_soc15_dma_settle(void);
/* The Radeon X1200 IGP's (RS690) AVIVO controller D1, in
 * engines/rs690_scanout.c: active only for ATI_RS690 (or ATI_RV515, R600)
 * stamped with V9X_DD_ENGINE_CAP_FLIP. Written under D1GRPH_UPDATE_LOCK, taken at the
 * vertical blank; pending until SURFACE_UPDATE_PENDING clears. */
int v9x_rs690_scanout_active(void);
int v9x_rs690_scanout_live(void);
int v9x_rs690_in_vblank(void);
int v9x_rs690_set_display_start(DWORD byte_offset);
int v9x_rs690_flip_pending(void);
void v9x_rs690_note_flip_done(void);
void v9x_rs690_scanout_reset(void);
/* engines/eng_rs690.c, for rs690_scanout.c: D1GRPH's address for the
 * surface at byte_offset, after the 2D engine has gone idle; zero when it
 * cannot be given. */
int v9x_rs690_flip_address(DWORD byte_offset, DWORD *address);
/* engines/eng_rs690.c, for d3d/d3d_rs690.c: the engine validated (its 2D
 * and 3D init lists written for this mode), the frame buffer's MC address
 * and where the mapped frame buffer starts in it; zero when the engine is
 * not usable. Marks the engine as having drawn, so the next idle wait
 * flushes. */
int v9x_rs690_3d_begin(DWORD *fb_gpu_base, DWORD *desktop_offset);
/* The RS690's command processor, in engines/rs690_cp.c. settle: the CP off,
 * a ring of ours finished and stopped, before validation writes the engine;
 * zero for a CP that is somebody else's. start: the CP on, or left off for
 * register writes; the engine is idle. While running, every engine write
 * goes through put_writes (at most V9X_RS690_3D_WRITES) or put_draw, and
 * kick gives them to the CP; those two answer zero when nothing was
 * written. drain: finished and flushed, zero while busy; a timeout in it or
 * in a put clears V9X_DD_ENGINE_VALID. desktop_gpu is the mapped frame
 * buffer's GPU address. */
int v9x_rs690_cp_settle(DWORD desktop_gpu);
void v9x_rs690_cp_start(DWORD desktop_gpu);
int v9x_rs690_cp_running(void);
int v9x_rs690_cp_put_writes(const v9x_u32 *offsets, const v9x_u32 *values,
                            DWORD count);
int v9x_rs690_cp_put_draw(DWORD vf_cntl, const DWORD *vertices,
                          const DWORD *uv1, DWORD vertex_count);
void v9x_rs690_cp_kick(void);
int v9x_rs690_cp_drain(int wait);
/* The CP off when a Direct3D context ends, everything drained; the next
 * draw starts it again. Nothing on another engine. In eng_rs690.c. */
void v9x_rs690_cp_rest(void);
/* The CP off, after a drain. */
void v9x_rs690_cp_stop(void);
/* The Radeon 9250's (RV280) legacy CRTC, in engines/rv280_scanout.c:
 * active only for ATI_RV280 or ATI_RV380 stamped with
 * V9X_DD_ENGINE_CAP_FLIP. Written
 * under OFFSET_LOCK as r100_page_flip does, taken at the vertical blank;
 * pending until GUI_TRIG_OFFSET clears. */
int v9x_rv280_scanout_active(void);
int v9x_rv280_scanout_live(void);
int v9x_rv280_in_vblank(void);
int v9x_rv280_set_display_start(DWORD byte_offset);
int v9x_rv280_flip_pending(void);
void v9x_rv280_note_flip_done(void);
void v9x_rv280_scanout_reset(void);
/* engines/eng_rv280.c, for rv280_scanout.c: CRTC_OFFSET's value for the
 * surface at byte_offset, after the 2D engine has gone idle; zero when it
 * cannot be given. */
int v9x_rv280_flip_address(DWORD byte_offset, DWORD *value);
/* engines/eng_rv280.c, for d3d/d3d_rv280.c: the engine validated (its 2D
 * and 3D init lists written for this mode) and idle after 2D work, the
 * frame buffer's GPU address and where the mapped frame buffer starts in
 * it; zero when the engine is not usable. Marks the engine as having drawn,
 * so the next idle wait flushes. */
int v9x_rv280_3d_start(DWORD *fb_gpu_base, DWORD *desktop_offset);
/* Non-zero when this Rage 128's flips go into the CCE ring behind the
 * frame instead of waiting for it. */
int v9x_r128_flip_queues(void);
/* The Rage 128's CCE, in engines/r128_cce.c. submit starts it if needed
 * and leaves it running; drain stops it, with the drawing finished and the
 * pixel caches flushed. Non-zero on success; drain(0) answers 0 while the
 * engine is still busy. A timeout in either clears V9X_DD_ENGINE_VALID.
 * count is even. */
int v9x_r128_cce_submit(const v9x_u32 *dwords, DWORD count);
int v9x_r128_cce_drain(int wait);
/* Flips through the ring: queues reports whether this boot's CCE runs a
 * ring; queue_flip puts a CRTC_OFFSET value in it behind everything
 * submitted (0 if it could not); in_flight is non-zero until the CCE has
 * executed the last one queued. */
int v9x_r128_cce_flip_queues(void);
/* AGP vertex space for an indexed draw (r128_cce.c): non-zero with the
 * linear address and the vertex list offset; zero to draw another way. */
int v9x_r128_cce_vertex_space(DWORD bytes, volatile DWORD **linear,
                              DWORD *card_offset);
int v9x_r128_cce_queue_flip(DWORD crtc_offset);
int v9x_r128_cce_flip_in_flight(void);
/* The GT218's 3D batches, in engines/eng_nv50.c, on the 2D engine's one
 * channel. begin validates the engine and waits for everything issued
 * to drain (GDI's kicks too), then hands out the 3D push area and the 3D
 * scratch (programs and texture tables), each as the CPU writes it and
 * as the GPU addresses it, and the channel's build count (a rebuilt
 * channel has lost the 3D object and setup). submit kicks count words
 * written at the push area and returns without waiting. Zero from either
 * when the engine cannot take the batch; a kick PFIFO never shows gives
 * the engine up. */
int v9x_nv50_3d_begin(volatile DWORD **push, DWORD *push_words,
                      volatile DWORD **scratch, DWORD *scratch_gpu,
                      DWORD *generation);
int v9x_nv50_3d_submit(DWORD count);
/* The unit a tiled Z or colour shadow is placed in (nv50_rblock.h): the
 * card's row block from its memory configuration, made a whole number of
 * 64 KiB pages; 0 while the engine is not valid or the registers are not
 * a configuration. */
DWORD v9x_nv50_rblock_unit_now(void);
/* d3d/d3d_nv50.c, for eng_nv50.c. resolve copies every Direct3D shadow
 * target with newer drawing back to its linear target (step 5b of
 * docs\plans\nvidia-gt218-3d-z.md); zero if a copy failed. depth_fill
 * fills a rectangle of a Z buffer the 3D engine placed, which is tiled,
 * by a draw; V9X_BLT_* as a fill answers. */
int v9x_d3d_nv50_resolve(void);
int v9x_d3d_nv50_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                            DWORD value, int wait);
/* The same for a D24S8 buffer's depth (V9X_BLT_MASK_DEPTH24) or stencil
 * (V9X_BLT_MASK_STENCIL8) alone, the other part of each cell kept. */
int v9x_d3d_nv50_depth_fill_masked(V9X_DD_SURFACE_LCL *surface,
                                   const LONG *rect, DWORD value, DWORD mask);
/* The Evergreen CP, in engines/eg_cp.c. ready: the 3D window is mapped
 * and the CP has not failed. submit starts it if needed (once per HAL),
 * waits for queued DMA work, and puts a padded stream in the ring; drain
 * waits for it to finish and flushes HDP, drain(0) answering 0 while it
 * is still busy. vertex_space gives room in the vertex arena, draining
 * first when it wraps. A timeout in any of them gives the CP up. */
int v9x_eg_cp_ready(void);
int v9x_eg_cp_running(void);
int v9x_eg_cp_submit(const v9x_u32 *dwords, DWORD count);
int v9x_eg_cp_drain(int wait);
/* Batches flushed as a group (eg_cp.c's note at v9x_eg_cp_open): a batch
 * without its own cache flush, drawing into target and depth (GPU
 * addresses' low halves, 0 for none); and closing the group before a
 * batch samples low. Non-zero on success; zero gave the CP up. */
int v9x_eg_cp_submit_open(const v9x_u32 *dwords, DWORD count, DWORD target,
                          DWORD depth);
int v9x_eg_cp_before_read(DWORD low);
/* For the shadow of a stream about to be built for submit_open (eg_3d.h):
 * null on every chip since 1.15.0, so each draw sends all its state, as
 * Trinity always did (the stall on one HD 5450, in eg_cp.c). One
 * attached and not submitted makes the next start from nothing, and so do
 * a submission without it and every drain. */
struct v9x_eg_pm4_shadow *v9x_eg_cp_shadow_attach(void);
int v9x_eg_cp_vertex_space(DWORD bytes, volatile DWORD **linear, DWORD *gpu);
/* Slot which of the translated pixel shaders (eg_3d.h,
 * V9X_EG_WINDOW_PROGRAMS), to be written: everything queued is drained
 * first, as a batch still running may use what the slot held. */
int v9x_eg_cp_program_space(DWORD which, volatile DWORD **linear, DWORD *gpu);
/* The same in the room for DirectX 9's (V9X_EG_WINDOW_PROGRAMS9): bytes from
 * at, both the caller's to keep. */
int v9x_eg_cp_program9_space(DWORD at, DWORD bytes, volatile DWORD **linear,
                             DWORD *gpu);
/* Where the framebuffer mapping starts in the GPU's address space, read
 * from the chip without starting the CP: bits 39:32 of every address in
 * gpu_high, the heap's bits 31:0 in heap_gpu; zero when it cannot be. After
 * it has answered, a shader slot's GPU address, bits 31:0 (eg_shader.h,
 * V9X_EG_SLOT_*). */
int v9x_eg_cp_addresses(DWORD *gpu_high, DWORD *heap_gpu);
DWORD v9x_eg_cp_shader_gpu(DWORD which);
/* engines/eng_eg.c: waits for DMA work queued since the engine was last
 * idle, so a 3D batch never reads what a fill or copy has yet to write.
 * Non-zero when idle, or when the DMA engine is not running.
 * heap_address, for eg_scanout.c: the heap's GPU address as bits 39:32 and
 * 31:0, zero until the engine is validated. */
int v9x_eg_dma_settle(void);
int v9x_eg_heap_address(DWORD *high, DWORD *low);
/* The R6xx CP (HD 2600 XT), in engines/r6_cp.c, Evergreen's contract
 * above: ready, submit, drain and vertex_space as v9x_eg_cp_*. addresses
 * gives the heap's GPU address (R6xx's are 32 bits) and
 * CC_GC_SHADER_PIPE_CONFIG, which the default state takes, read without
 * starting the CP; shader_gpu a slot's address (r6_shader.h,
 * V9X_R6_SLOT_*) once addresses has answered. */
int v9x_r6_cp_ready(void);
int v9x_r6_cp_submit(const v9x_u32 *dwords, DWORD count);
int v9x_r6_cp_drain(int wait);
int v9x_r6_cp_vertex_space(DWORD bytes, volatile DWORD **linear, DWORD *gpu);
int v9x_r6_cp_addresses(DWORD *heap_gpu, DWORD *pipe_config);
DWORD v9x_r6_cp_shader_gpu(DWORD which);
/* V9X_R6_CHIP_RV610 for the engine the RV610 row stamps, else
 * V9X_R6_CHIP_RV630 (r6_3d.h). */
v9x_u32 v9x_r6_cp_chip(void);
/* This board's tiling group, 256 or 512 bytes: the row step of a mip
 * chain's levels (r6_3d.h, v9x_r6_3d_group_bytes). */
v9x_u32 v9x_r6_cp_group_bytes(void);
/* engines/eng_r6.c: waits for DMA work queued since the engine was last
 * idle, so a 3D batch never reads what a fill or copy has yet to write.
 * Non-zero when idle, or when the DMA engine is not running. */
int v9x_r6_dma_settle(void);
/* engines/eng_r6.c, for rs690_scanout.c's flips on the RV630: the GPU
 * address D1GRPH takes for a surface byte_offset into the heap; zero
 * until the engine is validated or for an offset outside the heap. */
int v9x_r6_flip_address(DWORD byte_offset, DWORD *address);
/* d3d/d3d_r6.c: a rectangle of a 1D-tiled Z16 drawn on the CP, for
 * eng_r6.c's fills short of the whole surface (as v9x_d3d_eg_depth_fill). */
int v9x_d3d_r6_depth_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                          DWORD value, int wait);
/* engines/eng_vi.c, for eg_scanout.c on Carrizo: dma_settle waits for the
 * SDMA work queued since the engine was last idle (non-zero when idle, or
 * when it is not running); heap_address gives the heap's GPU address as
 * bits 39:32 and 31:0, zero until the engine is validated. */
int v9x_vi_dma_settle(void);
int v9x_vi_heap_address(DWORD *high, DWORD *low);
/* engines/vi_cp.c, for eng_vi.c: the note that DMA wrote, so the next CP
 * batch syncs its caches. */
void v9x_vi_cp_note_dma(void);
/* engines/eng_vi.c, for eg_scanout.c's queued flips: the CP fence and SDMA
 * sequence submitted so far, and whether both engines have passed them
 * (one read each, no wait). */
void v9x_vi_frame_mark(DWORD *cp_fence, DWORD *dma_sequence);
int v9x_vi_frame_done(DWORD cp_fence, DWORD dma_sequence);
/* What the engines wrote, for the CPU to read, and what the CPU wrote, for
 * the display (HDP's caches). */
void v9x_vi_frame_visible(void);
/* engines/eng_vi.c: the 4 MiB window's GPU address, as heap_address. */
int v9x_vi_window_address(DWORD *high, DWORD *low);
/* The Carrizo graphics CP, in engines/vi_cp.c, as Evergreen's above:
 * ready, submit (starting it once per HAL, after queued SDMA work), drain,
 * vertex_space (low halves; the high half is the window's). Each batch
 * ends with an end-of-pipe fence at fence_low carrying fence_next, which
 * submit then waits on as the batch's completion. shader_low is a shader
 * slot's GPU low half (V9X_VI_CP_SLOT_*), once addresses has answered. */
#define V9X_VI_CP_SLOT_VS        0ul
/* Then the pixel shaders, slot 1 + V9X_VI_PS_* (vi_shader.h), and the
 * same three with specular added, slot 4 + V9X_VI_PS_*. */
#define V9X_VI_CP_SLOT_PS_FIRST  1ul
#define V9X_VI_CP_SLOT_PS_SPECULAR_FIRST 4ul
/* GFX6 only: si_shader.h's TL2 VS, for a two-unit draw; empty elsewhere. */
#define V9X_VI_CP_SLOT_VS2       7ul
/* GFX6 only: si_shader.h's wide VS, for a pixel shader draw. */
#define V9X_VI_CP_SLOT_VS_WIDE   8ul
/* GFX6 only: si_shader.h's wide9 VS, for a pixel shader 2.0 draw. */
#define V9X_VI_CP_SLOT_VS_WIDE9  9ul
#define V9X_VI_CP_SLOT_COUNT     10ul
int v9x_vi_cp_ready(void);
int v9x_vi_cp_running(void);
/*
 * Oland: the engine and memory clocks si_clocks.c's policy picks from the
 * card's VBIOS, set by the VBIOS's own tables before the engines start
 * (engines\si_clock_apply.c, docs\plans\ati-si-clocks-from-the-vbios.md).
 * device is the PCI device id the ROM must name. 0 only when a table
 * stopped part way; every other outcome, set or left, returns 1. The
 * outcome goes to C:\V9XDIAG\V9XCLK.TXT.
 */
int v9x_si_clocks_apply(DWORD device);
/*
 * Trinity: the engine clock tn_clocks.c's policy picks from the APU's
 * VBIOS, set by the VBIOS's own SetEngineClock at Evergreen engine
 * validation (engines\tn_clock_apply.c). 0 only when the table stopped
 * part way; every other outcome returns 1. The outcome goes to
 * C:\V9XDIAG\V9XCLK.TXT.
 */
int v9x_tn_clocks_apply(void);
/*
 * Carrizo: sclk DPM on and the engine clock pinned at carrizo_sclk.c's
 * level, by SMU messages at engine validation (engines\cz_sclk_apply.c).
 * Never a reason to decline the engine: a refusal is only recorded. The
 * outcome goes to C:\V9XDIAG\V9XCZCLK.TXT.
 */
void v9x_cz_sclk_apply(void);
/*
 * The discrete Evergreen and Northern Islands rows: the VDDC, engine and
 * memory clocks eg_clocks.c's policy picks from the card's VBIOS, set by
 * the VBIOS's own SetVoltage, SetEngineClock and SetMemoryClock at engine
 * validation (engines\eg_clock_apply.c). device is the PCI device id the
 * ROM must name. 0 only when a table stopped part way; every other
 * outcome, set or left, returns 1. The outcome goes to
 * C:\V9XDIAG\V9XCLK.TXT.
 */
int v9x_eg_clocks_apply(DWORD device);
int v9x_vi_cp_submit(const v9x_u32 *dwords, DWORD count, DWORD fence);
/* Batches fenced as a group (vi_cp.c's note at v9x_vi_cp_open): one with
 * no fence of its own, drawing into target and depth (GPU low halves, 0
 * for none), synced when it begins with the shader-cache sync; the
 * group's fence; closing the group before a batch samples low; and
 * whether the next batch must carry the sync. */
int v9x_vi_cp_submit_open(const v9x_u32 *dwords, DWORD count, DWORD target,
                          DWORD depth, int synced);
int v9x_vi_cp_close(void);
int v9x_vi_cp_before_read(DWORD low);
int v9x_vi_cp_sync_due(void);
/* Bytes left unwritten after shader code in the arena, past the SQ's
 * instruction prefetch (vi_cp.c, v9x_vi_cp_sync). */
#define V9X_VI_CP_SHADER_PAD 256ul
int v9x_vi_cp_drain(int wait);
int v9x_vi_cp_vertex_space(DWORD bytes, volatile DWORD **linear,
                           DWORD *gpu_low);
DWORD v9x_vi_cp_vertex_epoch(void);
struct v9x_vi_pm4_shadow *v9x_vi_cp_shadow_attach(void);
int v9x_vi_cp_addresses(DWORD *high, DWORD *heap_low);
DWORD v9x_vi_cp_shader_low(DWORD which);
DWORD v9x_vi_cp_fence_low(void);
DWORD v9x_vi_cp_fence_next(void);
/* The resident buffer pool's stamps and writes (vi_cp.c says how). */
DWORD v9x_vi_cp_completed(void);
DWORD v9x_vi_cp_starts_count(void);
int v9x_vi_cp_wait_stamp(DWORD stamp);
void v9x_vi_cp_note_cpu_write(void);
/* The last batch's fence, and whether the CP has written it or a later
 * one (non-zero also when nothing is outstanding); no wait. */
DWORD v9x_vi_cp_last_fence(void);
int v9x_vi_cp_fence_passed(DWORD fence);
/* The two the core calls, in engines/i9xx_scanout.c: the Intel pipe
 * controls on a boot that armed the Intel flip, the Rage IIC's CRTC on
 * that chip, the SiS start address on the 6326, the VGA ones otherwise. */
int v9x_in_vblank(void);
int v9x_set_display_start(DWORD byte_offset);
/* The same, for a flip that skips the blank: the base is written to the
 * register at once and nothing is queued to the retrace. Differs from the
 * call above only on Intel, which otherwise flips through the ring. */
int v9x_set_display_start_now(DWORD byte_offset);
/* The flipping DirectDraw object, before either call above: a scanout that
 * needs a block of video memory for an unsynced flip takes it from that
 * object's heap. A no-op on every scanout but Haswell's. */
void v9x_scanout_note_dd(DWORD lpDD);
/* A new session or mode, from DriverInit: drops the PIPESTAT baseline so
 * the next flip opens a fresh measurement boundary, and the scanline
 * readings that describe the old timing. */
void v9x_scanout_reset(void);
/* Non-zero when v9x_in_vblank has a retrace to report: always for the VGA
 * status port, and for the Intel controls only while exactly one pipe and
 * plane are live. A flip armed without one cannot complete and is not
 * armed. */
int v9x_scanout_vblank_available(void);
/* Non-zero when the display-start write must be made INSIDE the vertical
 * blank because the hardware applies it at once rather than latching it at
 * the next retrace: the Intel controls, on intel65's evidence. */
int v9x_scanout_writes_in_blank(void);
/* Non-zero while an immediately applied base may be written: the first
 * lines of the vertical blank on the Intel path, the VGA blank elsewhere. */
int v9x_scanout_flip_window_open(void);
/* The offset the display is scanning from right now, read from the live
 * plane base register; 0xffffffff when the Intel controls are not active
 * or no plane resolves. */
DWORD v9x_scanout_displayed_offset(void);
/* Wait for the flip in progress, if any, to be taken by the scanout, so a
 * draw that follows lands off screen. NONE when nothing was pending, DONE
 * when the flip completed inside the bound, TIMEOUT when the bound ran out
 * (the flip state machine has then abandoned it). Direct3D draws are not
 * gated on GetFlipStatus by the runtime; this is that gate (intel78). */
#define V9X_FLIP_WAIT_NONE     2
#define V9X_FLIP_WAIT_DONE     1
#define V9X_FLIP_WAIT_TIMEOUT  0
int v9x_flip_wait_done(void);
/* Non-zero when a flip is still pending, with ONE advance of the flip state
 * machine and no wait. The instrument for a backend that does not gate its
 * draws on the flip; d3d_virge.c uses it to count the exposure. */
int v9x_flip_pending(void);
/*
 * The present trace (V9X_D3D_PRESENT_TRACE records). Order is the point:
 * a draw between an accepted flip and its completion, aimed at the buffer
 * the flip released, is premature reuse; the same draw aimed at the buffer
 * the flip presented is a stale binding. Aggregate counters cannot tell
 * those apart, so the three record kinds go into one ring.
 */
#define V9X_PRESENT_TRACE_FLIP_ACCEPTED 1ul
#define V9X_PRESENT_TRACE_FLIP_DONE     2ul
#define V9X_PRESENT_TRACE_DRAW          3ul
/* A DDI 7+ SETRENDERTARGET: context is the handle, with
 * V9X_PRESENT_SETRT_PRIMARY when it resolved to the surface carrying
 * PRIMARYSURFACE, V9X_PRESENT_SETRT_MOVED when it was found on another
 * surface of the chain than the one CreateSurfaceEx recorded, and
 * V9X_PRESENT_SETRT_REBOUND when a DDI 8 front was replaced by its back
 * buffer; offset is the target the context draws to after it
 * (docs\issues\2026-12-14-hd2500-dx9-render-target-textures.md). */
#define V9X_PRESENT_TRACE_SETRT         4ul
#define V9X_PRESENT_SETRT_PRIMARY       0x80000000ul
#define V9X_PRESENT_SETRT_MOVED         0x40000000ul
#define V9X_PRESENT_SETRT_REBOUND       0x20000000ul
void v9x_present_trace(DWORD kind, DWORD context, DWORD offset);
/* ddhal_core.c: the page (v9x_surface_offset) the calling process's next
 * flip will show, from its last flips' cycle; 0 when not known. The
 * history is started over for each new primary chain. */
int v9x_present_next_page(DWORD *offset);
void v9x_present_history_reset(void);
/* The offset of the most recently accepted flip - the buffer the panel was
 * last told to show. A draw aimed at it is a draw into the presented
 * buffer. */
DWORD v9x_present_flip_offset(void);
/* The surface the last accepted flip took off the screen; it is still on
 * it while that flip is pending. */
DWORD v9x_present_retiring_offset(void);
/* Whether GDI may be drawing on the screen: true unless this process holds
 * exclusive mode and has not flipped back to the GDI surface. A backend
 * leaves rendering running only while this is false (ddhal_core.c). */
int v9x_present_gdi_may_draw(void);
/*
 * Whether this batch is the frame's first draw to record, and consume the
 * marker if so. `submitted` says whether the backend actually launched a
 * command, which the caller establishes with v9x_present_submissions
 * across the call: the rule is in src\common\drawnote.c and is tested
 * there, because neither a return value nor call ordering is evidence of a
 * submission.
 */
int v9x_present_draw_record(int submitted);
/* Counted where commands launch, so a caller can tell whether a backend
 * call put anything on the hardware. */
void v9x_present_note_submission(void);
DWORD v9x_present_submissions(void);
/*
 * The flip sequence, so a diagnostic taken in the scanout path can be tied
 * to the present trace and to a panel recording. One more reader of the
 * same counter the trace already stamps; nothing here changes it.
 */
DWORD v9x_present_sequence(void);
/*
 * Tell the scanout layer which flip carried the buffer it last sampled.
 * Called after the sequence advances, because the sample is taken while
 * the flip can still be declined.
 */
void v9x_scanout_note_flip_sequence(DWORD sequence);
/* Intel rendering completion (d3d_i9xx.c). render_drain: 1 when nothing the
 * GPU was given is still unfinished, 0 when something is and the caller
 * should answer WASSTILLDRAWING; one bounded poll with wait, none without.
 * reset: a new session. Exported for ddhal_core's Flip, Lock and Blt; the
 * S3 engines have their own idle through V9X_ENGINE32_OPS. */
int v9x_d3d_i9xx_render_drain(int wait);
void v9x_d3d_i9xx_reset(void);
/* Non-zero when this boot's Intel flip goes through the ring: the display
 * takes it at the retrace and reports it pending meanwhile. */
int v9x_scanout_hw_flip(void);
int v9x_scanout_hw_flip_pending(void);
/* Non-zero when the active scanout's flip is queued in the engine's
 * command stream behind the frame, so Flip need not wait for the drawing
 * (the Rage 128 on its CCE ring, and the GCN parts behind their fences). */
int v9x_scanout_flip_queued(void);
/* A submission has gone to the GPU: a flip queued behind an earlier frame
 * that has now finished is written (the GCN parts; a no-op elsewhere). */
void v9x_scanout_flip_advance(void);
/* Non-zero when the active scanout takes a new base only at the vertical
 * blank even when it is written unsynced, so an unsynced flip is pending
 * until then (v9x_vsync_flip_stays_pending). The function lists them. */
int v9x_scanout_unsynced_base_latches(void);
/* The flip state machine has just declared a flip done: read the plane base
 * back and count whether it holds the offset that was flipped to. A no-op
 * on the VGA path. */
void v9x_scanout_note_flip_done(void);
/* The Gen3 ring submission the draws use, in d3d\d3d_i9xx.c. EXTERNAL from
 * 2026-09-18 so the scanout module can put a flip in the same ring; every
 * stream through it has passed an allowlist first. */
int v9x_d3d_i9xx_ring_submit(const DWORD *stream, DWORD dwords);
/* A 2D blit stream (blit plus MI_FLUSH) sealed with the breadcrumb, passed
 * through the 2D allowlist and submitted; 1 when the ring took it. For
 * engines\eng_i9xx.c. EXTERNAL from 2026-09-25, for the reason the ring
 * submit is: the breadcrumb sequence stays private to d3d_i9xx.c. */
int v9x_d3d_i9xx_submit_blt(DWORD *stream, DWORD dwords, DWORD capacity,
                            DWORD bytes_per_pixel);
/* A Gen4 3D batch (d3d\d3d_g4.c) started from the ring and sealed with the
 * breadcrumb; the batch itself was built and checked by g4_3d.c. 1 when
 * the ring took it; with wait, 1 only once the breadcrumb landed. sequence,
 * when not null, receives the breadcrumb value that marks it done, for the
 * Gen4 engine's slot reuse. EXTERNAL from 2026-10-21, for the reason
 * submit_blt is. */
int v9x_d3d_i9xx_submit_g4_batch(DWORD batch_address, int wait,
                                 DWORD *sequence);

/* CPU blit fallbacks, in blt_cpu.c. The plain pair works in the aperture;
 * the _in forms take the base each offset is relative to, which is how the
 * vbe screen shadow's half of a blit to the primary is drawn (option B of
 * docs\plans\vbe-shadow-framebuffer.md). */
void v9x_cpu_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                  DWORD bytes_per_pixel);
void v9x_cpu_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                  DWORD destination_offset, DWORD bytes_per_pixel);
void v9x_cpu_fill_in(V9X_DDHAL_BLTDATA *data, BYTE *base, DWORD offset,
                     DWORD bytes_per_pixel);
/* A 32-bit fill of `mask`'s bits only: a D24S8 depth or stencil clear. */
void v9x_cpu_fill_masked(V9X_DDHAL_BLTDATA *data, DWORD offset, DWORD mask);
void v9x_cpu_copy_in(V9X_DDHAL_BLTDATA *data,
                     const BYTE *source_base, DWORD source_offset,
                     BYTE *destination_base, DWORD destination_offset,
                     DWORD bytes_per_pixel);
/* The same copy skipping source pixels equal to key (DDBLT_KEYSRC). */
void v9x_cpu_copy_keyed_in(V9X_DDHAL_BLTDATA *data,
                           const BYTE *source_base, DWORD source_offset,
                           BYTE *destination_base, DWORD destination_offset,
                           DWORD bytes_per_pixel, DWORD key);
/* Copy rows of row_bytes at offset, stepping by pitch, from one base to
 * another of the same layout. */
void v9x_cpu_rect_copy(BYTE *destination_base, const BYTE *source_base,
                       DWORD offset, DWORD row_bytes, DWORD rows,
                       DWORD pitch);

/*
 * The Direct3D block, in d3d\d3d_core.c.
 *
 * v9x_d3d_publish fills the shared block's D3D global data, texture formats
 * and callback tables. DriverInit calls it at the point the single-file build
 * wrote those fields inline; the 16-bit side still clamps them back out for a
 * chipset whose engine_caps lack D3D.
 *
 * v9x_d3d_depth_bytes_per_pixel is the 2D side's one question for the D3D
 * side, and exists so that DDBLT_DEPTHFILL can fill a depth surface without
 * this file knowing how wide a depth pixel is on any particular chip. Zero
 * means the fitted chip has no D3D engine and therefore no depth buffers.
 * Declared here as well as in d3d\d3d_internal.h because ddhal_core.c must
 * not include the D3D internals to ask one number.
 */
void v9x_d3d_publish(V9X_DD_SHARED *shared);

/*
 * Source colour keys, per surface.
 *
 * DirectDraw tells the driver about a colour key once, through the surface
 * SetColorKey callback, and never again; the key is not in any structure the
 * D3D entry points receive. The HAL therefore keeps a small table, keyed by
 * the surface's LCL pointer, which the ViRGE engine consults at draw time.
 * `dirty` says the texels may have changed since the engine last rewrote
 * their alpha bits from the key: set by SetColorKey itself, by Unlock and by
 * a Blt into the surface, and by a TextureSwap. A HEL blit the HAL never
 * sees does not set it - recorded as a limit, not hidden.
 */
typedef struct v9x_d3d_color_key {
    const V9X_DD_SURFACE_LCL *surface;
    DWORD low;
    DWORD high;
    DWORD dirty;
} V9X_D3D_COLOR_KEY;

#define V9X_D3D_COLOR_KEY_COUNT 128ul

void v9x_d3d_color_key_set(const V9X_DD_SURFACE_LCL *surface, DWORD flags,
                           DWORD low, DWORD high);
void v9x_d3d_color_key_touch(const V9X_DD_SURFACE_LCL *surface);
void v9x_d3d_color_key_forget(const V9X_DD_SURFACE_LCL *surface);
/*
 * ARGB4444 textures whose alpha LSBs the Rage IIC rewrote to answer an
 * alpha test (v9x_r2_alpha_mask_texel), per surface. `key` is the test the
 * texels answer, zero when they may have changed since: cleared on the same
 * events as a colour key's dirty flag, with the same HEL-blit gap.
 */
typedef struct v9x_d3d_alpha_mask {
    const V9X_DD_SURFACE_LCL *surface;
    DWORD key;
} V9X_D3D_ALPHA_MASK;

#define V9X_D3D_ALPHA_MASK_COUNT 512ul

/* The surface's entry, claimed with key zero if it had none; 0 when full. */
V9X_D3D_ALPHA_MASK *v9x_d3d_alpha_mask_entry(
    const V9X_DD_SURFACE_LCL *surface);
void v9x_d3d_alpha_mask_touch(const V9X_DD_SURFACE_LCL *surface);
void v9x_d3d_alpha_mask_forget(const V9X_DD_SURFACE_LCL *surface);
/* And every texture record naming it, for the same reason and at the same
 * moment: a record outlives the context that created it now, so a destroyed
 * surface has to be what ends one. */
void v9x_d3d_textures_forget_surface(const V9X_DD_SURFACE_LCL *surface);
/* And every context whose render target or Z buffer it is: the runtime may
 * destroy those before the context, whose later lookups re-read the
 * target's address (v9x_d3d_contexts_forget_surface, d3d_core.c). */
void v9x_d3d_contexts_forget_surface(const V9X_DD_SURFACE_LCL *surface);
/*
 * Counts every CreateSurface, DestroySurface, AddAttachedSurface and mode
 * set (2026-12-19), the moments a surface's memory or its chain of
 * attachments can change: what is worked out from them per draw (d3d_hsw.c's
 * mip levels) is kept while it stays the same. Shared, as the surfaces are.
 */
extern DWORD v9x_surface_generation;
/*
 * Surface memory an engine lays out itself. CreateSurface asks the engine
 * first and returns what it answers: DRIVER_HANDLED with every surface of
 * the list placed, or DRIVER_NOTHANDLED for DirectDraw's heap to place them
 * as before. DestroySurface tells the engine so it can release what it
 * placed. Both are no-ops for an engine that places nothing - today every
 * engine but Gen3, which must place a mip chain where its sampler reads it.
 */
DWORD v9x_d3d_create_surface(V9X_DDHAL_CREATESURFACEDATA *data);
void v9x_d3d_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data);
/* The engine's own layout converted for a CPU Lock and back at Unlock
 * (d3d_internal.h, lock_surface). */
void v9x_d3d_lock_surface(const V9X_DD_SURFACE_LCL *surface);
void v9x_d3d_unlock_surface(const V9X_DD_SURFACE_LCL *surface);
/* A locked rectangle's address (rect as DirectDraw has it, left, top, right,
 * bottom; null for the whole surface) in a format that has a code and no bit
 * count, from which DirectDraw would work it out: L16, the signed and the
 * float ones, and a rectangle of a DXT one. 0 for any other surface, whose
 * address is DirectDraw's to give. */
DWORD v9x_d3d_lock_address(const V9X_DD_SURFACE_LCL *surface,
                           const LONG *rect);
/* The engine's surface_access op (d3d_internal.h): a surface, or with 0
 * every surface, about to be reached other than by the engine's draws. */
void v9x_d3d_surface_access(const V9X_DD_SURFACE_LCL *surface, int write);
/* A surface changed outside the engine: an Unlock or a Blt's destination
 * (d3d_internal.h, surface_written). */
void v9x_d3d_surface_written(const V9X_DD_SURFACE_LCL *surface);
/* The CPU is about to read or write the surface in video memory
 * (d3d_internal.h, cpu_access). */
void v9x_d3d_cpu_access(const V9X_DD_SURFACE_LCL *surface);
V9X_D3D_COLOR_KEY *v9x_d3d_color_key_find(const V9X_DD_SURFACE_LCL *surface);
/* This depth surface's cell: 2, 4 for a 32-bit one the engine takes, 0
 * when the engine has none or does not take this one. */
DWORD v9x_d3d_depth_bytes_per_pixel(const V9X_DD_SURFACE_LCL *surface);
/* The same for a pixel format CanCreateSurface was given: 0 when the
 * engine would refuse a depth surface made at it. */
DWORD v9x_d3d_depth_format_bytes(const V9X_DDPIXELFORMAT *format);
/* Non-zero when this depth surface is the engine's D24S8 cell: 24 bits of
 * depth and an 8-bit stencil, placed as v9x_d3d_zs_layout says. */
int v9x_d3d_depth_has_stencil(const V9X_DD_SURFACE_LCL *surface);
/* The fitted engine's D24S8 cell: the depth bits, the stencil bits, and
 * where a stencil value goes in (v9x_d3d_state_zs_layout). Gen3's when no
 * engine is fitted. */
void v9x_d3d_zs_layout(DWORD *depth_mask, DWORD *stencil_mask,
                       DWORD *stencil_shift);
/* A DDBLT_DEPTHFILL value in the fitted engine's depth scale, for a cell
 * of that many bytes. */
DWORD v9x_d3d_depth_fill_value(DWORD value, DWORD bytes_per_pixel);
/* Non-zero when the fitted engine's depth buffers are tiled: only the
 * engine's own depth fill is correct, and there is no CPU fallback. */
int v9x_d3d_depth_tiled(void);
/* The frame grab's depth half: this process's bound depth buffer written
 * raw to V9XZGRB<index>.BIN, the engine drained by the caller. */
void v9x_d3d_frame_grab_depth(DWORD index);
/* Draw what DrawPrimitives2 holds between calls (d3d_core.c,
 * v9x_d3d_dp2_run). Called first by every entry point that touches the
 * engine, a surface or a texture; a no-op when nothing is pending. */
void v9x_d3d_dp2_flush_pending(void);
/* Resident vertex and index buffers, the execute-buffer callbacks' half
 * (d3d\d3d_vbres.c): whether the engine places them, and create, destroy
 * and lock, each answering as a DirectDraw callback does. */
int v9x_d3d_vbres_claimed(void);
DWORD v9x_d3d_vbres_create(V9X_DDHAL_CREATESURFACEDATA *data);
void v9x_d3d_vbres_destroy(V9X_DDHAL_DESTROYSURFACEDATA *data);
DWORD v9x_d3d_vbres_lock(V9X_DDHAL_LOCKDATA *data);
/* ddhal_core.c: a depth-surface rectangle through the DEPTHFILL path. */
int v9x_hal_depth_fill(V9X_DD_SURFACE_LCL *surface, LONG left, LONG top,
                       LONG right, LONG bottom, DWORD value);
/* ddhal_core.c: the same rectangle of a D24S8 surface, writing its depth
 * (value on the depth's full scale), its stencil (stencil's low byte), or
 * both, per write's V9X_HAL_FILL_* bits; the other part is kept. */
#define V9X_HAL_FILL_DEPTH   0x1ul
#define V9X_HAL_FILL_STENCIL 0x2ul
int v9x_hal_depth_stencil_fill(V9X_DD_SURFACE_LCL *surface, LONG left,
                               LONG top, LONG right, LONG bottom,
                               DWORD value, DWORD stencil, DWORD write);
/* ddhal_core.c: a render-target rectangle through the COLORFILL path. */
int v9x_hal_color_fill(V9X_DD_SURFACE_LCL *surface, LONG left, LONG top,
                       LONG right, LONG bottom, DWORD value);
/* Drop what DrawPrimitives2 has already pointer-probed (d3d_core.c,
 * v9x_d3d_dp2_probed): called wherever a surface or a context goes. */
void v9x_d3d_dp2_forget_probes(void);
DWORD __stdcall V9xHalGetDriverInfo(V9X_DDHAL_GETDRIVERINFODATA *data);

#endif /* VELOCITY9X_DDHAL_INTERNAL_H */
