/*
 * V9XN34WR.EXE: NVIDIA GeForce FX 5200 (NV34) 2D engine write probe.
 *
 * Phase 4 of docs\plans\nvidia-nv34.md. Builds one op list per run and has
 * N34WR.VXD execute it; the VxD refuses any access outside its windows.
 * Writes C:\V9XDIAG\V9XN34WR.INI.
 *
 * Each run, in order:
 *   1. reads PMC_ENABLE, the PFIFO table registers, PGRAPH STATUS;
 *   2. saves the 64 KiB scratch window (video memory 8 MiB in) and fills it
 *      with a known pattern;
 *   3. xf86-video-nv's engine bring-up for NV_ARCH_30, in its order
 *      (nv_hw.c NVLoadStateExt, commit 8234bcee): PMC, the PFB tile
 *      regions, the RAMHT entries and objects in instance memory, PGRAPH,
 *      PFIFO channel 0 in DMA mode. Left out: its PTIMER writes (wrong
 *      offsets in the source, see nv34_2d.asm), the CRTC and PLL half;
 *   4. a push buffer at the top 128 KiB of video memory, as NVResetGraphics
 *      writes it: eight zero dwords, the eight subchannel binds, the
 *      surface (the scratch window, pitch 1024), pattern, rectangle and
 *      line formats, a solid pattern, ROP CCh, clipping off; then the
 *      draws; then PUT;
 *   5. waits for GET to reach PUT and PGRAPH STATUS to read 0 (NVSync);
 *   6. reads the scratch window and the interrupt registers back, and
 *      restores the window.
 *
 * Draws, at the given surface depth: fill A 40x5 at (8,2), and unless
 * /first, fill B 20x5 at (60,2) and a blit 80x7 from (4,1) to (120,1)
 * whose source covers both fills, as the RIVA 128 probe drew. The tool
 * models the expected bytes and counts bad pixels in each rectangle and
 * outside them.
 *
 *   (no switch)  one run at 8 bpp: the bring-up and fill A only.
 *   /all         three runs: 8, 16 (R5G6B5) and 32 bpp (X8R8G8B8), each
 *                with both fills and the blit.
 *   /argb        one run at 32 bpp in surface format 0Ah (A8R8G8B8),
 *                compared in all 32 bits.
 *   /overlap     8, 16 and 32 bpp (A8R8G8B8): fill A, then six blits
 *                whose source and destination overlap, one per direction,
 *                against a model that copies through a temporary. Any bad
 *                pixel, in any region, is a direction the engine gets
 *                wrong.
 *
 * The desktop is never drawn to and no display register is written; the
 * desktop mode does not matter. A hang costs the owner a power-cycle.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_N34WR_PATH      V9X_DIAG_PATH("V9XN34WR.INI")
#define V9X_N34WR_VXD       "\\\\.\\N34WR.VXD"
#define V9X_N34WR_MAGIC     0x52573433ul
#define V9X_N34WR_RUN       1u
#define V9X_OP_MAX          768u
#define V9X_BLOCK_DWORDS    16384u
#define V9X_HEADER_DWORDS   16u

/* Op codes, as nv34_2d.asm numbers them. */
#define V9X_OP_MMIO_READ    1ul
#define V9X_OP_MMIO_WRITE   2ul
#define V9X_OP_VRAM_BLOCK   6ul
#define V9X_OP_WAIT_MMIO    7ul
#define V9X_OP_SAVE         9ul
#define V9X_OP_RESTORE      10ul
#define V9X_OP_VRAM_PATTERN 11ul
#define V9X_OP_PRAMIN_WRITE 14ul
#define V9X_OP_MMIO_COPY    17ul
#define V9X_OP_MMIO_MODIFY  18ul
#define V9X_OP_PUSH_WRITE   19ul
#define V9X_OP_PUSH_FILL    21ul
#define V9X_TIMEOUT         0xfffffffful

#define V9X_ST_COMPLETE     0x00000010ul
#define V9X_ST_TIMEOUT      0x00000040ul

/* The card (docs\decisions\2026-12-06-nv34-register-probe.md): 128 MiB,
 * FbMapSize; xf86-video-nv's FbUsableSize on NV30 leaves the top 128 KiB
 * (nv_driver.c), where the push buffer goes. */
#define V9X_FB_MAP_SIZE     0x08000000ul
#define V9X_FB_USABLE_SIZE  (V9X_FB_MAP_SIZE - 0x00020000ul)

/* The scratch window: video memory 8 MiB in, 64 KiB, as a surface of
 * pitch 1024 bytes and 64 lines. */
#define V9X_SCRATCH_OFFSET  0x00800000ul
#define V9X_SCRATCH_DWORDS  16384ul
#define V9X_SCRATCH_PITCH   1024ul
#define V9X_PATTERN_SEED    0x13579bdful
#define V9X_PATTERN_STEP    0x9e3779b9ul

/* Push buffer layout (nv_xaa.c NVResetGraphics): SKIPS zero dwords, then a
 * bind per subchannel. Method headers are count << 18 | subchannel << 13 |
 * method (nv_local.h NVDmaStart); nv_dma.h's offsets carry the
 * subchannel. */
#define V9X_SKIPS           8ul
#define V9X_PUT             0x800040ul
#define V9X_GET             0x800044ul
#define V9X_PGRAPH_STATUS   0x400700ul
#define V9X_SURFACE_FORMAT  0x00000300ul
#define V9X_ROP_SET         0x00002300ul
#define V9X_PATTERN_FORMAT  0x00004300ul
#define V9X_PATTERN_COLOR_0 0x00004310ul
#define V9X_CLIP_POINT      0x00006300ul
#define V9X_LINE_FORMAT     0x00008300ul
#define V9X_BLIT_POINT_SRC  0x0000a300ul
#define V9X_RECT_FORMAT     0x0000c300ul
#define V9X_RECT_COLOR      0x0000c3fcul
#define V9X_RECT_RECTS      0x0000c400ul
#define V9X_ROP_COPY        0xccul

/* Registers read for the report. */
#define V9X_PMC_ENABLE      0x000200ul
#define V9X_PMC_INTR        0x000100ul
#define V9X_PFIFO_INTR      0x002100ul
#define V9X_PGRAPH_INTR     0x400100ul
#define V9X_PGRAPH_NSTATUS  0x400104ul
#define V9X_PGRAPH_NSOURCE  0x400108ul
#define V9X_DMA_STATE       0x003228ul
#define V9X_CACHE1_PUSH1    0x003204ul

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

/* One depth's formats (nv_xaa.c NVResetGraphics, nv_dma.h) and colours. */
struct v9x_depth {
    const char *name;
    DWORD bytes;
    DWORD surface;
    DWORD pattern;
    DWORD rect;
    DWORD line;
    DWORD colour_a;
    DWORD colour_b;
    DWORD mask;
};

static const struct v9x_depth v9x_depths[] = {
    { "8bpp", 1ul, 1ul, 3ul, 3ul, 3ul, 0x0000005aul, 0x000000c3ul,
      0x000000fful },
    { "16bpp", 2ul, 4ul, 1ul, 1ul, 1ul, 0x00007c1ful, 0x0000f81ful,
      0x0000fffful },
    { "32bpp", 4ul, 6ul, 3ul, 3ul, 3ul, 0x00ff00fful, 0xff123456ul,
      0x00fffffful },
    /* /argb: surface format 0Ah, A8R8G8B8 (nouveau's NV04 surface format
     * list, from memory, unchecked): whether it keeps the top byte that
     * format 6 writes as 0 (V9XBLTX at 1024x768x32, boot 5). Compared in
     * all 32 bits. */
    { "32bppA8R8G8B8", 4ul, 0x0aul, 3ul, 3ul, 3ul, 0x80ff00fful,
      0xff123456ul, 0xfffffffful }
};

/* The rectangles, in pixels. */
#define V9X_FILL_A_X 8ul
#define V9X_FILL_A_Y 2ul
#define V9X_FILL_A_W 40ul
#define V9X_FILL_A_H 5ul
#define V9X_FILL_B_X 60ul
#define V9X_FILL_B_Y 2ul
#define V9X_FILL_B_W 20ul
#define V9X_FILL_B_H 5ul
#define V9X_BLIT_SX  4ul
#define V9X_BLIT_SY  1ul
#define V9X_BLIT_DX  120ul
#define V9X_BLIT_DY  1ul
#define V9X_BLIT_W   80ul
#define V9X_BLIT_H   7ul

static struct v9x_request v9x_request;
static struct v9x_result v9x_result;
static DWORD v9x_model[V9X_SCRATCH_DWORDS];
static DWORD v9x_put_dwords;
static DWORD v9x_push_at;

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
    WritePrivateProfileStringA(section, key, value, V9X_N34WR_PATH);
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

/* Appends one op; returns its index. Callers stay well inside the list. */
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

static void v9x_write(DWORD offset, DWORD value)
{
    v9x_op(V9X_OP_MMIO_WRITE, offset, value, 0ul);
}

static DWORD v9x_read(DWORD offset)
{
    return v9x_op(V9X_OP_MMIO_READ, offset, 0ul, 0ul);
}

/* A PRAMIN word, by xf86-video-nv's index (PRAMIN = BAR0 + 710000h, so
 * index i is instance 10000h + 4i). */
static void v9x_pramin(DWORD index, DWORD value)
{
    v9x_op(V9X_OP_PRAMIN_WRITE, index * 4ul, value, 0ul);
}

static void v9x_push(DWORD value)
{
    v9x_op(V9X_OP_PUSH_WRITE, v9x_push_at * 4ul, value, 0ul);
    ++v9x_push_at;
}

static void v9x_method(DWORD tag, DWORD count)
{
    v9x_push((count << 18) | tag);
}

/* nv_hw.c NVLoadStateExt, the engine half for NV_ARCH_30. Line numbers
 * are that file's. */
static void v9x_bring_up(void)
{
    DWORD i;

    /* 945-947: PMC; the toggle resets PFIFO (bit 8) and PGRAPH (12). */
    v9x_write(0x000140ul, 0x00000000ul);
    v9x_write(0x000200ul, 0xffff00fful);
    v9x_write(0x000200ul, 0xfffffffful);

    /* 961-964: the eight PFB tile regions off, limit the whole memory. */
    for (i = 0ul; i < 8ul; ++i) {
        v9x_write(0x100240ul + i * 0x10ul, 0x00000000ul);
        v9x_write(0x100244ul + i * 0x10ul, V9X_FB_MAP_SIZE - 1ul);
    }

    /* 1068-1083: RAMHT, handles 80000010h-17h on channel 0, objects at
     * instance 1201h-1208h. */
    for (i = 0ul; i < 8ul; ++i) {
        v9x_pramin(i * 2ul, 0x80000010ul + i);
        v9x_pramin(i * 2ul + 1ul, 0x80011201ul + i);
    }

    /* 1084-1129: a DMA object over all of video memory (1200h), the
     * objects, and the push buffer's DMA object (1209h). Surfaces are
     * class 62h on NV10 and later; blit 9Fh where WaitVSyncPossible, which
     * nv_setup.c sets for NV10 and later. */
    v9x_pramin(0x800ul, 0x00003000ul);
    v9x_pramin(0x801ul, V9X_FB_MAP_SIZE - 1ul);
    v9x_pramin(0x802ul, 0x00000002ul);
    v9x_pramin(0x803ul, 0x00000002ul);
    v9x_pramin(0x804ul, 0x01008062ul);
    v9x_pramin(0x805ul, 0x00000000ul);
    v9x_pramin(0x806ul, 0x12001200ul);
    v9x_pramin(0x807ul, 0x00000000ul);
    v9x_pramin(0x808ul, 0x01008043ul);
    v9x_pramin(0x809ul, 0x00000000ul);
    v9x_pramin(0x80aul, 0x00000000ul);
    v9x_pramin(0x80bul, 0x00000000ul);
    v9x_pramin(0x80cul, 0x01008044ul);
    v9x_pramin(0x80dul, 0x00000002ul);
    v9x_pramin(0x80eul, 0x00000000ul);
    v9x_pramin(0x80ful, 0x00000000ul);
    v9x_pramin(0x810ul, 0x01008019ul);
    v9x_pramin(0x811ul, 0x00000000ul);
    v9x_pramin(0x812ul, 0x00000000ul);
    v9x_pramin(0x813ul, 0x00000000ul);
    v9x_pramin(0x814ul, 0x0100a05cul);
    v9x_pramin(0x815ul, 0x00000000ul);
    v9x_pramin(0x816ul, 0x00000000ul);
    v9x_pramin(0x817ul, 0x00000000ul);
    v9x_pramin(0x818ul, 0x0100809ful);
    v9x_pramin(0x819ul, 0x00000000ul);
    v9x_pramin(0x81aul, 0x12001200ul);
    v9x_pramin(0x81bul, 0x00000000ul);
    v9x_pramin(0x81cul, 0x0100804aul);
    v9x_pramin(0x81dul, 0x00000002ul);
    v9x_pramin(0x81eul, 0x00000000ul);
    v9x_pramin(0x81ful, 0x00000000ul);
    v9x_pramin(0x820ul, 0x01018077ul);
    v9x_pramin(0x821ul, 0x00000000ul);
    v9x_pramin(0x822ul, 0x12001200ul);
    v9x_pramin(0x823ul, 0x00000000ul);
    v9x_pramin(0x824ul, 0x00003002ul);
    v9x_pramin(0x825ul, 0x00007ffful);
    v9x_pramin(0x826ul, V9X_FB_USABLE_SIZE | 0x00000002ul);
    v9x_pramin(0x827ul, 0x00000002ul);

    /* 1166-1175: PGRAPH, NV10 and later. */
    v9x_write(0x400080ul, 0xfffffffful);
    v9x_write(0x400080ul, 0x00000000ul);
    v9x_write(0x400140ul, 0x00000000ul);
    v9x_write(0x400100ul, 0xfffffffful);
    v9x_write(0x400144ul, 0x10010100ul);
    v9x_write(0x400714ul, 0xfffffffful);
    v9x_write(0x400720ul, 0x00000001ul);
    v9x_op(V9X_OP_MMIO_MODIFY, 0x400710ul, 0x0007ff00ul, 0x00020100ul);

    /* 1265-1271: NV_ARCH_30. */
    v9x_write(0x400084ul, 0x40108700ul);
    v9x_write(0x400890ul, 0x00140000ul);
    v9x_write(0x40008cul, 0xf00e0431ul);
    v9x_write(0x400090ul, 0x00008000ul);
    v9x_write(0x400610ul, 0xf04b1f36ul);
    v9x_write(0x400b80ul, 0x1002d888ul);
    v9x_write(0x400b88ul, 0x62ff007ful);

    /* 1301-1303: PGRAPH's two copies of the PFB tile registers. */
    for (i = 0ul; i < 32ul; ++i) {
        v9x_op(V9X_OP_MMIO_COPY, 0x100240ul + i * 4ul, 0x400900ul + i * 4ul,
               0ul);
        v9x_op(V9X_OP_MMIO_COPY, 0x100240ul + i * 4ul, 0x406900ul + i * 4ul,
               0ul);
    }

    /* 1362-1376: PFB_CONFIG into PGRAPH, directly and through the pipe
     * port; offsets and limits. */
    v9x_op(V9X_OP_MMIO_COPY, 0x100200ul, 0x4009a4ul, 0ul);
    v9x_op(V9X_OP_MMIO_COPY, 0x100204ul, 0x4009a8ul, 0ul);
    v9x_write(0x400750ul, 0x00ea0000ul);
    v9x_op(V9X_OP_MMIO_COPY, 0x100200ul, 0x400754ul, 0ul);
    v9x_write(0x400750ul, 0x00ea0004ul);
    v9x_op(V9X_OP_MMIO_COPY, 0x100204ul, 0x400754ul, 0ul);
    v9x_write(0x400820ul, 0x00000000ul);
    v9x_write(0x400824ul, 0x00000000ul);
    v9x_write(0x400864ul, V9X_FB_MAP_SIZE - 1ul);
    v9x_write(0x400868ul, V9X_FB_MAP_SIZE - 1ul);
    v9x_write(0x400b20ul, 0x00000000ul);
    v9x_write(0x400b04ul, 0xfffffffful);

    /* 1379-1382: clipping. */
    v9x_write(0x40053cul, 0x00000000ul);
    v9x_write(0x400540ul, 0x00000000ul);
    v9x_write(0x400544ul, 0x00007ffful);
    v9x_write(0x400548ul, 0x00007ffful);

    /* 1384-1419: PFIFO, channel 0 in DMA mode on the push buffer's DMA
     * object (instance 1209h); RAMHT at 10000h (search 128), RAMFC
     * 11000h, RAMRO 11200h. */
    v9x_write(0x002500ul, 0x00000000ul);
    v9x_write(0x002504ul, 0x00000001ul);
    v9x_write(0x003200ul, 0x00000000ul);
    v9x_write(0x003250ul, 0x00000000ul);
    v9x_write(0x003204ul, 0x00000100ul);
    v9x_write(0x003240ul, 0x00000000ul);
    v9x_write(0x003244ul, 0x00000000ul);
    v9x_write(0x00322cul, 0x00001209ul);
    v9x_write(0x003000ul, 0x00000000ul);
    v9x_write(0x003050ul, 0x00000000ul);
    v9x_write(0x002210ul, 0x03000100ul);
    v9x_write(0x002214ul, 0x00000110ul);
    v9x_write(0x002218ul, 0x00000112ul);
    v9x_write(0x00250cul, 0x0000fffful);
    v9x_write(0x003258ul, 0x0000fffful);
    v9x_write(0x002140ul, 0x00000000ul);
    v9x_write(0x002100ul, 0xfffffffful);
    v9x_write(0x003054ul, 0x00000001ul);
    v9x_write(0x003230ul, 0x00000000ul);
    v9x_write(0x003280ul, 0x00000000ul);
    v9x_write(0x003224ul, 0x000f0078ul);
    v9x_write(0x003220ul, 0x00000001ul);
    v9x_write(0x003200ul, 0x00000001ul);
    v9x_write(0x003250ul, 0x00000001ul);
    v9x_write(0x003254ul, 0x00000001ul);
    v9x_write(0x002500ul, 0x00000001ul);
}

/*
 * /overlap: blits whose source and destination overlap within the scratch
 * surface, one in each direction, applied in order after fill A. The model
 * copies each through a temporary, which is what a correct overlapping
 * copy produces whatever order the engine walks in.
 */
struct v9x_overlap_blit {
    DWORD sx;
    DWORD sy;
    DWORD w;
    DWORD h;
    DWORD dx;
    DWORD dy;
};

static const struct v9x_overlap_blit v9x_overlap_blits[] = {
    { 10ul, 10ul, 60ul, 20ul, 14ul, 12ul },  /* down and right */
    { 14ul, 12ul, 60ul, 20ul,  8ul,  8ul },  /* up and left    */
    { 20ul, 30ul, 50ul, 15ul, 20ul, 34ul },  /* down only      */
    { 20ul, 30ul, 50ul, 15ul, 26ul, 30ul },  /* right only     */
    { 40ul, 40ul, 50ul, 10ul, 36ul, 40ul },  /* left only      */
    { 40ul, 45ul, 50ul, 10ul, 40ul, 41ul }   /* up only        */
};

#define V9X_OVERLAP_COUNT \
    (sizeof(v9x_overlap_blits) / sizeof(v9x_overlap_blits[0]))

static int v9x_overlap_mode;

/* The model's temporary: the largest overlap blit is 60x20. */
#define V9X_OVERLAP_TEMP_W 64ul
#define V9X_OVERLAP_TEMP_H 24ul
static DWORD v9x_overlap_temp[V9X_OVERLAP_TEMP_W * V9X_OVERLAP_TEMP_H];

/* nv_xaa.c NVResetGraphics and the draws, into the push buffer. */
static void v9x_build_push(const struct v9x_depth *depth, int first)
{
    DWORD s;

    v9x_push_at = 0ul;
    v9x_op(V9X_OP_PUSH_FILL, 0ul, V9X_SKIPS, 0ul);
    v9x_push_at = V9X_SKIPS;
    for (s = 0ul; s < 8ul; ++s) {
        v9x_push(0x00040000ul | (s << 13));
        v9x_push(0x80000010ul + s);
    }

    v9x_method(V9X_SURFACE_FORMAT, 4ul);
    v9x_push(depth->surface);
    v9x_push(V9X_SCRATCH_PITCH | (V9X_SCRATCH_PITCH << 16));
    v9x_push(V9X_SCRATCH_OFFSET);
    v9x_push(V9X_SCRATCH_OFFSET);
    v9x_method(V9X_PATTERN_FORMAT, 1ul);
    v9x_push(depth->pattern);
    v9x_method(V9X_RECT_FORMAT, 1ul);
    v9x_push(depth->rect);
    v9x_method(V9X_LINE_FORMAT, 1ul);
    v9x_push(depth->line);
    /* NVSetRopSolid from an invalid ROP: a solid pattern, then GXcopy. */
    v9x_method(V9X_PATTERN_COLOR_0, 4ul);
    v9x_push(0xfffffffful);
    v9x_push(0xfffffffful);
    v9x_push(0xfffffffful);
    v9x_push(0xfffffffful);
    v9x_method(V9X_ROP_SET, 1ul);
    v9x_push(V9X_ROP_COPY);
    /* NVDisableClipping. */
    v9x_method(V9X_CLIP_POINT, 2ul);
    v9x_push(0x00000000ul);
    v9x_push(0x7fff7ffful);

    /* NVSubsequentSolidFillRect: x << 16 | y, w << 16 | h. */
    v9x_method(V9X_RECT_COLOR, 1ul);
    v9x_push(depth->colour_a);
    v9x_method(V9X_RECT_RECTS, 2ul);
    v9x_push((V9X_FILL_A_X << 16) | V9X_FILL_A_Y);
    v9x_push((V9X_FILL_A_W << 16) | V9X_FILL_A_H);
    if (v9x_overlap_mode) {
        for (s = 0ul; s < V9X_OVERLAP_COUNT; ++s) {
            v9x_method(V9X_BLIT_POINT_SRC, 3ul);
            v9x_push((v9x_overlap_blits[s].sy << 16) | v9x_overlap_blits[s].sx);
            v9x_push((v9x_overlap_blits[s].dy << 16) | v9x_overlap_blits[s].dx);
            v9x_push((v9x_overlap_blits[s].h << 16) | v9x_overlap_blits[s].w);
        }
    } else if (!first) {
        v9x_method(V9X_RECT_COLOR, 1ul);
        v9x_push(depth->colour_b);
        v9x_method(V9X_RECT_RECTS, 2ul);
        v9x_push((V9X_FILL_B_X << 16) | V9X_FILL_B_Y);
        v9x_push((V9X_FILL_B_W << 16) | V9X_FILL_B_H);
        /* NVSubsequentScreenToScreenCopy: y << 16 | x. */
        v9x_method(V9X_BLIT_POINT_SRC, 3ul);
        v9x_push((V9X_BLIT_SY << 16) | V9X_BLIT_SX);
        v9x_push((V9X_BLIT_DY << 16) | V9X_BLIT_DX);
        v9x_push((V9X_BLIT_H << 16) | V9X_BLIT_W);
    }
    v9x_put_dwords = v9x_push_at;
}

/* The scratch window as bytes, little-endian, in the model. */
static DWORD v9x_pixel_get(const DWORD *dwords, DWORD bytes, DWORD x, DWORD y)
{
    const BYTE *base = (const BYTE *)dwords;
    DWORD at = y * V9X_SCRATCH_PITCH + x * bytes;
    DWORD value = 0ul;
    DWORD i;

    for (i = 0ul; i < bytes; ++i) {
        value |= (DWORD)base[at + i] << (i * 8u);
    }
    return value;
}

static void v9x_pixel_set(DWORD *dwords, DWORD bytes, DWORD x, DWORD y,
                          DWORD value)
{
    BYTE *base = (BYTE *)dwords;
    DWORD at = y * V9X_SCRATCH_PITCH + x * bytes;
    DWORD i;

    for (i = 0ul; i < bytes; ++i) {
        base[at + i] = (BYTE)(value >> (i * 8u));
    }
}

static void v9x_model_fill(DWORD bytes, DWORD x0, DWORD y0, DWORD w, DWORD h,
                           DWORD colour)
{
    DWORD x;
    DWORD y;

    for (y = y0; y < y0 + h; ++y) {
        for (x = x0; x < x0 + w; ++x) {
            v9x_pixel_set(v9x_model, bytes, x, y, colour);
        }
    }
}

static void v9x_build_model(const struct v9x_depth *depth, int first)
{
    DWORD i;
    DWORD x;
    DWORD y;
    DWORD value = V9X_PATTERN_SEED;

    for (i = 0ul; i < V9X_SCRATCH_DWORDS; ++i) {
        v9x_model[i] = value;
        value += V9X_PATTERN_STEP;
    }
    v9x_model_fill(depth->bytes, V9X_FILL_A_X, V9X_FILL_A_Y, V9X_FILL_A_W,
                   V9X_FILL_A_H, depth->colour_a);
    if (v9x_overlap_mode) {
        for (i = 0ul; i < V9X_OVERLAP_COUNT; ++i) {
            const struct v9x_overlap_blit *b = &v9x_overlap_blits[i];

            for (y = 0ul; y < b->h; ++y) {
                for (x = 0ul; x < b->w; ++x) {
                    v9x_overlap_temp[y * V9X_OVERLAP_TEMP_W + x] =
                        v9x_pixel_get(v9x_model, depth->bytes, b->sx + x,
                                      b->sy + y);
                }
            }
            for (y = 0ul; y < b->h; ++y) {
                for (x = 0ul; x < b->w; ++x) {
                    v9x_pixel_set(v9x_model, depth->bytes, b->dx + x,
                                  b->dy + y,
                                  v9x_overlap_temp[y * V9X_OVERLAP_TEMP_W +
                                                   x]);
                }
            }
        }
        return;
    }
    if (first) {
        return;
    }
    v9x_model_fill(depth->bytes, V9X_FILL_B_X, V9X_FILL_B_Y, V9X_FILL_B_W,
                   V9X_FILL_B_H, depth->colour_b);
    /* The source and destination do not overlap: copy in any order. */
    for (y = 0ul; y < V9X_BLIT_H; ++y) {
        for (x = 0ul; x < V9X_BLIT_W; ++x) {
            v9x_pixel_set(v9x_model, depth->bytes, V9X_BLIT_DX + x,
                          V9X_BLIT_DY + y,
                          v9x_pixel_get(v9x_model, depth->bytes,
                                        V9X_BLIT_SX + x, V9X_BLIT_SY + y));
        }
    }
}

static int v9x_inside(DWORD x, DWORD y, DWORD x0, DWORD y0, DWORD w, DWORD h)
{
    return x >= x0 && x < x0 + w && y >= y0 && y < y0 + h;
}

/*
 * Bad pixels by region: 0 fill A, 1 fill B, 2 the blit destination, 3
 * elsewhere; raw and under the depth's colour mask. The first bad pixel of
 * each region is recorded.
 */
static void v9x_compare(const char *section, const struct v9x_depth *depth,
                        const DWORD *read)
{
    static const char * const names[4] = {
        "FillA", "FillB", "Blit", "Outside"
    };
    DWORD bad[4] = { 0ul, 0ul, 0ul, 0ul };
    DWORD masked[4] = { 0ul, 0ul, 0ul, 0ul };
    DWORD first_at[4] = { 0ul, 0ul, 0ul, 0ul };
    DWORD first_got[4] = { 0ul, 0ul, 0ul, 0ul };
    DWORD first_want[4] = { 0ul, 0ul, 0ul, 0ul };
    DWORD width = V9X_SCRATCH_PITCH / depth->bytes;
    DWORD lines = (V9X_SCRATCH_DWORDS * 4ul) / V9X_SCRATCH_PITCH;
    DWORD x;
    DWORD y;
    DWORD region;
    DWORD got;
    DWORD want;
    char key[32];
    int r;

    for (y = 0ul; y < lines; ++y) {
        for (x = 0ul; x < width; ++x) {
            if (v9x_inside(x, y, V9X_FILL_A_X, V9X_FILL_A_Y, V9X_FILL_A_W,
                           V9X_FILL_A_H)) {
                region = 0ul;
            } else if (v9x_inside(x, y, V9X_FILL_B_X, V9X_FILL_B_Y,
                                  V9X_FILL_B_W, V9X_FILL_B_H)) {
                region = 1ul;
            } else if (v9x_inside(x, y, V9X_BLIT_DX, V9X_BLIT_DY, V9X_BLIT_W,
                                  V9X_BLIT_H)) {
                region = 2ul;
            } else {
                region = 3ul;
            }
            got = v9x_pixel_get(read, depth->bytes, x, y);
            want = v9x_pixel_get(v9x_model, depth->bytes, x, y);
            if (got == want) {
                continue;
            }
            if (bad[region] == 0ul) {
                first_at[region] = (y << 16) | x;
                first_got[region] = got;
                first_want[region] = want;
            }
            ++bad[region];
            if ((got & depth->mask) != (want & depth->mask)) {
                ++masked[region];
            }
        }
    }
    for (r = 0; r < 4; ++r) {
        lstrcpyA(key, names[r]);
        lstrcatA(key, "Bad");
        v9x_number(section, key, bad[r]);
        lstrcpyA(key, names[r]);
        lstrcatA(key, "BadMasked");
        v9x_number(section, key, masked[r]);
        if (bad[r] != 0ul) {
            lstrcpyA(key, names[r]);
            lstrcatA(key, "FirstYX");
            v9x_key(section, key, first_at[r]);
            lstrcpyA(key, names[r]);
            lstrcatA(key, "FirstGot");
            v9x_key(section, key, first_got[r]);
            lstrcpyA(key, names[r]);
            lstrcatA(key, "FirstWant");
            v9x_key(section, key, first_want[r]);
        }
    }
}

/* One DIOC run of v9x_request. Returns nonzero when the VxD answered. */
static int v9x_call(const char *section)
{
    HANDLE device;
    DWORD returned = 0ul;
    BOOL ok;

    device = CreateFileA(V9X_N34WR_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_text(section, "Result", "VXD-LOAD-FAILED");
        v9x_key(section, "LoadError", GetLastError());
        return 0;
    }
    ok = DeviceIoControl(device, V9X_N34WR_RUN, &v9x_request,
                         sizeof(DWORD) + v9x_request.count *
                         sizeof(struct v9x_op),
                         &v9x_result, sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_N34WR_MAGIC) {
        v9x_text(section, "Result", "DIOC-FAILED");
        v9x_key(section, "Returned", returned);
        return 0;
    }
    return 1;
}

static void v9x_record_op(const char *section, const char *key, DWORD index)
{
    if (index < v9x_result.executed) {
        v9x_key(section, key, v9x_result.op_results[index]);
    } else {
        v9x_text(section, key, "not-reached");
    }
}

/* One run at one depth. Returns nonzero when it completed without a
 * timeout, so a failed run stops the series. */
static int v9x_run(const struct v9x_depth *depth, int first)
{
    const char *section = depth->name;
    DWORD before_enable;
    DWORD before_ramht;
    DWORD before_status;
    DWORD after_put;
    DWORD wait_get;
    DWORD wait_idle;
    DWORD after_get;
    DWORD after_state;
    DWORD after_push1;
    DWORD after_status;
    DWORD after_pmc_intr;
    DWORD after_pfifo_intr;
    DWORD after_pgraph_intr;
    DWORD after_nstatus;
    DWORD after_nsource;
    DWORD block;

    v9x_request.count = 0ul;
    before_enable = v9x_read(V9X_PMC_ENABLE);
    before_ramht = v9x_read(0x002210ul);
    before_status = v9x_read(V9X_PGRAPH_STATUS);

    v9x_op(V9X_OP_SAVE, 0ul, 0ul, 0ul);
    v9x_op(V9X_OP_VRAM_PATTERN, 0ul, V9X_SCRATCH_DWORDS, V9X_PATTERN_SEED);

    v9x_bring_up();
    v9x_build_push(depth, first);
    after_put = v9x_op(V9X_OP_MMIO_WRITE, V9X_PUT, v9x_put_dwords * 4ul,
                       0ul);
    wait_get = v9x_op(V9X_OP_WAIT_MMIO, V9X_GET, 0xfffffffful,
                      v9x_put_dwords * 4ul);
    wait_idle = v9x_op(V9X_OP_WAIT_MMIO, V9X_PGRAPH_STATUS, 0xfffffffful,
                       0ul);

    after_get = v9x_read(V9X_GET);
    after_state = v9x_read(V9X_DMA_STATE);
    after_push1 = v9x_read(V9X_CACHE1_PUSH1);
    after_status = v9x_read(V9X_PGRAPH_STATUS);
    after_pmc_intr = v9x_read(V9X_PMC_INTR);
    after_pfifo_intr = v9x_read(V9X_PFIFO_INTR);
    after_pgraph_intr = v9x_read(V9X_PGRAPH_INTR);
    after_nstatus = v9x_read(V9X_PGRAPH_NSTATUS);
    after_nsource = v9x_read(V9X_PGRAPH_NSOURCE);
    block = v9x_op(V9X_OP_VRAM_BLOCK, 0ul, V9X_SCRATCH_DWORDS, 0ul);
    v9x_op(V9X_OP_RESTORE, 0ul, 0ul, 0ul);

    v9x_number(section, "Ops", v9x_request.count);
    v9x_number(section, "PutDwords", v9x_put_dwords);
    if (v9x_request.count >= V9X_OP_MAX) {
        v9x_text(section, "Result", "OP-LIST-FULL");
        return 0;
    }
    if (!v9x_call(section)) {
        return 0;
    }

    v9x_key(section, "Status", v9x_result.status);
    v9x_key(section, "Boot0", v9x_result.boot0);
    v9x_number(section, "Executed", v9x_result.executed);
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_number(section, "RefusedAt", v9x_result.refused);
    }
    v9x_record_op(section, "BeforePmcEnable", before_enable);
    v9x_record_op(section, "BeforeRamht", before_ramht);
    v9x_record_op(section, "BeforePgraphStatus", before_status);
    (void)after_put;
    v9x_record_op(section, "WaitGetReads", wait_get);
    v9x_record_op(section, "WaitIdleReads", wait_idle);
    v9x_record_op(section, "AfterGet", after_get);
    v9x_record_op(section, "AfterDmaState", after_state);
    v9x_record_op(section, "AfterCache1Push1", after_push1);
    v9x_record_op(section, "AfterPgraphStatus", after_status);
    v9x_record_op(section, "AfterPmcIntr", after_pmc_intr);
    v9x_record_op(section, "AfterPfifoIntr", after_pfifo_intr);
    v9x_record_op(section, "AfterPgraphIntr", after_pgraph_intr);
    v9x_record_op(section, "AfterPgraphNstatus", after_nstatus);
    v9x_record_op(section, "AfterPgraphNsource", after_nsource);

    if (block < v9x_result.executed &&
        v9x_result.block_used >= V9X_SCRATCH_DWORDS) {
        v9x_build_model(depth, first);
        v9x_compare(section, depth, v9x_result.block);
    } else {
        v9x_text(section, "Compare", "no-readback");
    }

    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_text(section, "Result", "REFUSED");
        return 0;
    }
    if ((v9x_result.status & V9X_ST_TIMEOUT) != 0ul) {
        v9x_text(section, "Result", "TIMEOUT");
        return 0;
    }
    v9x_text(section, "Result", "COMPLETE");
    return 1;
}

static void v9x_finish(const char *result, UINT code)
{
    v9x_text("Report", "Result", result);
    WritePrivateProfileStringA(0, 0, 0, V9X_N34WR_PATH);
    ExitProcess(code);
}

void __stdcall V9xNv34WriteEntry(void)
{
    int all = v9x_switch_given("/all");
    DWORD index;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_N34WR_PATH);
    v9x_text("Report", "Tool", "V9XN34WR");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_text("Report", "Access", "nv34-2d-engine-writes");
    v9x_text("Report", "Mode", all ? "all" : "first");

    if (v9x_switch_given("/overlap")) {
        /* 8 and 16 bpp, and 32 bpp in A8R8G8B8, the format copies use. */
        static const DWORD depths[] = { 0ul, 1ul, 3ul };

        v9x_overlap_mode = 1;
        v9x_text("Report", "Mode", "overlap");
        for (index = 0ul; index < 3ul; ++index) {
            if (!v9x_run(&v9x_depths[depths[index]], 0)) {
                v9x_finish("STOPPED", 2u);
            }
        }
        v9x_finish("COMPLETE", 0u);
    }
    if (v9x_switch_given("/argb")) {
        v9x_text("Report", "Mode", "argb");
        if (!v9x_run(&v9x_depths[3], 0)) {
            v9x_finish("STOPPED", 2u);
        }
        v9x_finish("COMPLETE", 0u);
    }
    if (!all) {
        if (!v9x_run(&v9x_depths[0], 1)) {
            v9x_finish("STOPPED", 2u);
        }
        v9x_finish("COMPLETE", 0u);
    }
    for (index = 0ul; index < 3ul; ++index) {
        if (!v9x_run(&v9x_depths[index], 0)) {
            v9x_finish("STOPPED", 2u);
        }
    }
    v9x_finish("COMPLETE", 0u);
}
