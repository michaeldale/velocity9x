/*
 * V9XSV3D.EXE: which SVGA3D path does this host execute, and does it draw
 * the same pictures?
 *
 * Phase 5a of docs\plans\vm-family.md. Runs under the vm family's driver,
 * which has the FIFO up (CONFIG_DONE set). SV3MAP.VXD maps the FIFO and
 * the memory the stages use. Writes C:\V9XDIAG\V9XSV3D.INI, and each
 * stage's 64x64 picture, read back from the host, to V9XSV3D.BIN.
 *
 *   (no switch)  guest-backed objects where the adapter has them and the
 *                FIFO shows no legacy 3D version, else the legacy commands;
 *   /legacy      the legacy commands whatever the version says;
 *   /vram        guest-backed, with the surfaces' MOBs over the off-screen
 *                frame buffer window instead of allocated pages. VMware 26
 *                refuses them: frame buffer memory is not main memory
 *                (docs\decisions\2026-12-15-vm-3d-surfaces-live-in-ram.md);
 *   /present     guest-backed, then two more stages with a render target in
 *                allocated pages, written back and copied to the visible
 *                screen by the CPU: Present (256x256 from row 200, left on
 *                screen six seconds for a host capture) and PresentFull (the
 *                whole screen, 50 frames, the draw and write-back timed
 *                apart from the copy). The screen is saved and restored;
 *   /advance     leave NEXT_CMD where the commands end. Only under a driver
 *                that reads it back before each command (1.9.0 on).
 *
 * Legacy surfaces are the host's, filled and read back by SURFACE_DMA
 * through off-screen frame buffer memory. Guest-backed ones live in pages
 * SV3MAP.VXD allocates: four object tables, then a MOB for each surface and
 * one for the context. State, clear and draw are the same commands.
 *
 * Stages, each a batch of commands then a fence and a full sync:
 *   Clear     a surface, a context, a render target, CLEAR, and the
 *             surface read back;
 *   Flat      a one-colour pre-transformed triangle (fixed function);
 *   Gouraud   the same triangle, red, green and blue at its corners;
 *   Texture   the same triangle through an 8x8 texture, two colours,
 *             nearest, modulated by white.
 * A stage whose readback keeps the guard pattern was not executed.
 *
 * What it changes, and how it is put back:
 *   - With /legacy, SVGA_FIFO_GUEST_3D_HWVERSION, if there is no version: the
 *     host reads it as CONFIG_DONE is set, so CONFIG_DONE goes 0 and back
 *     to 1 with the FIFO drained, and TRACES is set again after it.
 *   - The FIFO. Up to 1.8.0 vm_hw16.c kept its own copy of NEXT_CMD, so
 *     this fills whole laps of the ring and leaves NEXT_CMD where it found it. A
 *     NEXT_CMD that moved between batches means the driver wrote one
 *     meanwhile: the run stops and says so.
 *   - The frame buffer window, saved and restored.
 *   - Surfaces, the context, the MOBs and the object tables are taken away
 *     at the end. The pages behind them stay allocated (svga3d_map.asm).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/svga3d_cmd.h"
#include "velocity9x/vm.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_SV3_INI            V9X_DIAG_PATH("V9XSV3D.INI")
#define V9X_SV3_BIN            V9X_DIAG_PATH("V9XSV3D.BIN")
#define V9X_SV3_VXD            "\\\\.\\SV3MAP.VXD"
#define V9X_SV3_DIOC_MAP       1u
#define V9X_SV3_DIOC_PAGES     2u

#define V9X_PCI_CONFIG_ADDRESS ((WORD)0x0cf8u)
#define V9X_PCI_CONFIG_DATA    ((WORD)0x0cfcu)
#define V9X_PCI_SLOTS          8192ul       /* 256 buses of 32 devices */
#define V9X_ID_VMWARE_SVGA2    0x040515adul

/* Where in video memory the stages read back and upload: past any desktop
 * this guest runs (1920x1200x32 is 9.2 MB), inside its 16 MiB. */
#define V9X_SV3_WINDOW         0x00c00000ul
#define V9X_SV3_WINDOW_BYTES   0x00010000ul
#define V9X_SV3_UPLOAD         0x00008000ul /* vertices, in the window */
#define V9X_SV3_TEXELS         0x00009000ul
#define V9X_SV3_WINDOW_WORDS   (V9X_SV3_WINDOW_BYTES / 4ul)

/* The guest-backed block: the window's layout, then a page for each object
 * table, then the context's MOB. SVGAGBContextData is about 18 KiB. */
#define V9X_SV3_PAGE           4096ul
#define V9X_SV3_OTABLES        0x0000a000ul
#define V9X_SV3_CONTEXT        0x00010000ul
#define V9X_SV3_CONTEXT_BYTES  0x00008000ul
#define V9X_SV3_BLOCK_PAGES    24ul
#define V9X_SV3_MOB_CONTEXT    4ul          /* the surfaces' are their sids */

#define V9X_SV3_SIDE           64ul
#define V9X_SV3_PITCH          (V9X_SV3_SIDE * 4ul)
#define V9X_SV3_PIXELS         (V9X_SV3_SIDE * V9X_SV3_SIDE)
#define V9X_SV3_TEXTURE_SIDE   8ul
#define V9X_SV3_GUARD          0xdeadbeeful
#define V9X_SV3_STAGES         4u

#define V9X_SV3_CID            1ul
#define V9X_SV3_SID_TARGET     1ul
#define V9X_SV3_SID_VERTEX     2ul
#define V9X_SV3_SID_TEXTURE    3ul
#define V9X_SV3_STRIDE         28ul
#define V9X_SV3_VERTEX_WORDS   7ul

#define V9X_SV3_COLOUR_CLEAR   0xff204060ul
#define V9X_SV3_COLOUR_FLAT    0xffff8000ul
#define V9X_SV3_TEXEL_A        0xff10c020ul
#define V9X_SV3_TEXEL_B        0xffc010f0ul

#define V9X_SV3_SYNC_POLLS     2000000ul
#define V9X_SV3_BATCH_WORDS    4096ul

/* 0.0, 0.5, 1.0, and the triangle's corners 8.0 and 56.0. */
#define V9X_F_0   0x00000000ul
#define V9X_F_HALF 0x3f000000ul
#define V9X_F_1   0x3f800000ul
#define V9X_F_8   0x41000000ul
#define V9X_F_56  0x42600000ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

static WORD v9x_io;
static volatile DWORD *v9x_fifo;
static volatile DWORD *v9x_window;
static int v9x_guest_backed;
static volatile DWORD *v9x_block;
static DWORD v9x_block_pages;
static LARGE_INTEGER v9x_ticks_per_second;
static DWORD v9x_block_page;        /* the block's first page number */
static DWORD v9x_surface_page;      /* where the surfaces' MOBs start */
static DWORD v9x_next;
static DWORD v9x_min;
static DWORD v9x_max;
static DWORD v9x_written_words;
static DWORD v9x_fence_value;
static DWORD v9x_batch[V9X_SV3_BATCH_WORDS];
static DWORD v9x_saved[V9X_SV3_WINDOW_WORDS];
static DWORD v9x_pictures[V9X_SV3_STAGES][V9X_SV3_PIXELS];

/* /present's stages. Their target follows the context in the block. */
#define V9X_SV3_TARGET         0x00018000ul
#define V9X_SV3_PRESENT_PAGES  1024ul
#define V9X_SV3_SID_SCREEN     4ul
#define V9X_SV3_MOB_SCREEN     5ul
#define V9X_SV3_PRESENT_SIDE   256ul
#define V9X_SV3_PRESENT_ROW    200ul
#define V9X_SV3_PRESENT_HOLD   6000ul
#define V9X_SV3_PRESENT_FRAMES 50ul
#define V9X_SV3_SCREEN_WORDS   (4ul * 1024ul * 1024ul / 4ul)
static DWORD v9x_screen_saved[V9X_SV3_SCREEN_WORDS];

static void v9x_text(const char *section, const char *key, const char *value)
{
    WritePrivateProfileStringA(section, key, value, V9X_SV3_INI);
}

static void v9x_hex_key(const char *section, const char *key, DWORD value)
{
    static const char hex[] = "0123456789ABCDEF";
    char text[9];
    int index;

    for (index = 0; index < 8; ++index) {
        text[index] = hex[(value >> ((7 - index) * 4)) & 15ul];
    }
    text[8] = '\0';
    v9x_text(section, key, text);
}

static void v9x_number_key(const char *section, const char *key, DWORD value)
{
    char text[12];
    int index = 11;

    text[index] = '\0';
    do {
        text[--index] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    v9x_text(section, key, text + index);
}

static void v9x_finish(const char *result, UINT code)
{
    v9x_text("Summary", "Result", result);
    WritePrivateProfileStringA(0, 0, 0, V9X_SV3_INI);
    ExitProcess(code);
}

static DWORD v9x_svga_read(DWORD reg)
{
    v9x_outpd(v9x_io, reg);
    return v9x_inpd((WORD)(v9x_io + 1u));
}

static void v9x_svga_write(DWORD reg, DWORD value)
{
    v9x_outpd(v9x_io, reg);
    v9x_outpd((WORD)(v9x_io + 1u), value);
}

/* The adapter's I/O BAR, or 0. */
static WORD v9x_find_adapter(void)
{
    DWORD slot;
    DWORD saved = v9x_inpd(V9X_PCI_CONFIG_ADDRESS);
    DWORD address;
    DWORD bar = 0ul;

    for (slot = 0ul; slot < V9X_PCI_SLOTS; ++slot) {
        address = 0x80000000ul | (slot << 11);
        v9x_outpd(V9X_PCI_CONFIG_ADDRESS, address);
        if (v9x_inpd(V9X_PCI_CONFIG_DATA) == V9X_ID_VMWARE_SVGA2) {
            v9x_outpd(V9X_PCI_CONFIG_ADDRESS, address | 0x10ul);
            bar = v9x_inpd(V9X_PCI_CONFIG_DATA);
            break;
        }
    }
    v9x_outpd(V9X_PCI_CONFIG_ADDRESS, saved);
    return (bar & 1ul) != 0ul ? (WORD)(bar & 0xfffcul) : 0u;
}

static volatile DWORD *v9x_map(HANDLE device, const char *key,
                               DWORD physical, DWORD bytes)
{
    DWORD request[2];
    DWORD result[2];
    DWORD returned = 0ul;

    request[0] = physical;
    request[1] = bytes;
    result[0] = 0ul;
    result[1] = 0ul;
    if (!DeviceIoControl(device, V9X_SV3_DIOC_MAP, request, sizeof(request),
                         result, sizeof(result), &returned, 0)) {
        v9x_text("Map", key, "ioctl-failed");
        return 0;
    }
    v9x_hex_key("Map", key, result[0]);
    if (result[1] != 1ul) {
        v9x_number_key("Map", "RefusedStatus", result[1]);
        return 0;
    }
    return (volatile DWORD *)result[0];
}

/* The guest-backed block: its linear address, v9x_block_page set. */
static volatile DWORD *v9x_allocate(HANDLE device)
{
    DWORD request[2];
    DWORD result[2];
    DWORD returned = 0ul;

    request[0] = v9x_block_pages;
    request[1] = 0ul;
    result[0] = 0ul;
    result[1] = 0ul;
    if (!DeviceIoControl(device, V9X_SV3_DIOC_PAGES, request,
                         sizeof(request), result, sizeof(result), &returned,
                         0)) {
        v9x_text("Map", "Block", "ioctl-failed");
        return 0;
    }
    v9x_hex_key("Map", "Block", result[0]);
    v9x_hex_key("Map", "BlockPhysical", result[1]);
    if (result[0] == 0ul || result[1] == 0ul ||
        (result[1] & (V9X_SV3_PAGE - 1ul)) != 0ul) {
        return 0;
    }
    v9x_block_page = result[1] / V9X_SV3_PAGE;
    return (volatile DWORD *)result[0];
}

static int v9x_switch_given(const char *name)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(name);

    while (*line != '\0') {
        if (CompareStringA(LOCALE_SYSTEM_DEFAULT, NORM_IGNORECASE, line,
                           length, name, length) == 2) {
            return 1;
        }
        ++line;
    }
    return 0;
}

/* A surface, by whichever path: guest-backed, it is bound to a MOB of its
 * own number at `offset` in the block. */
static void v9x_make_surface(struct v9x_svga3d_stream *stream, DWORD sid,
                             DWORD flags, DWORD format, DWORD width,
                             DWORD height, DWORD offset, DWORD bytes)
{
    if (!v9x_guest_backed) {
        v9x_svga3d_define_surface(stream, sid, flags, format, width, height);
        return;
    }
    v9x_svga3d_define_mob(stream, sid,
                          bytes <= V9X_SV3_PAGE ? V9X_SVGA3D_MOBFMT_PT_0 :
                                                  V9X_SVGA3D_MOBFMT_RANGE,
                          v9x_surface_page + offset / V9X_SV3_PAGE, bytes);
    v9x_svga3d_define_gb_surface(stream, sid, flags, format, width, height);
    v9x_svga3d_bind_gb_surface(stream, sid, sid);
}

/* Moves a surface's pixels the way `dma` says, or by the guest-backed
 * command for that direction: its memory is already where `dma` points. */
static void v9x_move(struct v9x_svga3d_stream *stream,
                     const struct v9x_svga3d_dma *dma)
{
    if (!v9x_guest_backed) {
        v9x_svga3d_surface_dma(stream, dma);
    } else if (dma->transfer == V9X_SVGA3D_WRITE_HOST_VRAM) {
        v9x_svga3d_update_gb_surface(stream, dma->sid);
    } else {
        v9x_svga3d_readback_gb_surface(stream, dma->sid);
    }
}

/* Drain the FIFO: 1 once BUSY reads 0 and STOP has reached NEXT_CMD. */
static int v9x_sync(void)
{
    DWORD polls = V9X_SV3_SYNC_POLLS;

    v9x_svga_write(V9X_SVGA_REG_SYNC, 1ul);
    while (v9x_svga_read(V9X_SVGA_REG_BUSY) != 0ul) {
        if (--polls == 0ul) {
            return 0;
        }
    }
    return v9x_fifo[V9X_SVGA_FIFO_STOP] == v9x_fifo[V9X_SVGA_FIFO_NEXT_CMD];
}

static void v9x_stop(const char *why)
{
    v9x_hex_key("Summary", "NextAtStop", v9x_fifo[V9X_SVGA_FIFO_NEXT_CMD]);
    v9x_hex_key("Summary", "StopAtStop", v9x_fifo[V9X_SVGA_FIFO_STOP]);
    v9x_finish(why, 3u);
}

/* One batch of whole commands, then a sync. The batch is far below the
 * ring's size and the ring is empty at each call, so it always fits. */
static void v9x_submit(const struct v9x_svga3d_stream *stream)
{
    DWORD index;

    if (stream->overflow != V9X_FALSE) {
        v9x_stop("BATCH-OVERFLOW");
    }
    if (v9x_fifo[V9X_SVGA_FIFO_NEXT_CMD] != v9x_next) {
        v9x_stop("DRIVER-WROTE-THE-FIFO");
    }
    for (index = 0ul; index < stream->count; ++index) {
        v9x_fifo[v9x_next / 4ul] = stream->words[index];
        v9x_next += 4ul;
        if (v9x_next == v9x_max) {
            v9x_next = v9x_min;
        }
    }
    v9x_fifo[V9X_SVGA_FIFO_NEXT_CMD] = v9x_next;
    v9x_written_words += stream->count;
    if (!v9x_sync()) {
        v9x_stop("SYNC-TIMEOUT");
    }
}

static void v9x_read_versions(const char *section)
{
    v9x_hex_key(section, "Capabilities",
                v9x_fifo[V9X_SVGA_FIFO_CAPABILITIES]);
    v9x_hex_key(section, "HwVersion", v9x_fifo[V9X_SVGA_FIFO_3D_HWVERSION]);
    v9x_hex_key(section, "HwVersionRevised",
                v9x_fifo[V9X_SVGA_FIFO_3D_HWVERSION_REVISED]);
    v9x_hex_key(section, "GuestHwVersion",
                v9x_fifo[V9X_SVGA_FIFO_GUEST_3D_HWVERSION]);
    v9x_hex_key(section, "CapsBlock0", v9x_fifo[V9X_SVGA_FIFO_3D_CAPS]);
    v9x_hex_key(section, "CapsBlock1",
                v9x_fifo[V9X_SVGA_FIFO_3D_CAPS + 1u]);
}

/* Tell the host which 3D version this guest speaks, which it reads when
 * the FIFO is configured. The FIFO is empty, and MIN, MAX, NEXT_CMD and
 * STOP stay as they are. */
static void v9x_announce_version(void)
{
    if (!v9x_sync()) {
        v9x_stop("SYNC-TIMEOUT");
    }
    v9x_svga_write(V9X_SVGA_REG_CONFIG_DONE, 0ul);
    v9x_fifo[V9X_SVGA_FIFO_GUEST_3D_HWVERSION] =
        V9X_SVGA3D_HWVERSION_CURRENT;
    v9x_svga_write(V9X_SVGA_REG_CONFIG_DONE, 1ul);
    v9x_svga_write(V9X_SVGA_REG_TRACES, 1ul);
    v9x_number_key("FifoAfter", "Traces",
                   v9x_svga_read(V9X_SVGA_REG_TRACES));
    v9x_number_key("FifoAfter", "ConfigDone",
                   v9x_svga_read(V9X_SVGA_REG_CONFIG_DONE));
    v9x_hex_key("FifoAfter", "NextCmd", v9x_fifo[V9X_SVGA_FIFO_NEXT_CMD]);
    v9x_hex_key("FifoAfter", "Stop", v9x_fifo[V9X_SVGA_FIFO_STOP]);
    v9x_read_versions("FifoAfter");
}

static void v9x_begin_stage(struct v9x_svga3d_stream *stream)
{
    DWORD index;

    for (index = 0ul; index < V9X_SV3_PIXELS; ++index) {
        v9x_window[index] = V9X_SV3_GUARD;
    }
    v9x_svga3d_begin(stream, v9x_batch, V9X_SV3_BATCH_WORDS);
}

/* Queue the readback and a fence, run the batch and keep the picture. */
static void v9x_end_stage(struct v9x_svga3d_stream *stream, DWORD stage,
                          const char *name)
{
    struct v9x_svga3d_dma dma;
    DWORD index;
    DWORD guards = 0ul;
    DWORD clear = 0ul;
    DWORD started;

    dma.sid = V9X_SV3_SID_TARGET;
    dma.transfer = V9X_SVGA3D_READ_HOST_VRAM;
    dma.guest_offset = V9X_SV3_WINDOW;
    dma.guest_pitch = V9X_SV3_PITCH;
    dma.guest_bytes = V9X_SV3_PITCH * V9X_SV3_SIDE;
    dma.width = V9X_SV3_SIDE;
    dma.height = V9X_SV3_SIDE;
    v9x_move(stream, &dma);
    ++v9x_fence_value;
    v9x_svga3d_fence(stream, v9x_fence_value);

    started = GetTickCount();
    v9x_submit(stream);
    v9x_number_key(name, "Milliseconds", GetTickCount() - started);
    v9x_hex_key(name, "FenceSent", v9x_fence_value);
    v9x_hex_key(name, "FenceRead", v9x_fifo[V9X_SVGA_FIFO_FENCE]);

    for (index = 0ul; index < V9X_SV3_PIXELS; ++index) {
        DWORD pixel = v9x_window[index];

        v9x_pictures[stage][index] = pixel;
        if (pixel == V9X_SV3_GUARD) {
            ++guards;
        }
        if (pixel == V9X_SV3_COLOUR_CLEAR) {
            ++clear;
        }
    }
    v9x_number_key(name, "GuardPixels", guards);
    v9x_number_key(name, "ClearPixels", clear);
    v9x_number_key(name, "OtherPixels", V9X_SV3_PIXELS - guards - clear);
    /* Inside the triangle near each corner, its middle, and outside it. */
    v9x_hex_key(name, "At10_10",
                v9x_pictures[stage][10ul * V9X_SV3_SIDE + 10ul]);
    v9x_hex_key(name, "At52_9",
                v9x_pictures[stage][9ul * V9X_SV3_SIDE + 52ul]);
    v9x_hex_key(name, "At9_52",
                v9x_pictures[stage][52ul * V9X_SV3_SIDE + 9ul]);
    v9x_hex_key(name, "At24_24",
                v9x_pictures[stage][24ul * V9X_SV3_SIDE + 24ul]);
    v9x_hex_key(name, "At60_60",
                v9x_pictures[stage][60ul * V9X_SV3_SIDE + 60ul]);
}

/* Three pre-transformed vertices (8,8), (56,8), (8,56) into the window, and
 * their upload queued. */
static void v9x_vertices(struct v9x_svga3d_stream *stream, DWORD a, DWORD b,
                         DWORD c)
{
    static const DWORD corners[3][4] = {
        { V9X_F_8, V9X_F_8, V9X_F_0, V9X_F_0 },
        { V9X_F_56, V9X_F_8, V9X_F_1, V9X_F_0 },
        { V9X_F_8, V9X_F_56, V9X_F_0, V9X_F_1 }
    };
    struct v9x_svga3d_dma dma;
    volatile DWORD *out = v9x_window + V9X_SV3_UPLOAD / 4ul;
    DWORD colours[3];
    DWORD index;

    colours[0] = a;
    colours[1] = b;
    colours[2] = c;
    for (index = 0ul; index < 3ul; ++index) {
        out[0] = corners[index][0];
        out[1] = corners[index][1];
        out[2] = V9X_F_HALF;
        out[3] = V9X_F_1;
        out[4] = colours[index];
        out[5] = corners[index][2];
        out[6] = corners[index][3];
        out += V9X_SV3_VERTEX_WORDS;
    }
    dma.sid = V9X_SV3_SID_VERTEX;
    dma.transfer = V9X_SVGA3D_WRITE_HOST_VRAM;
    dma.guest_offset = V9X_SV3_WINDOW + V9X_SV3_UPLOAD;
    dma.guest_pitch = V9X_SV3_STRIDE * 3ul;
    dma.guest_bytes = V9X_SV3_STRIDE * 3ul;
    dma.width = V9X_SV3_STRIDE * 3ul;
    dma.height = 1ul;
    v9x_move(stream, &dma);
}

/* The triangle, from whatever the vertex surface holds. */
static void v9x_draw(struct v9x_svga3d_stream *stream)
{
    static const struct v9x_svga3d_decl decls[3] = {
        { V9X_SVGA3D_DECLTYPE_FLOAT4, V9X_SVGA3D_DECLUSAGE_POSITIONT, 0ul,
          0ul },
        { V9X_SVGA3D_DECLTYPE_D3DCOLOR, V9X_SVGA3D_DECLUSAGE_COLOR, 0ul,
          16ul },
        { V9X_SVGA3D_DECLTYPE_FLOAT2, V9X_SVGA3D_DECLUSAGE_TEXCOORD, 0ul,
          20ul }
    };

    v9x_svga3d_draw_triangles(stream, V9X_SV3_CID, V9X_SV3_SID_VERTEX,
                              V9X_SV3_STRIDE, decls, 3ul, 1ul);
}

static void v9x_clear_and_draw(struct v9x_svga3d_stream *stream)
{
    v9x_svga3d_clear(stream, V9X_SV3_CID, V9X_SVGA3D_CLEAR_COLOR,
                     V9X_SV3_COLOUR_CLEAR, V9X_F_1, V9X_SV3_SIDE,
                     V9X_SV3_SIDE);
    v9x_draw(stream);
}

static void v9x_stage_clear(void)
{
    struct v9x_svga3d_stream stream;
    DWORD table;

    v9x_begin_stage(&stream);
    if (v9x_guest_backed) {
        for (table = 0ul; table < V9X_SVGA3D_OTABLE_COUNT; ++table) {
            v9x_svga3d_set_otable(&stream, table,
                                  v9x_block_page +
                                      V9X_SV3_OTABLES / V9X_SV3_PAGE + table,
                                  V9X_SV3_PAGE, V9X_SVGA3D_MOBFMT_PT_0);
        }
    }
    v9x_make_surface(&stream, V9X_SV3_SID_TARGET,
                     V9X_SVGA3D_SURFACE_HINT_RENDERTARGET,
                     V9X_SVGA3D_A8R8G8B8, V9X_SV3_SIDE, V9X_SV3_SIDE, 0ul,
                     V9X_SV3_PITCH * V9X_SV3_SIDE);
    if (v9x_guest_backed) {
        v9x_svga3d_define_mob(&stream, V9X_SV3_MOB_CONTEXT,
                              V9X_SVGA3D_MOBFMT_RANGE,
                              v9x_block_page +
                                  V9X_SV3_CONTEXT / V9X_SV3_PAGE,
                              V9X_SV3_CONTEXT_BYTES);
        v9x_svga3d_define_gb_context(&stream, V9X_SV3_CID,
                                     V9X_SV3_MOB_CONTEXT);
    } else {
        v9x_svga3d_define_context(&stream, V9X_SV3_CID);
    }
    v9x_svga3d_set_render_target(&stream, V9X_SV3_CID, V9X_SVGA3D_RT_COLOR0,
                                 V9X_SV3_SID_TARGET);
    v9x_svga3d_set_viewport(&stream, V9X_SV3_CID, V9X_SV3_SIDE,
                            V9X_SV3_SIDE);
    v9x_svga3d_set_zrange(&stream, V9X_SV3_CID, V9X_F_0, V9X_F_1);
    v9x_svga3d_clear(&stream, V9X_SV3_CID, V9X_SVGA3D_CLEAR_COLOR,
                     V9X_SV3_COLOUR_CLEAR, V9X_F_1, V9X_SV3_SIDE,
                     V9X_SV3_SIDE);
    v9x_end_stage(&stream, 0ul, "Clear");
}

static void v9x_stage_flat(void)
{
    static const DWORD render[] = {
        V9X_SVGA3D_RS_ZENABLE, 0ul,
        V9X_SVGA3D_RS_ZWRITEENABLE, 0ul,
        V9X_SVGA3D_RS_ALPHATESTENABLE, 0ul,
        V9X_SVGA3D_RS_DITHERENABLE, 0ul,
        V9X_SVGA3D_RS_BLENDENABLE, 0ul,
        V9X_SVGA3D_RS_FOGENABLE, 0ul,
        V9X_SVGA3D_RS_SPECULARENABLE, 0ul,
        V9X_SVGA3D_RS_STENCILENABLE, 0ul,
        V9X_SVGA3D_RS_LIGHTINGENABLE, 0ul,
        V9X_SVGA3D_RS_CLIPPLANEENABLE, 0ul,
        V9X_SVGA3D_RS_FILLMODE, V9X_SVGA3D_FILL_SOLID_BOTH,
        V9X_SVGA3D_RS_SHADEMODE, V9X_SVGA3D_SHADE_SMOOTH,
        V9X_SVGA3D_RS_CULLMODE, V9X_SVGA3D_CULL_NONE,
        V9X_SVGA3D_RS_FRONTWINDING, V9X_SVGA3D_WINDING_CW,
        V9X_SVGA3D_RS_COORDINATETYPE, V9X_SVGA3D_LEFTHANDED,
        V9X_SVGA3D_RS_COLORWRITEENABLE, 15ul,
        V9X_SVGA3D_RS_VERTEXMATERIALENABLE, 0ul,
        V9X_SVGA3D_RS_SCISSORTESTENABLE, 0ul
    };
    static const DWORD texture[] = {
        0ul, V9X_SVGA3D_TS_BIND_TEXTURE, V9X_SVGA3D_INVALID_ID,
        0ul, V9X_SVGA3D_TS_COLOROP, V9X_SVGA3D_TC_SELECTARG1,
        0ul, V9X_SVGA3D_TS_COLORARG1, V9X_SVGA3D_TA_DIFFUSE,
        0ul, V9X_SVGA3D_TS_ALPHAOP, V9X_SVGA3D_TC_SELECTARG1,
        0ul, V9X_SVGA3D_TS_ALPHAARG1, V9X_SVGA3D_TA_DIFFUSE,
        1ul, V9X_SVGA3D_TS_COLOROP, V9X_SVGA3D_TC_DISABLE,
        1ul, V9X_SVGA3D_TS_ALPHAOP, V9X_SVGA3D_TC_DISABLE
    };
    struct v9x_svga3d_stream stream;

    v9x_begin_stage(&stream);
    v9x_make_surface(&stream, V9X_SV3_SID_VERTEX,
                     V9X_SVGA3D_SURFACE_HINT_VERTEXBUFFER, V9X_SVGA3D_BUFFER,
                     V9X_SV3_STRIDE * 3ul, 1ul, V9X_SV3_UPLOAD,
                     V9X_SV3_PAGE);
    v9x_svga3d_set_render_states(&stream, V9X_SV3_CID, render,
                                 sizeof(render) / 8ul);
    v9x_svga3d_set_texture_states(&stream, V9X_SV3_CID, texture,
                                  sizeof(texture) / 12ul);
    v9x_vertices(&stream, V9X_SV3_COLOUR_FLAT, V9X_SV3_COLOUR_FLAT,
                 V9X_SV3_COLOUR_FLAT);
    v9x_clear_and_draw(&stream);
    v9x_end_stage(&stream, 1ul, "Flat");
}

static void v9x_stage_gouraud(void)
{
    struct v9x_svga3d_stream stream;

    v9x_begin_stage(&stream);
    v9x_vertices(&stream, 0xffff0000ul, 0xff00ff00ul, 0xff0000fful);
    v9x_clear_and_draw(&stream);
    v9x_end_stage(&stream, 2ul, "Gouraud");
}

static void v9x_stage_texture(void)
{
    static const DWORD texture[] = {
        0ul, V9X_SVGA3D_TS_BIND_TEXTURE, V9X_SV3_SID_TEXTURE,
        0ul, V9X_SVGA3D_TS_COLOROP, V9X_SVGA3D_TC_MODULATE,
        0ul, V9X_SVGA3D_TS_COLORARG1, V9X_SVGA3D_TA_TEXTURE,
        0ul, V9X_SVGA3D_TS_COLORARG2, V9X_SVGA3D_TA_DIFFUSE,
        0ul, V9X_SVGA3D_TS_ADDRESSU, V9X_SVGA3D_TEX_ADDRESS_WRAP,
        0ul, V9X_SVGA3D_TS_ADDRESSV, V9X_SVGA3D_TEX_ADDRESS_WRAP,
        0ul, V9X_SVGA3D_TS_MIPFILTER, V9X_SVGA3D_TEX_FILTER_NONE,
        0ul, V9X_SVGA3D_TS_MAGFILTER, V9X_SVGA3D_TEX_FILTER_NEAREST,
        0ul, V9X_SVGA3D_TS_MINFILTER, V9X_SVGA3D_TEX_FILTER_NEAREST
    };
    struct v9x_svga3d_stream stream;
    struct v9x_svga3d_dma dma;
    volatile DWORD *texels = v9x_window + V9X_SV3_TEXELS / 4ul;
    DWORD x;
    DWORD y;

    v9x_begin_stage(&stream);
    for (y = 0ul; y < V9X_SV3_TEXTURE_SIDE; ++y) {
        for (x = 0ul; x < V9X_SV3_TEXTURE_SIDE; ++x) {
            texels[y * V9X_SV3_TEXTURE_SIDE + x] =
                ((x ^ y) & 1ul) == 0ul ? V9X_SV3_TEXEL_A : V9X_SV3_TEXEL_B;
        }
    }
    v9x_make_surface(&stream, V9X_SV3_SID_TEXTURE,
                     V9X_SVGA3D_SURFACE_HINT_TEXTURE, V9X_SVGA3D_A8R8G8B8,
                     V9X_SV3_TEXTURE_SIDE, V9X_SV3_TEXTURE_SIDE,
                     V9X_SV3_TEXELS, V9X_SV3_PAGE);
    dma.sid = V9X_SV3_SID_TEXTURE;
    dma.transfer = V9X_SVGA3D_WRITE_HOST_VRAM;
    dma.guest_offset = V9X_SV3_WINDOW + V9X_SV3_TEXELS;
    dma.guest_pitch = V9X_SV3_TEXTURE_SIDE * 4ul;
    dma.guest_bytes = V9X_SV3_TEXTURE_SIDE * V9X_SV3_TEXTURE_SIDE * 4ul;
    dma.width = V9X_SV3_TEXTURE_SIDE;
    dma.height = V9X_SV3_TEXTURE_SIDE;
    v9x_move(&stream, &dma);
    v9x_svga3d_set_texture_states(&stream, V9X_SV3_CID, texture,
                                  sizeof(texture) / 12ul);
    v9x_vertices(&stream, 0xfffffffful, 0xfffffffful, 0xfffffffful);
    v9x_clear_and_draw(&stream);
    v9x_end_stage(&stream, 3ul, "Texture");

    for (y = 0ul, x = 0ul; y < V9X_SV3_PIXELS; ++y) {
        if (v9x_pictures[3][y] == V9X_SV3_TEXEL_A ||
            v9x_pictures[3][y] == V9X_SV3_TEXEL_B) {
            ++x;
        }
    }
    v9x_number_key("Texture", "ExactTexels", x);
}

/* Microseconds since `start`: the low halves are enough for a second. */
static DWORD v9x_microseconds(const LARGE_INTEGER *start)
{
    LARGE_INTEGER now;
    DWORD ticks;
    DWORD per_millisecond = v9x_ticks_per_second.u.LowPart / 1000ul;

    (void)QueryPerformanceCounter(&now);
    ticks = now.u.LowPart - start->u.LowPart;
    if (per_millisecond == 0ul) {
        return 0ul;
    }
    return ticks / per_millisecond * 1000ul +
           ticks % per_millisecond * 1000ul / per_millisecond;
}

/* A render target in the block with the screen's pitch, `width` x
 * `height`, cleared, drawn and written back `frames` times, a full sync
 * each, and copied every time to the visible screen's left edge from
 * `row`. Counts the pixels beside the target the write-back changed, which
 * a host that ignored the pitch would. */
static void v9x_stage_present(HANDLE device, const char *name, DWORD row,
                              DWORD width, DWORD height, DWORD frames,
                              DWORD hold)
{
    struct v9x_svga3d_stream stream;
    volatile DWORD *screen;
    DWORD pitch = v9x_svga_read(V9X_SVGA_REG_BYTES_PER_LINE);
    DWORD depth = v9x_svga_read(V9X_SVGA_REG_BITS_PER_PIXEL);
    DWORD offset = pitch * row;
    DWORD words = pitch * height / 4ul;
    DWORD row_words = pitch / 4ul;
    DWORD used_words = width * (depth / 8ul) / 4ul;
    DWORD changed = 0ul;
    DWORD outside = 0ul;
    DWORD draw_us = 0ul;
    DWORD copy_us = 0ul;
    DWORD index;
    DWORD word;
    volatile DWORD *target = v9x_block + V9X_SV3_TARGET / 4ul;
    LARGE_INTEGER started;

    if (V9X_SV3_TARGET + pitch * height > v9x_block_pages * V9X_SV3_PAGE ||
        (depth != 16ul && depth != 32ul) ||
        words > V9X_SV3_SCREEN_WORDS) {
        v9x_text(name, "Skipped", "depth-or-size");
        return;
    }
    screen = v9x_map(device, name,
                     v9x_svga_read(V9X_SVGA_REG_FB_START) + offset,
                     pitch * height);
    if (screen == 0) {
        return;
    }
    for (index = 0ul; index < words; ++index) {
        v9x_screen_saved[index] = screen[index];
        target[index] = V9X_SV3_GUARD;
    }

    v9x_svga3d_begin(&stream, v9x_batch, V9X_SV3_BATCH_WORDS);
    v9x_svga3d_define_mob(&stream, V9X_SV3_MOB_SCREEN,
                          V9X_SVGA3D_MOBFMT_RANGE,
                          v9x_block_page + V9X_SV3_TARGET / V9X_SV3_PAGE,
                          pitch * height);
    v9x_svga3d_define_gb_surface(&stream, V9X_SV3_SID_SCREEN,
                                 V9X_SVGA3D_SURFACE_HINT_RENDERTARGET,
                                 depth == 16ul ? V9X_SVGA3D_R5G6B5 :
                                                 V9X_SVGA3D_X8R8G8B8,
                                 width, height);
    v9x_svga3d_bind_gb_surface_pitch(&stream, V9X_SV3_SID_SCREEN,
                                     V9X_SV3_MOB_SCREEN, pitch);
    v9x_svga3d_set_render_target(&stream, V9X_SV3_CID, V9X_SVGA3D_RT_COLOR0,
                                 V9X_SV3_SID_SCREEN);
    v9x_svga3d_set_viewport(&stream, V9X_SV3_CID, width, height);
    v9x_submit(&stream);

    for (index = 0ul; index < frames; ++index) {
        (void)QueryPerformanceCounter(&started);
        v9x_svga3d_begin(&stream, v9x_batch, V9X_SV3_BATCH_WORDS);
        v9x_svga3d_clear(&stream, V9X_SV3_CID, V9X_SVGA3D_CLEAR_COLOR,
                         V9X_SV3_COLOUR_FLAT, V9X_F_1, width, height);
        v9x_draw(&stream);
        v9x_svga3d_readback_gb_surface(&stream, V9X_SV3_SID_SCREEN);
        v9x_submit(&stream);
        draw_us += v9x_microseconds(&started);

        (void)QueryPerformanceCounter(&started);
        for (word = 0ul; word < words; ++word) {
            if (word % row_words < used_words) {
                screen[word] = target[word];
            }
        }
        copy_us += v9x_microseconds(&started);
    }
    v9x_number_key(name, "Frames", frames);
    v9x_number_key(name, "DrawMicroseconds", draw_us / frames);
    v9x_number_key(name, "CopyMicroseconds", copy_us / frames);

    for (index = 0ul; index < words; ++index) {
        if (target[index] != V9X_SV3_GUARD) {
            if (index % row_words < used_words) {
                ++changed;
            } else {
                ++outside;
            }
        }
    }
    v9x_number_key(name, "WordsInside", used_words * height);
    v9x_number_key(name, "ChangedInside", changed);
    v9x_number_key(name, "ChangedOutside", outside);
    v9x_hex_key(name, "FirstWord", screen[0]);
    v9x_hex_key(name, "AtRow10", screen[10ul * row_words +
                                        10ul * (depth / 8ul) / 4ul]);
    if (hold != 0ul) {
        WritePrivateProfileStringA(0, 0, 0, V9X_SV3_INI);
        Sleep(hold);
    }
    /* The driver may have queued a pointer shape meanwhile. */
    v9x_next = v9x_fifo[V9X_SVGA_FIFO_NEXT_CMD];

    v9x_svga3d_begin(&stream, v9x_batch, V9X_SV3_BATCH_WORDS);
    v9x_svga3d_set_render_target(&stream, V9X_SV3_CID, V9X_SVGA3D_RT_COLOR0,
                                 V9X_SVGA3D_INVALID_ID);
    v9x_svga3d_bind_gb_surface(&stream, V9X_SV3_SID_SCREEN,
                               V9X_SVGA3D_INVALID_ID);
    v9x_svga3d_destroy_gb_surface(&stream, V9X_SV3_SID_SCREEN);
    v9x_svga3d_destroy_mob(&stream, V9X_SV3_MOB_SCREEN);
    v9x_submit(&stream);
    for (index = 0ul; index < words; ++index) {
        screen[index] = v9x_screen_saved[index];
    }
}

/* Destroy what was made, then fill the lap so NEXT_CMD ends where it was. */
static void v9x_clean_up(DWORD original)
{
    struct v9x_svga3d_stream stream;
    DWORD ring_words = (v9x_max - v9x_min) / 4ul;
    DWORD left;
    DWORD index;

    v9x_svga3d_begin(&stream, v9x_batch, V9X_SV3_BATCH_WORDS);
    v9x_svga3d_set_render_target(&stream, V9X_SV3_CID, V9X_SVGA3D_RT_COLOR0,
                                 V9X_SVGA3D_INVALID_ID);
    if (v9x_guest_backed) {
        v9x_svga3d_destroy_gb_context(&stream, V9X_SV3_CID);
        for (index = V9X_SV3_SID_TARGET; index <= V9X_SV3_SID_TEXTURE;
             ++index) {
            v9x_svga3d_bind_gb_surface(&stream, index,
                                       V9X_SVGA3D_INVALID_ID);
            v9x_svga3d_destroy_gb_surface(&stream, index);
            v9x_svga3d_destroy_mob(&stream, index);
        }
        v9x_svga3d_destroy_mob(&stream, V9X_SV3_MOB_CONTEXT);
        /* The MOB table last: the others' entries name MOBs. */
        for (index = V9X_SVGA3D_OTABLE_COUNT; index-- != 0ul;) {
            v9x_svga3d_set_otable(&stream, index, 0ul, 0ul,
                                  V9X_SVGA3D_MOBFMT_INVALID);
        }
    } else {
        v9x_svga3d_destroy_context(&stream, V9X_SV3_CID);
        v9x_svga3d_destroy_surface(&stream, V9X_SV3_SID_TEXTURE);
        v9x_svga3d_destroy_surface(&stream, V9X_SV3_SID_VERTEX);
        v9x_svga3d_destroy_surface(&stream, V9X_SV3_SID_TARGET);
    }
    v9x_submit(&stream);

    left = v9x_switch_given("/advance") ? 0ul : 1ul;
    while (left != 0ul) {
        v9x_svga3d_begin(&stream, v9x_batch, V9X_SV3_BATCH_WORDS);
        left = v9x_svga3d_pad_lap(&stream, v9x_written_words, ring_words,
                                  v9x_fence_value);
        if (stream.count != 0ul) {
            v9x_submit(&stream);
        }
    }
    v9x_number_key("Summary", "WordsWritten", v9x_written_words);
    v9x_hex_key("Summary", "NextBefore", original);
    v9x_hex_key("Summary", "NextAfter", v9x_fifo[V9X_SVGA_FIFO_NEXT_CMD]);
}

static void v9x_write_pictures(void)
{
    HANDLE file;
    DWORD written;

    file = CreateFileA(V9X_SV3_BIN, GENERIC_WRITE, FILE_SHARE_READ, 0,
                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    WriteFile(file, v9x_pictures, sizeof(v9x_pictures), &written, 0);
    CloseHandle(file);
}

void __stdcall V9xSvga3dProbeEntry(void)
{
    HANDLE device;
    volatile DWORD *block;
    DWORD original;
    DWORD index;
    int executed;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_SV3_INI);
    v9x_text("Report", "Tool", "V9XSV3D");
    v9x_text("Report", "Build", V9X_BUILD_ID);

    v9x_io = v9x_find_adapter();
    v9x_hex_key("Svga", "IoBase", (DWORD)v9x_io);
    if (v9x_io == 0u) {
        v9x_finish("NO-ADAPTER", 1u);
    }
    v9x_number_key("Svga", "Width", v9x_svga_read(V9X_SVGA_REG_WIDTH));
    v9x_number_key("Svga", "BitsPerPixel",
                   v9x_svga_read(V9X_SVGA_REG_BITS_PER_PIXEL));
    v9x_number_key("Svga", "ConfigDone",
                   v9x_svga_read(V9X_SVGA_REG_CONFIG_DONE));
    v9x_hex_key("Svga", "FbStart", v9x_svga_read(V9X_SVGA_REG_FB_START));
    v9x_hex_key("Svga", "VramSize", v9x_svga_read(V9X_SVGA_REG_VRAM_SIZE));
    v9x_hex_key("Svga", "MemStart", v9x_svga_read(V9X_SVGA_REG_MEM_START));
    v9x_number_key("Svga", "MemRegs", v9x_svga_read(V9X_SVGA_REG_MEM_REGS));
    if (v9x_svga_read(V9X_SVGA_REG_CONFIG_DONE) == 0ul) {
        v9x_finish("NO-FIFO", 1u);
    }
    if (v9x_svga_read(V9X_SVGA_REG_VRAM_SIZE) <
            V9X_SV3_WINDOW + V9X_SV3_WINDOW_BYTES ||
        v9x_svga_read(V9X_SVGA_REG_BYTES_PER_LINE) *
                v9x_svga_read(V9X_SVGA_REG_HEIGHT) > V9X_SV3_WINDOW) {
        v9x_finish("NO-ROOM", 1u);
    }

    device = CreateFileA(V9X_SV3_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_number_key("Map", "VxdError", GetLastError());
        v9x_finish("NO-VXD", 1u);
    }
    v9x_fifo = v9x_map(device, "Fifo",
                       v9x_svga_read(V9X_SVGA_REG_MEM_START),
                       V9X_VM_FIFO_MAP_BYTES);
    v9x_window = v9x_map(device, "Window",
                         v9x_svga_read(V9X_SVGA_REG_FB_START) +
                             V9X_SV3_WINDOW,
                         V9X_SV3_WINDOW_BYTES);
    if (v9x_fifo == 0 || v9x_window == 0) {
        v9x_finish("NO-MAP", 1u);
    }

    v9x_min = v9x_fifo[V9X_SVGA_FIFO_MIN];
    v9x_max = v9x_fifo[V9X_SVGA_FIFO_MAX];
    original = v9x_fifo[V9X_SVGA_FIFO_NEXT_CMD];
    v9x_next = original;
    v9x_hex_key("FifoBefore", "Min", v9x_min);
    v9x_hex_key("FifoBefore", "Max", v9x_max);
    v9x_hex_key("FifoBefore", "NextCmd", original);
    v9x_hex_key("FifoBefore", "Stop", v9x_fifo[V9X_SVGA_FIFO_STOP]);
    v9x_read_versions("FifoBefore");
    if (v9x_min < (V9X_SVGA_FIFO_GUEST_3D_HWVERSION + 1ul) * 4ul ||
        v9x_max > V9X_VM_FIFO_MAP_BYTES || v9x_max <= v9x_min ||
        original < v9x_min || original >= v9x_max) {
        v9x_finish("FIFO-LAYOUT", 1u);
    }
    v9x_hex_key("Svga", "Capabilities",
                v9x_svga_read(V9X_SVGA_REG_CAPABILITIES));
    if (v9x_fifo[V9X_SVGA_FIFO_3D_HWVERSION_REVISED] == 0ul) {
        if (v9x_switch_given("/legacy")) {
            v9x_announce_version();
        } else if ((v9x_svga_read(V9X_SVGA_REG_CAPABILITIES) &
                    V9X_SVGA_CAP_GBOBJECTS) != 0ul) {
            v9x_guest_backed = 1;
            v9x_svga_write(V9X_SVGA_REG_DEV_CAP, V9X_SVGA3D_DEVCAP_3D);
            v9x_number_key("Svga", "DevCap3D",
                           v9x_svga_read(V9X_SVGA_REG_DEV_CAP));
            v9x_block_pages = v9x_switch_given("/present") ?
                                  V9X_SV3_PRESENT_PAGES :
                                  V9X_SV3_BLOCK_PAGES;
            block = v9x_allocate(device);
            v9x_block = block;
            if (block == 0) {
                v9x_finish("NO-PAGES", 1u);
            }
            if (v9x_switch_given("/vram")) {
                v9x_surface_page = (v9x_svga_read(V9X_SVGA_REG_FB_START) +
                                    V9X_SV3_WINDOW) / V9X_SV3_PAGE;
            } else {
                v9x_window = block;
                v9x_surface_page = v9x_block_page;
            }
            v9x_hex_key("Map", "SurfacePage", v9x_surface_page);
        }
    }
    v9x_text("Report", "Path",
             v9x_guest_backed ? "guest-backed" : "legacy");

    for (index = 0ul; index < V9X_SV3_WINDOW_WORDS; ++index) {
        v9x_saved[index] = v9x_window[index];
    }
    v9x_stage_clear();
    v9x_stage_flat();
    v9x_stage_gouraud();
    v9x_stage_texture();
    if (v9x_guest_backed && v9x_switch_given("/present")) {
        (void)QueryPerformanceFrequency(&v9x_ticks_per_second);
        v9x_stage_present(device, "Present", V9X_SV3_PRESENT_ROW,
                          V9X_SV3_PRESENT_SIDE, V9X_SV3_PRESENT_SIDE, 1ul,
                          V9X_SV3_PRESENT_HOLD);
        v9x_stage_present(device, "PresentFull", 0ul,
                          v9x_svga_read(V9X_SVGA_REG_WIDTH),
                          v9x_svga_read(V9X_SVGA_REG_HEIGHT),
                          V9X_SV3_PRESENT_FRAMES, 0ul);
    }
    v9x_clean_up(original);
    for (index = 0ul; index < V9X_SV3_WINDOW_WORDS; ++index) {
        v9x_window[index] = v9x_saved[index];
    }
    v9x_write_pictures();
    CloseHandle(device);

    executed = v9x_pictures[0][0] == V9X_SV3_COLOUR_CLEAR &&
               v9x_pictures[1][10ul * V9X_SV3_SIDE + 10ul] ==
                   V9X_SV3_COLOUR_FLAT;
    v9x_finish(executed ? "3D-EXECUTES" : "3D-NOT-EXECUTED",
               executed ? 0u : 2u);
}
