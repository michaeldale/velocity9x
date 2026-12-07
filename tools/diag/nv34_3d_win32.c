/*
 * V9XN343D.EXE: NVIDIA GeForce FX 5200 (NV34) 3D engine probe.
 *
 * Phases 1 and 2 of docs\plans\nvidia-nv34-3d.md. Builds op lists and has
 * N343D.VXD execute them; the VxD refuses any access outside its windows.
 * Writes C:\V9XDIAG\V9XN343D.INI.
 *
 * Unlike the 2D write probe it does no bring-up: the desktop driver's 2D
 * engine owns channel 0, so every batch here goes into the driver's push
 * buffer at the PUT PFIFO shows (the VxD's channel ops). The words come
 * from the shared builders, nv34_3d.c and nv34_2d.c.
 *
 * A preflight call reads, and changes nothing: the push buffer's DMA
 * object (its base must be the driver's reserve, 7EF0000h), RAMHT slots 8
 * and 9 and the instance the 3D object will use (each must be zero or
 * already this probe's), PGRAPH's interrupt, trap and FIFO registers,
 * the registers nouveau's nv30_gr_init writes differently from
 * xf86-video-nv, and the RDI words it writes for chipset 34h.
 *
 * Each run is then one call:
 *   1. saves the 256 KiB scratch window (video memory 8 MiB in) and fills
 *      it with a known pattern; writes the colour fragment program at
 *      8 MiB + 128 KiB when it will draw;
 *   2. writes the 3D object (class 0697h) at instance 120A0h, a class-3Dh
 *      whole-memory DMA object at 120B0h, and RAMHT slots 8 and 9 for
 *      them; they stay after the run (see the end of v9x_run);
 *   3. waits for idle and reads PGRAPH's interrupt and trap registers;
 *   4. with /kernel, writes nv30_gr_init's values for those registers;
 *   5. sends the setup (nv34_3d.c v9x_nv34_3d_build_init) for a linear
 *      256x32 target at 8 MiB, Z 64 KiB later, then binds subchannel 7
 *      back to the 2D object; kicks; reads the trap registers, then
 *      drains: acknowledges up to 48 traps one by one, recording each;
 *   6. with /tri, sends a second batch: bind, the colour program, a red
 *      rectangle from (16,8) to (48,24) as two triangles, unbind; kicks;
 *      reads the trap registers and drains;
 *   7. reads the target back;
 *   8. sends a 2D fill (nv34_2d.c) at 8 MiB + 192 KiB and reads it back,
 *      to show the 2D engine still draws after the 3D batches;
 *   9. acknowledges any PGRAPH interrupt and waits for idle, puts back
 *      the registers /kernel changed, and restores the scratch window.
 *
 * Idle, for the VxD, is GET at PUT, PGRAPH STATUS 0 and no PGRAPH
 * interrupt pending: a trap holds the engine with the first two true.
 * /recover only drains, for a channel a trap still holds.
 *
 *   (no switch)  Phase 1: setup only, at 32 bpp. Pass: no trap, both
 *                kicks reach idle, the target untouched, the 2D fill
 *                exact.
 *   /tri         Phase 2: setup and the rectangle, at 32 then 16 bpp.
 *                Pass also needs every pixel inside the rectangle red and
 *                every pixel outside it untouched.
 *   /kernel      either of the above with nv30_gr_init's PGRAPH values in
 *                place for the run (restored after).
 *
 * The desktop is never drawn to and no display register is written. A
 * hang costs the owner a power-cycle.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/nv34_2d.h"
#include "velocity9x/nv34_3d.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_N343D_PATH      V9X_DIAG_PATH("V9XN343D.INI")
#define V9X_N343D_VXD       "\\\\.\\N343D.VXD"
#define V9X_N343D_MAGIC     0x44333433ul
#define V9X_N343D_RUN       1u
#define V9X_OP_MAX          2048u
#define V9X_BLOCK_DWORDS    16384u

/* Op codes, as nv34_3d.asm numbers them. */
#define V9X_OP_MMIO_READ    1ul
#define V9X_OP_MMIO_WRITE   2ul
#define V9X_OP_VRAM_WRITE   3ul
#define V9X_OP_VRAM_BLOCK   6ul
#define V9X_OP_WAIT_MMIO    7ul
#define V9X_OP_SAVE         9ul
#define V9X_OP_RESTORE      10ul
#define V9X_OP_VRAM_PATTERN 11ul
#define V9X_OP_PRAMIN_WRITE 14ul
#define V9X_OP_PRAMIN_READ  15ul
#define V9X_OP_CHAN_BEGIN   22ul
#define V9X_OP_CHAN_WORD    23ul
#define V9X_OP_CHAN_KICK    24ul
#define V9X_TIMEOUT         0xfffffffful

#define V9X_ST_REFUSED      0x00000008ul
#define V9X_ST_COMPLETE     0x00000010ul
#define V9X_ST_TIMEOUT      0x00000040ul

/* The scratch window: video memory 8 MiB in, 256 KiB. The target at its
 * start (pitch 1024, 32 lines), Z 64 KiB in, the fragment program 128 KiB
 * in, the 2D check 192 KiB in. */
#define V9X_SCRATCH_VRAM    0x00800000ul
#define V9X_SCRATCH_DWORDS  65536ul
#define V9X_TARGET_AT       0x00000000ul
#define V9X_DEPTH_AT        0x00010000ul
#define V9X_PROGRAM_AT      0x00020000ul
#define V9X_CHECK_AT        0x00030000ul
#define V9X_PITCH           1024ul
#define V9X_TARGET_W        256ul
#define V9X_TARGET_H        32ul
#define V9X_TARGET_DWORDS   (V9X_PITCH / 4ul * V9X_TARGET_H)
#define V9X_CHECK_H         8ul
#define V9X_CHECK_DWORDS    (V9X_PITCH / 4ul * V9X_CHECK_H)
#define V9X_PATTERN_SEED    0x2468ace1ul
#define V9X_PATTERN_STEP    0x9e3779b9ul

/* The rectangle (pixel edges) and the 2D fill. */
#define V9X_RECT_L          16ul
#define V9X_RECT_T          8ul
#define V9X_RECT_R          48ul
#define V9X_RECT_B          24ul
#define V9X_FILL_X          8ul
#define V9X_FILL_Y          2ul
#define V9X_FILL_W          40ul
#define V9X_FILL_H          5ul

/* What must hold before anything is written: the push buffer's DMA
 * object base (nv34_2d.c writes push_offset | 2 at PRAMIN index 826h). */
#define V9X_PUSH_DMA_BASE   0x07ef0002ul
#define V9X_PRAMIN_PUSH_DMA 0x00002098ul
#define V9X_PRAMIN_SLOT8    (V9X_NV34_3D_RAMHT_SLOT * 8ul)
#define V9X_PRAMIN_OBJECT   (V9X_NV34_3D_INSTANCE - 0x010000ul)
#define V9X_PRAMIN_DMA      (V9X_NV34_3D_DMA_INSTANCE - 0x010000ul)
#define V9X_VRAM_LIMIT      0x07fffffful
#define V9X_VRAM_BYTES      0x08000000ul
#define V9X_PUSH_OFFSET     0x07ef0000ul

/* The PGRAPH context image's instance: 13000h, past the bring-up's
 * tables (to 1209Fh) and this probe's objects; CTX_POINTER takes it in
 * 16-byte units. The saved image goes to a file. */
#define V9X_CTX_INSTANCE    0x013000ul
#define V9X_PRAMIN_CTX      (V9X_CTX_INSTANCE - 0x010000ul)
#define V9X_CTX_DWORDS      ((V9X_NV34_3D_CONTEXT_BYTES + 3ul) / 4ul)
#define V9X_CTX_FILE        V9X_DIAG_PATH("V9XN34CX.BIN")
#define V9X_PGRAPH_CTX_CONTROL 0x400144ul
#define V9X_PGRAPH_CTX_USER 0x400148ul
#define V9X_OP_PRAMIN_FILL  16ul
#define V9X_OP_PRAMIN_BLOCK 25ul

/* Registers. */
#define V9X_PFIFO_INTR      0x002100ul
#define V9X_DMA_PUT         0x003240ul
#define V9X_DMA_GET         0x003244ul
#define V9X_PGRAPH_INTR     0x400100ul
#define V9X_PGRAPH_NSTATUS  0x400104ul
#define V9X_PGRAPH_NSOURCE  0x400108ul
#define V9X_PGRAPH_STATUS   0x400700ul
#define V9X_TRAPPED_ADDR    0x400704ul
#define V9X_TRAPPED_DATA    0x400708ul
#define V9X_PGRAPH_FIFO     0x400720ul
#define V9X_RDI_INDEX       0x400750ul
#define V9X_RDI_DATA        0x400754ul

struct v9x_op {
    DWORD op;
    DWORD a;
    DWORD b;
    DWORD c;
};

struct v9x_request {
    DWORD count;
    struct v9x_op ops[V9X_OP_MAX];
};

struct v9x_result {
    DWORD magic;
    DWORD status;
    DWORD id;
    DWORD bar0;
    DWORD bar1;
    DWORD boot0;
    DWORD reserved0;
    DWORD reserved1;
    DWORD executed;
    DWORD refused;
    DWORD block_used;
    DWORD config;
    DWORD reserved[4];
    DWORD op_results[V9X_OP_MAX];
    DWORD block[V9X_BLOCK_DWORDS];
};

/* nv30_gr_init's values where xf86-video-nv's differ or are absent
 * (gr\nv30.c, Linux d14d00a5). */
struct v9x_reg {
    const char *name;
    DWORD offset;
    DWORD kernel;
};

static const struct v9x_reg v9x_kernel_regs[] = {
    { "Debug1_400084", 0x400084ul, 0x401287c0ul },
    { "Reg_400890", 0x400890ul, 0x01b463fful },
    { "Debug3_40008C", 0x40008cul, 0xf2de0475ul },
    { "Debug4_400090", 0x400090ul, 0x00008000ul },
    { "LimitViolPix_400610", 0x400610ul, 0xf04bdff6ul },
    { "Reg_400B80", 0x400b80ul, 0x1003d888ul },
    { "Reg_400B84", 0x400b84ul, 0x0c000000ul },
    { "Reg_400098", 0x400098ul, 0x00000000ul },
    { "Reg_40009C", 0x40009cul, 0x0005ad00ul },
    { "Reg_400B88", 0x400b88ul, 0x62ff00fful },
    { "Reg_4000A0", 0x4000a0ul, 0x00000000ul },
    { "Reg_4000A4", 0x4000a4ul, 0x00000008ul },
    { "Reg_4008A8", 0x4008a8ul, 0xb784a400ul },
    { "Reg_400BA0", 0x400ba0ul, 0x002f8685ul },
    { "Reg_400BA4", 0x400ba4ul, 0x00231f3ful },
    { "Reg_4008A4", 0x4008a4ul, 0x40000020ul },
    { "Reg_4000C0", 0x4000c0ul, 0x00000016ul }
};
#define V9X_KERNEL_REG_COUNT \
    (sizeof(v9x_kernel_regs) / sizeof(v9x_kernel_regs[0]))

/* The RDI words nv30_gr_init writes for chipset 34h only, where
 * xf86-video-nv copies PFB_CONFIG into EA0000h and EA0004h. */
static const struct v9x_reg v9x_kernel_rdi[] = {
    { "Rdi_EA0004", 0x00ea0004ul, 0x00200201ul },
    { "Rdi_EA0008", 0x00ea0008ul, 0x00000008ul },
    { "Rdi_EA0000", 0x00ea0000ul, 0x00000032ul },
    { "Rdi_E00004", 0x00e00004ul, 0x00000002ul }
};
#define V9X_KERNEL_RDI_COUNT \
    (sizeof(v9x_kernel_rdi) / sizeof(v9x_kernel_rdi[0]))

/* Registers read around each batch. */
static const struct v9x_reg v9x_trap_regs[] = {
    { "PgraphIntr", V9X_PGRAPH_INTR, 0ul },
    { "PgraphNstatus", V9X_PGRAPH_NSTATUS, 0ul },
    { "PgraphNsource", V9X_PGRAPH_NSOURCE, 0ul },
    { "PgraphStatus", V9X_PGRAPH_STATUS, 0ul },
    { "TrappedAddr", V9X_TRAPPED_ADDR, 0ul },
    { "TrappedData", V9X_TRAPPED_DATA, 0ul },
    { "PgraphFifo", V9X_PGRAPH_FIFO, 0ul },
    { "PfifoIntr", V9X_PFIFO_INTR, 0ul },
    { "DmaPut", V9X_DMA_PUT, 0ul },
    { "DmaGet", V9X_DMA_GET, 0ul }
};
#define V9X_TRAP_REG_COUNT (sizeof(v9x_trap_regs) / sizeof(v9x_trap_regs[0]))

static struct v9x_request v9x_request;
static struct v9x_result v9x_result;
static struct v9x_nv34_3d_stream v9x_stream;
static DWORD v9x_pattern[V9X_SCRATCH_DWORDS];

/* Preflight values the run puts back. */
static DWORD v9x_saved_regs[V9X_KERNEL_REG_COUNT];
static DWORD v9x_saved_rdi[V9X_KERNEL_RDI_COUNT];
static DWORD v9x_saved_fifo;
static int v9x_kernel_mode;
static int v9x_ctx_mode;
static int v9x_vp_mode;
static int v9x_texvar_mode;
/* /p3 /zmix: the 32 bpp run over Z16 (A8R8G8B8 with ZETA_Z16), the pair
 * Direct3D applications create and Mesa never draws (V9XD32 on boot 35:
 * every depth-tested draw left nothing). */
static int v9x_zmix_mode;
/* /p3d stencil hypotheses (phase 3 left stencil ops not writing):
 *   /s3b0  method 03B0h = 00100000h after the init, which Mesa's
 *          nv30_screen.c sends on pre-NV40 classes and nothing here did;
 *   /sback the stencil state mirrored into the back-face registers
 *          (0348h), in case the quads count as back faces;
 *   /sall  REPLACE in fail, zfail and zpass alike, so a misordered op
 *          word or a depth-fail path still writes. */
static int v9x_s3b0_mode;
static int v9x_sback_mode;
static int v9x_sall_mode;
static struct v9x_nv34_setup v9x_setup_2d;

static void v9x_hex(char *text, DWORD value)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < 8; ++index) {
        text[index] = hex[(value >> ((7 - index) * 4)) & 15ul];
    }
    text[8] = '\0';
}

static void v9x_decimal(char *text, DWORD value)
{
    char digits[11];
    int count = 0;
    int at = 0;

    do {
        digits[count++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    while (count != 0) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_N343D_PATH);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value);
    v9x_text(section, key, text);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    v9x_text(section, key, text);
}

static int v9x_switch_given(const char *switch_text)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(switch_text);

    while (*line != '\0') {
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, line,
                           length, switch_text, length) == CSTR_EQUAL) {
            return 1;
        }
        ++line;
    }
    return 0;
}

static void v9x_reset_request(void)
{
    v9x_request.count = 0ul;
}

/* Appends one op; returns its index. A full list is caught by the caller
 * through v9x_request_full. */
static DWORD v9x_op(DWORD op, DWORD a, DWORD b, DWORD c)
{
    DWORD index = v9x_request.count;

    if (index >= V9X_OP_MAX) {
        return index;
    }
    v9x_request.ops[index].op = op;
    v9x_request.ops[index].a = a;
    v9x_request.ops[index].b = b;
    v9x_request.ops[index].c = c;
    ++v9x_request.count;
    return index;
}

static int v9x_request_full(void)
{
    return v9x_request.count >= V9X_OP_MAX;
}

static DWORD v9x_read(DWORD offset)
{
    return v9x_op(V9X_OP_MMIO_READ, offset, 0ul, 0ul);
}

static void v9x_write(DWORD offset, DWORD value)
{
    v9x_op(V9X_OP_MMIO_WRITE, offset, value, 0ul);
}

/* An RDI word: index, then the data port. Returns the read's index. */
static DWORD v9x_rdi_read(DWORD index)
{
    v9x_write(V9X_RDI_INDEX, index);
    return v9x_read(V9X_RDI_DATA);
}

static void v9x_rdi_write(DWORD index, DWORD value)
{
    v9x_write(V9X_RDI_INDEX, index);
    v9x_write(V9X_RDI_DATA, value);
}

/* A batch: begin at PUT with room for the words, the words, the kick.
 * Returns the kick's index. */
static DWORD v9x_batch(const unsigned long *words, unsigned long count,
                       DWORD *begin_index)
{
    unsigned long i;

    *begin_index = v9x_op(V9X_OP_CHAN_BEGIN, 0ul, count, 0ul);
    for (i = 0ul; i < count; ++i) {
        v9x_op(V9X_OP_CHAN_WORD, words[i], 0ul, 0ul);
    }
    return v9x_op(V9X_OP_CHAN_KICK, 0ul, 0ul, 0ul);
}

/* Reads the trap set; returns the first read's index. */
static DWORD v9x_read_traps(void)
{
    DWORD first = v9x_request.count;
    unsigned long i;

    for (i = 0ul; i < V9X_TRAP_REG_COUNT; ++i) {
        v9x_read(v9x_trap_regs[i].offset);
    }
    return first;
}

/*
 * Acknowledges traps one at a time, as nouveau's nv10_gr_intr does
 * (write the interrupt back, set PGRAPH_FIFO's access bit), reading what
 * each one trapped on first, with a pause for the next method to reach
 * the engine. With no trap pending the reads are zero and the writes
 * change nothing (the access bit is already set). Returns the first
 * read's index; each round is V9X_DRAIN_OPS ops.
 */
#define V9X_DRAIN_ROUNDS    48ul
#define V9X_DRAIN_OPS       8ul
#define V9X_DRAIN_PAUSE     2000ul
#define V9X_OP_DELAY        12ul
/* Rounds per drain; /expand drains after each of its five batches and
 * uses fewer to stay inside the op list. */
static DWORD v9x_drain_rounds = V9X_DRAIN_ROUNDS;

static DWORD v9x_value(DWORD index);
static void v9x_record_op(const char *section, const char *key, DWORD index);

static DWORD v9x_drain(void)
{
    DWORD first = v9x_request.count;
    unsigned long i;

    for (i = 0ul; i < v9x_drain_rounds; ++i) {
        v9x_read(V9X_PGRAPH_INTR);
        v9x_read(V9X_PGRAPH_NSOURCE);
        v9x_read(V9X_PGRAPH_NSTATUS);
        v9x_read(V9X_TRAPPED_ADDR);
        v9x_read(V9X_TRAPPED_DATA);
        v9x_write(V9X_PGRAPH_INTR, 0xfffffffful);
        v9x_write(V9X_PGRAPH_FIFO, 0x00000001ul);
        v9x_op(V9X_OP_DELAY, V9X_DRAIN_PAUSE, 0ul, 0ul);
    }
    return first;
}

/* Records each drained trap as Trap<n>Addr/Data/Source/Status. Returns
 * the number found. */
static DWORD v9x_record_drain(const char *section, const char *prefix,
                              DWORD first)
{
    static const char *const names[] = {
        "Source", "Status", "Addr", "Data"
    };
    char key[48];
    char number[12];
    DWORD found = 0ul;
    unsigned long i;
    unsigned long j;
    int at;

    for (i = 0ul; i < v9x_drain_rounds; ++i) {
        DWORD round = first + i * V9X_DRAIN_OPS;

        if (round >= v9x_result.executed || v9x_value(round) == 0ul) {
            continue;
        }
        v9x_decimal(number, found);
        for (j = 0ul; j < 4ul; ++j) {
            lstrcpyA(key, prefix);
            at = lstrlenA(key);
            lstrcpyA(key + at, "Trap");
            lstrcpyA(key + at + 4, number);
            lstrcatA(key, names[j]);
            v9x_record_op(section, key, round + 1ul + j);
        }
        ++found;
    }
    lstrcpyA(key, prefix);
    lstrcatA(key, "Traps");
    v9x_number(section, key, found);
    return found;
}

/*
 * A PGRAPH context transfer of the image at V9X_CTX_INSTANCE, as
 * nouveau's nv20_gr_chan_fini saves one: PGRAPH's FIFO access off, the
 * pointer, the transfer, wait for STATUS 0, access back. Call with the
 * engine idle. Returns the wait's index.
 */
static DWORD v9x_ctx_xfer(DWORD mode)
{
    DWORD wait;

    v9x_write(V9X_PGRAPH_FIFO, v9x_saved_fifo & ~1ul);
    v9x_write(V9X_NV34_3D_CTX_POINTER, V9X_CTX_INSTANCE >> 4);
    v9x_write(V9X_NV34_3D_CTX_XFER, mode);
    wait = v9x_op(V9X_OP_WAIT_MMIO, V9X_PGRAPH_STATUS, 0xfffffffful, 0ul);
    v9x_write(V9X_PGRAPH_FIFO, v9x_saved_fifo);
    return wait;
}

/* The 2D opening (nv34_2d.c, after its skips): the eight subchannel
 * binds and the defaults GDI's fill and copy rely on, which a context
 * load replaces. */
static int v9x_append_opening(struct v9x_nv34_3d_stream *stream)
{
    unsigned long i;

    if (v9x_nv34_build_setup(V9X_VRAM_BYTES, V9X_PUSH_OFFSET,
                             &v9x_setup_2d) != V9X_STATUS_OK) {
        return 0;
    }
    for (i = V9X_NV34_PUSH_SKIPS; i < v9x_setup_2d.opening_count; ++i) {
        if (stream->count >= V9X_NV34_3D_STREAM_MAX) {
            stream->overflow = 1ul;
            return 0;
        }
        stream->words[stream->count++] = v9x_setup_2d.opening[i];
    }
    return 1;
}

/* One DIOC run of v9x_request. Returns nonzero when the VxD answered. */
static int v9x_call(const char *section)
{
    HANDLE device;
    DWORD returned = 0ul;
    BOOL ok;

    device = CreateFileA(V9X_N343D_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text(section, "Result", "VXD-LOAD-FAILED");
        v9x_key(section, "LoadError", GetLastError());
        return 0;
    }
    ok = DeviceIoControl(device, V9X_N343D_RUN, &v9x_request,
                         sizeof(DWORD) + v9x_request.count *
                         sizeof(struct v9x_op),
                         &v9x_result, sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_N343D_MAGIC) {
        v9x_text(section, "Result", "DIOC-FAILED");
        v9x_key(section, "Returned", returned);
        return 0;
    }
    v9x_key(section, "Status", v9x_result.status);
    v9x_key(section, "Boot0", v9x_result.boot0);
    v9x_number(section, "Ops", v9x_request.count);
    v9x_number(section, "Executed", v9x_result.executed);
    if ((v9x_result.status & V9X_ST_REFUSED) != 0ul) {
        v9x_number(section, "RefusedAt", v9x_result.refused);
    }
    return 1;
}

static DWORD v9x_value(DWORD index)
{
    if (index < v9x_result.executed) {
        return v9x_result.op_results[index];
    }
    return V9X_TIMEOUT;
}

static void v9x_record_op(const char *section, const char *key, DWORD index)
{
    if (index < v9x_result.executed) {
        v9x_key(section, key, v9x_result.op_results[index]);
    } else {
        v9x_text(section, key, "not-reached");
    }
}

/* Records the trap set read at first, each key prefixed. Returns nonzero
 * if PGRAPH_INTR or PFIFO_INTR was set. */
static int v9x_record_traps(const char *section, const char *prefix,
                            DWORD first)
{
    char key[48];
    unsigned long i;
    int at;
    int raised = 0;

    for (i = 0ul; i < V9X_TRAP_REG_COUNT; ++i) {
        lstrcpyA(key, prefix);
        at = lstrlenA(key);
        lstrcpyA(key + at, v9x_trap_regs[i].name);
        v9x_record_op(section, key, first + i);
    }
    if (v9x_value(first) != 0ul || v9x_value(first + 7ul) != 0ul) {
        raised = 1;
    }
    return raised;
}

/* The scratch pattern the VxD writes: seed, then + step each dword. */
static void v9x_build_pattern(void)
{
    DWORD value = V9X_PATTERN_SEED;
    unsigned long i;

    for (i = 0ul; i < V9X_SCRATCH_DWORDS; ++i) {
        v9x_pattern[i] = value;
        value += V9X_PATTERN_STEP;
    }
}

static DWORD v9x_pixel(const DWORD *dwords, DWORD bytes, DWORD x, DWORD y)
{
    DWORD byte = y * V9X_PITCH + x * bytes;
    DWORD word = dwords[byte / 4ul];

    if (bytes == 2ul) {
        return (byte & 2ul) != 0ul ? word >> 16 : word & 0xfffful;
    }
    return word;
}

static int v9x_inside(DWORD x, DWORD y, DWORD l, DWORD t, DWORD r, DWORD b)
{
    return x >= l && x < r && y >= t && y < b;
}

/*
 * Counts pixels of an area read back into the block at block_at against
 * the pattern from pattern_at, with the rectangle expected to hold colour
 * (under mask). Records the counts and the first bad pixel of each kind.
 * Returns nonzero when everything matched.
 */
static int v9x_compare(const char *section, const char *prefix,
                       DWORD block_at, DWORD pattern_at, DWORD lines,
                       DWORD bytes, DWORD l, DWORD t, DWORD r, DWORD b,
                       DWORD colour, DWORD mask)
{
    const DWORD *got = &v9x_result.block[block_at];
    const DWORD *was = &v9x_pattern[pattern_at / 4ul];
    DWORD width = V9X_PITCH / bytes;
    DWORD in_bad = 0ul;
    DWORD out_bad = 0ul;
    DWORD in_first = V9X_TIMEOUT;
    DWORD out_first = V9X_TIMEOUT;
    DWORD in_value = 0ul;
    DWORD out_value = 0ul;
    DWORD x;
    DWORD y;
    char key[48];
    int at;

    for (y = 0ul; y < lines; ++y) {
        for (x = 0ul; x < width; ++x) {
            DWORD pixel = v9x_pixel(got, bytes, x, y);

            if (v9x_inside(x, y, l, t, r, b)) {
                if ((pixel & mask) != (colour & mask)) {
                    if (in_bad == 0ul) {
                        in_first = (y << 16) | x;
                        in_value = pixel;
                    }
                    ++in_bad;
                }
            } else if (pixel != v9x_pixel(was, bytes, x, y)) {
                if (out_bad == 0ul) {
                    out_first = (y << 16) | x;
                    out_value = pixel;
                }
                ++out_bad;
            }
        }
    }

    lstrcpyA(key, prefix);
    at = lstrlenA(key);
    lstrcpyA(key + at, "BadInside");
    v9x_number(section, key, in_bad);
    lstrcpyA(key + at, "BadOutside");
    v9x_number(section, key, out_bad);
    if (in_bad != 0ul) {
        lstrcpyA(key + at, "FirstBadInsideYX");
        v9x_key(section, key, in_first);
        lstrcpyA(key + at, "FirstBadInsideValue");
        v9x_key(section, key, in_value);
    }
    if (out_bad != 0ul) {
        lstrcpyA(key + at, "FirstBadOutsideYX");
        v9x_key(section, key, out_first);
        lstrcpyA(key + at, "FirstBadOutsideValue");
        v9x_key(section, key, out_value);
    }
    if (l < r) {
        lstrcpyA(key + at, "CentreValue");
        v9x_key(section, key, v9x_pixel(got, bytes, (l + r) / 2ul,
                                        (t + b) / 2ul));
    }
    return in_bad == 0ul && out_bad == 0ul;
}

/*
 * The preflight: reads only. Records what it found and keeps the values
 * a /kernel run must put back. Returns nonzero when it is safe to write.
 */
static int v9x_preflight(void)
{
    static const char section[] = "Preflight";
    DWORD push_dma;
    DWORD slots;
    DWORD object;
    DWORD traps;
    DWORD regs;
    DWORD rdi[V9X_KERNEL_RDI_COUNT];
    DWORD begin;
    DWORD kick;
    unsigned long i;
    int ok = 1;

    v9x_reset_request();
    push_dma = v9x_op(V9X_OP_PRAMIN_READ, V9X_PRAMIN_PUSH_DMA, 0ul, 0ul);
    slots = v9x_request.count;
    for (i = 0ul; i < 4ul; ++i) {
        v9x_op(V9X_OP_PRAMIN_READ, V9X_PRAMIN_SLOT8 + i * 4ul, 0ul, 0ul);
    }
    object = v9x_request.count;
    for (i = 0ul; i < 4ul; ++i) {
        v9x_op(V9X_OP_PRAMIN_READ, V9X_PRAMIN_OBJECT + i * 4ul, 0ul, 0ul);
    }
    traps = v9x_read_traps();
    regs = v9x_request.count;
    for (i = 0ul; i < V9X_KERNEL_REG_COUNT; ++i) {
        v9x_read(v9x_kernel_regs[i].offset);
    }

    /* RDI only with the engine idle: an empty batch waits for it. */
    v9x_batch(0, 0ul, &begin);
    kick = v9x_request.count - 1ul;
    for (i = 0ul; i < V9X_KERNEL_RDI_COUNT; ++i) {
        rdi[i] = v9x_rdi_read(v9x_kernel_rdi[i].offset);
    }

    if (!v9x_call(section)) {
        return 0;
    }
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }

    v9x_record_op(section, "PushDmaBase", push_dma);
    if (v9x_value(push_dma) != V9X_PUSH_DMA_BASE) {
        v9x_text(section, "Refusal", "push-buffer-not-the-driver-reserve");
        ok = 0;
    }
    v9x_record_op(section, "RamhtSlot8Handle", slots);
    v9x_record_op(section, "RamhtSlot8Context", slots + 1ul);
    v9x_record_op(section, "RamhtSlot9Handle", slots + 2ul);
    v9x_record_op(section, "RamhtSlot9Context", slots + 3ul);
    /* The BIOS leaves instance memory uninitialised and the bring-up
     * writes only slots 0-7 (first preflight on boot 23 read FDFFFFFFh
     * and FFFFFFFFh there and at the object's instance), so anything is
     * accepted but one of the driver's own handles. */
    for (i = 0ul; i < 4ul; i += 2ul) {
        DWORD handle = v9x_value(slots + i);

        if (handle >= V9X_NV34_RAMHT_FIRST &&
            handle < V9X_NV34_RAMHT_FIRST + 8ul) {
            v9x_text(section, "Refusal", "ramht-slot-holds-a-driver-handle");
            ok = 0;
        }
    }
    v9x_record_op(section, "ObjectWord0", object);
    v9x_record_op(section, "ObjectWord1", object + 1ul);
    v9x_record_op(section, "ObjectWord2", object + 2ul);
    v9x_record_op(section, "ObjectWord3", object + 3ul);
    v9x_record_traps(section, "", traps);
    for (i = 0ul; i < V9X_KERNEL_REG_COUNT; ++i) {
        v9x_saved_regs[i] = v9x_value(regs + i);
        v9x_key(section, v9x_kernel_regs[i].name, v9x_saved_regs[i]);
    }
    v9x_record_op(section, "IdleWaitBegin", begin);
    v9x_record_op(section, "IdleWaitKick", kick);
    for (i = 0ul; i < V9X_KERNEL_RDI_COUNT; ++i) {
        v9x_saved_rdi[i] = v9x_value(rdi[i]);
        v9x_key(section, v9x_kernel_rdi[i].name, v9x_saved_rdi[i]);
    }
    v9x_saved_fifo = v9x_value(traps + 6ul);
    if ((v9x_result.status & V9X_ST_TIMEOUT) != 0ul) {
        v9x_text(section, "Refusal", "engine-not-idle");
        ok = 0;
    }
    if (v9x_value(traps) != 0ul) {
        v9x_text(section, "Refusal", "pgraph-interrupt-pending");
        ok = 0;
    }
    v9x_text(section, "Result", ok ? "SAFE" : "REFUSED");
    return ok;
}

/* One run at one depth. Returns nonzero when everything passed. */
static int v9x_run(const char *section, DWORD bytes, int draw)
{
    struct v9x_nv34_3d_target target;
    struct v9x_nv34_fill fill;
    struct v9x_nv34_op fill_op;
    static const unsigned long red[4] = {
        0x3f800000ul, 0ul, 0ul, 0x3f800000ul
    };
    DWORD setup_begin;
    DWORD setup_kick;
    DWORD draw_begin = 0ul;
    DWORD draw_kick = 0ul;
    DWORD fill_begin;
    DWORD fill_kick;
    DWORD idle_begin;
    DWORD before;
    DWORD after_setup;
    DWORD after_draw = 0ul;
    DWORD setup_drain;
    DWORD draw_drain = 0ul;
    DWORD ctx_control = 0ul;
    DWORD ctx_wait = 0ul;
    DWORD final_traps;
    DWORD final_wait;
    DWORD target_block;
    DWORD red_pixel;
    DWORD red_mask;
    unsigned long i;
    int pass = 1;
    int raised;

    v9x_text(section, "Bpp", bytes == 4ul ? "32" : "16");
    v9x_text(section, "Draw", draw ? "rectangle" : "none");
    v9x_text(section, "PgraphValues", v9x_kernel_mode ? "kernel" :
                                      "xf86-video-nv");

    target.colour_offset = V9X_SCRATCH_VRAM + V9X_TARGET_AT;
    target.depth_offset = V9X_SCRATCH_VRAM + V9X_DEPTH_AT;
    target.pitch_bytes = V9X_PITCH;
    target.depth_pitch_bytes = 0ul;
    target.depth_bytes_per_pixel = 0ul;
    target.bytes_per_pixel = bytes;
    target.width = V9X_TARGET_W;
    target.height = V9X_TARGET_H;

    fill.limit_bytes = 0x08000000ul;
    fill.target_offset = V9X_SCRATCH_VRAM + V9X_CHECK_AT;
    fill.pitch_bytes = V9X_PITCH;
    fill.bytes_per_pixel = bytes;
    fill.left = V9X_FILL_X;
    fill.top = V9X_FILL_Y;
    fill.width = V9X_FILL_W;
    fill.height = V9X_FILL_H;
    fill.color = bytes == 4ul ? 0x00123456ul : 0x00001234ul;
    if (v9x_nv34_build_fill(&fill, &fill_op) != V9X_STATUS_OK) {
        v9x_text(section, "Result", "FILL-BUILD-FAILED");
        return 0;
    }

    v9x_reset_request();
    v9x_op(V9X_OP_SAVE, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_VRAM_PATTERN, 0ul, V9X_SCRATCH_DWORDS, V9X_PATTERN_SEED);
    if (draw) {
        for (i = 0ul; i < V9X_NV34_3D_FP_COLOUR_WORDS; ++i) {
            v9x_op(V9X_OP_VRAM_WRITE, V9X_PROGRAM_AT + i * 4ul,
                   v9x_nv34_3d_fp_colour[i], 0ul);
        }
    }

    /* The 3D object, the DMA object and their RAMHT slots. */
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT, V9X_NV34_3D_CLASS, 0ul);
    for (i = 1ul; i < 4ul; ++i) {
        v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT + i * 4ul, 0ul, 0ul);
    }
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA, V9X_NV34_3D_DMA_WORD0, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 4ul, V9X_VRAM_LIMIT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 8ul, V9X_NV34_3D_DMA_WORD2,
           0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 12ul,
           V9X_NV34_3D_DMA_WORD2, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8, V9X_NV34_3D_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 4ul,
           V9X_NV34_3D_CONTEXT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 8ul,
           V9X_NV34_3D_VRAM_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 12ul,
           V9X_NV34_3D_VRAM_CONTEXT, 0ul);

    /* Idle, then the starting trap set; /kernel's values. */
    v9x_batch(0, 0ul, &idle_begin);
    before = v9x_read_traps();
    if (v9x_kernel_mode) {
        for (i = 0ul; i < V9X_KERNEL_REG_COUNT; ++i) {
            v9x_write(v9x_kernel_regs[i].offset, v9x_kernel_regs[i].kernel);
        }
        for (i = 0ul; i < V9X_KERNEL_RDI_COUNT; ++i) {
            v9x_rdi_write(v9x_kernel_rdi[i].offset, v9x_kernel_rdi[i].kernel);
        }
    }

    /* /ctx: nouveau's default context, loaded with the engine idle; the
     * setup batch then opens with the 2D binds and defaults it replaced. */
    v9x_stream.count = 0ul;
    v9x_stream.overflow = 0ul;
    if (v9x_ctx_mode) {
        ctx_control = v9x_read(V9X_PGRAPH_CTX_CONTROL);
        v9x_read(V9X_PGRAPH_CTX_USER);
        ctx_wait = v9x_ctx_xfer(V9X_NV34_3D_CTX_XFER_LOAD);
        v9x_read(V9X_PGRAPH_CTX_CONTROL);
        v9x_read(V9X_PGRAPH_CTX_USER);
        if (!v9x_append_opening(&v9x_stream)) {
            v9x_text(section, "Result", "OPENING-BUILD-FAILED");
            return 0;
        }
    }

    /* Phase 1: the setup, then subchannel 7 back to 2D. */
    if (v9x_nv34_3d_build_init(&target, &v9x_stream) != V9X_STATUS_OK) {
        v9x_text(section, "Result", "SETUP-BUILD-FAILED");
        return 0;
    }
    v9x_nv34_3d_build_unbind(&v9x_stream);
    v9x_number(section, "SetupWords", v9x_stream.count);
    setup_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &setup_begin);
    after_setup = v9x_read_traps();
    setup_drain = v9x_drain();

    /* Phase 2: the rectangle. */
    if (draw) {
        v9x_stream.count = 0ul;
        v9x_nv34_3d_build_bind(&v9x_stream);
        if (v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_AT,
                                      0ul, 0ul, &v9x_stream) !=
            V9X_STATUS_OK ||
            v9x_nv34_3d_build_rect(V9X_RECT_L, V9X_RECT_T, V9X_RECT_R,
                                   V9X_RECT_B, red, &v9x_stream) !=
            V9X_STATUS_OK) {
            v9x_text(section, "Result", "DRAW-BUILD-FAILED");
            return 0;
        }
        v9x_nv34_3d_build_unbind(&v9x_stream);
        v9x_number(section, "DrawWords", v9x_stream.count);
        draw_kick = v9x_batch(v9x_stream.words, v9x_stream.count,
                              &draw_begin);
        after_draw = v9x_read_traps();
        draw_drain = v9x_drain();
    }

    /* The VxD fills its block from 0 on each call, in op order. */
    target_block = 0ul;
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_TARGET_AT, V9X_TARGET_DWORDS, 0ul);

    /* The 2D engine after the 3D batches. */
    fill_kick = v9x_batch(fill_op.words, fill_op.count, &fill_begin);
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_CHECK_AT, V9X_CHECK_DWORDS, 0ul);

    /* Clear any trap the batches left, if the FIFO bit was on to begin
     * with (nouveau nv10_gr_intr acknowledges and sets it), and wait for
     * the engine. */
    v9x_write(V9X_PGRAPH_INTR, 0xfffffffful);
    if ((v9x_saved_fifo & 1ul) != 0ul) {
        v9x_write(V9X_PGRAPH_FIFO, v9x_saved_fifo);
    }
    final_wait = v9x_op(V9X_OP_WAIT_MMIO, V9X_PGRAPH_STATUS, 0xfffffffful,
                        0ul);
    if (v9x_kernel_mode) {
        for (i = 0ul; i < V9X_KERNEL_REG_COUNT; ++i) {
            v9x_write(v9x_kernel_regs[i].offset, v9x_saved_regs[i]);
        }
        for (i = 0ul; i < V9X_KERNEL_RDI_COUNT; ++i) {
            v9x_rdi_write(v9x_kernel_rdi[i].offset, v9x_saved_rdi[i]);
        }
    }
    final_traps = v9x_read_traps();

    /* The objects and RAMHT slots stay: with a trap pending, methods still
     * queued name them, and a handle gone from RAMHT under them is a
     * PFIFO cache error rather than a trap. Nothing else uses slots 8
     * and 9 or the two instances. */
    v9x_op(V9X_OP_RESTORE, 0ul, 0ul, 0ul);

    if (v9x_request_full()) {
        v9x_text(section, "Result", "OP-LIST-FULL");
        return 0;
    }
    if (!v9x_call(section)) {
        return 0;
    }

    raised = v9x_record_traps(section, "Before", before);
    if (v9x_ctx_mode) {
        v9x_record_op(section, "CtxControlBefore", ctx_control);
        v9x_record_op(section, "CtxUserBefore", ctx_control + 1ul);
        v9x_record_op(section, "CtxLoadWait", ctx_wait);
        v9x_record_op(section, "CtxControlAfter", ctx_wait + 2ul);
        v9x_record_op(section, "CtxUserAfter", ctx_wait + 3ul);
    }
    v9x_record_op(section, "SetupBegin", setup_begin);
    v9x_record_op(section, "SetupKick", setup_kick);
    raised |= v9x_record_traps(section, "AfterSetup", after_setup);
    if (v9x_record_drain(section, "Setup", setup_drain) != 0ul) {
        raised = 1;
    }
    if (v9x_value(setup_kick) == V9X_TIMEOUT) {
        pass = 0;
    }
    if (draw) {
        v9x_record_op(section, "DrawBegin", draw_begin);
        v9x_record_op(section, "DrawKick", draw_kick);
        raised |= v9x_record_traps(section, "AfterDraw", after_draw);
        if (v9x_record_drain(section, "Draw", draw_drain) != 0ul) {
            raised = 1;
        }
        if (v9x_value(draw_kick) == V9X_TIMEOUT) {
            pass = 0;
        }
    }
    v9x_record_op(section, "FillBegin", fill_begin);
    v9x_record_op(section, "FillKick", fill_kick);
    v9x_record_op(section, "FinalIdleWait", final_wait);
    v9x_record_traps(section, "Final", final_traps);
    if (raised) {
        v9x_text(section, "Trap", "yes");
        pass = 0;
    }

    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }

    /* The target: untouched after the setup alone; the rectangle red
     * (X8R8G8B8's low 24 bits, or R5G6B5) after the draw. */
    red_pixel = bytes == 4ul ? 0x00ff0000ul : 0x0000f800ul;
    red_mask = bytes == 4ul ? 0x00fffffful : 0x0000fffful;
    if (draw) {
        if (!v9x_compare(section, "Target", target_block, V9X_TARGET_AT,
                         V9X_TARGET_H, bytes, V9X_RECT_L, V9X_RECT_T,
                         V9X_RECT_R, V9X_RECT_B, red_pixel, red_mask)) {
            pass = 0;
        }
    } else if (!v9x_compare(section, "Target", target_block, V9X_TARGET_AT,
                            V9X_TARGET_H, bytes, 0ul, 0ul, 0ul, 0ul, 0ul,
                            0ul)) {
        pass = 0;
    }
    if (!v9x_compare(section, "Fill2d", target_block + V9X_TARGET_DWORDS,
                     V9X_CHECK_AT, V9X_CHECK_H, bytes, V9X_FILL_X,
                     V9X_FILL_Y, V9X_FILL_X + V9X_FILL_W,
                     V9X_FILL_Y + V9X_FILL_H, fill.color,
                     bytes == 4ul ? 0x00fffffful : 0x0000fffful)) {
        pass = 0;
    }

    v9x_text(section, "Result", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * /recover: for a channel a run left held by a trap (the first Phase 1
 * run on boot 23 stopped before its own acknowledges). Reads the trap
 * set, drains, reads it again. Leaves the RAMHT slots and the object in
 * place: methods still queued may name them.
 */
static int v9x_recover(void)
{
    static const char section[] = "Recover";
    DWORD before;
    DWORD drain;
    DWORD after;

    v9x_reset_request();
    before = v9x_read_traps();
    drain = v9x_drain();
    after = v9x_read_traps();
    if (!v9x_call(section)) {
        return 0;
    }
    v9x_record_traps(section, "Before", before);
    v9x_record_drain(section, "", drain);
    v9x_record_traps(section, "After", after);
    if (v9x_value(after) != 0ul || v9x_value(after + 3ul) != 0ul ||
        v9x_value(after + 8ul) != v9x_value(after + 9ul)) {
        v9x_text(section, "Result", "STILL-HELD");
        return 0;
    }
    v9x_text(section, "Result", "IDLE");
    return 1;
}

/* Writes nouveau's default context image (nv34_3d.c) at V9X_CTX_INSTANCE:
 * zero fill, then its non-zero words. Instance memory only; nothing reads
 * it until a load names it. */
static int v9x_write_context_image(void)
{
    static const char section[] = "ContextImage";
    unsigned long offset;
    DWORD written = 0ul;

    v9x_reset_request();
    v9x_op(V9X_OP_PRAMIN_FILL, V9X_PRAMIN_CTX, V9X_CTX_DWORDS, 0ul);
    for (offset = 0ul; offset < V9X_NV34_3D_CONTEXT_BYTES; offset += 4ul) {
        DWORD value = v9x_nv34_3d_context_value(offset);

        if (value != 0ul) {
            v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_CTX + offset, value, 0ul);
            ++written;
        }
    }
    v9x_number(section, "NonZeroWords", written);
    if (v9x_request_full()) {
        v9x_text(section, "Result", "OP-LIST-FULL");
        return 0;
    }
    if (!v9x_call(section) ||
        (v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }
    v9x_text(section, "Result", "WRITTEN");
    return 1;
}

/*
 * /ctxsave: saves the channel's live PGRAPH context to the image's
 * instance, reads it back, and loads it again - which should change
 * nothing - then shows the 2D engine still fills. The image goes to
 * V9XN34CX.BIN; the key counts compare it with nouveau's defaults.
 */
static int v9x_ctx_roundtrip(void)
{
    static const char section[] = "CtxRoundTrip";
    struct v9x_nv34_fill fill;
    struct v9x_nv34_op fill_op;
    DWORD before;
    DWORD save_wait;
    DWORD load_wait;
    DWORD after;
    DWORD fill_kick;
    DWORD begin;
    DWORD matches = 0ul;
    DWORD defaults = 0ul;
    DWORD nonzero = 0ul;
    DWORD written;
    HANDLE file;
    unsigned long i;
    int pass;

    fill.limit_bytes = V9X_VRAM_BYTES;
    fill.target_offset = V9X_SCRATCH_VRAM + V9X_CHECK_AT;
    fill.pitch_bytes = V9X_PITCH;
    fill.bytes_per_pixel = 4ul;
    fill.left = V9X_FILL_X;
    fill.top = V9X_FILL_Y;
    fill.width = V9X_FILL_W;
    fill.height = V9X_FILL_H;
    fill.color = 0x00123456ul;
    if (v9x_nv34_build_fill(&fill, &fill_op) != V9X_STATUS_OK) {
        return 0;
    }

    v9x_reset_request();
    v9x_op(V9X_OP_SAVE, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_VRAM_PATTERN, 0ul, V9X_SCRATCH_DWORDS, V9X_PATTERN_SEED);
    v9x_batch(0, 0ul, &begin);
    before = v9x_read(V9X_PGRAPH_CTX_CONTROL);
    v9x_read(V9X_PGRAPH_CTX_USER);
    save_wait = v9x_ctx_xfer(V9X_NV34_3D_CTX_XFER_SAVE);
    v9x_op(V9X_OP_PRAMIN_BLOCK, V9X_PRAMIN_CTX, V9X_CTX_DWORDS, 0ul);
    load_wait = v9x_ctx_xfer(V9X_NV34_3D_CTX_XFER_LOAD);
    after = v9x_read(V9X_PGRAPH_CTX_CONTROL);
    v9x_read(V9X_PGRAPH_CTX_USER);
    fill_kick = v9x_batch(fill_op.words, fill_op.count, &begin);
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_CHECK_AT, V9X_CHECK_DWORDS, 0ul);
    v9x_read_traps();
    v9x_op(V9X_OP_RESTORE, 0ul, 0ul, 0ul);

    if (!v9x_call(section) ||
        (v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }
    v9x_record_op(section, "CtxControlBefore", before);
    v9x_record_op(section, "CtxUserBefore", before + 1ul);
    v9x_record_op(section, "SaveWait", save_wait);
    v9x_record_op(section, "LoadWait", load_wait);
    v9x_record_op(section, "CtxControlAfter", after);
    v9x_record_op(section, "CtxUserAfter", after + 1ul);
    v9x_record_op(section, "FillKick", fill_kick);
    v9x_record_traps(section, "Final", fill_kick + 2ul);

    for (i = 0ul; i < V9X_CTX_DWORDS; ++i) {
        DWORD value = v9x_result.block[i];
        DWORD expected = v9x_nv34_3d_context_value(i * 4ul);

        if (value != 0ul) {
            ++nonzero;
        }
        if (expected != 0ul) {
            ++defaults;
            if (value == expected) {
                ++matches;
            }
        }
    }
    v9x_number(section, "SavedNonZeroWords", nonzero);
    v9x_number(section, "DefaultWords", defaults);
    v9x_number(section, "DefaultWordsMatching", matches);
    v9x_key(section, "SavedWord0028", v9x_result.block[0x28ul / 4ul]);

    file = CreateFileA(V9X_CTX_FILE, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file != INVALID_HANDLE_VALUE) {
        WriteFile(file, v9x_result.block, V9X_CTX_DWORDS * 4ul, &written, 0);
        CloseHandle(file);
    }

    pass = v9x_compare(section, "Fill2d", V9X_CTX_DWORDS, V9X_CHECK_AT,
                       V9X_CHECK_H, 4ul, V9X_FILL_X, V9X_FILL_Y,
                       V9X_FILL_X + V9X_FILL_W, V9X_FILL_Y + V9X_FILL_H,
                       fill.color, 0x00fffffful);
    if (v9x_value(save_wait) == V9X_TIMEOUT ||
        v9x_value(load_wait) == V9X_TIMEOUT ||
        v9x_value(fill_kick) == V9X_TIMEOUT) {
        pass = 0;
    }
    v9x_text(section, "Result", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * /p3: Phase 3's pixel checks, on nouveau's default context (as /ctx),
 * in one draw batch after the setup. Regions of the 256x32 target:
 *   G (16,8)-(48,24)    Gouraud: red, green, blue, white corners;
 *                       sampled at the four corner pixels.
 *   W (176,8)-(208,24)  red, every position sent as (2x, 2y, 2z, 2): the
 *                       rectangle lands here only if the engine divides
 *                       by w.
 *   Z A (64,4)-(96,20) red at z 0.25, then B (80,12)-(112,28) green at
 *                       z 0.75, depth test LESS after a depth clear to 1:
 *                       A all red, B outside A green.
 *   T1 (128,8)-(136,16) an 8x8 A8R8G8B8 RECT texture, nearest, replace.
 *   T2 (144,8)-(152,16) the same, modulated by magenta (1, 0, 1, 1).
 * Everything else must keep the pattern. At 16 bpp the texture regions
 * are compared within one step a channel (the 8888-to-565 rounding is
 * not known).
 */
#define V9X_FLOAT_HALF      0x3f000000ul
#define V9X_FLOAT_QUARTER   0x3e800000ul
#define V9X_FLOAT_3QUARTER  0x3f400000ul
#define V9X_FLOAT_ONE       0x3f800000ul
#define V9X_FLOAT_TWO       0x40000000ul
#define V9X_TEXTURE_AT      0x00028000ul
#define V9X_TEXTURE_PITCH   64ul
#define V9X_PROGRAM_TEX_AT  (V9X_PROGRAM_AT + 0x100ul)
#define V9X_PROGRAM_MOD_AT  (V9X_PROGRAM_AT + 0x200ul)
#define V9X_DEPTH_ROW       16ul
#define V9X_CARE_PATTERN    0
#define V9X_CARE_EXACT      1
#define V9X_CARE_IGNORE     2
#define V9X_CARE_NEAR       3

static DWORD v9x_model[V9X_TARGET_W * V9X_TARGET_H];
static BYTE v9x_care[V9X_TARGET_W * V9X_TARGET_H];
static struct v9x_nv34_fp v9x_fp;

/*
 * Diagnostic textures, drawn with the replace program into T3-T5 and
 * recorded, not compared: 1 one colour, 80402010h, for the channel
 * order; 2 a ramp in x, 3 a ramp in y, each value in all four bytes, for
 * which coordinate reaches the sampler.
 */
#define V9X_DIAG_TEXTURE_STEP 0x1000ul

static DWORD v9x_diag_texel(DWORD kind, DWORD x, DWORD y)
{
    DWORD v;

    if (kind == 1ul) {
        return 0x80402010ul;
    }
    v = (kind == 2ul ? x : y) * 32ul;
    return (v << 24) | (v << 16) | (v << 8) | v;
}

static DWORD v9x_texel(DWORD x, DWORD y)
{
    return 0xff000000ul | ((x * 32ul) << 16) | ((y * 32ul) << 8) |
           (((x + y) * 16ul) & 0xf0ul);
}

/* X8R8G8B8 (alpha in the top byte, as the engine writes it) to the
 * target's depth. */
static DWORD v9x_to_depth(DWORD argb, DWORD bytes)
{
    if (bytes == 4ul) {
        return argb;
    }
    return (((argb >> 19) & 0x1ful) << 11) | (((argb >> 10) & 0x3ful) << 5) |
           ((argb >> 3) & 0x1ful);
}

static void v9x_model_rect(DWORD l, DWORD t, DWORD r, DWORD b, DWORD value,
                           BYTE care)
{
    DWORD x;
    DWORD y;

    for (y = t; y < b; ++y) {
        for (x = l; x < r; ++x) {
            v9x_model[y * V9X_TARGET_W + x] = value;
            v9x_care[y * V9X_TARGET_W + x] = care;
        }
    }
}

/* A rectangle of two triangles from four corner vertices: TL, TR, BL,
 * BR, split along TR-BL. */
static void v9x_quad(struct v9x_nv34_3d_vertex corner[4])
{
    v9x_nv34_3d_build_begin(&v9x_stream, V9X_NV34_3D_PRIM_TRIANGLES);
    v9x_nv34_3d_build_vertex(&v9x_stream, &corner[0]);
    v9x_nv34_3d_build_vertex(&v9x_stream, &corner[1]);
    v9x_nv34_3d_build_vertex(&v9x_stream, &corner[2]);
    v9x_nv34_3d_build_vertex(&v9x_stream, &corner[1]);
    v9x_nv34_3d_build_vertex(&v9x_stream, &corner[3]);
    v9x_nv34_3d_build_vertex(&v9x_stream, &corner[2]);
    v9x_nv34_3d_build_end(&v9x_stream);
}

/* Corners of (l,t)-(r,b) at depth z, all w (positions multiplied by w),
 * one colour, texture coordinates 0..tw, 0..th if tw is non-zero. */
static void v9x_corners(struct v9x_nv34_3d_vertex corner[4], DWORD l,
                        DWORD t, DWORD r, DWORD b, DWORD z, DWORD w,
                        const DWORD colour[4], DWORD tw, DWORD th)
{
    DWORD i;
    DWORD j;

    for (i = 0ul; i < 4ul; ++i) {
        DWORD x = (i & 1ul) != 0ul ? r : l;
        DWORD y = (i & 2ul) != 0ul ? b : t;

        corner[i].position[0] = v9x_nv34_3d_float((long)(x * w));
        corner[i].position[1] = v9x_nv34_3d_float((long)(y * w));
        corner[i].position[2] = z;
        corner[i].position[3] = v9x_nv34_3d_float((long)w);
        if (w == 2ul && z != 0ul) {
            corner[i].position[2] = z + 0x00800000ul; /* 2z */
        }
        for (j = 0ul; j < 4ul; ++j) {
            corner[i].colour[j] = colour[j];
        }
        corner[i].has_tex = tw != 0ul;
        corner[i].has_specular = 0ul;
        corner[i].has_extra = 0ul;
        corner[i].has_tex1 = 0ul;
        corner[i].tex[0] = v9x_nv34_3d_float((long)((i & 1ul) ? tw : 0ul));
        corner[i].tex[1] = v9x_nv34_3d_float((long)((i & 2ul) ? th : 0ul));
        corner[i].tex[2] = 0ul;
        corner[i].tex[3] = V9X_FLOAT_ONE;
    }
}

static DWORD v9x_channel_far(DWORD got, DWORD want, DWORD bytes)
{
    DWORD shifts[3];
    DWORD masks[3];
    DWORD i;

    if (bytes == 4ul) {
        return got != want;
    }
    shifts[0] = 11ul; masks[0] = 0x1ful;
    shifts[1] = 5ul;  masks[1] = 0x3ful;
    shifts[2] = 0ul;  masks[2] = 0x1ful;
    for (i = 0ul; i < 3ul; ++i) {
        long g = (long)((got >> shifts[i]) & masks[i]);
        long w = (long)((want >> shifts[i]) & masks[i]);

        if (g - w > 1l || w - g > 1l) {
            return 1ul;
        }
    }
    return 0ul;
}

/* One expanded colour channel (0 red, 1 green, 2 blue) as 0..255. */
static DWORD v9x_channel(DWORD pixel, DWORD bytes, DWORD channel)
{
    if (bytes == 4ul) {
        return (pixel >> (16ul - channel * 8ul)) & 0xfful;
    }
    if (channel == 0ul) {
        return ((pixel >> 11) & 0x1ful) << 3;
    }
    if (channel == 1ul) {
        return ((pixel >> 5) & 0x3ful) << 2;
    }
    return (pixel & 0x1ful) << 3;
}

static int v9x_run_p3(const char *section, DWORD bytes)
{
    static const DWORD red[4] = { V9X_FLOAT_ONE, 0ul, 0ul, V9X_FLOAT_ONE };
    static const DWORD green[4] = { 0ul, V9X_FLOAT_ONE, 0ul, V9X_FLOAT_ONE };
    static const DWORD blue[4] = { 0ul, 0ul, V9X_FLOAT_ONE, V9X_FLOAT_ONE };
    static const DWORD white[4] = {
        V9X_FLOAT_ONE, V9X_FLOAT_ONE, V9X_FLOAT_ONE, V9X_FLOAT_ONE
    };
    static const DWORD magenta[4] = {
        V9X_FLOAT_ONE, 0ul, V9X_FLOAT_ONE, V9X_FLOAT_ONE
    };
    static const char *const region_names[] = {
        "G", "W", "Z", "T1", "T2", "Outside"
    };
    struct v9x_nv34_3d_target target;
    struct v9x_nv34_3d_texture texture;
    struct v9x_nv34_3d_vertex corner[4];
    struct v9x_nv34_fp_insn insn;
    DWORD colour_fp_control;
    DWORD tex_words;
    DWORD tex_control;
    DWORD mod_words;
    DWORD mod_control;
    DWORD tex_program[16];
    DWORD mod_program[16];
    DWORD bad[6];
    DWORD first_bad[6];
    DWORD first_value[6];
    DWORD setup_begin;
    DWORD setup_kick;
    DWORD draw_begin;
    DWORD draw_kick;
    DWORD draw_drain;
    DWORD before;
    DWORD ctx_wait;
    DWORD final_traps;
    DWORD idle_begin;
    DWORD x;
    DWORD y;
    DWORD i;
    DWORD depth_clear;
    char key[48];
    int pass = 1;

    v9x_text(section, "Bpp", bytes == 4ul ? "32" : "16");
    target.colour_offset = V9X_SCRATCH_VRAM + V9X_TARGET_AT;
    target.depth_offset = V9X_SCRATCH_VRAM + V9X_DEPTH_AT;
    target.pitch_bytes = V9X_PITCH;
    target.depth_pitch_bytes = 0ul;
    target.depth_bytes_per_pixel =
        v9x_zmix_mode && bytes == 4ul ? 2ul : 0ul;
    target.bytes_per_pixel = bytes;
    target.width = V9X_TARGET_W;
    target.height = V9X_TARGET_H;
    v9x_text(section, "ZetaBytes",
             target.depth_bytes_per_pixel == 2ul ? "2" : "same");

    /* The two texture programs. */
    {
        BYTE *bytes_of = (BYTE *)&insn;

        for (i = 0ul; i < sizeof(insn); ++i) {
            bytes_of[i] = 0;
        }
    }
    v9x_nv34_fp_init(&v9x_fp);
    insn.opcode = V9X_NV34_FP_OP_TEX;
    insn.dst_half = 1ul;
    insn.mask = V9X_NV34_FP_MASK_XYZW;
    insn.src[0].kind = V9X_NV34_FP_SRC_INPUT;
    insn.src[0].index = V9X_NV34_FP_IN_TEX(0ul);
    insn.src[0].swizzle = V9X_NV34_FP_SWZ_XYZW;
    insn.src[1].swizzle = V9X_NV34_FP_SWZ_XYZW;
    insn.src[2].swizzle = V9X_NV34_FP_SWZ_XYZW;
    v9x_nv34_fp_emit(&v9x_fp, &insn);
    v9x_nv34_fp_end(&v9x_fp);
    tex_words = v9x_fp.count;
    tex_control = v9x_fp.control;
    for (i = 0ul; i < tex_words && i < 16ul; ++i) {
        tex_program[i] = v9x_fp.words[i];
    }

    v9x_nv34_fp_init(&v9x_fp);
    insn.dst_half = 0ul;
    v9x_nv34_fp_emit(&v9x_fp, &insn);              /* TEX R0, f[TEX0] */
    insn.opcode = V9X_NV34_FP_OP_MUL;
    insn.dst_half = 1ul;
    insn.src[0].kind = V9X_NV34_FP_SRC_TEMP;
    insn.src[0].index = 0ul;
    insn.src[1].kind = V9X_NV34_FP_SRC_INPUT;
    insn.src[1].index = V9X_NV34_FP_IN_COL0;
    v9x_nv34_fp_emit(&v9x_fp, &insn);              /* MUL H0, R0, COL0 */
    v9x_nv34_fp_end(&v9x_fp);
    mod_words = v9x_fp.count;
    mod_control = v9x_fp.control;
    for (i = 0ul; i < mod_words && i < 16ul; ++i) {
        mod_program[i] = v9x_fp.words[i];
    }
    colour_fp_control = 0ul;
    if (tex_words > 16ul || mod_words > 16ul || v9x_fp.overflow) {
        v9x_text(section, "Result", "PROGRAM-BUILD-FAILED");
        return 0;
    }
    v9x_number(section, "ModulateRegs", v9x_fp.regs);

    v9x_reset_request();
    v9x_op(V9X_OP_SAVE, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_VRAM_PATTERN, 0ul, V9X_SCRATCH_DWORDS, V9X_PATTERN_SEED);
    for (i = 0ul; i < V9X_NV34_3D_FP_COLOUR_WORDS; ++i) {
        v9x_op(V9X_OP_VRAM_WRITE, V9X_PROGRAM_AT + i * 4ul,
               v9x_nv34_3d_fp_colour[i], 0ul);
    }
    for (i = 0ul; i < tex_words; ++i) {
        v9x_op(V9X_OP_VRAM_WRITE, V9X_PROGRAM_TEX_AT + i * 4ul,
               tex_program[i], 0ul);
    }
    for (i = 0ul; i < mod_words; ++i) {
        v9x_op(V9X_OP_VRAM_WRITE, V9X_PROGRAM_MOD_AT + i * 4ul,
               mod_program[i], 0ul);
    }
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            v9x_op(V9X_OP_VRAM_WRITE,
                   V9X_TEXTURE_AT + y * V9X_TEXTURE_PITCH + x * 4ul,
                   v9x_texel(x, y), 0ul);
            for (i = 1ul; i < 4ul; ++i) {
                v9x_op(V9X_OP_VRAM_WRITE,
                       V9X_TEXTURE_AT + i * V9X_DIAG_TEXTURE_STEP +
                       y * V9X_TEXTURE_PITCH + x * 4ul,
                       v9x_diag_texel(i, x, y), 0ul);
            }
        }
    }
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT, V9X_NV34_3D_CLASS, 0ul);
    for (i = 1ul; i < 4ul; ++i) {
        v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT + i * 4ul, 0ul, 0ul);
    }
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA, V9X_NV34_3D_DMA_WORD0, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 4ul, V9X_VRAM_LIMIT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 8ul, V9X_NV34_3D_DMA_WORD2,
           0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 12ul,
           V9X_NV34_3D_DMA_WORD2, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8, V9X_NV34_3D_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 4ul,
           V9X_NV34_3D_CONTEXT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 8ul,
           V9X_NV34_3D_VRAM_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 12ul,
           V9X_NV34_3D_VRAM_CONTEXT, 0ul);

    v9x_batch(0, 0ul, &idle_begin);
    before = v9x_read_traps();
    ctx_wait = v9x_ctx_xfer(V9X_NV34_3D_CTX_XFER_LOAD);

    /* The setup, opening with the 2D binds and defaults. */
    v9x_stream.count = 0ul;
    v9x_stream.overflow = 0ul;
    if (!v9x_append_opening(&v9x_stream) ||
        v9x_nv34_3d_build_init(&target, &v9x_stream) != V9X_STATUS_OK) {
        v9x_text(section, "Result", "SETUP-BUILD-FAILED");
        return 0;
    }
    v9x_nv34_3d_build_unbind(&v9x_stream);
    setup_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &setup_begin);

    /* The draws; /vp through Mesa's pass-through vertex program. */
    v9x_stream.count = 0ul;
    v9x_nv34_3d_build_bind(&v9x_stream);
    if (v9x_vp_mode) {
        v9x_nv34_3d_build_passthrough(&v9x_stream);
    }
    v9x_text(section, "VertexPath", v9x_vp_mode ? "passthrough-program" :
                                    "fixed-function");
    v9x_nv34_3d_build_depth(&v9x_stream, 0ul, 0ul,
                            V9X_NV34_3D_DEPTH_ALWAYS);
    v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_AT,
                              colour_fp_control, 0ul, &v9x_stream);

    v9x_corners(corner, 16ul, 8ul, 48ul, 24ul, 0ul, 1ul, red, 0ul, 0ul);
    for (i = 0ul; i < 4ul; ++i) {
        corner[1].colour[i] = green[i];
        corner[2].colour[i] = blue[i];
        corner[3].colour[i] = white[i];
    }
    v9x_quad(corner);

    v9x_corners(corner, 176ul, 8ul, 208ul, 24ul, 0ul, 2ul, red, 0ul, 0ul);
    v9x_quad(corner);

    depth_clear = bytes == 4ul && !v9x_zmix_mode ? 0xffffff00ul
                                                 : 0x0000fffful;
    v9x_nv34_3d_build_clear(&v9x_stream, V9X_NV34_3D_CLEAR_DEPTH |
                            (bytes == 4ul ? V9X_NV34_3D_CLEAR_STENCIL : 0ul),
                            depth_clear, 0ul);
    v9x_nv34_3d_build_depth(&v9x_stream, 1ul, 1ul, V9X_NV34_3D_DEPTH_LESS);
    v9x_corners(corner, 64ul, 4ul, 96ul, 20ul, V9X_FLOAT_QUARTER, 1ul, red,
                0ul, 0ul);
    v9x_quad(corner);
    v9x_corners(corner, 80ul, 12ul, 112ul, 28ul, V9X_FLOAT_3QUARTER, 1ul,
                green, 0ul, 0ul);
    v9x_quad(corner);
    v9x_nv34_3d_build_depth(&v9x_stream, 0ul, 0ul,
                            V9X_NV34_3D_DEPTH_ALWAYS);

    texture.offset = V9X_SCRATCH_VRAM + V9X_TEXTURE_AT;
    texture.format = V9X_NV34_3D_TEXFMT_A8R8G8B8_RECT;
    texture.width = 8ul;
    texture.height = 8ul;
    texture.pitch_bytes = V9X_TEXTURE_PITCH;
    texture.wrap = V9X_NV34_3D_WRAP_CLAMP_EDGE;
    texture.filter = V9X_NV34_3D_FILTER_NEAREST;
    texture.levels = 1ul;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_TEX_AT,
                              tex_control, 1ul, &v9x_stream);
    v9x_corners(corner, 128ul, 8ul, 136ul, 16ul, 0ul, 1ul, white, 8ul, 8ul);
    v9x_quad(corner);
    v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_MOD_AT,
                              mod_control, 1ul, &v9x_stream);
    v9x_corners(corner, 144ul, 8ul, 152ul, 16ul, 0ul, 1ul, magenta, 8ul,
                8ul);
    v9x_quad(corner);
    v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_TEX_AT,
                              tex_control, 1ul, &v9x_stream);
    for (i = 1ul; i < 4ul; ++i) {
        texture.offset = V9X_SCRATCH_VRAM + V9X_TEXTURE_AT +
                         i * V9X_DIAG_TEXTURE_STEP;
        v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
        v9x_corners(corner, 200ul + i * 16ul, 8ul, 208ul + i * 16ul, 16ul,
                    0ul, 1ul, white, 8ul, 8ul);
        v9x_quad(corner);
    }
    if (v9x_texvar_mode) {
        /* /texvar: the constant texture through six variants of the
         * unit's words, replace program, at (16 + 16k, 8)-(24 + 16k, 16):
         * 0 as built; 1 without format bit 10000h; 2 the swizzle's sources
         * reversed; 3 format 06h (swizzled, normalised coordinates 0..1);
         * 4 the filter without 2000h; 5 every output code 3. */
        static const DWORD variants[6][4] = {
            /* format       swizzle low  filter       coordinate max */
            { 0x03311229ul, 0x0000e4aaul, 0x01012000ul, 8ul },
            { 0x03301229ul, 0x0000e4aaul, 0x01012000ul, 8ul },
            { 0x03311229ul, 0x00001baaul, 0x01012000ul, 8ul },
            { 0x03310629ul, 0x0000e4aaul, 0x01012000ul, 1ul },
            { 0x03311229ul, 0x0000e4aaul, 0x01010000ul, 8ul },
            { 0x03311229ul, 0x0000e4fful, 0x01012000ul, 8ul }
        };
        DWORD k;

        v9x_stream.count = 0ul;
        v9x_nv34_3d_build_bind(&v9x_stream);
        if (v9x_vp_mode) {
            v9x_nv34_3d_build_passthrough(&v9x_stream);
        }
        v9x_nv34_3d_build_depth(&v9x_stream, 0ul, 0ul,
                                V9X_NV34_3D_DEPTH_ALWAYS);
        v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_TEX_AT,
                                  tex_control, 1ul, &v9x_stream);
        for (k = 0ul; k < 6ul; ++k) {
            DWORD pitch = variants[k][3] == 8ul ? V9X_TEXTURE_PITCH : 0ul;

            v9x_stream.words[v9x_stream.count++] =
                (8ul << 18) | 0x0000e000ul | 0x1a00ul;
            v9x_stream.words[v9x_stream.count++] =
                V9X_SCRATCH_VRAM + V9X_TEXTURE_AT + V9X_DIAG_TEXTURE_STEP;
            v9x_stream.words[v9x_stream.count++] = variants[k][0];
            v9x_stream.words[v9x_stream.count++] =
                V9X_NV34_3D_WRAP_CLAMP_EDGE;
            v9x_stream.words[v9x_stream.count++] = 0x40000000ul;
            v9x_stream.words[v9x_stream.count++] =
                (pitch << 16) | variants[k][1];
            v9x_stream.words[v9x_stream.count++] = variants[k][2];
            v9x_stream.words[v9x_stream.count++] = 0x00080008ul;
            v9x_stream.words[v9x_stream.count++] = 0ul;
            v9x_corners(corner, 16ul + 16ul * k, 8ul, 24ul + 16ul * k, 16ul,
                        0ul, 1ul, white, variants[k][3], variants[k][3]);
            v9x_quad(corner);
        }
    }
    v9x_nv34_3d_build_texture_off(&v9x_stream, 0ul);
    v9x_nv34_3d_build_unbind(&v9x_stream);
    v9x_number(section, "DrawWords", v9x_stream.count);
    if (v9x_stream.overflow) {
        v9x_text(section, "Result", "DRAW-BUILD-FAILED");
        return 0;
    }
    draw_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &draw_begin);
    v9x_read_traps();
    draw_drain = v9x_drain();
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_TARGET_AT, V9X_TARGET_DWORDS, 0ul);
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_DEPTH_AT + V9X_DEPTH_ROW * V9X_PITCH,
           V9X_PITCH / 4ul, 0ul);
    final_traps = v9x_read_traps();
    v9x_op(V9X_OP_RESTORE, 0ul, 0ul, 0ul);

    if (v9x_request_full()) {
        v9x_text(section, "Result", "OP-LIST-FULL");
        return 0;
    }
    v9x_number(section, "SetupBeginOp", setup_begin);
    v9x_number(section, "DrawBeginOp", draw_begin);
    v9x_number(section, "DrawKickOp", draw_kick);
    if (!v9x_call(section)) {
        return 0;
    }
    v9x_record_traps(section, "Before", before);
    v9x_record_op(section, "SetupBegin", setup_begin);
    v9x_record_op(section, "DrawBegin", draw_begin);
    v9x_record_op(section, "CtxLoadWait", ctx_wait);
    v9x_record_op(section, "SetupKick", setup_kick);
    v9x_record_op(section, "DrawKick", draw_kick);
    if (v9x_record_drain(section, "Draw", draw_drain) != 0ul ||
        v9x_value(setup_kick) == V9X_TIMEOUT ||
        v9x_value(draw_kick) == V9X_TIMEOUT) {
        pass = 0;
    }
    v9x_record_traps(section, "Final", final_traps);
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }

    /* The model. */
    for (i = 0ul; i < V9X_TARGET_W * V9X_TARGET_H; ++i) {
        v9x_care[i] = V9X_CARE_PATTERN;
    }
    v9x_model_rect(16ul, 8ul, 48ul, 24ul, 0ul, V9X_CARE_IGNORE);
    for (i = 1ul; i < 4ul; ++i) {
        v9x_model_rect(200ul + i * 16ul, 8ul, 208ul + i * 16ul, 16ul, 0ul,
                       V9X_CARE_IGNORE);
    }
    v9x_model_rect(176ul, 8ul, 208ul, 24ul,
                   v9x_to_depth(0xffff0000ul, bytes), V9X_CARE_EXACT);
    v9x_model_rect(80ul, 12ul, 112ul, 28ul,
                   v9x_to_depth(0xff00ff00ul, bytes), V9X_CARE_EXACT);
    v9x_model_rect(64ul, 4ul, 96ul, 20ul,
                   v9x_to_depth(0xffff0000ul, bytes), V9X_CARE_EXACT);
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            DWORD t = v9x_texel(x, y);
            BYTE care = bytes == 4ul ? V9X_CARE_EXACT : V9X_CARE_NEAR;

            v9x_model[(8ul + y) * V9X_TARGET_W + 128ul + x] =
                v9x_to_depth(t, bytes);
            v9x_care[(8ul + y) * V9X_TARGET_W + 128ul + x] = care;
            v9x_model[(8ul + y) * V9X_TARGET_W + 144ul + x] =
                v9x_to_depth(t & 0xffff00fful, bytes);
            v9x_care[(8ul + y) * V9X_TARGET_W + 144ul + x] = care;
        }
    }

    for (i = 0ul; i < 6ul; ++i) {
        bad[i] = 0ul;
        first_bad[i] = 0ul;
        first_value[i] = 0ul;
    }
    for (y = 0ul; y < V9X_TARGET_H; ++y) {
        for (x = 0ul; x < V9X_TARGET_W; ++x) {
            DWORD got = v9x_pixel(v9x_result.block, bytes, x, y);
            DWORD at = y * V9X_TARGET_W + x;
            DWORD region;
            DWORD wrong;

            if (x >= 176ul && x < 208ul) {
                region = 1ul;
            } else if (x >= 64ul && x < 112ul) {
                region = 2ul;
            } else if (x >= 128ul && x < 136ul) {
                region = 3ul;
            } else if (x >= 144ul && x < 152ul) {
                region = 4ul;
            } else if (x >= 16ul && x < 48ul) {
                region = 0ul;
            } else {
                region = 5ul;
            }
            if (v9x_care[at] == V9X_CARE_IGNORE) {
                continue;
            }
            if (v9x_care[at] == V9X_CARE_PATTERN) {
                /* Pattern pixels in a region's columns but outside its
                 * rectangles count against that region. */
                wrong = got != v9x_pixel(v9x_pattern, bytes, x, y);
            } else if (v9x_care[at] == V9X_CARE_NEAR) {
                wrong = v9x_channel_far(got, v9x_model[at], bytes);
            } else if (bytes == 4ul && region != 3ul && region != 4ul) {
                /* Colour rectangles: the low 24 bits; the top byte is the
                 * fragment's alpha, 1.0 here. */
                wrong = (got & 0x00fffffful) != (v9x_model[at] & 0x00fffffful);
            } else {
                wrong = got != v9x_model[at];
            }
            if (wrong) {
                if (bad[region] == 0ul) {
                    first_bad[region] = (y << 16) | x;
                    first_value[region] = got;
                }
                ++bad[region];
            }
        }
    }
    for (i = 0ul; i < 6ul; ++i) {
        lstrcpyA(key, region_names[i]);
        lstrcatA(key, "Bad");
        v9x_number(section, key, bad[i]);
        if (bad[i] != 0ul) {
            lstrcpyA(key, region_names[i]);
            lstrcatA(key, "FirstBadYX");
            v9x_key(section, key, first_bad[i]);
            lstrcpyA(key, region_names[i]);
            lstrcatA(key, "FirstBadValue");
            v9x_key(section, key, first_value[i]);
            pass = 0;
        }
    }

    /* Gouraud: each corner pixel's own colour should dominate. */
    {
        static const DWORD gx[4] = { 16ul, 47ul, 16ul, 47ul };
        static const DWORD gy[4] = { 8ul, 8ul, 23ul, 23ul };
        static const char *const names[4] = {
            "GouraudTL", "GouraudTR", "GouraudBL", "GouraudBR"
        };
        /* Wanted high (1) or low (0) per channel R, G, B. */
        static const DWORD want[4][3] = {
            { 1ul, 0ul, 0ul }, { 0ul, 1ul, 0ul }, { 0ul, 0ul, 1ul },
            { 1ul, 1ul, 1ul }
        };
        DWORD c;

        for (i = 0ul; i < 4ul; ++i) {
            DWORD got = v9x_pixel(v9x_result.block, bytes, gx[i], gy[i]);

            v9x_key(section, names[i], got);
            for (c = 0ul; c < 3ul; ++c) {
                DWORD value = v9x_channel(got, bytes, c);

                if ((want[i][c] && value < 0xd0ul) ||
                    (!want[i][c] && value > 0x30ul)) {
                    v9x_text(section, "GouraudCorners", "WRONG");
                    pass = 0;
                }
            }
        }
        v9x_key(section, "GouraudCentre",
                v9x_pixel(v9x_result.block, bytes, 32ul, 16ul));
    }

    if (v9x_texvar_mode) {
        char name[16];

        for (i = 0ul; i < 6ul; ++i) {
            lstrcpyA(name, "Variant0");
            name[7] = (char)('0' + (int)i);
            v9x_key(section, name, v9x_pixel(v9x_result.block, bytes,
                                             20ul + 16ul * i, 12ul));
        }
        v9x_text(section, "Result", "RECORDED");
        return 1;
    }

    /* The textured rectangles' first and last rows, pixel by pixel. */
    {
        static const DWORD rows[2] = { 8ul, 15ul };
        static const DWORD lefts[5] = {
            128ul, 144ul, 216ul, 232ul, 248ul
        };
        char name[24];
        DWORD r;
        DWORD k;

        for (k = 0ul; k < 5ul; ++k) {
            for (r = 0ul; r < 2ul; ++r) {
                for (x = 0ul; x < 8ul; ++x) {
                    name[0] = 'T';
                    name[1] = (char)('1' + (int)k);
                    name[2] = '\0';
                    lstrcatA(name, r == 0ul ? "Row0X" : "Row7X");
                    name[lstrlenA(name) + 1] = '\0';
                    name[lstrlenA(name)] = (char)('0' + (int)x);
                    v9x_key(section, name,
                            v9x_pixel(v9x_result.block, bytes,
                                      lefts[k] + x, rows[r]));
                }
            }
        }
    }

    /* The depth buffer on row 16: in A only (x 70), where A and B overlap
     * (88), in B only (100), cleared (120). */
    {
        const DWORD *row = &v9x_result.block[V9X_TARGET_DWORDS];

        v9x_key(section, "DepthA", v9x_pixel(row, bytes, 70ul, 0ul));
        v9x_key(section, "DepthAB", v9x_pixel(row, bytes, 88ul, 0ul));
        v9x_key(section, "DepthB", v9x_pixel(row, bytes, 100ul, 0ul));
        v9x_key(section, "DepthCleared", v9x_pixel(row, bytes, 120ul, 0ul));
    }
    v9x_text(section, "Result", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * /p3b: blending, alpha test, specular, fog and two more stage ops, with
 * every program from the keyed builder (nv34_3d.c v9x_nv34_ffp_build).
 * On nouveau's default context, one batch, regions of the 256x32 target:
 *   B1 (16,8)-(48,24)   green, then red at alpha 0.5 over its left half
 *                       with SRC_ALPHA / INV_SRC_ALPHA.
 *   B2 (64,8)-(72,16)   texture A whose alpha is x * 32, rgb 406080h,
 *                       TEXTURE/TEXTURE, alpha test GREATER 80h: x 5-7
 *                       drawn, x 0-4 left as the pattern.
 *   B3 (96,8)-(104,16)  DIFFUSE (0.5, 0, 0) + specular (0, 0.5, 0.25).
 *   B4 (112,8)-(120,16) DIFFUSE red, fog factor 0.25 towards blue.
 *   B5 (128,8)-(136,16) MODULATE2X of the Phase 3 texture by grey 0.5.
 *   B6 (144,8)-(152,16) BLEND_TEXTURE_ALPHA of texture A over green.
 * Colours are compared within 2 a channel (1 a 565 step at 16 bpp).
 */
#define V9X_CARE_NEAR8      4
#define V9X_TEXTURE_A_AT    (V9X_TEXTURE_AT + 4ul * V9X_DIAG_TEXTURE_STEP)
#define V9X_P3B_PROGRAMS    7ul
#define V9X_P3B_REGIONS     8ul
#define V9X_P3B_PROGRAM_STEP 0x100ul

static DWORD v9x_texel_a(DWORD x, DWORD y)
{
    (void)y;
    return ((x * 32ul) << 24) | 0x00406080ul;
}

/* Within 2 a channel at 8 bits, or one 565 step, of an ARGB model. */
static int v9x_near8(DWORD got, DWORD argb, DWORD bytes)
{
    DWORD c;

    if (bytes == 2ul) {
        return !v9x_channel_far(got, v9x_to_depth(argb, 2ul), 2ul);
    }
    for (c = 0ul; c < 3ul; ++c) {
        long g = (long)((got >> (c * 8ul)) & 0xfful);
        long w = (long)((argb >> (c * 8ul)) & 0xfful);

        if (g - w > 2l || w - g > 2l) {
            return 0;
        }
    }
    return 1;
}

/* a * t + (1 - a) * d per channel, 8-bit, rounded. */
static DWORD v9x_lerp8(DWORD a, DWORD t, DWORD d)
{
    DWORD out = 0xff000000ul;
    DWORD c;

    for (c = 0ul; c < 3ul; ++c) {
        DWORD tc = (t >> (c * 8ul)) & 0xfful;
        DWORD dc = (d >> (c * 8ul)) & 0xfful;

        out |= ((a * tc + (255ul - a) * dc + 127ul) / 255ul) << (c * 8ul);
    }
    return out;
}

static int v9x_run_p3b(const char *section, DWORD bytes)
{
    static const DWORD green[4] = { 0ul, V9X_FLOAT_ONE, 0ul, V9X_FLOAT_ONE };
    static const DWORD red_half[4] = {
        V9X_FLOAT_ONE, 0ul, 0ul, V9X_FLOAT_HALF
    };
    static const DWORD red[4] = { V9X_FLOAT_ONE, 0ul, 0ul, V9X_FLOAT_ONE };
    static const DWORD white[4] = {
        V9X_FLOAT_ONE, V9X_FLOAT_ONE, V9X_FLOAT_ONE, V9X_FLOAT_ONE
    };
    static const DWORD dark_red[4] = {
        V9X_FLOAT_HALF, 0ul, 0ul, V9X_FLOAT_ONE
    };
    static const DWORD grey[4] = {
        V9X_FLOAT_HALF, V9X_FLOAT_HALF, V9X_FLOAT_HALF, V9X_FLOAT_ONE
    };
    static const DWORD spec_b3[4] = {
        0ul, V9X_FLOAT_HALF, V9X_FLOAT_QUARTER, V9X_FLOAT_ONE
    };
    static const DWORD spec_b4[4] = { 0ul, 0ul, 0ul, V9X_FLOAT_QUARTER };
    static const char *const names[V9X_P3B_REGIONS] = {
        "B1", "B2", "B3", "B4", "B5", "B6", "B7", "Outside"
    };
    /* colour op, alpha op, specular, fog, fog source for programs 0-6. */
    static const DWORD keys[V9X_P3B_PROGRAMS][5] = {
        { V9X_NV34_FFP_DIFFUSE, V9X_NV34_FFP_DIFFUSE, 0ul, 0ul, 0ul },
        { V9X_NV34_FFP_TEXTURE, V9X_NV34_FFP_TEXTURE, 0ul, 0ul, 0ul },
        { V9X_NV34_FFP_DIFFUSE, V9X_NV34_FFP_DIFFUSE, 1ul, 0ul, 0ul },
        { V9X_NV34_FFP_DIFFUSE, V9X_NV34_FFP_DIFFUSE, 0ul, 1ul,
          V9X_NV34_FFP_FOG_FOGC },
        { V9X_NV34_FFP_MODULATE2X, V9X_NV34_FFP_MODULATE, 0ul, 0ul, 0ul },
        { V9X_NV34_FFP_BLEND_TEXTURE_ALPHA, V9X_NV34_FFP_DIFFUSE, 0ul, 0ul,
          0ul },
        { V9X_NV34_FFP_DIFFUSE, V9X_NV34_FFP_DIFFUSE, 0ul, 1ul,
          V9X_NV34_FFP_FOG_TEX7 }
    };
    struct v9x_nv34_3d_target target;
    struct v9x_nv34_3d_texture texture;
    struct v9x_nv34_3d_vertex corner[4];
    struct v9x_nv34_ffp_key key;
    DWORD control[V9X_P3B_PROGRAMS];
    DWORD texcoords[V9X_P3B_PROGRAMS];
    DWORD fog_word;
    DWORD bad[V9X_P3B_REGIONS];
    DWORD first_bad[V9X_P3B_REGIONS];
    DWORD first_value[V9X_P3B_REGIONS];
    DWORD setup_begin;
    DWORD setup_kick;
    DWORD draw_begin;
    DWORD draw_kick;
    DWORD draw_drain;
    DWORD idle_begin;
    DWORD x;
    DWORD y;
    DWORD i;
    DWORD k;
    char name[32];
    int pass = 1;

    v9x_text(section, "Bpp", bytes == 4ul ? "32" : "16");
    target.colour_offset = V9X_SCRATCH_VRAM + V9X_TARGET_AT;
    target.depth_offset = V9X_SCRATCH_VRAM + V9X_DEPTH_AT;
    target.pitch_bytes = V9X_PITCH;
    target.depth_pitch_bytes = 0ul;
    target.depth_bytes_per_pixel = 0ul;
    target.bytes_per_pixel = bytes;
    target.width = V9X_TARGET_W;
    target.height = V9X_TARGET_H;

    v9x_reset_request();
    v9x_op(V9X_OP_SAVE, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_VRAM_PATTERN, 0ul, V9X_SCRATCH_DWORDS, V9X_PATTERN_SEED);

    /* The six programs from the builder; fog towards blue. */
    for (k = 0ul; k < V9X_P3B_PROGRAMS; ++k) {
        key.colour_op = keys[k][0];
        key.alpha_op = keys[k][1];
        key.specular = keys[k][2];
        key.fog = keys[k][3];
        key.fog_source = keys[k][4];
        key.stage1 = 0ul;
        key.fog_colour[0] = 0ul;
        key.fog_colour[1] = 0ul;
        key.fog_colour[2] = V9X_FLOAT_ONE;
        key.fog_colour[3] = V9X_FLOAT_ONE;
        if (v9x_nv34_ffp_build(&key, &v9x_fp, &fog_word, &texcoords[k]) !=
            V9X_STATUS_OK || v9x_fp.count * 4ul > V9X_P3B_PROGRAM_STEP) {
            v9x_text(section, "Result", "PROGRAM-BUILD-FAILED");
            return 0;
        }
        control[k] = v9x_fp.control;
        for (i = 0ul; i < v9x_fp.count; ++i) {
            v9x_op(V9X_OP_VRAM_WRITE,
                   V9X_PROGRAM_AT + k * V9X_P3B_PROGRAM_STEP + i * 4ul,
                   v9x_fp.words[i], 0ul);
        }
    }
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            v9x_op(V9X_OP_VRAM_WRITE,
                   V9X_TEXTURE_AT + y * V9X_TEXTURE_PITCH + x * 4ul,
                   v9x_texel(x, y), 0ul);
            v9x_op(V9X_OP_VRAM_WRITE,
                   V9X_TEXTURE_A_AT + y * V9X_TEXTURE_PITCH + x * 4ul,
                   v9x_texel_a(x, y), 0ul);
        }
    }
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT, V9X_NV34_3D_CLASS, 0ul);
    for (i = 1ul; i < 4ul; ++i) {
        v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT + i * 4ul, 0ul, 0ul);
    }
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA, V9X_NV34_3D_DMA_WORD0, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 4ul, V9X_VRAM_LIMIT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 8ul, V9X_NV34_3D_DMA_WORD2,
           0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 12ul,
           V9X_NV34_3D_DMA_WORD2, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8, V9X_NV34_3D_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 4ul,
           V9X_NV34_3D_CONTEXT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 8ul,
           V9X_NV34_3D_VRAM_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 12ul,
           V9X_NV34_3D_VRAM_CONTEXT, 0ul);

    v9x_batch(0, 0ul, &idle_begin);
    v9x_ctx_xfer(V9X_NV34_3D_CTX_XFER_LOAD);
    v9x_stream.count = 0ul;
    v9x_stream.overflow = 0ul;
    if (!v9x_append_opening(&v9x_stream) ||
        v9x_nv34_3d_build_init(&target, &v9x_stream) != V9X_STATUS_OK) {
        v9x_text(section, "Result", "SETUP-BUILD-FAILED");
        return 0;
    }
    v9x_nv34_3d_build_unbind(&v9x_stream);
    setup_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &setup_begin);

    v9x_stream.count = 0ul;
    v9x_nv34_3d_build_bind(&v9x_stream);
    v9x_nv34_3d_build_depth(&v9x_stream, 0ul, 0ul,
                            V9X_NV34_3D_DEPTH_ALWAYS);
    texture.format = V9X_NV34_3D_TEXFMT_A8R8G8B8_RECT;
    texture.width = 8ul;
    texture.height = 8ul;
    texture.pitch_bytes = V9X_TEXTURE_PITCH;
    texture.wrap = V9X_NV34_3D_WRAP_CLAMP_EDGE;
    texture.filter = V9X_NV34_3D_FILTER_NEAREST;
    texture.levels = 1ul;

#define V9X_P3B_PROGRAM(n) \
    v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_AT + \
                              (n) * V9X_P3B_PROGRAM_STEP, control[n], \
                              texcoords[n], &v9x_stream)

    /* B1: green, then red at alpha 0.5 blended over the left half. */
    V9X_P3B_PROGRAM(0ul);
    v9x_corners(corner, 16ul, 8ul, 48ul, 24ul, 0ul, 1ul, green, 0ul, 0ul);
    v9x_quad(corner);
    v9x_nv34_3d_build_blend(&v9x_stream, 1ul, V9X_NV34_3D_BLEND_SRC_ALPHA,
                            V9X_NV34_3D_BLEND_INV_SRC_ALPHA);
    v9x_corners(corner, 16ul, 8ul, 32ul, 24ul, 0ul, 1ul, red_half, 0ul,
                0ul);
    v9x_quad(corner);
    v9x_nv34_3d_build_blend(&v9x_stream, 0ul, V9X_NV34_3D_BLEND_ONE,
                            V9X_NV34_3D_BLEND_ZERO);

    /* B2: alpha test on texture A. */
    texture.offset = V9X_SCRATCH_VRAM + V9X_TEXTURE_A_AT;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    V9X_P3B_PROGRAM(1ul);
    v9x_nv34_3d_build_alpha_test(&v9x_stream, 1ul, V9X_NV34_3D_FUNC_GREATER,
                                 0x80ul);
    v9x_corners(corner, 64ul, 8ul, 72ul, 16ul, 0ul, 1ul, white, 8ul, 8ul);
    v9x_quad(corner);
    v9x_nv34_3d_build_alpha_test(&v9x_stream, 0ul, V9X_NV34_3D_DEPTH_ALWAYS,
                                 0ul);

    /* B3: specular. */
    V9X_P3B_PROGRAM(2ul);
    v9x_corners(corner, 96ul, 8ul, 104ul, 16ul, 0ul, 1ul, dark_red, 0ul,
                0ul);
    for (i = 0ul; i < 4ul; ++i) {
        corner[i].has_specular = 1ul;
        for (k = 0ul; k < 4ul; ++k) {
            corner[i].specular[k] = spec_b3[k];
        }
    }
    v9x_quad(corner);

    /* B4: fog factor 0.25 towards blue, in the fog coordinate; B7 the
     * same in texture coordinate set 7. Both also send it in the
     * specular alpha, where D3D keeps it. */
    for (k = 0ul; k < 2ul; ++k) {
        DWORD left = k == 0ul ? 112ul : 160ul;
        DWORD j;

        V9X_P3B_PROGRAM(k == 0ul ? 3ul : 6ul);
        v9x_corners(corner, left, 8ul, left + 8ul, 16ul, 0ul, 1ul, red, 0ul,
                    0ul);
        for (i = 0ul; i < 4ul; ++i) {
            corner[i].has_specular = 1ul;
            corner[i].has_extra = 1ul;
            corner[i].extra_attr = k == 0ul ? V9X_NV34_FFP_FOG_ATTR :
                                              V9X_NV34_FFP_TEX7_ATTR;
            corner[i].extra[0] = V9X_FLOAT_QUARTER;
            corner[i].extra[1] = 0ul;
            corner[i].extra[2] = 0ul;
            corner[i].extra[3] = V9X_FLOAT_ONE;
            for (j = 0ul; j < 4ul; ++j) {
                corner[i].specular[j] = spec_b4[j];
            }
        }
        v9x_quad(corner);
    }

    /* B5: MODULATE2X of the Phase 3 texture by grey. */
    texture.offset = V9X_SCRATCH_VRAM + V9X_TEXTURE_AT;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    V9X_P3B_PROGRAM(4ul);
    v9x_corners(corner, 128ul, 8ul, 136ul, 16ul, 0ul, 1ul, grey, 8ul, 8ul);
    v9x_quad(corner);

    /* B6: BLEND_TEXTURE_ALPHA of texture A over green. */
    texture.offset = V9X_SCRATCH_VRAM + V9X_TEXTURE_A_AT;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    V9X_P3B_PROGRAM(5ul);
    v9x_corners(corner, 144ul, 8ul, 152ul, 16ul, 0ul, 1ul, green, 8ul, 8ul);
    v9x_quad(corner);
#undef V9X_P3B_PROGRAM

    v9x_nv34_3d_build_texture_off(&v9x_stream, 0ul);
    v9x_nv34_3d_build_unbind(&v9x_stream);
    v9x_number(section, "DrawWords", v9x_stream.count);
    if (v9x_stream.overflow) {
        v9x_text(section, "Result", "DRAW-BUILD-FAILED");
        return 0;
    }
    draw_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &draw_begin);
    v9x_read_traps();
    draw_drain = v9x_drain();
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_TARGET_AT, V9X_TARGET_DWORDS, 0ul);
    v9x_read_traps();
    v9x_op(V9X_OP_RESTORE, 0ul, 0ul, 0ul);

    if (v9x_request_full()) {
        v9x_text(section, "Result", "OP-LIST-FULL");
        return 0;
    }
    if (!v9x_call(section)) {
        return 0;
    }
    v9x_record_op(section, "SetupBegin", setup_begin);
    v9x_record_op(section, "SetupKick", setup_kick);
    v9x_record_op(section, "DrawBegin", draw_begin);
    v9x_record_op(section, "DrawKick", draw_kick);
    if (v9x_record_drain(section, "Draw", draw_drain) != 0ul ||
        v9x_value(setup_kick) == V9X_TIMEOUT ||
        v9x_value(draw_kick) == V9X_TIMEOUT) {
        pass = 0;
    }
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }

    /* The model, as ARGB, compared within V9X_CARE_NEAR8's tolerance. */
    for (i = 0ul; i < V9X_TARGET_W * V9X_TARGET_H; ++i) {
        v9x_care[i] = V9X_CARE_PATTERN;
    }
    v9x_model_rect(16ul, 8ul, 32ul, 24ul, 0xff808000ul, V9X_CARE_NEAR8);
    v9x_model_rect(32ul, 8ul, 48ul, 24ul, 0xff00ff00ul, V9X_CARE_NEAR8);
    for (x = 5ul; x < 8ul; ++x) {
        v9x_model_rect(64ul + x, 8ul, 65ul + x, 16ul, 0xff406080ul,
                       V9X_CARE_NEAR8);
    }
    v9x_model_rect(96ul, 8ul, 104ul, 16ul, 0xff808040ul, V9X_CARE_NEAR8);
    v9x_model_rect(112ul, 8ul, 120ul, 16ul, 0xff4000bful, V9X_CARE_NEAR8);
    v9x_model_rect(160ul, 8ul, 168ul, 16ul, 0xff4000bful, V9X_CARE_NEAR8);
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            DWORD at = (8ul + y) * V9X_TARGET_W;

            v9x_model[at + 128ul + x] = v9x_texel(x, y);
            v9x_care[at + 128ul + x] = V9X_CARE_NEAR8;
            v9x_model[at + 144ul + x] =
                v9x_lerp8(x * 32ul, 0x00406080ul, 0x0000ff00ul);
            v9x_care[at + 144ul + x] = V9X_CARE_NEAR8;
        }
    }

    for (i = 0ul; i < V9X_P3B_REGIONS; ++i) {
        bad[i] = 0ul;
        first_bad[i] = 0ul;
        first_value[i] = 0ul;
    }
    for (y = 0ul; y < V9X_TARGET_H; ++y) {
        for (x = 0ul; x < V9X_TARGET_W; ++x) {
            DWORD got = v9x_pixel(v9x_result.block, bytes, x, y);
            DWORD at = y * V9X_TARGET_W + x;
            DWORD region = 7ul;
            int wrong;

            if (x >= 16ul && x < 48ul) {
                region = 0ul;
            } else if (x >= 64ul && x < 72ul) {
                region = 1ul;
            } else if (x >= 96ul && x < 104ul) {
                region = 2ul;
            } else if (x >= 112ul && x < 120ul) {
                region = 3ul;
            } else if (x >= 128ul && x < 136ul) {
                region = 4ul;
            } else if (x >= 144ul && x < 152ul) {
                region = 5ul;
            } else if (x >= 160ul && x < 168ul) {
                region = 6ul;
            }
            if (v9x_care[at] == V9X_CARE_PATTERN) {
                wrong = got != v9x_pixel(v9x_pattern, bytes, x, y);
            } else {
                wrong = !v9x_near8(got, v9x_model[at], bytes);
            }
            if (wrong) {
                if (bad[region] == 0ul) {
                    first_bad[region] = (y << 16) | x;
                    first_value[region] = got;
                }
                ++bad[region];
            }
        }
    }
    for (i = 0ul; i < V9X_P3B_REGIONS; ++i) {
        lstrcpyA(name, names[i]);
        lstrcatA(name, "Bad");
        v9x_number(section, name, bad[i]);
        if (bad[i] != 0ul) {
            lstrcpyA(name, names[i]);
            lstrcatA(name, "FirstBadYX");
            v9x_key(section, name, first_bad[i]);
            lstrcpyA(name, names[i]);
            lstrcatA(name, "FirstBadValue");
            v9x_key(section, name, first_value[i]);
            pass = 0;
        }
    }
    {
        static const DWORD sx[7] = { 20ul, 44ul, 69ul, 100ul, 116ul, 131ul,
                                     148ul };
        static const char *const sn[7] = {
            "SampleB1Blend", "SampleB1Green", "SampleB2x5", "SampleB3",
            "SampleB4", "SampleB5x3", "SampleB6x4"
        };

        for (i = 0ul; i < 7ul; ++i) {
            v9x_key(section, sn[i],
                    v9x_pixel(v9x_result.block, bytes, sx[i], 12ul));
        }
    }
    v9x_text(section, "Result", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * /p3c: swizzled textures, written in Mesa's swizzled order by the CPU.
 * Replace program from the keyed builder, nouveau's default context:
 *   C1 (16,8)-(32,24)   8x8 A8R8G8B8 (the Phase 3 texels), REPEAT,
 *                       coordinates 0..2: the texture twice each way.
 *   C2 (40,8)-(44,12)   the same with four levels, NEAREST_MIPMAP_NEAREST,
 *                       drawn 4x4: level 1, whose texels differ.
 *   C3 (56,8)-(64,16)   8x8 R5G6B5.
 *   C4 (72,8)-(80,16)   8x8 A1R5G5B5.
 *   C5 (88,8)-(96,16)   8x8 A4R4G4B4.
 *   C6 (104,8)-(112,16) 8x8 DXT1, four blocks: red, green, blue, white.
 * 16-bit formats within 8 a channel at 32 bpp (the expansion's rounding
 * is not known), one 565 step at 16 bpp; the rest within 2.
 */
#define V9X_P3C_MIP_AT      0x00030000ul
#define V9X_P3C_565_AT      0x00031000ul
#define V9X_P3C_1555_AT     0x00031100ul
#define V9X_P3C_4444_AT     0x00031200ul
#define V9X_P3C_DXT1_AT     0x00031300ul
#define V9X_P3C_REGIONS     7ul

static DWORD v9x_level1_texel(DWORD x, DWORD y)
{
    return 0xff0000aaul | ((x * 0x40ul) << 16) | ((y * 0x40ul) << 8);
}

static DWORD v9x_texel_565(DWORD x, DWORD y)
{
    return ((x * 4ul) << 11) | ((y * 8ul) << 5) | ((x + y) * 2ul);
}

static DWORD v9x_texel_1555(DWORD x, DWORD y)
{
    return 0x8000ul | ((31ul - x * 4ul) << 10) | ((y * 4ul) << 5) |
           (x * 2ul + y);
}

static DWORD v9x_texel_4444(DWORD x, DWORD y)
{
    return 0xf000ul | ((x * 2ul) << 8) | ((y * 2ul) << 4) | (15ul - x);
}

/* n bits to 8 by replication. */
static DWORD v9x_expand(DWORD value, DWORD bits)
{
    DWORD out = value << (8ul - bits);

    return out | (out >> bits);
}

static DWORD v9x_argb_of(DWORD format, DWORD texel)
{
    if (format == V9X_NV34_3D_TEXFMT_R5G6B5) {
        return 0xff000000ul | (v9x_expand((texel >> 11) & 0x1ful, 5ul) << 16) |
               (v9x_expand((texel >> 5) & 0x3ful, 6ul) << 8) |
               v9x_expand(texel & 0x1ful, 5ul);
    }
    if (format == V9X_NV34_3D_TEXFMT_A1R5G5B5) {
        return 0xff000000ul | (v9x_expand((texel >> 10) & 0x1ful, 5ul) << 16) |
               (v9x_expand((texel >> 5) & 0x1ful, 5ul) << 8) |
               v9x_expand(texel & 0x1ful, 5ul);
    }
    return 0xff000000ul | (((texel >> 8) & 0xful) * 0x11ul << 16) |
           (((texel >> 4) & 0xful) * 0x11ul << 8) | ((texel & 0xful) * 0x11ul);
}

/* Within tol a channel at 8 bits, or one 565 step at 16 bpp. */
static int v9x_near_tol(DWORD got, DWORD argb, DWORD bytes, long tol)
{
    DWORD c;

    if (bytes == 2ul) {
        return !v9x_channel_far(got, v9x_to_depth(argb, 2ul), 2ul);
    }
    for (c = 0ul; c < 3ul; ++c) {
        long g = (long)((got >> (c * 8ul)) & 0xfful);
        long w = (long)((argb >> (c * 8ul)) & 0xfful);

        if (g - w > tol || w - g > tol) {
            return 0;
        }
    }
    return 1;
}

/* Sixteen-bit texels of an 8x8 texture into dwords, swizzled. */
static void v9x_write_texture16(DWORD at, DWORD (*texel)(DWORD, DWORD))
{
    static DWORD by_index[64];
    DWORD x;
    DWORD y;
    DWORD i;

    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            by_index[v9x_nv34_3d_swizzle_index(x, y, 8ul, 8ul)] = texel(x, y);
        }
    }
    for (i = 0ul; i < 32ul; ++i) {
        v9x_op(V9X_OP_VRAM_WRITE, at + i * 4ul,
               by_index[i * 2ul] | (by_index[i * 2ul + 1ul] << 16), 0ul);
    }
}

static int v9x_run_p3c(const char *section, DWORD bytes)
{
    static const DWORD white[4] = {
        V9X_FLOAT_ONE, V9X_FLOAT_ONE, V9X_FLOAT_ONE, V9X_FLOAT_ONE
    };
    static const char *const names[V9X_P3C_REGIONS] = {
        "C1", "C2", "C3", "C4", "C5", "C6", "Outside"
    };
    /* DXT1 blocks in order (0,0), (1,0), (0,1), (1,1): colour 0, colour 1
     * 0 (colour 0 above colour 1: four-colour mode), every index 0. */
    static const DWORD dxt_colour[4] = { 0xf800ul, 0x07e0ul, 0x001ful,
                                         0xfffful };
    static const DWORD dxt_argb[4] = { 0xffff0000ul, 0xff00ff00ul,
                                       0xff0000fful, 0xfffffffful };
    struct v9x_nv34_3d_target target;
    struct v9x_nv34_3d_texture texture;
    struct v9x_nv34_3d_vertex corner[4];
    struct v9x_nv34_ffp_key key;
    DWORD control;
    DWORD texcoords;
    DWORD fog_word;
    DWORD bad[V9X_P3C_REGIONS];
    DWORD first_bad[V9X_P3C_REGIONS];
    DWORD first_value[V9X_P3C_REGIONS];
    DWORD setup_begin;
    DWORD setup_kick;
    DWORD draw_begin;
    DWORD draw_kick;
    DWORD draw_drain;
    DWORD idle_begin;
    DWORD level;
    DWORD side;
    DWORD x;
    DWORD y;
    DWORD i;
    char name[32];
    int pass = 1;

    v9x_text(section, "Bpp", bytes == 4ul ? "32" : "16");
    target.colour_offset = V9X_SCRATCH_VRAM + V9X_TARGET_AT;
    target.depth_offset = V9X_SCRATCH_VRAM + V9X_DEPTH_AT;
    target.pitch_bytes = V9X_PITCH;
    target.depth_pitch_bytes = 0ul;
    target.depth_bytes_per_pixel = 0ul;
    target.bytes_per_pixel = bytes;
    target.width = V9X_TARGET_W;
    target.height = V9X_TARGET_H;

    key.colour_op = V9X_NV34_FFP_TEXTURE;
    key.alpha_op = V9X_NV34_FFP_TEXTURE;
    key.specular = 0ul;
    key.fog = 0ul;
    key.fog_source = 0ul;
    key.stage1 = 0ul;
    if (v9x_nv34_ffp_build(&key, &v9x_fp, &fog_word, &texcoords) !=
        V9X_STATUS_OK) {
        v9x_text(section, "Result", "PROGRAM-BUILD-FAILED");
        return 0;
    }
    control = v9x_fp.control;

    v9x_reset_request();
    v9x_op(V9X_OP_SAVE, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_VRAM_PATTERN, 0ul, V9X_SCRATCH_DWORDS, V9X_PATTERN_SEED);
    for (i = 0ul; i < v9x_fp.count; ++i) {
        v9x_op(V9X_OP_VRAM_WRITE, V9X_PROGRAM_AT + i * 4ul, v9x_fp.words[i],
               0ul);
    }

    /* The mip texture: level 0 the Phase 3 texels, level 1 its own, levels
     * 2 and 3 grey; all swizzled. */
    side = 8ul;
    for (level = 0ul; level < 4ul; ++level) {
        DWORD base = V9X_P3C_MIP_AT +
                     v9x_nv34_3d_level_offset(V9X_NV34_3D_TEXFMT_A8R8G8B8,
                                              8ul, 8ul, level);

        for (y = 0ul; y < side; ++y) {
            for (x = 0ul; x < side; ++x) {
                DWORD value = level == 0ul ? v9x_texel(x, y) :
                              level == 1ul ? v9x_level1_texel(x, y) :
                                             0xff808080ul;

                v9x_op(V9X_OP_VRAM_WRITE,
                       base + 4ul * v9x_nv34_3d_swizzle_index(x, y, side,
                                                              side),
                       value, 0ul);
            }
        }
        side /= 2ul;
    }
    v9x_write_texture16(V9X_P3C_565_AT, v9x_texel_565);
    v9x_write_texture16(V9X_P3C_1555_AT, v9x_texel_1555);
    v9x_write_texture16(V9X_P3C_4444_AT, v9x_texel_4444);
    for (i = 0ul; i < 4ul; ++i) {
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3C_DXT1_AT + i * 8ul, dxt_colour[i],
               0ul);
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3C_DXT1_AT + i * 8ul + 4ul, 0ul, 0ul);
    }

    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT, V9X_NV34_3D_CLASS, 0ul);
    for (i = 1ul; i < 4ul; ++i) {
        v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT + i * 4ul, 0ul, 0ul);
    }
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA, V9X_NV34_3D_DMA_WORD0, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 4ul, V9X_VRAM_LIMIT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 8ul, V9X_NV34_3D_DMA_WORD2,
           0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 12ul,
           V9X_NV34_3D_DMA_WORD2, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8, V9X_NV34_3D_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 4ul,
           V9X_NV34_3D_CONTEXT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 8ul,
           V9X_NV34_3D_VRAM_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 12ul,
           V9X_NV34_3D_VRAM_CONTEXT, 0ul);

    v9x_batch(0, 0ul, &idle_begin);
    v9x_ctx_xfer(V9X_NV34_3D_CTX_XFER_LOAD);
    v9x_stream.count = 0ul;
    v9x_stream.overflow = 0ul;
    if (!v9x_append_opening(&v9x_stream) ||
        v9x_nv34_3d_build_init(&target, &v9x_stream) != V9X_STATUS_OK) {
        v9x_text(section, "Result", "SETUP-BUILD-FAILED");
        return 0;
    }
    v9x_nv34_3d_build_unbind(&v9x_stream);
    setup_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &setup_begin);

    v9x_stream.count = 0ul;
    v9x_nv34_3d_build_bind(&v9x_stream);
    v9x_nv34_3d_build_depth(&v9x_stream, 0ul, 0ul,
                            V9X_NV34_3D_DEPTH_ALWAYS);
    v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_AT, control,
                              texcoords, &v9x_stream);
    texture.width = 8ul;
    texture.height = 8ul;
    texture.pitch_bytes = 0ul;
    texture.filter = V9X_NV34_3D_FILTER_NEAREST;
    texture.levels = 1ul;

    /* C1: REPEAT, twice each way. */
    texture.offset = V9X_SCRATCH_VRAM + V9X_P3C_MIP_AT;
    texture.format = V9X_NV34_3D_TEXFMT_A8R8G8B8;
    texture.wrap = V9X_NV34_3D_WRAP_REPEAT;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    v9x_corners(corner, 16ul, 8ul, 32ul, 24ul, 0ul, 1ul, white, 2ul, 2ul);
    v9x_quad(corner);

    /* C2: four levels, drawn at half size. */
    texture.levels = 4ul;
    texture.filter = V9X_NV34_3D_FILTER_NEAREST_MIP_NEAREST;
    texture.wrap = V9X_NV34_3D_WRAP_CLAMP_EDGE;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    v9x_corners(corner, 40ul, 8ul, 44ul, 12ul, 0ul, 1ul, white, 1ul, 1ul);
    v9x_quad(corner);

    /* C3-C6. */
    texture.levels = 1ul;
    texture.filter = V9X_NV34_3D_FILTER_NEAREST;
    for (i = 0ul; i < 4ul; ++i) {
        static const DWORD formats[4] = {
            V9X_NV34_3D_TEXFMT_R5G6B5, V9X_NV34_3D_TEXFMT_A1R5G5B5,
            V9X_NV34_3D_TEXFMT_A4R4G4B4, V9X_NV34_3D_TEXFMT_DXT1
        };
        static const DWORD offsets[4] = {
            V9X_P3C_565_AT, V9X_P3C_1555_AT, V9X_P3C_4444_AT,
            V9X_P3C_DXT1_AT
        };

        texture.format = formats[i];
        texture.offset = V9X_SCRATCH_VRAM + offsets[i];
        v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
        v9x_corners(corner, 56ul + 16ul * i, 8ul, 64ul + 16ul * i, 16ul, 0ul,
                    1ul, white, 1ul, 1ul);
        v9x_quad(corner);
    }
    v9x_nv34_3d_build_texture_off(&v9x_stream, 0ul);
    v9x_nv34_3d_build_unbind(&v9x_stream);
    v9x_number(section, "DrawWords", v9x_stream.count);
    if (v9x_stream.overflow) {
        v9x_text(section, "Result", "DRAW-BUILD-FAILED");
        return 0;
    }
    draw_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &draw_begin);
    v9x_read_traps();
    draw_drain = v9x_drain();
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_TARGET_AT, V9X_TARGET_DWORDS, 0ul);
    v9x_read_traps();
    v9x_op(V9X_OP_RESTORE, 0ul, 0ul, 0ul);

    if (v9x_request_full()) {
        v9x_text(section, "Result", "OP-LIST-FULL");
        return 0;
    }
    if (!v9x_call(section)) {
        return 0;
    }
    v9x_record_op(section, "SetupKick", setup_kick);
    v9x_record_op(section, "DrawKick", draw_kick);
    if (v9x_record_drain(section, "Draw", draw_drain) != 0ul ||
        v9x_value(setup_kick) == V9X_TIMEOUT ||
        v9x_value(draw_kick) == V9X_TIMEOUT) {
        pass = 0;
    }
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }

    /* The model (ARGB) and each pixel's tolerance (care: 0 pattern, else
     * the tolerance + 1). */
    for (i = 0ul; i < V9X_TARGET_W * V9X_TARGET_H; ++i) {
        v9x_care[i] = 0;
    }
    for (y = 0ul; y < 16ul; ++y) {
        for (x = 0ul; x < 16ul; ++x) {
            DWORD at = (8ul + y) * V9X_TARGET_W + 16ul + x;

            v9x_model[at] = v9x_texel(x % 8ul, y % 8ul);
            v9x_care[at] = 3;
        }
    }
    for (y = 0ul; y < 4ul; ++y) {
        for (x = 0ul; x < 4ul; ++x) {
            DWORD at = (8ul + y) * V9X_TARGET_W + 40ul + x;

            v9x_model[at] = v9x_level1_texel(x, y);
            v9x_care[at] = 3;
        }
    }
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            DWORD at = (8ul + y) * V9X_TARGET_W;

            v9x_model[at + 56ul + x] =
                v9x_argb_of(V9X_NV34_3D_TEXFMT_R5G6B5, v9x_texel_565(x, y));
            v9x_model[at + 72ul + x] =
                v9x_argb_of(V9X_NV34_3D_TEXFMT_A1R5G5B5, v9x_texel_1555(x, y));
            v9x_model[at + 88ul + x] =
                v9x_argb_of(V9X_NV34_3D_TEXFMT_A4R4G4B4, v9x_texel_4444(x, y));
            v9x_model[at + 104ul + x] =
                dxt_argb[(y / 4ul) * 2ul + x / 4ul];
            v9x_care[at + 56ul + x] = 9;
            v9x_care[at + 72ul + x] = 9;
            v9x_care[at + 88ul + x] = 9;
            v9x_care[at + 104ul + x] = 3;
        }
    }

    for (i = 0ul; i < V9X_P3C_REGIONS; ++i) {
        bad[i] = 0ul;
        first_bad[i] = 0ul;
        first_value[i] = 0ul;
    }
    for (y = 0ul; y < V9X_TARGET_H; ++y) {
        for (x = 0ul; x < V9X_TARGET_W; ++x) {
            DWORD got = v9x_pixel(v9x_result.block, bytes, x, y);
            DWORD at = y * V9X_TARGET_W + x;
            DWORD region = 6ul;
            int wrong;

            if (x >= 16ul && x < 32ul) {
                region = 0ul;
            } else if (x >= 40ul && x < 44ul) {
                region = 1ul;
            } else if (x >= 56ul && x < 64ul) {
                region = 2ul;
            } else if (x >= 72ul && x < 80ul) {
                region = 3ul;
            } else if (x >= 88ul && x < 96ul) {
                region = 4ul;
            } else if (x >= 104ul && x < 112ul) {
                region = 5ul;
            }
            if (v9x_care[at] == 0) {
                wrong = got != v9x_pixel(v9x_pattern, bytes, x, y);
            } else {
                wrong = !v9x_near_tol(got, v9x_model[at], bytes,
                                      (long)v9x_care[at] - 1l);
            }
            if (wrong) {
                if (bad[region] == 0ul) {
                    first_bad[region] = (y << 16) | x;
                    first_value[region] = got;
                }
                ++bad[region];
            }
        }
    }
    for (i = 0ul; i < V9X_P3C_REGIONS; ++i) {
        lstrcpyA(name, names[i]);
        lstrcatA(name, "Bad");
        v9x_number(section, name, bad[i]);
        if (bad[i] != 0ul) {
            lstrcpyA(name, names[i]);
            lstrcatA(name, "FirstBadYX");
            v9x_key(section, name, first_bad[i]);
            lstrcpyA(name, names[i]);
            lstrcatA(name, "FirstBadValue");
            v9x_key(section, name, first_value[i]);
            pass = 0;
        }
    }
    {
        static const DWORD sx[6] = { 25ul, 41ul, 59ul, 75ul, 91ul, 109ul };
        static const char *const sn[6] = {
            "SampleC1", "SampleC2", "SampleC3", "SampleC4", "SampleC5",
            "SampleC6"
        };

        for (i = 0ul; i < 6ul; ++i) {
            v9x_key(section, sn[i],
                    v9x_pixel(v9x_result.block, bytes, sx[i], 9ul));
        }
    }
    v9x_text(section, "Result", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * /p3d: the rest of Phase 3 (docs\plans\nvidia-nv34-3d.md), 2026-12-07.
 *
 *   D3  8x8 DXT3, four blocks, explicit alpha F, 8, 4, 0 per block
 *   D5  8x8 DXT5, four blocks, interpolated alpha (index 0) FF, 88, 44, 0
 *       Both drawn with BLEND_TEXTURE_ALPHA over black diffuse, so the
 *       colour is alpha times the texel: the alpha shows in the pixel.
 *   ST  two stages: stage 0 the Phase 3 texels, stage 1 MODULATE by an
 *       8x8 texture on unit 1, texture coordinate set 1 (attribute 9)
 *   S   32 bpp only (Z24S8; Z16 has no stencil): clear depth to 1 and
 *       stencil to 0; green (64,8)-(96,24) with stencil ALWAYS, ref 1,
 *       REPLACE; red (80,8)-(112,24) with stencil EQUAL 1, KEEP. Expected:
 *       64-80 green, 80-96 red, 96-112 untouched; depth row 16 holds
 *       stencil 1 at x 64-96 and 0 elsewhere.
 */
#define V9X_P3D_DXT3_AT     0x00031400ul
#define V9X_P3D_DXT5_AT     0x00031500ul
#define V9X_P3D_T0_AT       0x00031600ul
#define V9X_P3D_T1_AT       0x00031700ul
#define V9X_P3D_PROGRAMS    3ul
#define V9X_P3D_REGIONS     7ul

static DWORD v9x_t1_texel(DWORD x, DWORD y)
{
    return 0xff000000ul | ((255ul - x * 32ul) << 16) | ((y * 32ul + 31ul)
           << 8) | 0x80ul;
}

/* a times each colour channel of argb, divided by 255, rounded. */
static DWORD v9x_scale_argb(DWORD argb, DWORD a)
{
    DWORD out = 0xff000000ul;
    DWORD c;

    for (c = 0ul; c < 3ul; ++c) {
        DWORD v = (argb >> (c * 8ul)) & 0xfful;

        out |= ((v * a + 127ul) / 255ul) << (c * 8ul);
    }
    return out;
}

static DWORD v9x_mul_argb(DWORD p, DWORD q)
{
    DWORD out = 0xff000000ul;
    DWORD c;

    for (c = 0ul; c < 3ul; ++c) {
        DWORD a = (p >> (c * 8ul)) & 0xfful;
        DWORD b = (q >> (c * 8ul)) & 0xfful;

        out |= ((a * b + 127ul) / 255ul) << (c * 8ul);
    }
    return out;
}

/* Raw 3D methods on subchannel 7, for sending state as Mesa does. */
static void v9x_p3d_word(unsigned long word)
{
    if (v9x_stream.count >= V9X_NV34_3D_STREAM_MAX) {
        v9x_stream.overflow = 1ul;
        return;
    }
    v9x_stream.words[v9x_stream.count++] = word;
}

static void v9x_p3d_method(unsigned long method, unsigned long count)
{
    v9x_p3d_word((count << 18) | 0x0000e000ul | method);
}

/* The builder's front-face stencil state; under /sback the same eight
 * words to the back face's registers (STENCIL_ENABLE(1), 0348h); under
 * /sall a REPLACE zpass is REPLACE on fail and zfail too. */
static void v9x_p3d_stencil(struct v9x_nv34_3d_stencil *stencil)
{
    if (v9x_sall_mode && stencil->zpass == V9X_NV34_3D_STENCIL_REPLACE) {
        stencil->fail = V9X_NV34_3D_STENCIL_REPLACE;
        stencil->zfail = V9X_NV34_3D_STENCIL_REPLACE;
    } else {
        stencil->fail = V9X_NV34_3D_STENCIL_KEEP;
        stencil->zfail = V9X_NV34_3D_STENCIL_KEEP;
    }
    v9x_nv34_3d_build_stencil(&v9x_stream, stencil);
    if (v9x_sback_mode) {
        v9x_p3d_method(0x0348ul, 8ul);
        v9x_p3d_word(stencil->enable ? 1ul : 0ul);
        v9x_p3d_word(stencil->write_mask & 0xfful);
        v9x_p3d_word(stencil->func);
        v9x_p3d_word(stencil->ref & 0xfful);
        v9x_p3d_word(stencil->read_mask & 0xfful);
        v9x_p3d_word(stencil->fail);
        v9x_p3d_word(stencil->zfail);
        v9x_p3d_word(stencil->zpass);
    }
}

static int v9x_run_p3d(const char *section, DWORD bytes)
{
    static const DWORD black[4] = { 0ul, 0ul, 0ul, V9X_FLOAT_ONE };
    static const DWORD green[4] = { 0ul, V9X_FLOAT_ONE, 0ul, V9X_FLOAT_ONE };
    static const DWORD red[4] = { V9X_FLOAT_ONE, 0ul, 0ul, V9X_FLOAT_ONE };
    static const DWORD dxt_colour[4] = { 0xf800ul, 0x07e0ul, 0x001ful,
                                         0xfffful };
    static const DWORD dxt_argb[4] = { 0xffff0000ul, 0xff00ff00ul,
                                       0xff0000fful, 0xfffffffful };
    static const DWORD dxt3_nibble[4] = { 0xful, 0x8ul, 0x4ul, 0x0ul };
    static const DWORD dxt5_alpha[4] = { 0xfful, 0x88ul, 0x44ul, 0x00ul };
    static const char *const names[V9X_P3D_REGIONS] = {
        "D3", "D5", "ST", "S", "S2", "S3", "Outside"
    };
    struct v9x_nv34_3d_target target;
    struct v9x_nv34_3d_texture texture;
    struct v9x_nv34_3d_vertex corner[4];
    struct v9x_nv34_3d_stencil stencil;
    struct v9x_nv34_ffp_key key;
    DWORD control[V9X_P3D_PROGRAMS];
    DWORD texcoords[V9X_P3D_PROGRAMS];
    DWORD fog_word;
    DWORD bad[V9X_P3D_REGIONS];
    DWORD first_bad[V9X_P3D_REGIONS];
    DWORD first_value[V9X_P3D_REGIONS];
    DWORD setup_begin;
    DWORD setup_kick;
    DWORD draw_begin;
    DWORD draw_kick;
    DWORD draw_drain;
    DWORD idle_begin;
    DWORD x;
    DWORD y;
    DWORD i;
    DWORD k;
    int stencil_run = bytes == 4ul;
    char name[32];
    int pass = 1;

    v9x_text(section, "Bpp", bytes == 4ul ? "32" : "16");
    target.colour_offset = V9X_SCRATCH_VRAM + V9X_TARGET_AT;
    target.depth_offset = V9X_SCRATCH_VRAM + V9X_DEPTH_AT;
    target.pitch_bytes = V9X_PITCH;
    target.depth_pitch_bytes = 0ul;
    target.depth_bytes_per_pixel = 0ul;
    target.bytes_per_pixel = bytes;
    target.width = V9X_TARGET_W;
    target.height = V9X_TARGET_H;

    v9x_reset_request();
    v9x_op(V9X_OP_SAVE, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_VRAM_PATTERN, 0ul, V9X_SCRATCH_DWORDS, V9X_PATTERN_SEED);

    /* Programs: 0 alpha times texel (DXT), 1 two stages, 2 diffuse. */
    for (k = 0ul; k < V9X_P3D_PROGRAMS; ++k) {
        for (i = 0ul; i < sizeof(key) / sizeof(unsigned long); ++i) {
            ((unsigned long *)&key)[i] = 0ul;
        }
        if (k == 0ul) {
            key.colour_op = V9X_NV34_FFP_BLEND_TEXTURE_ALPHA;
            key.alpha_op = V9X_NV34_FFP_TEXTURE;
        } else if (k == 1ul) {
            key.colour_op = V9X_NV34_FFP_TEXTURE;
            key.alpha_op = V9X_NV34_FFP_TEXTURE;
            key.stage1 = 1ul;
            key.stage1_colour_op = V9X_NV34_FFP_MODULATE;
            key.stage1_alpha_op = V9X_NV34_FFP_DIFFUSE;
        }
        if (v9x_nv34_ffp_build(&key, &v9x_fp, &fog_word, &texcoords[k]) !=
                V9X_STATUS_OK ||
            v9x_fp.count * 4ul > V9X_P3B_PROGRAM_STEP) {
            v9x_text(section, "Result", "PROGRAM-BUILD-FAILED");
            return 0;
        }
        control[k] = v9x_fp.control;
        for (i = 0ul; i < v9x_fp.count; ++i) {
            v9x_op(V9X_OP_VRAM_WRITE,
                   V9X_PROGRAM_AT + k * V9X_P3B_PROGRAM_STEP + i * 4ul,
                   v9x_fp.words[i], 0ul);
        }
    }
    v9x_key(section, "TwoStageTexcoords", texcoords[1]);

    /* Textures: DXT3 and DXT5 blocks in raster order, 16 bytes each;
     * the two stage textures, swizzled. */
    for (i = 0ul; i < 4ul; ++i) {
        DWORD n = dxt3_nibble[i] * 0x11111111ul;

        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_DXT3_AT + i * 16ul, n, 0ul);
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_DXT3_AT + i * 16ul + 4ul, n, 0ul);
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_DXT3_AT + i * 16ul + 8ul,
               dxt_colour[i], 0ul);
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_DXT3_AT + i * 16ul + 12ul, 0ul,
               0ul);
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_DXT5_AT + i * 16ul, dxt5_alpha[i],
               0ul);
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_DXT5_AT + i * 16ul + 4ul, 0ul,
               0ul);
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_DXT5_AT + i * 16ul + 8ul,
               dxt_colour[i], 0ul);
        v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_DXT5_AT + i * 16ul + 12ul, 0ul,
               0ul);
    }
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            DWORD at = 4ul * v9x_nv34_3d_swizzle_index(x, y, 8ul, 8ul);

            v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_T0_AT + at, v9x_texel(x, y),
                   0ul);
            v9x_op(V9X_OP_VRAM_WRITE, V9X_P3D_T1_AT + at,
                   v9x_t1_texel(x, y), 0ul);
        }
    }

    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT, V9X_NV34_3D_CLASS, 0ul);
    for (i = 1ul; i < 4ul; ++i) {
        v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_OBJECT + i * 4ul, 0ul, 0ul);
    }
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA, V9X_NV34_3D_DMA_WORD0, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 4ul, V9X_VRAM_LIMIT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 8ul, V9X_NV34_3D_DMA_WORD2,
           0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_DMA + 12ul,
           V9X_NV34_3D_DMA_WORD2, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8, V9X_NV34_3D_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 4ul,
           V9X_NV34_3D_CONTEXT, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 8ul,
           V9X_NV34_3D_VRAM_HANDLE, 0ul);
    v9x_op(V9X_OP_PRAMIN_WRITE, V9X_PRAMIN_SLOT8 + 12ul,
           V9X_NV34_3D_VRAM_CONTEXT, 0ul);

    v9x_batch(0, 0ul, &idle_begin);
    v9x_ctx_xfer(V9X_NV34_3D_CTX_XFER_LOAD);
    /* /kernel: nv30_gr_init's PGRAPH values for this run, after the
     * context load (which may carry some of them), put back at the end
     * (p3d-4: no stencil op wrote with xf86-video-nv's). */
    if (v9x_kernel_mode) {
        for (i = 0ul; i < V9X_KERNEL_REG_COUNT; ++i) {
            v9x_write(v9x_kernel_regs[i].offset, v9x_kernel_regs[i].kernel);
        }
        for (i = 0ul; i < V9X_KERNEL_RDI_COUNT; ++i) {
            v9x_rdi_write(v9x_kernel_rdi[i].offset, v9x_kernel_rdi[i].kernel);
        }
    }
    v9x_stream.count = 0ul;
    v9x_stream.overflow = 0ul;
    if (!v9x_append_opening(&v9x_stream) ||
        v9x_nv34_3d_build_init(&target, &v9x_stream) != V9X_STATUS_OK) {
        v9x_text(section, "Result", "SETUP-BUILD-FAILED");
        return 0;
    }
    v9x_nv34_3d_build_unbind(&v9x_stream);
    setup_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &setup_begin);

    v9x_stream.count = 0ul;
    v9x_nv34_3d_build_bind(&v9x_stream);
    v9x_nv34_3d_build_depth(&v9x_stream, 0ul, 0ul,
                            V9X_NV34_3D_DEPTH_ALWAYS);
    texture.width = 8ul;
    texture.height = 8ul;
    texture.pitch_bytes = 0ul;
    texture.filter = V9X_NV34_3D_FILTER_NEAREST;
    texture.levels = 1ul;
    texture.wrap = V9X_NV34_3D_WRAP_CLAMP_EDGE;

    /* D3 and D5. */
    v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_AT, control[0],
                              texcoords[0], &v9x_stream);
    texture.format = V9X_NV34_3D_TEXFMT_DXT3;
    texture.offset = V9X_SCRATCH_VRAM + V9X_P3D_DXT3_AT;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    v9x_corners(corner, 16ul, 8ul, 24ul, 16ul, 0ul, 1ul, black, 1ul, 1ul);
    v9x_quad(corner);
    texture.format = V9X_NV34_3D_TEXFMT_DXT5;
    texture.offset = V9X_SCRATCH_VRAM + V9X_P3D_DXT5_AT;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    v9x_corners(corner, 32ul, 8ul, 40ul, 16ul, 0ul, 1ul, black, 1ul, 1ul);
    v9x_quad(corner);

    /* ST: unit 0 and unit 1, coordinates for both sets. */
    v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_AT +
                              V9X_P3B_PROGRAM_STEP, control[1],
                              texcoords[1], &v9x_stream);
    texture.format = V9X_NV34_3D_TEXFMT_A8R8G8B8;
    texture.offset = V9X_SCRATCH_VRAM + V9X_P3D_T0_AT;
    v9x_nv34_3d_build_texture(&v9x_stream, 0ul, &texture);
    texture.offset = V9X_SCRATCH_VRAM + V9X_P3D_T1_AT;
    v9x_nv34_3d_build_texture(&v9x_stream, 1ul, &texture);
    v9x_corners(corner, 48ul, 8ul, 56ul, 16ul, 0ul, 1ul, black, 1ul, 1ul);
    for (i = 0ul; i < 4ul; ++i) {
        corner[i].has_extra = 1ul;
        corner[i].extra_attr = V9X_NV34_FFP_TEX1_ATTR;
        for (k = 0ul; k < 4ul; ++k) {
            corner[i].extra[k] = corner[i].tex[k];
        }
    }
    v9x_quad(corner);
    v9x_nv34_3d_build_texture_off(&v9x_stream, 1ul);
    v9x_nv34_3d_build_texture_off(&v9x_stream, 0ul);

    /* S. */
    if (stencil_run) {
        if (v9x_s3b0_mode) {
            /* Mesa nv30_screen.c, pre-NV40 classes: SUBC_3D(0x03b0). */
            v9x_p3d_method(0x03b0ul, 1ul);
            v9x_p3d_word(0x00100000ul);
        }
        v9x_nv34_3d_build_program(V9X_SCRATCH_VRAM + V9X_PROGRAM_AT +
                                  2ul * V9X_P3B_PROGRAM_STEP, control[2],
                                  texcoords[2], &v9x_stream);
        stencil.enable = 0ul;
        stencil.write_mask = 0xfful;
        stencil.func = V9X_NV34_3D_DEPTH_ALWAYS;
        stencil.ref = 0ul;
        stencil.read_mask = 0xfful;
        stencil.fail = V9X_NV34_3D_STENCIL_KEEP;
        stencil.zfail = V9X_NV34_3D_STENCIL_KEEP;
        stencil.zpass = V9X_NV34_3D_STENCIL_KEEP;
        v9x_p3d_stencil(&stencil);
        v9x_nv34_3d_build_clear(&v9x_stream, V9X_NV34_3D_CLEAR_DEPTH |
                                V9X_NV34_3D_CLEAR_STENCIL, 0xffffff00ul,
                                0ul);
        /*
         * Three times, depth test and write on (func ALWAYS, z 0), so
         * every draw writes the zeta word, after a clear to stencil 55h
         * (p3d-3 found REPLACE ref 1, REPLACE ref FFh and INCR all
         * leaving 0 after a clear to 0):
         *   S   x 64: KEEP - does a depth write keep the stencil byte?
         *   S2  x 128: REPLACE ref 1, sent as Mesa sends it (ENABLE,
         *       MASK, FUNC; REF alone; FUNC_MASK and the three ops)
         *   S3  x 192: REPLACE ref 1, as the builder sends it (one
         *       method of eight words)
         * The second draw of each tests EQUAL 1.
         */
        v9x_nv34_3d_build_clear(&v9x_stream, V9X_NV34_3D_CLEAR_DEPTH |
                                V9X_NV34_3D_CLEAR_STENCIL, 0xffffff55ul,
                                0ul);
        for (k = 0ul; k < 3ul; ++k) {
            DWORD l = 64ul + 64ul * k;

            v9x_nv34_3d_build_depth(&v9x_stream, 1ul, 1ul,
                                    V9X_NV34_3D_DEPTH_ALWAYS);
            stencil.enable = 1ul;
            stencil.ref = 1ul;
            stencil.func = V9X_NV34_3D_DEPTH_ALWAYS;
            stencil.zpass = k == 0ul ? V9X_NV34_3D_STENCIL_KEEP
                                     : V9X_NV34_3D_STENCIL_REPLACE;
            if (k == 1ul) {
                /* Mesa nv30_state.c and nv30_state_validate.c. */
                v9x_p3d_method(0x0328ul, 3ul);
                v9x_p3d_word(1ul);
                v9x_p3d_word(0xfful);
                v9x_p3d_word(V9X_NV34_3D_DEPTH_ALWAYS);
                v9x_p3d_method(0x0334ul, 1ul);
                v9x_p3d_word(1ul);
                v9x_p3d_method(0x0338ul, 4ul);
                v9x_p3d_word(0xfful);
                v9x_p3d_word(V9X_NV34_3D_STENCIL_KEEP);
                v9x_p3d_word(V9X_NV34_3D_STENCIL_KEEP);
                v9x_p3d_word(V9X_NV34_3D_STENCIL_REPLACE);
            } else {
                v9x_p3d_stencil(&stencil);
            }
            v9x_corners(corner, l, 8ul, l + 32ul, 24ul, 0ul, 1ul, green,
                        0ul, 0ul);
            v9x_quad(corner);
            stencil.func = V9X_NV34_3D_FUNC_EQUAL;
            stencil.ref = 1ul;
            stencil.zpass = V9X_NV34_3D_STENCIL_KEEP;
            v9x_p3d_stencil(&stencil);
            v9x_corners(corner, l + 16ul, 8ul, l + 48ul, 24ul, 0ul, 1ul,
                        red, 0ul, 0ul);
            v9x_quad(corner);
            stencil.enable = 0ul;
            v9x_p3d_stencil(&stencil);
        }
        v9x_nv34_3d_build_depth(&v9x_stream, 0ul, 0ul,
                                V9X_NV34_3D_DEPTH_ALWAYS);
    }
    v9x_nv34_3d_build_unbind(&v9x_stream);
    v9x_number(section, "DrawWords", v9x_stream.count);
    if (v9x_stream.overflow) {
        v9x_text(section, "Result", "DRAW-BUILD-FAILED");
        return 0;
    }
    draw_kick = v9x_batch(v9x_stream.words, v9x_stream.count, &draw_begin);
    v9x_read_traps();
    draw_drain = v9x_drain();
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_TARGET_AT, V9X_TARGET_DWORDS, 0ul);
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_DEPTH_AT + V9X_DEPTH_ROW * V9X_PITCH,
           V9X_PITCH / 4ul, 0ul);
    v9x_read_traps();
    if (v9x_kernel_mode) {
        v9x_op(V9X_OP_WAIT_MMIO, V9X_PGRAPH_STATUS, 0xfffffffful, 0ul);
        for (i = 0ul; i < V9X_KERNEL_REG_COUNT; ++i) {
            v9x_write(v9x_kernel_regs[i].offset, v9x_saved_regs[i]);
        }
        for (i = 0ul; i < V9X_KERNEL_RDI_COUNT; ++i) {
            v9x_rdi_write(v9x_kernel_rdi[i].offset, v9x_saved_rdi[i]);
        }
    }
    v9x_op(V9X_OP_RESTORE, 0ul, 0ul, 0ul);

    if (v9x_request_full()) {
        v9x_text(section, "Result", "OP-LIST-FULL");
        return 0;
    }
    if (!v9x_call(section)) {
        return 0;
    }
    v9x_text(section, "PgraphValues", v9x_kernel_mode ? "kernel" :
                                      "xf86-video-nv");
    v9x_record_op(section, "SetupKick", setup_kick);
    v9x_record_op(section, "DrawKick", draw_kick);
    if (v9x_record_drain(section, "Draw", draw_drain) != 0ul ||
        v9x_value(setup_kick) == V9X_TIMEOUT ||
        v9x_value(draw_kick) == V9X_TIMEOUT) {
        pass = 0;
    }
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }

    /* The model: care 0 pattern, else tolerance + 1. */
    for (i = 0ul; i < V9X_TARGET_W * V9X_TARGET_H; ++i) {
        v9x_care[i] = 0;
    }
    for (y = 0ul; y < 8ul; ++y) {
        for (x = 0ul; x < 8ul; ++x) {
            DWORD block = (y / 4ul) * 2ul + x / 4ul;
            DWORD row = (8ul + y) * V9X_TARGET_W;

            v9x_model[row + 16ul + x] =
                v9x_scale_argb(dxt_argb[block], dxt3_nibble[block] * 17ul);
            v9x_model[row + 32ul + x] =
                v9x_scale_argb(dxt_argb[block], dxt5_alpha[block]);
            v9x_model[row + 48ul + x] =
                v9x_mul_argb(v9x_texel(x, y), v9x_t1_texel(x, y));
            v9x_care[row + 16ul + x] = 5;
            v9x_care[row + 32ul + x] = 5;
            v9x_care[row + 48ul + x] = 4;
        }
    }
    if (stencil_run) {
        /* S keeps 55h, so its red draw fails EQUAL 1 everywhere. */
        v9x_model_rect(64ul, 8ul, 96ul, 24ul, 0xff00ff00ul, 1);
        v9x_model_rect(128ul, 8ul, 144ul, 24ul, 0xff00ff00ul, 1);
        v9x_model_rect(144ul, 8ul, 160ul, 24ul, 0xffff0000ul, 1);
        v9x_model_rect(192ul, 8ul, 208ul, 24ul, 0xff00ff00ul, 1);
        v9x_model_rect(208ul, 8ul, 224ul, 24ul, 0xffff0000ul, 1);
    }

    for (i = 0ul; i < V9X_P3D_REGIONS; ++i) {
        bad[i] = 0ul;
        first_bad[i] = 0ul;
        first_value[i] = 0ul;
    }
    for (y = 0ul; y < V9X_TARGET_H; ++y) {
        for (x = 0ul; x < V9X_TARGET_W; ++x) {
            DWORD got = v9x_pixel(v9x_result.block, bytes, x, y);
            DWORD at = y * V9X_TARGET_W + x;
            DWORD region = 6ul;
            int wrong;

            if (x >= 16ul && x < 24ul) {
                region = 0ul;
            } else if (x >= 32ul && x < 40ul) {
                region = 1ul;
            } else if (x >= 48ul && x < 56ul) {
                region = 2ul;
            } else if (x >= 64ul && x < 112ul) {
                region = 3ul;
            } else if (x >= 128ul && x < 176ul) {
                region = 4ul;
            } else if (x >= 192ul && x < 240ul) {
                region = 5ul;
            }
            if (v9x_care[at] == 0) {
                wrong = got != v9x_pixel(v9x_pattern, bytes, x, y);
            } else {
                wrong = !v9x_near_tol(got, v9x_model[at], bytes,
                                      (long)v9x_care[at] - 1l);
            }
            if (wrong) {
                if (bad[region] == 0ul) {
                    first_bad[region] = (y << 16) | x;
                    first_value[region] = got;
                }
                ++bad[region];
            }
        }
    }
    for (i = 0ul; i < V9X_P3D_REGIONS; ++i) {
        lstrcpyA(name, names[i]);
        lstrcatA(name, "Bad");
        v9x_number(section, name, bad[i]);
        if (bad[i] != 0ul) {
            lstrcpyA(name, names[i]);
            lstrcatA(name, "FirstBadYX");
            v9x_key(section, name, first_bad[i]);
            lstrcpyA(name, names[i]);
            lstrcatA(name, "FirstBadValue");
            v9x_key(section, name, first_value[i]);
            pass = 0;
        }
    }
    {
        static const DWORD sx[5] = { 17ul, 33ul, 21ul, 37ul, 52ul };
        static const DWORD sy[5] = { 9ul, 9ul, 13ul, 13ul, 11ul };
        static const char *const sn[5] = {
            "SampleD3B0", "SampleD5B0", "SampleD3B3", "SampleD5B3",
            "SampleST"
        };

        for (i = 0ul; i < 5ul; ++i) {
            v9x_key(section, sn[i],
                    v9x_pixel(v9x_result.block, bytes, sx[i], sy[i]));
        }
    }

    /* The depth row: Z in the top 24 bits, stencil in the low byte. */
    if (stencil_run) {
        const DWORD *row = &v9x_result.block[V9X_TARGET_DWORDS];
        DWORD stencil_bad[3] = { 0ul, 0ul, 0ul };
        DWORD depth_bad = 0ul;
        static const DWORD at[6] = { 70ul, 90ul, 130ul, 150ul, 200ul,
                                     215ul };
        static const char *const at_name[6] = {
            "DepthRowAt70", "DepthRowAt90", "DepthRowAt130",
            "DepthRowAt150", "DepthRowAt200", "DepthRowAt215"
        };

        /* Stencil 55h kept at 64-96 (S), 1 at 128-160 (S2) and 192-224
         * (S3), 55h from the clear elsewhere; Z 0 wherever something
         * drew (z 0), FFFFFFh elsewhere. */
        for (x = 0ul; x < V9X_TARGET_W; ++x) {
            DWORD v = x < 128ul ? 0ul : x < 192ul ? 1ul : 2ul;
            DWORD drawn = (x >= 64ul && x < 96ul) ||
                          (x >= 128ul && x < 160ul) ||
                          (x >= 192ul && x < 224ul);
            DWORD want = !drawn || v == 0ul ? 0x55ul : 1ul;

            if ((row[x] & 0xfful) != want) {
                ++stencil_bad[v];
            }
            if ((row[x] >> 8) != (drawn ? 0ul : 0x00fffffful)) {
                ++depth_bad;
            }
        }
        for (i = 0ul; i < 6ul; ++i) {
            v9x_key(section, at_name[i], row[at[i]]);
        }
        v9x_number(section, "StencilBadS", stencil_bad[0]);
        v9x_number(section, "StencilBadS2", stencil_bad[1]);
        v9x_number(section, "StencilBadS3", stencil_bad[2]);
        v9x_number(section, "DepthBad", depth_bad);
        if (stencil_bad[0] != 0ul || stencil_bad[1] != 0ul ||
            stencil_bad[2] != 0ul || depth_bad != 0ul) {
            pass = 0;
        }
    }
    v9x_text(section, "Result", pass ? "PASS" : "FAIL");
    return pass;
}

/*
 * /expand: GDI text's monochrome expansion through the GDI rectangle
 * (nv34_2d.c v9x_nv34_build_expand), 2026-12-07. The driver's first text
 * call with it stalled the engine at boot (M-28DFMK boot 29: one idle
 * timeout, the arm poisoned). Each variant is its own batch, its traps
 * read and drained before the next:
 *
 *   X1  xf86-video-nv's sequence exactly: no MONOCHROME_FORMAT, opaque
 *   X2  with MONOCHROME_FORMAT 1 (CGA6), opaque - the driver's
 *   X3  CGA6, transparent
 *   X4  CGA6, opaque, clipped 3 pixels in from the left and one row down
 *   X5  the driver's failing shape: one dword a row, 13 rows, CGA6
 *
 * Then MONOCHROME_FORMAT goes back to 2 (LE), the object's own value.
 * Each region is compared against both bit orders (bit 7 leftmost, bit 0
 * leftmost), so the result also says which one the engine read.
 */
#define V9X_EXPAND_VARIANTS 5ul
#define V9X_EXPAND_ROWS     8ul

static DWORD v9x_expand_row(DWORD variant, DWORD row)
{
    if (variant == 4ul) {
        return 0x000000c1ul ^ (row << 3);
    }
    return (0x80ul >> row) | ((row & 1ul) != 0ul ? 0ul : 0x0000ff00ul) |
           0x000f0000ul | 0x33000000ul;
}

/* The expected value at (x, y) of a region, or 0xffffffff where the
 * pattern must remain. msb: bit 7 of each byte leftmost. */
static DWORD v9x_expand_model(DWORD variant, DWORD x, DWORD y, int msb,
                              DWORD fg, DWORD bg)
{
    DWORD word = v9x_expand_row(variant, y);
    DWORD byte = (word >> ((x >> 3) * 8ul)) & 0xfful;
    DWORD bit = msb ? (byte >> (7ul - (x & 7ul))) & 1ul
                    : (byte >> (x & 7ul)) & 1ul;

    if (bit != 0ul) {
        return fg;
    }
    return variant == 2ul ? 0xfffffffful : bg;
}

static DWORD v9x_pixel_any(const DWORD *dwords, DWORD bytes, DWORD x,
                           DWORD y)
{
    DWORD byte = y * V9X_PITCH + x * bytes;

    if (bytes == 1ul) {
        return (dwords[byte / 4ul] >> ((byte & 3ul) * 8ul)) & 0xfful;
    }
    return v9x_pixel(dwords, bytes, x, y);
}

static int v9x_run_expand(const char *section, DWORD bytes)
{
    static const char *const names[V9X_EXPAND_VARIANTS] = {
        "X1", "X2", "X3", "X4", "X5"
    };
    struct v9x_nv34_expand expand;
    struct v9x_nv34_op op;
    unsigned long words[64];
    DWORD fg = bytes == 1ul ? 0xc3ul : bytes == 2ul ? 0xf800ul
                                                     : 0x00ff0000ul;
    DWORD bg = bytes == 1ul ? 0x3cul : bytes == 2ul ? 0x001ful
                                                     : 0x000000fful;
    DWORD kick[V9X_EXPAND_VARIANTS];
    DWORD drain[V9X_EXPAND_VARIANTS];
    DWORD restore_kick;
    DWORD begin;
    DWORD v;
    DWORD i;
    DWORD x;
    DWORD y;
    char key[32];
    int pass = 1;

    v9x_text(section, "Bpp", bytes == 4ul ? "32" : bytes == 2ul ? "16" : "8");
    v9x_reset_request();
    v9x_op(V9X_OP_SAVE, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_VRAM_PATTERN, 0ul, V9X_SCRATCH_DWORDS, V9X_PATTERN_SEED);

    for (v = 0ul; v < V9X_EXPAND_VARIANTS; ++v) {
        DWORD rows = v == 4ul ? 13ul : V9X_EXPAND_ROWS;
        unsigned long count = 0ul;

        expand.limit_bytes = V9X_SCRATCH_VRAM + V9X_PITCH * V9X_TARGET_H;
        expand.offset = V9X_SCRATCH_VRAM + V9X_TARGET_AT;
        expand.pitch_bytes = V9X_PITCH;
        expand.bytes_per_pixel = bytes;
        expand.left = 8ul + 48ul * v;
        expand.top = 4ul;
        expand.row_dwords = 1ul;
        expand.height = rows;
        expand.clip_left = expand.left + (v == 3ul ? 3ul : 0ul);
        expand.clip_top = expand.top + (v == 3ul ? 1ul : 0ul);
        expand.clip_right = expand.left + 32ul;
        expand.clip_bottom = expand.top + rows;
        expand.transparent = v == 2ul ? 1ul : 0ul;
        expand.foreground = fg;
        expand.background = bg;
        if (v9x_nv34_build_expand(&expand, &op) != V9X_STATUS_OK) {
            v9x_text(section, "Result", "EXPAND-BUILD-FAILED");
            return 0;
        }
        /* Words 7 and 8 are MONOCHROME_FORMAT; X1 leaves them out. */
        for (i = 0ul; i < op.count; ++i) {
            if (v == 0ul && (i == 7ul || i == 8ul)) {
                continue;
            }
            words[count++] = op.words[i];
        }
        words[count++] = v9x_nv34_expand_data(expand.transparent, rows);
        for (y = 0ul; y < rows; ++y) {
            words[count++] = v9x_expand_row(v, y);
        }
        words[count++] = V9X_NV34_EXPAND_TAIL_0;
        words[count++] = V9X_NV34_EXPAND_TAIL_1;
        kick[v] = v9x_batch(words, count, &begin);
        v9x_read_traps();
        drain[v] = v9x_drain();
    }
    words[0] = v9x_nv34_header(0x0000c304ul, 1ul);
    words[1] = 2ul;
    restore_kick = v9x_batch(words, 2ul, &begin);
    v9x_op(V9X_OP_VRAM_BLOCK, V9X_TARGET_AT, V9X_TARGET_DWORDS, 0ul);
    v9x_read_traps();
    v9x_op(V9X_OP_RESTORE, 0ul, 0ul, 0ul);

    if (v9x_request_full()) {
        v9x_text(section, "Result", "OP-LIST-FULL");
        return 0;
    }
    if (!v9x_call(section)) {
        return 0;
    }
    for (v = 0ul; v < V9X_EXPAND_VARIANTS; ++v) {
        lstrcpyA(key, names[v]);
        lstrcatA(key, "Kick");
        v9x_record_op(section, key, kick[v]);
        if (v9x_record_drain(section, names[v], drain[v]) != 0ul ||
            v9x_value(kick[v]) == V9X_TIMEOUT) {
            pass = 0;
        }
    }
    v9x_record_op(section, "RestoreKick", restore_kick);
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "INCOMPLETE");
        return 0;
    }

    /* Per region: bad pixels under each bit order; outside every region
     * the pattern must remain. */
    {
        DWORD bad_msb[V9X_EXPAND_VARIANTS];
        DWORD bad_lsb[V9X_EXPAND_VARIANTS];
        DWORD outside = 0ul;

        for (v = 0ul; v < V9X_EXPAND_VARIANTS; ++v) {
            bad_msb[v] = 0ul;
            bad_lsb[v] = 0ul;
        }
        for (y = 0ul; y < V9X_TARGET_H; ++y) {
            for (x = 0ul; x < V9X_PITCH / bytes; ++x) {
                DWORD got = v9x_pixel_any(v9x_result.block, bytes, x, y);
                DWORD was = v9x_pixel_any(v9x_pattern, bytes, x, y);
                DWORD region = V9X_EXPAND_VARIANTS;

                for (v = 0ul; v < V9X_EXPAND_VARIANTS; ++v) {
                    DWORD l = 8ul + 48ul * v + (v == 3ul ? 3ul : 0ul);
                    DWORD t = 4ul + (v == 3ul ? 1ul : 0ul);
                    DWORD r = 8ul + 48ul * v + 32ul;
                    DWORD b = 4ul + (v == 4ul ? 13ul : V9X_EXPAND_ROWS);

                    if (x >= l && x < r && y >= t && y < b) {
                        region = v;
                    }
                }
                if (region == V9X_EXPAND_VARIANTS) {
                    if (got != was) {
                        ++outside;
                    }
                    continue;
                }
                {
                    DWORD bx = x - (8ul + 48ul * region);
                    DWORD by = y - 4ul;
                    DWORD m = v9x_expand_model(region, bx, by, 1, fg, bg);
                    DWORD l = v9x_expand_model(region, bx, by, 0, fg, bg);

                    if (got != (m == 0xfffffffful ? was : m)) {
                        ++bad_msb[region];
                    }
                    if (got != (l == 0xfffffffful ? was : l)) {
                        ++bad_lsb[region];
                    }
                }
            }
        }
        for (v = 0ul; v < V9X_EXPAND_VARIANTS; ++v) {
            lstrcpyA(key, names[v]);
            lstrcatA(key, "BadMsbFirst");
            v9x_number(section, key, bad_msb[v]);
            lstrcpyA(key, names[v]);
            lstrcatA(key, "BadLsbFirst");
            v9x_number(section, key, bad_lsb[v]);
            lstrcpyA(key, names[v]);
            lstrcatA(key, "Sample");
            v9x_key(section, key,
                    v9x_pixel_any(v9x_result.block, bytes,
                                  8ul + 48ul * v + 3ul, 5ul));
        }
        v9x_number(section, "OutsideBad", outside);
        if (outside != 0ul || bad_msb[1] != 0ul || bad_msb[2] != 0ul ||
            bad_msb[3] != 0ul || bad_msb[4] != 0ul) {
            pass = 0;
        }
    }
    v9x_text(section, "Result", pass ? "PASS" : "FAIL");
    return pass;
}

static void v9x_finish(const char *result, UINT code)
{
    v9x_text("Report", "Result", result);
    WritePrivateProfileStringA(0, 0, 0, V9X_N343D_PATH);
    ExitProcess(code);
}

void __stdcall V9xNv343dEntry(void)
{
    int draw = v9x_switch_given("/tri");
    int pass;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_N343D_PATH);
    v9x_text("Report", "Tool", "V9XN343D");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "nv34-3d-engine-on-the-live-channel");
    v9x_text("Report", "Mode", draw ? "tri" : "setup");
    v9x_kernel_mode = v9x_switch_given("/kernel");
    v9x_s3b0_mode = v9x_switch_given("/s3b0");
    v9x_sback_mode = v9x_switch_given("/sback");
    v9x_sall_mode = v9x_switch_given("/sall");
    v9x_number("Report", "StencilS3b0", (DWORD)v9x_s3b0_mode);
    v9x_number("Report", "StencilSback", (DWORD)v9x_sback_mode);
    v9x_number("Report", "StencilSall", (DWORD)v9x_sall_mode);
    v9x_text("Report", "PgraphValues", v9x_kernel_mode ? "kernel" :
                                       "xf86-video-nv");
    v9x_build_pattern();

    if (v9x_switch_given("/recover")) {
        v9x_text("Report", "Mode", "recover");
        v9x_finish(v9x_recover() ? "IDLE" : "STILL-HELD",
                   v9x_request_full() ? 4u : 0u);
    }
    if (!v9x_preflight()) {
        v9x_finish("REFUSED", 3u);
    }
    if (v9x_switch_given("/expand")) {
        v9x_text("Report", "Mode", "expand");
        v9x_drain_rounds = 4ul;
        pass = v9x_run_expand("ExpandRun8", 1ul);
        if (!v9x_preflight()) {
            v9x_finish("REFUSED", 3u);
        }
        pass = v9x_run_expand("ExpandRun16", 2ul) && pass;
        if (!v9x_preflight()) {
            v9x_finish("REFUSED", 3u);
        }
        pass = v9x_run_expand("ExpandRun32", 4ul) && pass;
        v9x_finish(pass ? "PASS" : "FAIL", pass ? 0u : 2u);
    }
    if (v9x_switch_given("/ctxsave")) {
        v9x_text("Report", "Mode", "ctxsave");
        pass = v9x_ctx_roundtrip();
        v9x_finish(pass ? "PASS" : "FAIL", pass ? 0u : 2u);
    }
    if (v9x_switch_given("/p3d")) {
        v9x_text("Report", "Mode", "p3d");
        if (!v9x_write_context_image()) {
            v9x_finish("STOPPED", 2u);
        }
        pass = v9x_run_p3d("P3dRun32", 4ul);
        if (!v9x_preflight()) {
            v9x_finish("REFUSED", 3u);
        }
        pass = v9x_run_p3d("P3dRun16", 2ul) && pass;
        v9x_finish(pass ? "PASS" : "FAIL", pass ? 0u : 2u);
    }
    if (v9x_switch_given("/p3c")) {
        v9x_text("Report", "Mode", "p3c");
        if (!v9x_write_context_image()) {
            v9x_finish("STOPPED", 2u);
        }
        pass = v9x_run_p3c("P3cRun32", 4ul);
        if (!v9x_preflight()) {
            v9x_finish("REFUSED", 3u);
        }
        pass = v9x_run_p3c("P3cRun16", 2ul) && pass;
        v9x_finish(pass ? "PASS" : "FAIL", pass ? 0u : 2u);
    }
    if (v9x_switch_given("/p3b")) {
        v9x_text("Report", "Mode", "p3b");
        if (!v9x_write_context_image()) {
            v9x_finish("STOPPED", 2u);
        }
        pass = v9x_run_p3b("P3bRun32", 4ul);
        if (!v9x_preflight()) {
            v9x_finish("REFUSED", 3u);
        }
        pass = v9x_run_p3b("P3bRun16", 2ul) && pass;
        v9x_finish(pass ? "PASS" : "FAIL", pass ? 0u : 2u);
    }
    if (v9x_switch_given("/p3")) {
        v9x_vp_mode = v9x_switch_given("/vp");
        v9x_texvar_mode = v9x_switch_given("/texvar");
        v9x_zmix_mode = v9x_switch_given("/zmix");
        v9x_text("Report", "Mode", "p3");
        v9x_text("Report", "Context", "nouveau-default");
        if (!v9x_write_context_image()) {
            v9x_finish("STOPPED", 2u);
        }
        pass = v9x_run_p3("P3Run32", 4ul);
        if (!v9x_preflight()) {
            v9x_finish("REFUSED", 3u);
        }
        pass = v9x_run_p3("P3Run16", 2ul) && pass;
        v9x_finish(pass ? "PASS" : "FAIL", pass ? 0u : 2u);
    }
    v9x_ctx_mode = v9x_switch_given("/ctx");
    v9x_text("Report", "Context", v9x_ctx_mode ? "nouveau-default" : "live");
    if (v9x_ctx_mode && !v9x_write_context_image()) {
        v9x_finish("STOPPED", 2u);
    }
    pass = v9x_run("Run32", 4ul, draw);
    if (draw && pass) {
        if (!v9x_preflight()) {
            v9x_finish("REFUSED", 3u);
        }
        pass = v9x_run("Run16", 2ul, draw);
    }
    v9x_finish(pass ? "PASS" : "FAIL", pass ? 0u : 2u);
}
