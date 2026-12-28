/*
 * V9XGAFW.EXE: whether a GeForce RTX 3080 (GA102) runs a file NVIDIA signed
 * when Windows 98 hands it over. "What 3D would need" in
 * docs\plans\nvidia-ga102-rtx3080.md.
 *
 * The first file nouveau runs on this chip is nvdec/scrubber.bin: the video
 * decoder's small processor (a "falcon") checks its signature, runs it, and
 * it unlocks the memory range the BIOS left protected. Its success is one
 * bit, 1FA80Ch bit 4, that only the signed file can clear, and it involves
 * neither the graphics engine nor the display. If this does not run,
 * nothing later in the chain can.
 *
 *   /state   reads the processors, the fuses and the protection. No writes.
 *   /scrub   /state, then loads SCRUBBER.BIN from the program's folder,
 *            starts it and reads what it left. Writes the card.
 *   /acr     /scrub if the memory is still locked, then the secure loader:
 *            AHESASC.BIN on SEC2 checks an image of the three programs the
 *            graphics engine needs and copies it into a region only signed
 *            programs can write; ASB.BIN on the GSP then prepares SEC2.
 *            It starts none of the three. Writes the card, and 256 KiB of
 *            video memory at 128 MiB. Once a boot.
 *   /start   resets the graphics engine, does all of /acr, then starts
 *            SEC2's program, has it load the graphics engine's two
 *            processors (FECS and GPCCS) and starts those. Draws nothing.
 *            Leaves them running: restart afterwards. Once a boot.
 *   /setup   /start with the whole of nouveau's engine set-up, then makes
 *            the first drawing state: a memory map, NVIDIA's lists, FECS
 *            told to save the result, twice, compared. Writes 14 MiB of
 *            video memory from 130 MiB. Draws nothing. Restart afterwards.
 *            Step 1 of docs\plans\nvidia-ga102-3d.md.
 *   /draw    /setup with one drawing state instead of two, then a channel
 *            of our own on the graphics engine with a copy of it: a word
 *            written by the host unit, rectangles filled by the 2D class
 *            and cleared by the 3D class in 64 KiB surfaces at 130 MiB,
 *            10,000 of them, every pixel compared; stopped, and all but
 *            the 10,000 done again. Nothing reaches the screen. Restart
 *            afterwards. Step 2 of the same plan.
 *   /triangle  /draw's channel, twice, with triangles in place of its
 *            rectangles: our two shaders, one colour, smooth colours, with
 *            and without perspective, a texture, a tiled surface with a Z
 *            buffer, that copied to a linear one, and 10,000 random ones.
 *            The CPU draws each picture too and compares every pixel; what
 *            the card drew is saved as .BMP files beside the report.
 *            Nothing reaches the screen. Restart afterwards. Step 3.
 *   /look    the units present, BAR1's size, the interrupts allowed, and
 *            how much of the memory from 16 to 144 MiB is not zero. No
 *            writes.
 *   /keep    copies the two states /setup left in video memory to
 *            STATEA.BIN and STATEB.BIN. Same boot as /setup. Writes
 *            nothing to the card.
 *   /parse   reads the three signed files and reports the last one's
 *            layout. Any machine.
 *   /image   builds the image and prints the sum of each 4 KiB. Any
 *            machine.
 *   /load    loads the VxD with an empty list. Any machine; without the
 *            card the VxD must say it found none.
 *
 * The .BIN files are NVIDIA's, under linux-firmware's LICENCE.nvidia: they
 * are not in this repository and not ours to hand out. The program changes
 * nothing in them but the place for the signature and, in the loader, the
 * address of the region, as nouveau does.
 *
 * The steps are nouveau's (Linux master, read 2026-12-27): nvkm_falcon_reset
 * (falcon/gm200.c), ga102_flcn_fw_load and ga102_flcn_fw_boot
 * (falcon/ga102.c), the signature choice of falcon/ga100.c. Writes
 * C:\V9XDIAG\V9XGAFW.INI, and V9XGAFW.LOG through the disk cache, so a hang
 * leaves the step it happened in.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/types.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/ga102_chan.h"
#include "velocity9x/ga102_3d.h"
#include "velocity9x/ga102_gr.h"
#include "velocity9x/ga102_wpr.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_GAFW_PATH        V9X_DIAG_PATH("V9XGAFW.INI")
#define V9X_GAFW_LOG         V9X_DIAG_PATH("V9XGAFW.LOG")
#define V9X_GAFW_VXD         "\\\\.\\GAFW.VXD"
#define V9X_GA102_ID         0x221610deul

/* The op list and result, as ga102_firmware_probe.asm lays them out. */
#define V9X_GAFW_MAGIC       0x57464147ul
#define V9X_GAFW_RUN         1u
#define V9X_GAFW_OP_MAX      512u
#define V9X_GAFW_BLOCK       0x4000u
#define V9X_GAFW_DATA        0x8000u
#define V9X_GAFW_HEADER      16u

#define V9X_OP_MMIO_READ     1ul
#define V9X_OP_MMIO_WRITE    2ul
#define V9X_OP_VRAM_DATA     3ul
#define V9X_OP_VRAM_BLOCK    6ul
#define V9X_OP_WAIT_MMIO     7ul
#define V9X_OP_DELAY         9ul
#define V9X_OP_SOURCE        10ul
#define V9X_OP_RESET         11ul
#define V9X_OP_VIDEO_DATA    12ul
#define V9X_OP_VIDEO_BLOCK   13ul
#define V9X_OP_MASK          14ul
#define V9X_OP_COPY          15ul
#define V9X_OP_VIDEO_FILL    16ul
#define V9X_OP_LOOK          17ul
#define V9X_OP_WAIT_STUCK    18ul
#define V9X_OP_VIDEO_WAIT    19ul
#define V9X_OP_TIMEOUT       0xfffffffful

#define V9X_ST_FOUND         0x00000001ul
#define V9X_ST_COMPLETE      0x00000010ul

struct v9x_gafw_request {
    v9x_u32 count;
    v9x_u32 ops[V9X_GAFW_OP_MAX][4];
    v9x_u32 data_count;
    v9x_u32 data[V9X_GAFW_DATA];
};

struct v9x_gafw_result {
    v9x_u32 magic;
    v9x_u32 status;
    v9x_u32 id;
    v9x_u32 bar0;
    v9x_u32 unused[2];
    v9x_u32 boot0;
    v9x_u32 done;
    v9x_u32 refused_at;
    v9x_u32 config;
    v9x_u32 block_used;
    v9x_u32 buffer_phys;
    v9x_u32 reserved[4];
    v9x_u32 results[V9X_GAFW_OP_MAX];
    v9x_u32 block[V9X_GAFW_BLOCK];
};

typedef char v9x_gafw_header_matches[
    offsetof(struct v9x_gafw_result, results) ==
    sizeof(DWORD) * V9X_GAFW_HEADER ? 1 : -1];

/* The protection register, and the bit the file clears (tu102_fb.c). */
#define V9X_MEM_LOCK         0x1fa80cul
#define V9X_MEM_LOCKED       0x00000010ul
#define V9X_PMC_ENGINES      0x000600ul
#define V9X_NVDEC_BIT        0x00008000ul

/* A processor's registers, from its base and from its second block, which
 * for NVDEC is at + 1C00h (engine/nvdec/ga102.c). */
#define V9X_NVDEC            0x848000ul
#define V9X_NVDEC_2          (V9X_NVDEC + 0x1c00ul)
#define V9X_FL_IRQMCLR       0x014ul
#define V9X_FL_MAILBOX0      0x040ul
#define V9X_FL_MAILBOX1      0x044ul
#define V9X_FL_ITFEN         0x048ul
#define V9X_FL_IDENTITY      0x084ul
#define V9X_FL_HWCFG2        0x0f4ul
#define V9X_FL_CPUCTL        0x100ul
#define V9X_FL_BOOTVEC       0x104ul
#define V9X_FL_HWCFG         0x108ul
#define V9X_FL_DMACTL        0x10cul
#define V9X_FL_DMA_DEST      0x114ul
#define V9X_FL_DMA_COMMAND   0x118ul
#define V9X_FL_DMA_OFFSET    0x11cul
#define V9X_FL_DMA_HIGH      0x128ul
#define V9X_FL_SCTL          0x240ul
#define V9X_FL_TARGET        0x600ul
#define V9X_FL_624           0x624ul
#define V9X_F2_ALGORITHM     0x180ul
#define V9X_F2_UCODE         0x198ul
#define V9X_F2_ENGINE        0x19cul
#define V9X_F2_SIGNATURE     0x210ul
#define V9X_F2_SELECT        0x668ul
#define V9X_F2_SELECT_RISCV  0x00000010ul
#define V9X_FL_RESET         0x3c0ul

#define V9X_FL_MEM_CLEARING  0x00001000ul
#define V9X_FL_START         0x00000002ul
#define V9X_FL_HALTED        0x00000010ul
#define V9X_FL_DMA_IDLE      0x00000002ul
/* 256 bytes a transfer; into code memory, marked secure; into data. */
#define V9X_DMA_BYTES        256ul
#define V9X_TRANSFERS        64ul     /* in one op list */
#define V9X_DMA_CODE         0x00000614ul
#define V9X_DMA_DATA         0x00000600ul
/* Physical addresses, coherent system memory. */
#define V9X_TARGET_MASK      0x00010007ul
#define V9X_TARGET_SYSTEM    0x00000005ul

/* The last stage: SEC2's start and queues (engine/sec2/ga102.c), the
 * graphics engine's processors (engine/gr/gf100.c). */
#define V9X_SEC2             0x840000ul
#define V9X_FECS             0x409000ul
#define V9X_GPCCS            0x41a000ul
#define V9X_FALCON_FECS      2ul
#define V9X_FALCON_GPCCS     3ul
#define V9X_FL_CPUCTL_ALIAS  0x130ul
#define V9X_FL_ALIAS         0x00000040ul
#define V9X_SEC2_COMMAND_HEAD 0x840c00ul
#define V9X_SEC2_MESSAGE_HEAD 0x840c80ul
#define V9X_SEC2_MESSAGE     0x00000040ul  /* its interrupt */
#define V9X_SEC2_EMEM        0x01000000ul
#define V9X_SEC2_UNIT_ACR    7ul
#define V9X_LOAD_BYTES       24ul
#define V9X_MESSAGE_WORDS    32u
#define V9X_POLL_ROUNDS      40ul
#define V9X_POLL_READS       50ul
#define V9X_RESET_GRAPHICS   4ul     /* the VxD's reset op; + 1 is on */

#define V9X_FW_MAGIC         0x000010deul
#define V9X_FW_FILE_MAX      0x10000ul

/* The image in video memory, then the region it is copied to: GAFW.VXD's
 * window of BAR1. */
#define V9X_WPR_SHADOW       0x08000000ul
#define V9X_WPR_BASE         (V9X_WPR_SHADOW + V9X_WPR_BYTES)
#define V9X_WPR_START_REG    0x1fa81cul
#define V9X_WPR_END_REG      0x1fa820ul
#define V9X_VIDEO_STEP       0x10000ul

/* What /setup gives the engine to work in, past the region above: from its
 * start, the channel structures, a second instance block, two drawing
 * states, and the four buffers of ga102_3d.h. */
#define V9X_MIB              0x100000ul
#define V9X_SETUP_BASE       0x08200000ul
#define V9X_SETUP_BYTES      0x00e00000ul
#define V9X_SETUP_INSTANCE_B 0x00010000ul
#define V9X_SETUP_STATE_A    0x00100000ul
#define V9X_SETUP_STATE_B    0x00300000ul
#define V9X_SETUP_UNKNOWN    0x00500000ul
#define V9X_SETUP_PAGEPOOL   0x00580000ul
#define V9X_SETUP_BUNDLE     0x005a0000ul
#define V9X_SETUP_ATTRIBUTE  0x00600000ul
/* A state's memory: a reserved part, then what FECS saves (ctxgf100.c). */
#define V9X_STATES           2ul
#define V9X_STATE_RESERVED   0x00080000ul
#define V9X_STATE_ROOM       0x00180000ul
#define V9X_KEEP_BYTES       0x00129b00ul
#define V9X_INSTANCE_WORDS   0x400ul
#define V9X_INSTANCE_STATE   0x210ul
#define V9X_STEPS_MAX        V9X_GA102_INIT_MAX_STEPS
#define V9X_IDLE_PATIENCE    3ul
#define V9X_DIFFERENT_LISTED 16ul

/* What /draw adds, in the same memory: a slot of method words for each ring
 * entry, one long run of them, the registers the channel's state begins
 * with, and five 64 KiB blocks: a surface for each class between three
 * that nothing may write. The channel's state takes the second one's
 * place. */
#define V9X_DRAW_PUSH        0x00020000ul
#define V9X_DRAW_SLOT_BYTES  256ul
#define V9X_DRAW_LONG        0x00040000ul
#define V9X_DRAW_LONG_WORDS  256ul
#define V9X_DRAW_LIST        0x00050000ul
#define V9X_DRAW_BLOCKS      0x00060000ul
#define V9X_DRAW_BLOCK_COUNT 5ul
#define V9X_DRAW_BLOCK_2D    1ul
#define V9X_DRAW_BLOCK_3D    3ul
#define V9X_DRAW_PITCH       512ul
#define V9X_DRAW_SIDE        128ul
/* The surfaces /triangle adds, 64 KiB each in the first state's reserved
 * part, which nothing uses once the state is saved: what the draws read, a
 * tiled surface and its Z buffer, between three more that nothing may
 * write. */
#define V9X_TRI_BLOCK_DATA   5ul
#define V9X_TRI_BLOCK_TILED  7ul
#define V9X_TRI_BLOCK_DEPTH  9ul
#define V9X_BLOCK_COUNT      11ul
/* Where the engine sees all of its memory again, as tiled pages. */
#define V9X_TILED_SHIFT      0x02000000ul
/* In the data block. */
#define V9X_TRI_VERTEX_CODE  0x0000ul
#define V9X_TRI_PIXEL_CODE   0x0800ul
#define V9X_TRI_TEXTURE_CODE 0x1000ul
#define V9X_TRI_CODE_WORDS   0x200ul
#define V9X_TRI_CONSTANTS    0x1800ul
#define V9X_TRI_CONSTANT_BYTES 256ul
#define V9X_TRI_HEADERS      0x2000ul
#define V9X_TRI_SAMPLERS     0x3000ul
#define V9X_TRI_TABLE_ENTRIES 4ul
#define V9X_TRI_TEXTURE      0x4000ul
#define V9X_TRI_TEXTURE_SIDE 32ul
#define V9X_TRI_VERTICES     0x8000ul
#define V9X_TRI_VERTEX_MAX   1024ul
#define V9X_TRI_MANY         100ul
#define V9X_TRI_PICTURES     100ul
/* What the CPU knows of a pixel. */
#define V9X_MARK_DRAWN       1ul
#define V9X_MARK_EDGE        2ul
/* Z in 2^-24, and how far out the chip's may be: 2^-18. */
#define V9X_FLOAT_ONE        0x3f800000ul
#define V9X_DEPTH_ONE        0x01000000ul
#define V9X_DEPTH_NEAR       64ul
#define V9X_DRAW_WAIT        1000000ul
#define V9X_DRAW_SOAK        10000ul
#define V9X_DRAW_BATCH       80ul

typedef char v9x_draw_memory_fits[
    V9X_DRAW_SLOT_BYTES * V9X_GA102_GPFIFO_ENTRIES <=
        V9X_DRAW_LONG - V9X_DRAW_PUSH &&
    V9X_DRAW_BLOCKS + V9X_DRAW_BLOCK_COUNT * V9X_GAFW_BLOCK * 4ul <=
        V9X_SETUP_STATE_A &&
    (V9X_BLOCK_COUNT - V9X_DRAW_BLOCK_COUNT) * V9X_GAFW_BLOCK * 4ul <=
        V9X_STATE_RESERVED ? 1 : -1];

/* The graphics engine's runlist, from the card's own device table and the
 * runlist's registers (V9XNVG.INI in docs\probe\m-y594fb-ga102-2026-12-27):
 * 022808h = 00C00000; C00004h = 00C2000B, the channel table; C00010h and
 * C00014h = 80040000 and 80040801, two host units. */
#define V9X_GR_RUNLIST       0xc00000ul
#define V9X_GR_VECTOR        (V9X_GR_RUNLIST + 0x160ul)
#define V9X_GR_CHANNEL       1ul
#define V9X_GR_CHANNEL_TABLE 0x00c2000bul
#define V9X_GR_CHANNEL_ENTRY (0xc20000ul + V9X_GR_CHANNEL * 4ul)
#define V9X_GR_HOST_A        0x040000ul
#define V9X_GR_HOST_B        0x040800ul
#define V9X_HOST_INTR_0      0x108ul
#define V9X_HOST_INTR_1      0x148ul

#define V9X_BAR_FLUSH        0x070000ul
/* Interrupts allowed, 32 a register (vfn/tu102.c). */
#define V9X_INTR_LEAF_ALLOW  0xb81200ul
#define V9X_INTR_TOP_ALLOW   0xb81608ul
#define V9X_INTR_LEAVES      16ul
#define V9X_PCI_MIRROR       0x088000ul
#define V9X_PCI_RESIZABLE    0x0015ul
#define V9X_LOOK_FIRST       16ul
#define V9X_LOOK_LIMIT       144ul
#define V9X_LOOK_STEP        8ul

/* The processors, and what the file for each must say it is. */
#define V9X_UNIT_NVDEC       0u
#define V9X_UNIT_SEC2        1u
#define V9X_UNIT_GSP         2u
#define V9X_NO_RESET_BIT     0xfffffffful

struct v9x_unit {
    const char *file;
    const char *section;
    const char *after;      /* the state's section afterwards */
    DWORD base;
    DWORD second;
    DWORD source;           /* the VxD's number for it */
    DWORD reset_off;        /* the VxD's reset op; + 1 is on */
    int has_select;         /* two cores, and a reset of its own */
    DWORD fuses;
    DWORD engine;
    DWORD ucode;
    void (*setup)(void);    /* after signing, before loading */
};

static void v9x_acr_setup(void);

static const struct v9x_unit v9x_units[] = {
    { "SCRUBBER.BIN", "Scrub", "AfterScrub", V9X_NVDEC, V9X_NVDEC_2,
      0ul, 0ul, 0, 0x824100ul, 4ul, 14ul, 0 },
    { "AHESASC.BIN", "Ahesasc", "AfterAhesasc", 0x840000ul, 0x841000ul,
      1ul, 2ul, 1, 0x824140ul, 1ul, 1ul, v9x_acr_setup },
    { "ASB.BIN", "Asb", "AfterAsb", 0x110000ul, 0x111000ul,
      2ul, V9X_NO_RESET_BIT, 1, 0x8241c0ul, 0x400ul, 1ul, 0 }
};

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

static struct v9x_gafw_request v9x_request;
static struct v9x_gafw_result v9x_result;
static v9x_u32 v9x_file[V9X_FW_FILE_MAX / 4ul];
static const struct v9x_unit *v9x_unit = &v9x_units[V9X_UNIT_NVDEC];
static v9x_u32 v9x_parts[0x50000 / 4];
static struct v9x_wpr_file v9x_part[V9X_WPR_FILES];
static v9x_u32 v9x_image[V9X_WPR_BYTES / 4ul];
static struct v9x_wpr_layout v9x_layout;

static const DWORD v9x_state_instance[V9X_STATES] = {
    V9X_SETUP_BASE, V9X_SETUP_BASE + V9X_SETUP_INSTANCE_B
};
static const DWORD v9x_state_data[V9X_STATES] = {
    V9X_SETUP_BASE + V9X_SETUP_STATE_A, V9X_SETUP_BASE + V9X_SETUP_STATE_B
};
static struct v9x_ga102_gr v9x_gr;
static struct v9x_ga102_step v9x_steps[V9X_STEPS_MAX];
static v9x_u32 v9x_region[V9X_GA102_STRUCT_WORDS];
static v9x_u32 v9x_saved[V9X_STATE_ROOM / 4ul];
static DWORD v9x_state_bytes;
static DWORD v9x_idle_timeouts;
/* What each of /draw's blocks should hold, kept by the CPU. */
static v9x_u32 v9x_expect[V9X_BLOCK_COUNT][V9X_GAFW_BLOCK];
/* /triangle: a picture read back, its marks, the Z the CPU worked out. */
static int v9x_triangle_run;
static v9x_u32 v9x_got[V9X_GAFW_BLOCK];
static BYTE v9x_mark[V9X_GAFW_BLOCK];
static v9x_u32 v9x_deep[V9X_GAFW_BLOCK];
static struct v9x_ga102_program v9x_programs[3];
static DWORD v9x_vertex;
static DWORD v9x_channel_up;
static DWORD v9x_put;
static DWORD v9x_payload;

static HANDLE v9x_device = INVALID_HANDLE_VALUE;
static DWORD v9x_config;

/* The file's layout, all offsets in it checked against its size. */
static struct {
    DWORD bytes;
    DWORD image;            /* where the image starts in the file */
    DWORD image_bytes;
    DWORD signatures;       /* the first, in the file */
    DWORD signature_bytes;  /* of one */
    DWORD signature_count;
    DWORD signature_at;     /* where one goes, in the image */
    DWORD code;             /* in the image */
    DWORD code_bytes;
    DWORD data;             /* in the image */
    DWORD data_bytes;
    DWORD fuse_version;
    DWORD engine;
    DWORD ucode;
} v9x_fw;

/* ---- Text, the INI and the log. ---- */

static void v9x_hex(char *text, DWORD value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < digits; ++index) {
        text[index] = hex[(value >> ((digits - 1 - index) * 4)) & 15ul];
    }
    text[digits] = '\0';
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

/* Written through and committed: what survives the machine stopping. */
static void v9x_log(const char *what, const char *step)
{
    HANDLE file;
    DWORD written;
    char line[160];
    char tick[12];

    if (lstrlenA(what) + lstrlenA(step) + 16 > (int)sizeof(line)) {
        return;
    }
    file = CreateFileA(V9X_GAFW_LOG, GENERIC_WRITE, 0, 0, OPEN_ALWAYS,
                       FILE_FLAG_WRITE_THROUGH, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_decimal(tick, GetTickCount());
    lstrcpyA(line, tick);
    lstrcatA(line, " ");
    lstrcatA(line, what);
    lstrcatA(line, " ");
    lstrcatA(line, step);
    lstrcatA(line, "\r\n");
    SetFilePointer(file, 0, 0, FILE_END);
    WriteFile(file, line, (DWORD)lstrlenA(line), &written, 0);
    FlushFileBuffers(file);
    CloseHandle(file);
}

static void v9x_text(const char *section, const char *key, const char *value)
{
    char name[48];

    WritePrivateProfileStringA(section, key, value, V9X_GAFW_PATH);
    if (lstrlenA(section) + lstrlenA(key) + 2 > (int)sizeof(name)) {
        return;
    }
    lstrcpyA(name, section);
    lstrcatA(name, ".");
    lstrcatA(name, key);
    v9x_log(name, value);
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    v9x_text(section, key, text);
}

static void v9x_number(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_decimal(text, value);
    v9x_text(section, key, text);
}

static void v9x_end(const char *result, UINT code)
{
    v9x_text("Report", "Result", result);
    WritePrivateProfileStringA(0, 0, 0, V9X_GAFW_PATH);
    if (v9x_device != INVALID_HANDLE_VALUE) {
        CloseHandle(v9x_device);
    }
    ExitProcess(code);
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

static DWORD v9x_config_read(DWORD device, DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(0x0cf8u);
    v9x_outpd(0x0cf8u, device | (offset & 0xfcul));
    value = v9x_inpd(0x0cfcu);
    v9x_outpd(0x0cf8u, saved);
    return value;
}

/* ---- The op list. ---- */

static void v9x_begin(void)
{
    v9x_request.count = 0ul;
    v9x_request.data_count = 0ul;
}

/* Returns the op's index, for reading its result after the run. */
static DWORD v9x_op(DWORD op, DWORD a, DWORD b, DWORD c)
{
    DWORD at = v9x_request.count;

    if (at >= V9X_GAFW_OP_MAX) {
        v9x_end("TOO-MANY-OPS", 9u);
    }
    v9x_request.ops[at][0] = op;
    v9x_request.ops[at][1] = a;
    v9x_request.ops[at][2] = b;
    v9x_request.ops[at][3] = c;
    ++v9x_request.count;
    return at;
}

static DWORD v9x_read(DWORD offset)
{
    return v9x_op(V9X_OP_MMIO_READ, offset, 0ul, 0ul);
}

static void v9x_write(DWORD offset, DWORD value)
{
    v9x_op(V9X_OP_MMIO_WRITE, offset, value, 0ul);
}

static DWORD v9x_wait(DWORD offset, DWORD mask, DWORD value)
{
    return v9x_op(V9X_OP_WAIT_MMIO, offset, mask, value);
}

static void v9x_vram_data(DWORD offset, const v9x_u32 *words, DWORD count)
{
    DWORD first = v9x_request.data_count;
    DWORD index;

    if (first + count > V9X_GAFW_DATA) {
        v9x_end("TOO-MUCH-DATA", 9u);
    }
    for (index = 0ul; index < count; ++index) {
        v9x_request.data[first + index] = words[index];
    }
    v9x_request.data_count = first + count;
    v9x_op(V9X_OP_VRAM_DATA, offset, first, count);
}

static DWORD v9x_value(DWORD op)
{
    return v9x_result.results[op];
}

/* Runs the list. The step's name reaches the disk first. */
static void v9x_run(const char *stage)
{
    DWORD returned = 0ul;

    v9x_text("Report", "Stage", stage);
    if (!DeviceIoControl(v9x_device, V9X_GAFW_RUN, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0) ||
        returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_GAFW_MAGIC) {
        v9x_end("DIOC-FAILED", 2u);
    }
    v9x_key("Report", "Status", v9x_result.status);
    if (v9x_config != 0ul &&
        v9x_config_read(v9x_config, 0ul) != V9X_GA102_ID) {
        v9x_end("CARD-LOST", 3u);
    }
    if ((v9x_result.status & V9X_ST_COMPLETE) == 0ul) {
        v9x_number("Report", "RefusedAt", v9x_result.refused_at);
        v9x_key("Report", "RefusedOp",
                v9x_request.ops[v9x_result.refused_at][1]);
        v9x_end("REFUSED", 4u);
    }
}

static void v9x_open(void)
{
    DWORD bus;
    DWORD slot;
    DWORD address;

    for (bus = 0ul; bus < 16ul && v9x_config == 0ul; ++bus) {
        for (slot = 0ul; slot < 32ul; ++slot) {
            address = 0x80000000ul | (bus << 16) | (slot << 11);
            if (v9x_config_read(address, 0ul) == V9X_GA102_ID) {
                v9x_config = address;
                break;
            }
        }
    }
    if (v9x_config == 0ul) {
        v9x_end("NO-GA102", 1u);
    }
    v9x_key("Report", "Config", v9x_config);
    v9x_device = CreateFileA(V9X_GAFW_VXD, 0, 0, 0, CREATE_NEW,
                             FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (v9x_device == INVALID_HANDLE_VALUE) {
        v9x_key("Report", "LoadError", GetLastError());
        v9x_end("VXD-LOAD-FAILED", 2u);
    }
}

/* ---- The file. ---- */

/* The dword at a byte offset, or the end of the program: every offset in
 * the file comes from the file. */
static DWORD v9x_at(DWORD offset)
{
    if ((offset & 3ul) != 0ul || offset > v9x_fw.bytes ||
        v9x_fw.bytes - offset < 4ul) {
        v9x_key("File", "BadOffset", offset);
        v9x_end("BAD-FILE", 5u);
    }
    return v9x_file[offset / 4ul];
}

static void v9x_need(int good, const char *what)
{
    if (!good) {
        v9x_text("File", "Bad", what);
        v9x_end("BAD-FILE", 5u);
    }
}

/* count bytes from start lie inside limit. */
static int v9x_inside(DWORD start, DWORD count, DWORD limit)
{
    return start <= limit && count <= limit - start;
}

/* A file from the program's folder. Returns its size; ends the program if it
 * is missing or larger than the room. */
static DWORD v9x_read_file(const char *name, v9x_u32 *to, DWORD room)
{
    char path[MAX_PATH];
    HANDLE file;
    DWORD bytes = 0ul;
    int length;

    length = (int)GetModuleFileNameA(0, path, sizeof(path));
    while (length > 0 && path[length - 1] != '\\') {
        --length;
    }
    if (length == 0 || length + 13 > (int)sizeof(path)) {
        v9x_end("NO-FILE", 5u);
    }
    lstrcpyA(path + length, name);
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
                       0, 0);
    if (file == INVALID_HANDLE_VALUE) {
        v9x_text("Files", "Missing", name);
        v9x_end("NO-FILE", 5u);
    }
    if (GetFileSize(file, 0) > room ||
        !ReadFile(file, to, room, &bytes, 0)) {
        CloseHandle(file);
        v9x_text("Files", "Unreadable", name);
        v9x_end("BAD-FILE", 5u);
    }
    CloseHandle(file);
    return bytes;
}

/* v9x_unit's file, in the container nouveau's nvkm_falcon_fw_ctor_hs_v2
 * reads. */
static void v9x_load_file(void)
{
    DWORD header;
    DWORD load;
    DWORD meta;
    DWORD sum = 0ul;
    DWORD index;

    v9x_text("File", "Name", v9x_unit->file);
    v9x_fw.bytes = v9x_read_file(v9x_unit->file, v9x_file, sizeof(v9x_file));
    for (index = 0ul; index < v9x_fw.bytes / 4ul; ++index) {
        sum = ((sum << 1) | (sum >> 31)) ^ v9x_file[index];
    }
    v9x_number("File", "Bytes", v9x_fw.bytes);
    v9x_key("File", "Sum", sum);

    v9x_need(v9x_at(0ul) == V9X_FW_MAGIC, "magic");
    header = v9x_at(12ul);
    v9x_fw.image = v9x_at(16ul);
    v9x_fw.image_bytes = v9x_at(20ul);
    v9x_need((v9x_fw.image & 3ul) == 0ul &&
             v9x_inside(v9x_fw.image, v9x_fw.image_bytes, v9x_fw.bytes) &&
             v9x_fw.image_bytes <= V9X_FW_FILE_MAX, "image");
    v9x_fw.signature_at = v9x_at(v9x_at(header + 8ul));
    v9x_fw.signature_count = v9x_at(v9x_at(header + 24ul));
    v9x_need(v9x_fw.signature_count != 0ul &&
             v9x_fw.signature_count <= 32ul, "signature count");
    v9x_fw.signature_bytes = v9x_at(header + 4ul) / v9x_fw.signature_count;
    v9x_fw.signatures = v9x_at(header) + v9x_at(v9x_at(header + 12ul));
    v9x_need((v9x_fw.signatures & 3ul) == 0ul &&
             (v9x_fw.signature_at & 3ul) == 0ul &&
             v9x_fw.signature_bytes != 0ul &&
             (v9x_fw.signature_bytes & 3ul) == 0ul &&
             v9x_fw.signature_bytes <= 0x1000ul &&
             v9x_inside(v9x_fw.signatures,
                        v9x_fw.signature_bytes * v9x_fw.signature_count,
                        v9x_fw.bytes) &&
             v9x_inside(v9x_fw.signature_at, v9x_fw.signature_bytes,
                        v9x_fw.image_bytes), "signatures");
    meta = v9x_at(header + 16ul);
    v9x_fw.fuse_version = v9x_at(meta);
    v9x_fw.engine = v9x_at(meta + 4ul);
    v9x_fw.ucode = v9x_at(meta + 8ul);
    load = v9x_at(header + 28ul);
    v9x_fw.data = v9x_at(load + 8ul);
    v9x_fw.data_bytes = v9x_at(load + 12ul);
    v9x_fw.code = v9x_at(load + 20ul);
    v9x_fw.code_bytes = v9x_at(load + 24ul);
    v9x_need(v9x_fw.code_bytes != 0ul && v9x_fw.data_bytes != 0ul &&
             ((v9x_fw.code | v9x_fw.code_bytes | v9x_fw.data |
               v9x_fw.data_bytes) & (V9X_DMA_BYTES - 1ul)) == 0ul &&
             v9x_inside(v9x_fw.code, v9x_fw.code_bytes,
                        v9x_fw.image_bytes) &&
             v9x_inside(v9x_fw.data, v9x_fw.data_bytes,
                        v9x_fw.image_bytes) &&
             v9x_fw.signature_at >= v9x_fw.data, "code or data");

    v9x_number("File", "Signatures", v9x_fw.signature_count);
    v9x_number("File", "SignatureBytes", v9x_fw.signature_bytes);
    v9x_key("File", "SignatureAt", v9x_fw.signature_at);
    v9x_key("File", "Code", v9x_fw.code);
    v9x_key("File", "CodeBytes", v9x_fw.code_bytes);
    v9x_key("File", "Data", v9x_fw.data);
    v9x_key("File", "DataBytes", v9x_fw.data_bytes);
    v9x_number("File", "FuseVersion", v9x_fw.fuse_version);
    v9x_key("File", "Engine", v9x_fw.engine);
    v9x_number("File", "Ucode", v9x_fw.ucode);
    v9x_need(v9x_fw.engine == v9x_unit->engine &&
             v9x_fw.ucode == v9x_unit->ucode, "not the file it is named");
}

/* The signature for the card's fuse version, copied into the image, as
 * ga100_flcn_fw_signature chooses it: the card's version is the number of
 * its highest set bit, and the signatures run from the file's version down.
 */
static void v9x_sign(DWORD fuse)
{
    DWORD version = 0ul;
    DWORD chosen;
    DWORD index;

    while (fuse != 0ul) {
        ++version;
        fuse >>= 1;
    }
    v9x_number(v9x_unit->section, "CardFuseVersion", version);
    if (version == 0ul) {
        chosen = v9x_fw.signature_count - 1ul;
    } else {
        if (v9x_fw.fuse_version < version) {
            v9x_end("FILE-TOO-OLD-FOR-CARD", 6u);
        }
        chosen = v9x_fw.fuse_version - version;
    }
    if (chosen >= v9x_fw.signature_count) {
        v9x_end("NO-SIGNATURE-FOR-CARD", 6u);
    }
    v9x_number(v9x_unit->section, "SignatureChosen", chosen);
    for (index = 0ul; index < v9x_fw.signature_bytes / 4ul; ++index) {
        v9x_file[(v9x_fw.image + v9x_fw.signature_at) / 4ul + index] =
            v9x_file[(v9x_fw.signatures +
                      chosen * v9x_fw.signature_bytes) / 4ul + index];
    }
}

/* ---- The card. ---- */

static const struct {
    DWORD offset;
    const char *name;
} v9x_state[] = {
    { 0x000000ul, "Boot0" },
    { 0x000200ul, "PmcEnable" },
    { V9X_PMC_ENGINES, "PmcEngines" },
    { 0x118128ul, "BiosDone" },
    { 0x118234ul, "BiosStage" },
    { 0x1183a4ul, "MemoryMib" },
    { V9X_MEM_LOCK, "MemoryLock" },
    { 0x1fa81cul, "Range1Low" },
    { 0x1fa820ul, "Range1High" },
    { 0x1fa824ul, "Range2Low" },
    { 0x1fa828ul, "Range2High" },
    { 0x1fa82cul, "Range82C" },
    { 0x1fa830ul, "Range830" },
    { 0x824100ul, "FuseNvdec1" },
    { 0x824134ul, "FuseNvdec14" },
    { 0x824140ul, "FuseSec2_1" },
    { 0x8241c0ul, "FuseGsp1" },
    { 0x110040ul, "GspMailbox0" },
    { 0x1100f4ul, "GspHwcfg2" },
    { 0x110100ul, "GspCpuctl" },
    { 0x110108ul, "GspHwcfg" },
    { 0x110240ul, "GspSctl" },
    { 0x111388ul, "GspRiscv" },
    { 0x111668ul, "GspSelect" },
    { 0x840040ul, "Sec2Mailbox0" },
    { 0x8400f4ul, "Sec2Hwcfg2" },
    { 0x840100ul, "Sec2Cpuctl" },
    { 0x840108ul, "Sec2Hwcfg" },
    { 0x840240ul, "Sec2Sctl" },
    { 0x841388ul, "Sec2Riscv" },
    { 0x841668ul, "Sec2Select" },
    { 0x409100ul, "FecsCpuctl" },
    { 0x409108ul, "FecsHwcfg" },
    { 0x41a100ul, "GpccsCpuctl" },
    { V9X_NVDEC + V9X_FL_MAILBOX0, "NvdecMailbox0" },
    { V9X_NVDEC + V9X_FL_MAILBOX1, "NvdecMailbox1" },
    { V9X_NVDEC + V9X_FL_ITFEN, "NvdecItfen" },
    { V9X_NVDEC + V9X_FL_HWCFG2, "NvdecHwcfg2" },
    { V9X_NVDEC + V9X_FL_CPUCTL, "NvdecCpuctl" },
    { V9X_NVDEC + V9X_FL_HWCFG, "NvdecHwcfg" },
    { V9X_NVDEC + V9X_FL_DMACTL, "NvdecDmactl" },
    { V9X_NVDEC + V9X_FL_DMA_COMMAND, "NvdecDmaCommand" },
    { V9X_NVDEC + V9X_FL_SCTL, "NvdecSctl" },
    { V9X_NVDEC + V9X_FL_TARGET, "NvdecTarget" },
    { V9X_NVDEC + V9X_FL_624, "Nvdec624" },
    { V9X_NVDEC_2 + V9X_F2_ALGORITHM, "NvdecAlgorithm" },
    { V9X_NVDEC_2 + V9X_F2_SIGNATURE, "NvdecSignature" }
};

#define V9X_STATE_COUNT (sizeof(v9x_state) / sizeof(v9x_state[0]))

static void v9x_report_state(const char *section)
{
    DWORD index;

    v9x_begin();
    for (index = 0ul; index < V9X_STATE_COUNT; ++index) {
        v9x_read(v9x_state[index].offset);
    }
    v9x_run(section);
    for (index = 0ul; index < V9X_STATE_COUNT; ++index) {
        v9x_key(section, v9x_state[index].name, v9x_value(index));
    }
}

static DWORD v9x_read_now(const char *stage, DWORD offset)
{
    v9x_begin();
    v9x_read(offset);
    v9x_run(stage);
    return v9x_value(0ul);
}

/* A register's bits under mask set to value, in two runs. */
static void v9x_change(const char *stage, DWORD offset, DWORD mask,
                       DWORD value)
{
    DWORD now = v9x_read_now(stage, offset);

    v9x_begin();
    v9x_write(offset, (now & ~mask) | value);
    v9x_run(stage);
}

/* ga102_flcn_select: SEC2 and the GSP each hold two cores; this picks the
 * one that runs these files. */
static void v9x_select(void)
{
    DWORD waited;

    if ((v9x_read_now("Select", v9x_unit->second + V9X_F2_SELECT) &
         V9X_F2_SELECT_RISCV) == 0ul) {
        return;
    }
    v9x_begin();
    v9x_write(v9x_unit->second + V9X_F2_SELECT, 0ul);
    waited = v9x_wait(v9x_unit->second + V9X_F2_SELECT, 1ul, 1ul);
    v9x_run("Select");
    v9x_number(v9x_unit->section, "SelectWait", v9x_value(waited));
    if (v9x_value(waited) == V9X_OP_TIMEOUT) {
        v9x_report_state("AfterFailure");
        v9x_end("SELECT-TIMEOUT", 7u);
    }
}

/* nvkm_falcon_reset: interfaces and interrupts off, the engine's reset bit
 * where it has one, the processor's own reset where nouveau uses it, its
 * memories cleared by the hardware, the chip's identity. nouveau gives
 * SEC2 its own reset both with the engine off and before turning it on;
 * here it is once, after, when the processor can answer. */
static void v9x_reset(void)
{
    DWORD boot0;
    DWORD own;
    DWORD waited;

    if (v9x_unit->has_select) {
        v9x_select();
    }
    v9x_change("ResetOff", v9x_unit->base + V9X_FL_ITFEN, 0x3ul, 0ul);
    boot0 = v9x_read_now("ResetOff", 0ul);
    v9x_begin();
    v9x_write(v9x_unit->base + V9X_FL_IRQMCLR, 0xfffffffful);
    v9x_read(v9x_unit->base + V9X_FL_HWCFG2);
    v9x_op(V9X_OP_DELAY, 1000ul, 0ul, 0ul);
    if (v9x_unit->reset_off != V9X_NO_RESET_BIT) {
        v9x_op(V9X_OP_RESET, v9x_unit->reset_off, 0ul, 0ul);
        v9x_op(V9X_OP_RESET, v9x_unit->reset_off + 1ul, 0ul, 0ul);
    }
    v9x_run("Reset");
    if (v9x_unit->has_select) {
        own = v9x_read_now("Reset", v9x_unit->base + V9X_FL_RESET);
        v9x_begin();
        v9x_read(v9x_unit->base + V9X_FL_HWCFG2);
        v9x_op(V9X_OP_DELAY, 1000ul, 0ul, 0ul);
        v9x_write(v9x_unit->base + V9X_FL_RESET, own | 1ul);
        v9x_op(V9X_OP_DELAY, 100ul, 0ul, 0ul);
        v9x_write(v9x_unit->base + V9X_FL_RESET, own & ~1ul);
        v9x_wait(v9x_unit->base + V9X_FL_HWCFG2,
                 V9X_FL_MEM_CLEARING, 0ul);
        v9x_run("Reset");
        v9x_select();
    }
    v9x_begin();
    waited = v9x_wait(v9x_unit->base + V9X_FL_HWCFG2, V9X_FL_MEM_CLEARING, 0ul);
    v9x_write(v9x_unit->base + V9X_FL_IDENTITY, boot0);
    v9x_run("Reset");
    v9x_number(v9x_unit->section, "ResetWait", v9x_value(waited));
    if (v9x_value(waited) == V9X_OP_TIMEOUT) {
        v9x_report_state("AfterFailure");
        v9x_end("RESET-TIMEOUT", 7u);
    }
}

/* One memory's worth of 256-byte transfers, in lists the VxD's limit
 * allows. The source register holds the buffer plus base; each transfer
 * names its offset from there. */
static void v9x_transfer(const char *stage, DWORD base, DWORD first,
                         DWORD bytes, DWORD command)
{
    DWORD at;
    DWORD waits[V9X_TRANSFERS];
    DWORD count = 0ul;
    DWORD index;

    v9x_begin();
    v9x_op(V9X_OP_SOURCE, v9x_unit->source, base, 0ul);
    v9x_write(v9x_unit->base + V9X_FL_DMA_HIGH, 0ul);
    for (at = 0ul; at < bytes; at += V9X_DMA_BYTES) {
        v9x_write(v9x_unit->base + V9X_FL_DMA_DEST, at);
        v9x_write(v9x_unit->base + V9X_FL_DMA_OFFSET, first + at);
        v9x_write(v9x_unit->base + V9X_FL_DMA_COMMAND, command);
        waits[count++] = v9x_wait(v9x_unit->base + V9X_FL_DMA_COMMAND,
                                  V9X_FL_DMA_IDLE, V9X_FL_DMA_IDLE);
        if (count != V9X_TRANSFERS && at + V9X_DMA_BYTES < bytes) {
            continue;
        }
        v9x_run(stage);
        for (index = 0ul; index < count; ++index) {
            if (v9x_value(waits[index]) == V9X_OP_TIMEOUT) {
                v9x_number(v9x_unit->section, "TransferStuck", index);
                v9x_report_state("AfterFailure");
                v9x_end("TRANSFER-TIMEOUT", 8u);
            }
        }
        count = 0ul;
        v9x_begin();
    }
    v9x_number(v9x_unit->section, stage, bytes / V9X_DMA_BYTES);
}

/* Signs, loads and starts the file in v9x_file on v9x_unit, and waits for
 * it to halt. Ends the program unless the file reports success. */
static void v9x_start_file(void)
{
    DWORD fuse;
    DWORD words = v9x_fw.image_bytes / 4ul;
    DWORD index;
    DWORD wait_1;
    DWORD wait_2;
    DWORD mailbox;
    DWORD control;

    /* Read, not assumed: the processor answers and is not running. */
    if (v9x_unit->has_select) {
        v9x_select();
    }
    control = v9x_read_now("Precheck", v9x_unit->base + V9X_FL_CPUCTL);
    v9x_key(v9x_unit->section, "CpuctlBefore", control);
    if ((control & 0xffff0000ul) == 0xbadf0000ul) {
        v9x_end("PROCESSOR-NOT-READABLE", 7u);
    }
    fuse = v9x_read_now("Precheck", v9x_unit->fuses + (v9x_fw.ucode - 1ul) * 4ul);
    v9x_key(v9x_unit->section, "Fuse", fuse);
    if ((fuse & 0xffff0000ul) == 0xbadf0000ul) {
        v9x_end("FUSE-NOT-READABLE", 7u);
    }
    v9x_sign(fuse);

    if (v9x_unit->setup != 0) {
        v9x_unit->setup();
    }

    v9x_begin();
    v9x_vram_data(0ul, v9x_file + v9x_fw.image / 4ul, words);
    v9x_op(V9X_OP_VRAM_BLOCK, 0ul, words, 0ul);
    v9x_run("Buffer");
    v9x_key(v9x_unit->section, "BufferPhysical", v9x_result.buffer_phys);
    for (index = 0ul; index < words; ++index) {
        if (v9x_result.block[index] !=
            v9x_file[v9x_fw.image / 4ul + index]) {
            v9x_end("BUFFER-WRONG", 7u);
        }
    }

    v9x_reset();
    v9x_change("Target", v9x_unit->base + V9X_FL_624, 0x80ul, 0x80ul);
    v9x_begin();
    v9x_write(v9x_unit->base + V9X_FL_DMACTL, 0ul);
    v9x_run("Target");
    v9x_change("Target", v9x_unit->base + V9X_FL_TARGET, V9X_TARGET_MASK,
               V9X_TARGET_SYSTEM);
    v9x_transfer("CodeBlocks", 0ul, v9x_fw.code, v9x_fw.code_bytes,
                 V9X_DMA_CODE);
    v9x_transfer("DataBlocks", v9x_fw.data, 0ul, v9x_fw.data_bytes,
                 V9X_DMA_DATA);
    v9x_report_state("Loaded");

    v9x_begin();
    v9x_write(v9x_unit->second + V9X_F2_SIGNATURE,
              v9x_fw.signature_at - v9x_fw.data);
    v9x_write(v9x_unit->second + V9X_F2_ENGINE, v9x_fw.engine);
    v9x_write(v9x_unit->second + V9X_F2_UCODE, v9x_fw.ucode);
    v9x_write(v9x_unit->second + V9X_F2_ALGORITHM, 1ul);
    /* Not 0, which is the file's word for success. */
    v9x_write(v9x_unit->base + V9X_FL_MAILBOX0, 0xcafebeeful);
    v9x_write(v9x_unit->base + V9X_FL_BOOTVEC, v9x_fw.code);
    v9x_write(v9x_unit->base + V9X_FL_CPUCTL, V9X_FL_START);
    wait_1 = v9x_wait(v9x_unit->base + V9X_FL_CPUCTL, V9X_FL_HALTED,
                      V9X_FL_HALTED);
    wait_2 = v9x_wait(v9x_unit->base + V9X_FL_CPUCTL, V9X_FL_HALTED,
                      V9X_FL_HALTED);
    v9x_run("Start");
    v9x_number(v9x_unit->section, "HaltWait1", v9x_value(wait_1));
    v9x_number(v9x_unit->section, "HaltWait2", v9x_value(wait_2));
    v9x_begin();
    v9x_read(v9x_unit->base + V9X_FL_MAILBOX0);
    v9x_read(v9x_unit->base + V9X_FL_MAILBOX1);
    v9x_read(v9x_unit->base + V9X_FL_SCTL);
    v9x_run("Mailbox");
    mailbox = v9x_value(0ul);
    v9x_key(v9x_unit->section, "Mailbox0", mailbox);
    v9x_key(v9x_unit->section, "Mailbox1", v9x_value(1ul));
    v9x_key(v9x_unit->section, "Sctl", v9x_value(2ul));
    v9x_report_state(v9x_unit->after);
    if (mailbox == 0xcafebeeful) {
        v9x_end("DID-NOT-RUN", 10u);
    }
    if (mailbox != 0ul) {
        v9x_end("FILE-REPORTED-ERROR", 10u);
    }
}

/* Returns when the memory is unlocked, by this run or before it. */
static void v9x_scrub(void)
{
    DWORD lock = v9x_read_now("Precheck", V9X_MEM_LOCK);

    if ((lock & V9X_MEM_LOCKED) == 0ul) {
        v9x_text("Scrub", "Result", "NOT-LOCKED");
        return;
    }
    v9x_unit = &v9x_units[V9X_UNIT_NVDEC];
    v9x_load_file();
    v9x_start_file();
    lock = v9x_read_now("Verdict", V9X_MEM_LOCK);
    v9x_key("Scrub", "LockAfter", lock);
    if ((lock & V9X_MEM_LOCKED) != 0ul) {
        v9x_end("RAN-STILL-LOCKED", 10u);
    }
    v9x_text("Scrub", "Result", "UNLOCKED");
}

/* ---- The secure loader. ---- */

/* gp102_acr_load_setup: where the loader finds the image and where the
 * protected region goes, in its own data (struct flcn_acr_desc_v1). */
static void v9x_acr_setup(void)
{
    v9x_u32 *desc = v9x_file + (v9x_fw.image + v9x_fw.data) / 4ul;

    v9x_need(v9x_fw.data_bytes >= 0x240ul, "loader data");
    desc[0x210 / 4] = 1ul;                              /* region */
    desc[0x21c / 4] = 2ul;                              /* regions */
    desc[0x220 / 4] = V9X_WPR_BASE >> 8;
    desc[0x224 / 4] = (V9X_WPR_BASE + V9X_WPR_BYTES) >> 8;
    desc[0x228 / 4] = 1ul;
    desc[0x22c / 4] = 0xful;                            /* read */
    desc[0x230 / 4] = 0xcul;                            /* write */
    desc[0x234 / 4] = 2ul;                              /* clients */
    desc[0x238 / 4] = V9X_WPR_SHADOW >> 8;
}

/* The nine files of the image into v9x_parts, one after another. */
static void v9x_load_parts(void)
{
    static const char *const names[V9X_WPR_FILES] = {
        "FECSBL.BIN", "FECSSIG.BIN", "GPCCSBL.BIN", "GPCCSSIG.BIN",
        "NETIMG.BIN", "SEC2IMG.BIN", "SEC2DESC.BIN", "SEC2SIG.BIN",
        "SEC2HSBL.BIN"
    };
    DWORD at = 0ul;
    DWORD index;

    for (index = 0ul; index < V9X_WPR_FILES; ++index) {
        v9x_part[index].words = v9x_parts + at;
        v9x_part[index].bytes =
            v9x_read_file(names[index], v9x_parts + at,
                          sizeof(v9x_parts) - at * 4ul);
        v9x_key("Files", names[index], v9x_part[index].bytes);
        at += (v9x_part[index].bytes + 3ul) / 4ul;
    }
}

static DWORD v9x_sum(const v9x_u32 *words, DWORD count)
{
    DWORD sum = 0ul;
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        sum = ((sum << 1) | (sum >> 31)) ^ words[index];
    }
    return sum;
}

static void v9x_build_image(DWORD fuse)
{
    static const char *const names[V9X_WPR_ENTRIES] = {
        "Fecs", "Gpccs", "Sec2"
    };
    const char *bad;
    DWORD index;

    bad = v9x_ga102_wpr_build(v9x_part, V9X_WPR_BASE, fuse, v9x_image,
                              &v9x_layout);
    if (bad != 0) {
        v9x_text("Image", "Bad", bad);
        v9x_end("BAD-IMAGE", 5u);
    }
    v9x_key("Image", "Used", v9x_layout.used);
    v9x_key("Image", "Sum", v9x_sum(v9x_image, V9X_WPR_BYTES / 4ul));
    v9x_number("Image", "Sec2Signature", v9x_layout.sec2_signature);
    for (index = 0ul; index < V9X_WPR_ENTRIES; ++index) {
        v9x_key("Image", names[index], v9x_layout.program[index]);
    }
}

/* Off the card: the sum of each 4 KiB, to compare with another builder's. */
static void v9x_print_image(void)
{
    char name[12];
    DWORD page;

    for (page = 0ul; page < V9X_WPR_BYTES / 0x1000ul; ++page) {
        lstrcpyA(name, "Page");
        v9x_hex(name + 4, page, 2);
        v9x_key("Pages", name, v9x_sum(v9x_image + page * 0x400ul, 0x400ul));
    }
}

/* A run of the BAR1 window into the result's block. */
static void v9x_video_read(const char *stage, DWORD offset, DWORD dwords)
{
    v9x_begin();
    v9x_op(V9X_OP_VIDEO_BLOCK, offset, dwords, 0ul);
    v9x_run(stage);
}

/* The image into video memory, below the region it will be copied to, and
 * read back. The region itself is only looked at. */
static void v9x_place_image(void)
{
    DWORD at;
    DWORD index;
    DWORD used = 0ul;
    DWORD wrong = 0ul;

    for (at = 0ul; at < 2ul * V9X_WPR_BYTES; at += V9X_VIDEO_STEP) {
        v9x_video_read("WindowBefore", at, V9X_VIDEO_STEP / 4ul);
        for (index = 0ul; index < V9X_VIDEO_STEP / 4ul; ++index) {
            used += v9x_result.block[index] != 0ul ? 1ul : 0ul;
        }
    }
    v9x_number("Image", "WindowNotZero", used);
    for (at = 0ul; at < V9X_WPR_BYTES; at += V9X_VIDEO_STEP) {
        v9x_begin();
        for (index = 0ul; index < V9X_VIDEO_STEP / 4ul; ++index) {
            v9x_request.data[index] = v9x_image[at / 4ul + index];
        }
        v9x_request.data_count = V9X_VIDEO_STEP / 4ul;
        v9x_op(V9X_OP_VIDEO_DATA, at, 0ul, V9X_VIDEO_STEP / 4ul);
        v9x_op(V9X_OP_VIDEO_BLOCK, at, V9X_VIDEO_STEP / 4ul, 0ul);
        v9x_run("PlaceImage");
        for (index = 0ul; index < V9X_VIDEO_STEP / 4ul; ++index) {
            wrong += v9x_result.block[index] != v9x_image[at / 4ul + index] ?
                1ul : 0ul;
        }
    }
    v9x_number("Image", "ReadBackWrong", wrong);
    if (wrong != 0ul) {
        v9x_end("IMAGE-WRONG", 7u);
    }
}

/* What the CPU sees of the protected copy: the state of each entry, and how
 * much of it matches the image. A refusal is a result too. */
static void v9x_report_region(const char *section)
{
    static const char *const names[V9X_WPR_ENTRIES] = {
        "FecsStatus", "GpccsStatus", "Sec2Status"
    };
    DWORD index;

    v9x_video_read(section, V9X_WPR_BYTES, V9X_VIDEO_STEP / 4ul);
    v9x_key(section, "RegionFirst", v9x_result.block[0]);
    for (index = 0ul; index < V9X_WPR_ENTRIES; ++index) {
        v9x_key(section, names[index],
                v9x_result.block[(index * V9X_WPR_ENTRY_BYTES +
                                  V9X_WPR_ENTRY_STATUS) / 4ul]);
    }
}

static int v9x_region_set(const char *section)
{
    DWORD start;
    DWORD end;

    v9x_begin();
    v9x_read(V9X_WPR_START_REG);
    v9x_read(V9X_WPR_END_REG);
    v9x_run("Region");
    start = v9x_value(0ul);
    end = v9x_value(1ul);
    v9x_key(section, "RegionStart", start);
    v9x_key(section, "RegionEnd", end);
    /* ga100_acr_wpr_check: 256-byte units, the end 128 KiB short. */
    return (start & 0xffffff00ul) == V9X_WPR_BASE >> 8 &&
           (end & 0xffffff00ul) ==
               (V9X_WPR_BASE + V9X_WPR_BYTES - 0x20000ul) >> 8;
}

/* tu102_acr_init: the first file on SEC2 checks the image, copies it into
 * the region and protects it; the second, on the GSP, starts SEC2's own
 * program from there. */
static void v9x_acr(void)
{
    DWORD fuse;

    v9x_begin();
    v9x_read(V9X_WPR_START_REG);
    v9x_read(V9X_WPR_END_REG);
    v9x_run("Precheck");
    if ((v9x_value(1ul) & 0xffffff00ul) != 0ul) {
        /* A region exists: only a restart or the unload file clears it. */
        v9x_end("ALREADY-PROTECTED", 0u);
    }
    fuse = v9x_read_now("Precheck", v9x_ga102_wpr_fuse_register(v9x_part));
    v9x_key("Image", "Fuse", fuse);
    if ((fuse & 0xffff0000ul) == 0xbadf0000ul) {
        v9x_end("FUSE-NOT-READABLE", 7u);
    }
    v9x_build_image(fuse);
    v9x_place_image();

    v9x_unit = &v9x_units[V9X_UNIT_SEC2];
    v9x_load_file();
    v9x_start_file();
    v9x_report_region("Ahesasc");
    if (!v9x_region_set("Ahesasc")) {
        v9x_end("NO-REGION", 10u);
    }

    v9x_unit = &v9x_units[V9X_UNIT_GSP];
    v9x_load_file();
    v9x_start_file();
    v9x_report_region("Asb");
    if (!v9x_region_set("Asb")) {
        v9x_end("REGION-LOST", 10u);
    }
}

/* ---- The graphics engine's processors. ---- */

/* What the last stage touches, for the report and for a failure. */
static const struct {
    DWORD offset;
    const char *name;
} v9x_start_state[] = {
    { 0x840008ul, "Sec2Interrupt" },
    { 0x840040ul, "Sec2Mailbox0" },
    { 0x840044ul, "Sec2Mailbox1" },
    { 0x840100ul, "Sec2Cpuctl" },
    { 0x840240ul, "Sec2Sctl" },
    { 0x840c00ul, "Sec2CommandHead" },
    { 0x840c04ul, "Sec2CommandTail" },
    { 0x840c80ul, "Sec2MessageHead" },
    { 0x840c84ul, "Sec2MessageTail" },
    { 0x000600ul, "PmcEngines" },
    { 0x400100ul, "GrInterrupt" },
    { 0x400108ul, "GrTrap" },
    { 0x400500ul, "Gr400500" },
    { 0x40060cul, "GrBusy" },
    { 0x400700ul, "GrStatus" },
    { 0x4188b0ul, "Gpc4188b0" },
    { 0x409100ul, "FecsCpuctl" },
    { 0x409240ul, "FecsSctl" },
    { 0x409604ul, "FecsUnits" },
    { 0x409800ul, "Fecs800" },
    { 0x409804ul, "Fecs804" },
    { 0x409808ul, "Fecs808" },
    { 0x40980cul, "Fecs80c" },
    { 0x409810ul, "Fecs810" },
    { 0x409814ul, "Fecs814" },
    { 0x409818ul, "Fecs818" },
    { 0x40981cul, "Fecs81c" },
    { 0x41a100ul, "GpccsCpuctl" },
    { 0x41a240ul, "GpccsSctl" },
    { 0x41a800ul, "Gpccs800" },
    { 0x41a804ul, "Gpccs804" }
};

#define V9X_START_COUNT (sizeof(v9x_start_state) / sizeof(v9x_start_state[0]))

static void v9x_report_start(const char *section)
{
    DWORD index;

    v9x_begin();
    for (index = 0ul; index < V9X_START_COUNT; ++index) {
        v9x_read(v9x_start_state[index].offset);
    }
    v9x_run(section);
    for (index = 0ul; index < V9X_START_COUNT; ++index) {
        v9x_key(section, v9x_start_state[index].name, v9x_value(index));
    }
}

static void v9x_start_failed(const char *result)
{
    v9x_report_start("AfterFailure");
    v9x_end(result, 10u);
}

/* Reads until the bits under mask are no longer avoid, about two seconds.
 * The bus's own error value counts as no answer. Returns whether it came,
 * and the last value read. */
static int v9x_poll(const char *stage, DWORD offset, DWORD mask, DWORD avoid,
                    DWORD *value)
{
    DWORD round;
    DWORD index;

    for (round = 0ul; round < V9X_POLL_ROUNDS; ++round) {
        v9x_begin();
        for (index = 0ul; index < V9X_POLL_READS; ++index) {
            v9x_read(offset);
            v9x_op(V9X_OP_DELAY, 1000ul, 0ul, 0ul);
        }
        v9x_run(stage);
        for (index = 0ul; index < V9X_POLL_READS; ++index) {
            *value = v9x_value(index * 2ul);
            if ((*value & 0xffff0000ul) != 0xbadf0000ul &&
                (*value & mask) != avoid) {
                return 1;
            }
        }
    }
    return 0;
}

/* SEC2's queues lie in the memory it shares with the host, which its
 * program addresses from 01000000h, or in its data memory below that
 * (nvkm_falcon_pio, falcon/base.c). */
static DWORD v9x_queue_port(DWORD position, DWORD *address)
{
    if (position >= V9X_SEC2_EMEM) {
        *address = position - V9X_SEC2_EMEM;
        return V9X_SEC2 + 0xac0ul;
    }
    *address = position;
    return V9X_SEC2 + 0x1c0ul;
}

static void v9x_queue_read(DWORD position, v9x_u32 *to, DWORD count)
{
    DWORD address;
    DWORD port = v9x_queue_port(position, &address);
    DWORD index;

    v9x_begin();
    v9x_write(port, 0x02000000ul | address);
    for (index = 0ul; index < count; ++index) {
        v9x_read(port + 4ul);
    }
    v9x_run("QueueRead");
    for (index = 0ul; index < count; ++index) {
        to[index] = v9x_value(index + 1ul);
    }
}

static struct {
    DWORD head;             /* registers */
    DWORD tail;
    DWORD offset;           /* where the queue starts */
    DWORD bytes;
} v9x_commands, v9x_messages;

static v9x_u32 v9x_message[V9X_MESSAGE_WORDS];

/* One message off SEC2's queue into v9x_message (nvkm_falcon_msgq_read).
 * The first dword is unit, size, flags and sequence. */
static void v9x_receive(const char *section)
{
    char name[12];
    DWORD head;
    DWORD position;
    DWORD bytes;
    DWORD index;

    position = v9x_read_now("Message", v9x_messages.tail);
    if (!v9x_poll("Message", v9x_messages.head, 0xfffffffful, position,
                  &head)) {
        v9x_start_failed("SEC2-NO-ANSWER");
    }
    if (head < position) {
        position = v9x_messages.offset;
    }
    v9x_key(section, "Position", position);
    v9x_queue_read(position, v9x_message, 1ul);
    v9x_key(section, "Header", v9x_message[0]);
    bytes = (v9x_message[0] >> 8) & 0xfful;
    if (bytes < 4ul || bytes > sizeof(v9x_message) ||
        head - position < bytes) {
        v9x_start_failed("SEC2-MESSAGE-BAD");
    }
    bytes = (bytes + 3ul) & ~3ul;
    v9x_queue_read(position, v9x_message, bytes / 4ul);
    lstrcpyA(name, "Word");
    for (index = 1ul; index < bytes / 4ul; ++index) {
        v9x_decimal(name + 4, index);
        v9x_key(section, name, v9x_message[index]);
    }
    v9x_begin();
    v9x_write(v9x_messages.tail, position + bytes);
    v9x_write(V9X_SEC2 + 0x004ul, V9X_SEC2_MESSAGE);
    v9x_run("Message");
}

/* nvkm_sec2_init and ga102_sec2_initmsg: starts the program the loader left
 * in SEC2, and takes from its first message where its queues are. */
static void v9x_sec2_start(void)
{
    DWORD control;
    DWORD value;
    DWORD index;
    DWORD place;
    DWORD number;

    control = v9x_read_now("Sec2Start", V9X_SEC2 + V9X_FL_CPUCTL);
    v9x_key("Sec2", "CpuctlBefore", control);
    v9x_begin();
    v9x_write(V9X_SEC2 + V9X_FL_IRQMCLR, 0xfffffffful);
    v9x_write(V9X_SEC2 + ((control & V9X_FL_ALIAS) != 0ul ?
                          V9X_FL_CPUCTL_ALIAS : V9X_FL_CPUCTL),
              V9X_FL_START);
    v9x_run("Sec2Start");
    if (!v9x_poll("Sec2Start", V9X_SEC2 + 0x008ul, V9X_SEC2_MESSAGE, 0ul,
                  &value)) {
        v9x_start_failed("SEC2-SILENT");
    }
    v9x_messages.head = V9X_SEC2_MESSAGE_HEAD;
    v9x_messages.tail = V9X_SEC2_MESSAGE_HEAD + 4ul;
    v9x_messages.offset = v9x_read_now("Sec2Start", v9x_messages.tail);
    v9x_receive("Sec2Hello");
    if ((v9x_message[0] & 0xfffful) != 0x4001ul ||
        (v9x_message[1] & 0xfful) != 0ul) {
        v9x_start_failed("SEC2-MESSAGE-BAD");
    }
    for (index = 0ul; index < 2ul; ++index) {
        place = v9x_message[2ul + index * 2ul];
        value = v9x_message[3ul + index * 2ul];
        number = (value >> 16) & 0xfful;
        if (number >= 8ul) {
            v9x_start_failed("SEC2-MESSAGE-BAD");
        }
        if ((value >> 24) == 1ul) {
            v9x_messages.head = V9X_SEC2_MESSAGE_HEAD + number * 8ul;
            v9x_messages.tail = v9x_messages.head + 4ul;
            v9x_messages.offset = place;
            v9x_messages.bytes = value & 0xfffful;
        } else {
            v9x_commands.head = V9X_SEC2_COMMAND_HEAD + number * 8ul;
            v9x_commands.tail = v9x_commands.head + 4ul;
            v9x_commands.offset = place;
            v9x_commands.bytes = value & 0xfffful;
        }
    }
    if (v9x_commands.head == 0ul) {
        v9x_start_failed("SEC2-MESSAGE-BAD");
    }
}

/* ga102_sec2_acr_bootstrap_falcon: SEC2 resets one of the two processors
 * and loads it from the protected region. */
static void v9x_sec2_load(const char *section, DWORD falcon, DWORD sequence)
{
    DWORD head;
    DWORD tail;
    DWORD port;
    DWORD address;

    v9x_begin();
    v9x_read(v9x_commands.head);
    v9x_read(v9x_commands.tail);
    v9x_run("Command");
    head = v9x_value(0ul);
    tail = v9x_value(1ul);
    v9x_key(section, "CommandAt", head);
    /* Two commands after a fresh start never reach the queue's end, so
     * going back to its beginning is not written. */
    if (head != tail || head < v9x_commands.offset ||
        head - v9x_commands.offset + V9X_LOAD_BYTES + 4ul >
            v9x_commands.bytes) {
        v9x_start_failed("SEC2-QUEUE-WRONG");
    }
    port = v9x_queue_port(head, &address);
    v9x_begin();
    v9x_write(port, 0x01000000ul | address);
    /* The unit, the size, answer with status and interrupt, the number. */
    v9x_write(port + 4ul, V9X_SEC2_UNIT_ACR | (V9X_LOAD_BYTES << 8) |
                          0x00030000ul | (sequence << 24));
    v9x_write(port + 4ul, 0ul);         /* load a processor */
    v9x_write(port + 4ul, 0ul);         /* resetting it */
    v9x_write(port + 4ul, falcon);
    v9x_write(port + 4ul, 0ul);
    v9x_write(port + 4ul, 0ul);
    v9x_write(v9x_commands.head, head + V9X_LOAD_BYTES);
    v9x_run("Command");
    v9x_receive(section);
    if ((v9x_message[0] & 0xfful) != V9X_SEC2_UNIT_ACR ||
        (v9x_message[0] >> 24) != sequence ||
        ((v9x_message[0] >> 8) & 0xfful) < 16ul ||
        v9x_message[3] != falcon) {
        v9x_start_failed("SEC2-MESSAGE-BAD");
    }
    if (v9x_message[2] != 0ul) {
        v9x_start_failed("LOAD-REFUSED");
    }
    v9x_text(section, "Result", "LOADED");
}

/* One region of gr/NET_img, a list of entries of entry_bytes each. */
static const v9x_u32 *v9x_net_region(DWORD id, DWORD entry_bytes,
                                     DWORD *entries)
{
    const struct v9x_wpr_file *net = &v9x_part[V9X_WPR_NET];
    DWORD index;
    const v9x_u32 *row;

    v9x_need(net->bytes >= 8ul &&
             net->words[1] <= (net->bytes - 8ul) / 12ul, "netlist");
    for (index = 0ul; index < net->words[1]; ++index) {
        row = net->words + 2ul + index * 3ul;
        if (row[0] == id) {
            v9x_need((row[2] & 3ul) == 0ul &&
                     row[1] % entry_bytes == 0ul &&
                     v9x_inside(row[2], row[1], net->bytes), "netlist");
            *entries = row[1] / entry_bytes;
            return net->words + row[2] / 4ul;
        }
    }
    v9x_need(0, "netlist region");
    return 0;
}

/* Address and value pairs. */
static const v9x_u32 *v9x_net_list(DWORD id, DWORD *pairs)
{
    return v9x_net_region(id, 8ul, pairs);
}

/* ---- The drawing state (/setup), and what is there (/look). ---- */

/* What a failure or an exception leaves (gf100_gr_intr, gf100_gr_trap_intr,
 * tu102_fault_info_fault), and the two waits' registers. */
static const struct {
    DWORD offset;
    const char *name;
} v9x_setup_state[] = {
    { 0x000200ul, "PmcEnable" },
    { 0x020460ul, "Temperature" },
    { 0x400100ul, "GrInterrupt" },
    { 0x400108ul, "GrTrap" },
    { 0x400110ul, "GrDataError" },
    { 0x400118ul, "GrGpcs" },
    { 0x400500ul, "Gr400500" },
    { 0x40060cul, "GrBusy" },
    { 0x400700ul, "GrStatus" },
    { 0x400704ul, "GrMethod" },
    { 0x400708ul, "GrMethodData" },
    { 0x404000ul, "Dispatch" },
    { 0x404600ul, "M2mf" },
    { 0x408030ul, "Ccache" },
    { 0x405840ul, "Shader" },
    { 0x406018ul, "Unk6" },
    { 0x40601cul, "Unk6Code" },
    { 0x404490ul, "Macro" },
    { 0x404494ul, "MacroAddress" },
    { 0x40449cul, "MacroPc" },
    { 0x407020ul, "Sked" },
    { 0x404154ul, "IdleLimit" },
    { 0x404170ul, "PowerMode" },
    { 0x409800ul, "Fecs800" },
    { 0x409b00ul, "FecsChannel" },
    { 0x409c18ul, "FecsInterrupt" },
    { 0xb83080ul, "FaultAddress" },
    { 0xb83084ul, "FaultAddressHigh" },
    { 0xb83088ul, "FaultInstance" },
    { 0xb8308cul, "FaultInstanceHigh" },
    { 0xb83090ul, "FaultInfo" },
    { 0xb83094ul, "FaultStatus" }
};

#define V9X_SETUP_COUNT (sizeof(v9x_setup_state) / sizeof(v9x_setup_state[0]))
#define V9X_SETUP_AT_INTERRUPT 2ul
#define V9X_SETUP_AT_TRAP      3ul
#define V9X_GPC_TRAP           0x2c90ul

/* "Gpc", 3, "Tpcs". */
static void v9x_key_of(const char *section, const char *what, DWORD index,
                       const char *part, DWORD value)
{
    char name[32];

    lstrcpyA(name, what);
    v9x_decimal(name + lstrlenA(name), index);
    lstrcatA(name, part);
    v9x_key(section, name, value);
}

/* Returns whether the engine reports an error. */
static int v9x_report_setup(const char *section)
{
    DWORD gpcs = v9x_gr.read.gpcs;
    DWORD index;
    int bad;

    v9x_begin();
    for (index = 0ul; index < V9X_SETUP_COUNT; ++index) {
        v9x_read(v9x_setup_state[index].offset);
    }
    for (index = 0ul; index < gpcs; ++index) {
        v9x_read(V9X_GA102_GPC(index, V9X_GPC_TRAP));
    }
    v9x_run(section);
    for (index = 0ul; index < V9X_SETUP_COUNT; ++index) {
        v9x_key(section, v9x_setup_state[index].name, v9x_value(index));
    }
    for (index = 0ul; index < gpcs; ++index) {
        v9x_key_of(section, "Gpc", index, "Trap",
                   v9x_value(V9X_SETUP_COUNT + index));
    }
    bad = v9x_value(V9X_SETUP_AT_INTERRUPT) != 0ul ||
          v9x_value(V9X_SETUP_AT_TRAP) != 0ul;
    return bad;
}

static void v9x_setup_failed(const char *result)
{
    v9x_report_setup("SetupAtFailure");
    v9x_start_failed(result);
}

/* The units present, for v9x_ga102_gr_units. nouveau keeps the low byte of
 * each count. Returns false when they cannot be read or make no sense. */
static int v9x_units_read(const char *section)
{
    struct v9x_ga102_gr_read read;
    DWORD gpc;
    DWORD ppc;
    DWORD at;
    DWORD value;
    DWORD per = 2ul + V9X_GA102_PPCS_PER_GPC;
    int good = 1;

    value = v9x_read_now(section, V9X_GA102_GR_GPCS);
    v9x_key(section, "Gpcs", value);
    if ((value & 0xffff0000ul) == 0xbadf0000ul) {
        return 0;
    }
    read.gpcs = value & V9X_GA102_GR_GPCS_MASK;
    if (read.gpcs == 0ul || read.gpcs > V9X_GA102_MAX_GPCS) {
        return 0;
    }
    v9x_begin();
    for (gpc = 0ul; gpc < read.gpcs; ++gpc) {
        v9x_read(V9X_GA102_GPC(gpc, V9X_GA102_GPC_TPCS));
        v9x_read(V9X_GA102_GPC(gpc, V9X_GA102_GPC_PES));
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            v9x_read(V9X_GA102_GPC(gpc, V9X_GA102_GPC_PPC_MASK + ppc * 4ul));
        }
    }
    v9x_run(section);
    for (at = 0ul; at < read.gpcs * per; ++at) {
        good = good && (v9x_value(at) & 0xffff0000ul) != 0xbadf0000ul;
    }
    for (gpc = 0ul; gpc < read.gpcs; ++gpc) {
        at = gpc * per;
        read.tpcs[gpc] = v9x_value(at) & 0xfful;
        read.pes[gpc] = v9x_value(at + 1ul);
        v9x_key_of(section, "Gpc", gpc, "Tpcs", v9x_value(at));
        v9x_key_of(section, "Gpc", gpc, "Pes", v9x_value(at + 1ul));
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            value = v9x_value(at + 2ul + ppc);
            read.masks[gpc][ppc] = value & 0xfful;
            v9x_key_of(section, "Gpc", gpc,
                       ppc == 0ul ? "Ppc0" : ppc == 1ul ? "Ppc1" : "Ppc2",
                       value);
        }
    }
    if (!good || v9x_ga102_gr_units(&read, &v9x_gr) != V9X_STATUS_OK) {
        v9x_gr.read.gpcs = 0ul;
        return 0;
    }
    v9x_number(section, "Tpcs", v9x_gr.total);
    v9x_number(section, "Ppcs", v9x_gr.ppcs);
    v9x_number(section, "AttributeBytes",
               v9x_ga102_attribute_bytes(&v9x_gr.units));
    return 1;
}

/* Nothing in Windows 98 answers this engine's interrupt, and the set-up
 * turns its error reports on. So the run ends if the chip would pass one of
 * its two vectors on or, for a channel, its runlist's. */
static void v9x_interrupts_check(int channel)
{
    static const DWORD vectors[3] = {
        0x400154ul, 0x400160ul, V9X_GR_VECTOR
    };
    static const char *const names[3] = {
        "Vector", "OtherVector", "RunlistVector"
    };
    static const char *const leaves[3] = {
        "Allowed", "OtherAllowed", "RunlistAllowed"
    };
    DWORD vector;
    DWORD allowed;
    DWORD index;

    v9x_key("Interrupts", "TopAllowed",
            v9x_read_now("Interrupts", V9X_INTR_TOP_ALLOW));
    for (index = 0ul; index < (channel ? 3ul : 2ul); ++index) {
        vector = v9x_read_now("Interrupts", vectors[index]);
        v9x_key("Interrupts", names[index], vector);
        if ((vector & 0xffff0000ul) == 0xbadf0000ul ||
            (vector & 0xffful) >= V9X_INTR_LEAVES * 32ul) {
            v9x_end("INTERRUPT-UNKNOWN", 7u);
        }
        vector &= 0xffful;
        allowed = v9x_read_now("Interrupts",
                               V9X_INTR_LEAF_ALLOW + vector / 32ul * 4ul);
        v9x_key("Interrupts", leaves[index], allowed);
        if ((allowed & (1ul << (vector % 32ul))) != 0ul) {
            v9x_end("INTERRUPT-ALLOWED", 7u);
        }
    }
}

/* Runs steps from ga102_gr.h. An engine that stays busy is counted and,
 * after three times, no longer waited for: nouveau goes on too. A bundle
 * never taken ends the run. */
static void v9x_play(const char *stage, const struct v9x_ga102_steps *list)
{
    static DWORD waits[V9X_GAFW_OP_MAX];
    const struct v9x_ga102_step *step;
    DWORD count;
    DWORD at = 0ul;
    DWORD index;

    if (list->overflow != 0ul) {
        v9x_setup_failed("TOO-MANY-STEPS");
    }
    while (at < list->count) {
        v9x_begin();
        count = 0ul;
        /* An idle wait takes two. */
        while (at < list->count &&
               v9x_request.count + 2ul <= V9X_GAFW_OP_MAX) {
            step = &list->steps[at++];
            switch (step->op) {
            case V9X_GA102_STEP_WRITE:
                v9x_write(step->address, step->value);
                break;
            case V9X_GA102_STEP_MASK:
                v9x_op(V9X_OP_MASK, step->address, step->mask, step->value);
                break;
            case V9X_GA102_STEP_COPY:
                v9x_op(V9X_OP_COPY, step->address, step->mask, step->value);
                break;
            case V9X_GA102_STEP_IDLE:
                if (v9x_idle_timeouts < V9X_IDLE_PATIENCE) {
                    v9x_read(V9X_GA102_GR_STATUS);
                    waits[count++] = v9x_wait(V9X_GA102_GR_BUSY,
                                              V9X_GA102_GR_BUSY_BIT, 0ul);
                }
                break;
            default:
                waits[count++] = v9x_op(V9X_OP_WAIT_STUCK,
                                        V9X_GA102_GR_STATUS,
                                        V9X_GA102_GR_STATUS_BUNDLE, 0ul);
                break;
            }
        }
        v9x_run(stage);
        for (index = 0ul; index < count; ++index) {
            if (v9x_value(waits[index]) != V9X_OP_TIMEOUT) {
                continue;
            }
            if (v9x_request.ops[waits[index]][0] == V9X_OP_WAIT_STUCK) {
                v9x_number("Report", "StuckAtOp", waits[index]);
                v9x_setup_failed("BUNDLE-STUCK");
            }
            ++v9x_idle_timeouts;
        }
    }
}

/* One of NET_img's lists for the drawing state. */
static void v9x_play_list(const char *stage, DWORD id)
{
    struct v9x_ga102_net_cursor cursor;
    struct v9x_ga102_steps list;
    const v9x_u32 *words;
    DWORD entries;

    cursor.entry = 0ul;
    cursor.repeat = 0ul;
    cursor.low = 0ul;
    cursor.high = 0ul;
    cursor.done = 0ul;
    words = v9x_net_region(id, v9x_ga102_net_entry(id) * 4ul, &entries);
    for (;;) {
        v9x_ga102_steps_init(&list, v9x_steps, V9X_STEPS_MAX);
        if (!v9x_ga102_net_steps(id, words, entries, &cursor, &list)) {
            return;
        }
        v9x_play(stage, &list);
    }
}

static void v9x_video_words(DWORD address, const v9x_u32 *words, DWORD count)
{
    DWORD first = v9x_request.data_count;
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        v9x_request.data[first + index] = words[index];
    }
    v9x_request.data_count = first + count;
    v9x_op(V9X_OP_VIDEO_DATA, address - V9X_WPR_SHADOW, first, count);
}

/* The memory the state needs, cleared; the page directory that lets the
 * engine reach it and nothing else; one instance block a state. */
static void v9x_setup_memory(void)
{
    DWORD at;
    DWORD used = 0ul;
    DWORD wrong = 0ul;
    DWORD flushed;
    DWORD tables;
    DWORD index;

    v9x_begin();
    for (at = V9X_SETUP_BASE; at < V9X_SETUP_BASE + V9X_SETUP_BYTES;
         at += V9X_MIB) {
        v9x_op(V9X_OP_LOOK, at / V9X_MIB, 0ul, 0ul);
    }
    v9x_run("SetupMemoryBefore");
    for (index = 0ul; index < V9X_SETUP_BYTES / V9X_MIB; ++index) {
        used += v9x_value(index);
    }
    v9x_number("SetupMemory", "NotZeroBefore", used);
    for (at = V9X_SETUP_BASE; at < V9X_SETUP_BASE + V9X_SETUP_BYTES;
         at += V9X_MIB) {
        v9x_begin();
        v9x_op(V9X_OP_VIDEO_FILL, at - V9X_WPR_SHADOW, V9X_MIB / 4ul, 0ul);
        v9x_run("SetupMemoryClear");
    }

    if (v9x_ga102_chan_build(V9X_SETUP_BASE, V9X_SETUP_BASE,
                             V9X_SETUP_BYTES, 1ul, 0ul, v9x_region,
                             V9X_GA102_STRUCT_WORDS) != V9X_STATUS_OK) {
        v9x_setup_failed("CHANNEL-NOT-BUILT");
    }
    for (index = 0ul; index < V9X_STATES; ++index) {
        if (v9x_ga102_channel_graphics(v9x_region, V9X_GA102_STRUCT_WORDS,
                                       v9x_state_data[index] +
                                       V9X_STATE_RESERVED) !=
            V9X_STATUS_OK) {
            v9x_setup_failed("CHANNEL-NOT-BUILT");
        }
        v9x_begin();
        if (index == 0ul) {
            v9x_video_words(V9X_SETUP_BASE, v9x_region,
                            V9X_GA102_STRUCT_WORDS);
        }
        v9x_video_words(v9x_state_instance[index], v9x_region,
                        V9X_INSTANCE_WORDS);
        v9x_op(V9X_OP_VIDEO_BLOCK, v9x_state_instance[index] -
                                   V9X_WPR_SHADOW, V9X_INSTANCE_WORDS, 0ul);
        v9x_run("SetupChannel");
        for (at = 0ul; at < V9X_INSTANCE_WORDS; ++at) {
            wrong += v9x_result.block[at] != v9x_region[at] ? 1ul : 0ul;
        }
    }
    v9x_number("SetupMemory", "InstanceWrong", wrong);
    if (wrong != 0ul) {
        v9x_setup_failed("CHANNEL-WRONG");
    }

    /* As the copy engine's channel is made known (ga102_channel_probe). */
    v9x_begin();
    v9x_write(V9X_BAR_FLUSH, 1ul);
    flushed = v9x_wait(V9X_BAR_FLUSH, 2ul, 0ul);
    v9x_write(V9X_GA102_FLUSH_PDB_LOW,
              (V9X_SETUP_BASE + V9X_GA102_PD3) >> 8);
    v9x_write(V9X_GA102_FLUSH_PDB_HIGH, 0ul);
    v9x_write(V9X_GA102_FLUSH_TRIGGER,
              V9X_GA102_FLUSH_GO | V9X_GA102_FLUSH_PAGE_ALL);
    tables = v9x_wait(V9X_GA102_FLUSH_TRIGGER, V9X_GA102_FLUSH_GO, 0ul);
    v9x_run("SetupFlush");
    v9x_key("SetupMemory", "FlushWait", v9x_value(flushed));
    v9x_key("SetupMemory", "TableFlushWait", v9x_value(tables));
    if (v9x_value(flushed) == V9X_OP_TIMEOUT ||
        v9x_value(tables) == V9X_OP_TIMEOUT) {
        v9x_setup_failed("FLUSH-TIMEOUT");
    }
}

/* A command to FECS with a pointer to an instance block. done is the bit it
 * sets when finished; the one above says it refused. */
static void v9x_fecs_pointer(const char *section, const char *key,
                             DWORD instance, DWORD method, DWORD done)
{
    DWORD value;

    v9x_begin();
    v9x_op(V9X_OP_MASK, 0x409800ul, done * 3ul, 0ul);
    v9x_write(0x409500ul, 0x80000000ul | (instance >> 12));
    v9x_write(0x409504ul, method);
    v9x_run(section);
    if (!v9x_poll(section, 0x409800ul, done * 3ul, 0ul, &value)) {
        v9x_text("Report", "Unanswered", key);
        v9x_setup_failed("FECS-NO-ANSWER");
    }
    v9x_key(section, key, value);
    if ((value & (done * 2ul)) != 0ul) {
        v9x_setup_failed("FECS-REFUSED");
    }
}

/* gf100_grctx_generate: the engine's drawing state set from the lists, then
 * saved by FECS into this state's memory. Returns whether the engine then
 * reports an error. */
static int v9x_state_make(const char *section, DWORD which)
{
    static const v9x_u32 pointer_off[2] = { 0ul, 0ul };
    static const v9x_u32 reserved[5] = { 1ul, 0ul, 0ul, 0ul, 0ul };
    struct v9x_ga102_buffers buffers;
    struct v9x_ga102_steps list;
    DWORD instance = v9x_state_instance[which];
    DWORD data = v9x_state_data[which];
    DWORD limit;
    DWORD on;
    DWORD automatic;
    int bad;

    v9x_begin();
    v9x_write(0x404170ul, 0x12ul);              /* power forced on */
    on = v9x_wait(0x404170ul, 0x10ul, 0ul);
    v9x_write(0x409614ul, 0x10ul);              /* ga102_gr_fecs_reset */
    v9x_write(0x41a614ul, 0x20ul);
    v9x_op(V9X_OP_DELAY, 1000ul, 0ul, 0ul);
    v9x_write(0x409614ul, 0x110ul);
    v9x_write(0x41a614ul, 0xa20ul);
    v9x_op(V9X_OP_DELAY, 1000ul, 0ul, 0ul);
    v9x_read(0x409614ul);
    v9x_read(0x41a614ul);
    v9x_write(0x404170ul, 0x10ul);              /* power automatic */
    automatic = v9x_wait(0x404170ul, 0x10ul, 0ul);
    v9x_write(0x40802cul, 1ul);
    v9x_run(section);
    v9x_key(section, "PowerOnWait", v9x_value(on));
    v9x_key(section, "PowerAutomaticWait", v9x_value(automatic));

    v9x_fecs_pointer(section, "Bind", instance, 3ul, 0x10ul);
    /* nouveau writes these four at the start of the memory, not at the
     * state's own start, 80000h on; 24h between them is zero already. */
    v9x_begin();
    v9x_video_words(data + 0x1cul, reserved, 5ul);
    v9x_run(section);

    buffers.pagepool = V9X_SETUP_BASE + V9X_SETUP_PAGEPOOL;
    buffers.bundle = V9X_SETUP_BASE + V9X_SETUP_BUNDLE;
    buffers.attribute = V9X_SETUP_BASE + V9X_SETUP_ATTRIBUTE;
    buffers.unknown = V9X_SETUP_BASE + V9X_SETUP_UNKNOWN;
    v9x_play_list("StateRegisters", V9X_GA102_NET_STATE);
    limit = v9x_read_now(section, V9X_GA102_GR_IDLE_LIMIT);
    v9x_ga102_steps_init(&list, v9x_steps, V9X_STEPS_MAX);
    if (v9x_ga102_gr_state_begin(&v9x_gr, &buffers, &list) !=
        V9X_STATUS_OK) {
        v9x_setup_failed("STATE-NOT-BUILT");
    }
    v9x_play("StateBegin", &list);
    v9x_play_list("StateBundles", V9X_GA102_NET_BUNDLES);
    v9x_play_list("StateBundlesEach", V9X_GA102_NET_BUNDLES_VEID);
    v9x_play_list("StateBundlesWide", V9X_GA102_NET_BUNDLES_64);
    v9x_ga102_steps_init(&list, v9x_steps, V9X_STEPS_MAX);
    v9x_ga102_gr_state_end(limit, &list);
    v9x_play("StateEnd", &list);
    v9x_play_list("StateMethods", V9X_GA102_NET_METHODS);
    v9x_steps[0].op = V9X_GA102_STEP_IDLE;
    list.count = 1ul;
    v9x_play("StateIdle", &list);
    v9x_number(section, "IdleTimeouts", v9x_idle_timeouts);

    v9x_fecs_pointer(section, "Save", instance, 9ul, 1ul);
    v9x_begin();
    v9x_op(V9X_OP_MASK, 0x409b00ul, 0x80000000ul, 0ul);
    v9x_video_words(instance + V9X_INSTANCE_STATE, pointer_off, 2ul);
    v9x_run(section);
    bad = v9x_report_setup(section);
    return bad;
}

/* What FECS wrote: how much of it, its sum and, for the second, how it
 * differs from the first. */
static DWORD v9x_state_read(const char *section, DWORD which,
                            DWORD *different)
{
    DWORD used = 0ul;
    DWORD last = 0ul;
    DWORD sum = 0ul;
    DWORD at;
    DWORD index;
    DWORD count;
    DWORD value;

    *different = 0ul;
    for (at = 0ul; at < v9x_state_bytes / 4ul; at += count) {
        count = v9x_state_bytes / 4ul - at;
        if (count > V9X_GAFW_BLOCK) {
            count = V9X_GAFW_BLOCK;
        }
        v9x_video_read(section, v9x_state_data[which] + V9X_STATE_RESERVED +
                                at * 4ul - V9X_WPR_SHADOW, count);
        for (index = 0ul; index < count; ++index) {
            value = v9x_result.block[index];
            sum = ((sum << 1) | (sum >> 31)) ^ value;
            if (value != 0ul) {
                ++used;
                last = (at + index) * 4ul;
            }
            if (which == 0ul) {
                v9x_saved[at + index] = value;
            } else if (value != v9x_saved[at + index]) {
                if (*different < V9X_DIFFERENT_LISTED) {
                    v9x_key_of("Compare", "At", *different, "",
                               (at + index) * 4ul);
                }
                ++*different;
            }
        }
    }
    v9x_number(section, "NotZero", used);
    v9x_key(section, "LastNotZero", last);
    v9x_key(section, "Sum", sum);
    return used;
}

/* ---- A channel of our own on the graphics engine (/draw). ---- */

/* The channel's side of things, beside v9x_setup_state's. */
static const struct {
    DWORD offset;
    const char *name;
    int bad;                /* not zero means an error */
} v9x_channel_state[] = {
    { V9X_GR_CHANNEL_ENTRY, "ChannelEntry", 0 },
    { V9X_GR_RUNLIST + V9X_GA102_RL_ADDR_LOW, "RunlistAddress", 0 },
    { V9X_GR_RUNLIST + V9X_GA102_RL_COUNT, "RunlistCount", 0 },
    { V9X_GR_RUNLIST + V9X_GA102_RL_INFO, "RunlistInfo", 0 },
    { V9X_GR_RUNLIST + 0x094ul, "RunlistBlock", 0 },
    { V9X_GR_RUNLIST + V9X_GA102_RL_PREEMPT, "Preempt", 0 },
    /* 30h after good runs on the copy engine's runlist. */
    { V9X_GR_RUNLIST + V9X_GA102_RL_INTR, "RunlistIntr", 0 },
    { V9X_GR_RUNLIST + V9X_GA102_RL_ENGINE, "Engine", 0 },
    { V9X_GR_RUNLIST + 0x224ul, "EngineTimeout", 0 },
    { V9X_GR_RUNLIST + V9X_GA102_RL_DOORBELL_EN, "DoorbellEnable", 0 },
    { V9X_GR_HOST_A + V9X_HOST_INTR_0, "HostAIntr0", 1 },
    { V9X_GR_HOST_A + V9X_HOST_INTR_1, "HostAIntr1", 1 },
    { V9X_GR_HOST_A + 0x120ul, "HostAChannel", 0 },
    { V9X_GR_HOST_A + 0x15cul, "HostAStatus", 0 },
    { V9X_GR_HOST_B + V9X_HOST_INTR_0, "HostBIntr0", 1 },
    { V9X_GR_HOST_B + V9X_HOST_INTR_1, "HostBIntr1", 1 },
    { V9X_GR_HOST_B + 0x120ul, "HostBChannel", 0 },
    { V9X_GR_HOST_B + 0x15cul, "HostBStatus", 0 },
    /* The class on each subchannel in use (gf100_gr_intr). */
    { 0x404200ul, "Class0", 0 },
    { 0x40420cul, "Class3", 0 }
};

#define V9X_CHANNEL_COUNT \
    (sizeof(v9x_channel_state) / sizeof(v9x_channel_state[0]))
#define V9X_FAULT_FIRST      0xb83080ul
#define V9X_FAULT_WORDS      6ul

/* Everything a failure would leave, into the INI. Returns whether any of it
 * is an error. The last memory fault is compared with the one there before
 * the channel: reading the protected region in /acr leaves one. */
static int v9x_report_channel(const char *section)
{
    static DWORD fault[V9X_FAULT_WORDS];
    static int fault_known;
    DWORD index;
    DWORD value;
    int bad = v9x_report_setup(section);

    v9x_begin();
    for (index = 0ul; index < V9X_CHANNEL_COUNT; ++index) {
        v9x_read(v9x_channel_state[index].offset);
    }
    for (index = 0ul; index < V9X_FAULT_WORDS; ++index) {
        v9x_read(V9X_FAULT_FIRST + index * 4ul);
    }
    v9x_run(section);
    for (index = 0ul; index < V9X_CHANNEL_COUNT; ++index) {
        value = v9x_value(index);
        v9x_key(section, v9x_channel_state[index].name, value);
        if (v9x_channel_state[index].bad && value != 0ul) {
            bad = 1;
        }
    }
    for (index = 0ul; index < V9X_FAULT_WORDS; ++index) {
        value = v9x_value(V9X_CHANNEL_COUNT + index);
        if (!fault_known) {
            fault[index] = value;
        } else if (fault[index] != value) {
            v9x_text(section, "NewFault", "yes");
            bad = 1;
        }
    }
    fault_known = 1;
    return bad;
}

/* ga100_chan_stop and the runlist emptied, as on the copy engine. Returns
 * false when a wait ran out. */
static int v9x_channel_stop(const char *section)
{
    DWORD preempt;
    DWORD empty;
    DWORD enable;

    if (v9x_channel_up == 0ul) {
        return 1;
    }
    v9x_channel_up = 0ul;
    v9x_begin();
    v9x_write(V9X_GR_CHANNEL_ENTRY, V9X_GA102_CHAN_STOP);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_PREEMPT,
              V9X_GA102_RL_PREEMPT_GROUP | V9X_GR_CHANNEL);
    preempt = v9x_wait(V9X_GR_RUNLIST + V9X_GA102_RL_PREEMPT,
                       V9X_GA102_RL_PREEMPT_PENDING, 0ul);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_COUNT, 0ul);
    empty = v9x_wait(V9X_GR_RUNLIST + V9X_GA102_RL_INFO,
                     V9X_GA102_RL_INFO_PENDING, 0ul);
    v9x_write(V9X_GR_CHANNEL_ENTRY, V9X_GA102_CHAN_UNBIND);
    enable = v9x_read(V9X_GR_RUNLIST + V9X_GA102_RL_DOORBELL_EN);
    v9x_run(section);
    preempt = v9x_value(preempt);
    empty = v9x_value(empty);
    enable = v9x_value(enable);
    v9x_key(section, "PreemptWait", preempt);
    v9x_key(section, "EmptyWait", empty);

    v9x_begin();
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_DOORBELL_EN,
              enable & ~V9X_GA102_RL_DOORBELL_ON);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_ADDR_LOW, 0ul);
    v9x_write(V9X_GA102_FLUSH_PDB_LOW, 0ul);
    v9x_run(section);
    return preempt != V9X_OP_TIMEOUT && empty != V9X_OP_TIMEOUT;
}

/* What the chip says, then the channel taken down. */
static void v9x_draw_failed(const char *result)
{
    v9x_text("Report", "Failure", result);
    v9x_report_channel("DrawAtFailure");
    v9x_channel_stop("StopAfterFailure");
    v9x_report_channel("AfterStop");
    v9x_end(result, 11u);
}

/* Words into video memory and back. Returns how many came back wrong. */
static DWORD v9x_place(const char *stage, DWORD address,
                       const v9x_u32 *words, DWORD count)
{
    DWORD wrong = 0ul;
    DWORD at;
    DWORD part;
    DWORD index;

    for (at = 0ul; at < count; at += part) {
        part = count - at;
        if (part > V9X_GAFW_BLOCK) {
            part = V9X_GAFW_BLOCK;
        }
        v9x_begin();
        v9x_video_words(address + at * 4ul, words + at, part);
        v9x_op(V9X_OP_VIDEO_BLOCK, address + at * 4ul - V9X_WPR_SHADOW,
               part, 0ul);
        v9x_run(stage);
        for (index = 0ul; index < part; ++index) {
            wrong += v9x_result.block[index] != words[at + index] ?
                     1ul : 0ul;
        }
    }
    return wrong;
}

/* The channel's memory: gf100_gr_chan_new and _bind, a copy of the saved
 * state and the registers it begins with; then the copy engine's channel
 * structures with that state in them. */
static void v9x_channel_memory(const char *section, DWORD vector)
{
    static v9x_u32 list[V9X_GA102_BUFFER_MAX_PAIRS * 2ul];
    struct v9x_ga102_buffers buffers;
    DWORD state = v9x_state_data[1] + V9X_STATE_RESERVED;
    v9x_u32 pairs;
    DWORD wrong;

    buffers.pagepool = V9X_SETUP_BASE + V9X_SETUP_PAGEPOOL;
    buffers.bundle = V9X_SETUP_BASE + V9X_SETUP_BUNDLE;
    buffers.attribute = V9X_SETUP_BASE + V9X_SETUP_ATTRIBUTE;
    buffers.unknown = V9X_SETUP_BASE + V9X_SETUP_UNKNOWN;
    if (v9x_ga102_buffer_list(&v9x_gr.units, &buffers, list,
                              V9X_GA102_BUFFER_MAX_PAIRS, &pairs) !=
            V9X_STATUS_OK ||
        v9x_ga102_state_bind(v9x_saved, v9x_state_bytes / 4ul,
                             V9X_SETUP_BASE + V9X_DRAW_LIST, pairs) !=
            V9X_STATUS_OK ||
        v9x_ga102_chan_build(V9X_SETUP_BASE, V9X_SETUP_BASE,
                             V9X_SETUP_BYTES, V9X_GR_CHANNEL, vector,
                             v9x_region, V9X_GA102_STRUCT_WORDS) !=
            V9X_STATUS_OK ||
        v9x_ga102_channel_graphics(v9x_region, V9X_GA102_STRUCT_WORDS,
                                   state) != V9X_STATUS_OK ||
        (v9x_triangle_run &&
         v9x_ga102_chan_alias(v9x_region, V9X_GA102_STRUCT_WORDS,
                              V9X_SETUP_BASE, V9X_SETUP_BYTES,
                              V9X_SETUP_BASE + V9X_TILED_SHIFT,
                              V9X_GA102_KIND_GENERIC) != V9X_STATUS_OK)) {
        v9x_draw_failed("CHANNEL-NOT-BUILT");
    }
    v9x_number(section, "ListPairs", pairs);
    wrong = v9x_place(section, state, v9x_saved, v9x_state_bytes / 4ul);
    wrong += v9x_place(section, V9X_SETUP_BASE + V9X_DRAW_LIST, list,
                       pairs * 2ul);
    wrong += v9x_place(section, V9X_SETUP_BASE, v9x_region,
                       V9X_GA102_STRUCT_WORDS);
    v9x_number(section, "ReadBackWrong", wrong);
    if (wrong != 0ul) {
        v9x_draw_failed("CHANNEL-WRONG");
    }
}

/* The page table flush, ga100_runl_init without its interrupt enables, the
 * runlist and the channel's start: the order that ran on the copy engine
 * (ga102_channel_probe_win32.c), with two host units instead of one. */
static void v9x_channel_start(const char *section)
{
    static const DWORD hosts[2] = { V9X_GR_HOST_A, V9X_GR_HOST_B };
    DWORD vector = v9x_read_now(section, 0x400160ul);
    DWORD table = v9x_read_now(section, V9X_GR_RUNLIST +
                                        V9X_GA102_RL_CHANNELS);
    DWORD bar;
    DWORD flush;
    DWORD preempt;
    DWORD enable;
    DWORD submit;
    DWORD index;

    v9x_key(section, "Vector", vector);
    v9x_key(section, "ChannelTable", table);
    if ((vector & 0xffff0000ul) == 0xbadf0000ul ||
        table != V9X_GR_CHANNEL_TABLE) {
        v9x_draw_failed("RUNLIST-UNKNOWN");
    }
    v9x_channel_memory(section, vector);
    v9x_put = 0ul;
    v9x_payload = 0ul;

    v9x_channel_up = 1ul;
    v9x_begin();
    v9x_write(V9X_BAR_FLUSH, 1ul);
    bar = v9x_wait(V9X_BAR_FLUSH, 2ul, 0ul);
    v9x_write(V9X_GA102_FLUSH_PDB_LOW,
              (V9X_SETUP_BASE + V9X_GA102_PD3) >> 8);
    v9x_write(V9X_GA102_FLUSH_PDB_HIGH, 0ul);
    v9x_write(V9X_GA102_FLUSH_TRIGGER,
              V9X_GA102_FLUSH_GO | V9X_GA102_FLUSH_PAGE_ALL);
    flush = v9x_wait(V9X_GA102_FLUSH_TRIGGER, V9X_GA102_FLUSH_GO, 0ul);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_COUNT, 0ul);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_PREEMPT, 0ul);
    preempt = v9x_wait(V9X_GR_RUNLIST + V9X_GA102_RL_PREEMPT,
                       V9X_GA102_RL_PREEMPT_PENDING, 0ul);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_INTR, 0xfffffffful);
    for (index = 0ul; index < 2ul; ++index) {
        v9x_write(hosts[index] + V9X_HOST_INTR_0, 0xfffffffful);
        v9x_write(hosts[index] + V9X_HOST_INTR_1, 0xfffffffful);
    }
    enable = v9x_read(V9X_GR_RUNLIST + V9X_GA102_RL_DOORBELL_EN);
    v9x_run(section);
    v9x_key(section, "BarFlushWait", v9x_value(bar));
    v9x_key(section, "TableFlushWait", v9x_value(flush));
    v9x_key(section, "PreemptWait", v9x_value(preempt));
    if (v9x_value(bar) == V9X_OP_TIMEOUT ||
        v9x_value(flush) == V9X_OP_TIMEOUT ||
        v9x_value(preempt) == V9X_OP_TIMEOUT) {
        v9x_draw_failed("CHANNEL-TIMEOUT");
    }
    enable = v9x_value(enable);

    v9x_begin();
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_DOORBELL_EN,
              enable | V9X_GA102_RL_DOORBELL_ON);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_ADDR_LOW,
              V9X_SETUP_BASE + V9X_GA102_RUNLIST);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_ADDR_HIGH, 0ul);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_COUNT, V9X_GA102_RUNLIST_COUNT);
    submit = v9x_wait(V9X_GR_RUNLIST + V9X_GA102_RL_INFO,
                      V9X_GA102_RL_INFO_PENDING, 0ul);
    v9x_write(V9X_GR_CHANNEL_ENTRY, V9X_GA102_CHAN_START);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_DOORBELL, V9X_GR_CHANNEL);
    v9x_run(section);
    v9x_key(section, "SubmitWait", v9x_value(submit));
    if (v9x_value(submit) == V9X_OP_TIMEOUT) {
        v9x_draw_failed("CHANNEL-TIMEOUT");
    }
    if (v9x_report_channel(section)) {
        v9x_draw_failed("CHANNEL-ERROR");
    }
}

/* Queues the words: pushbuffer, ring entry, GP_PUT, doorbell, and a wait
 * for the payload, whose op it returns. Words too long for a slot go in the
 * one long place, so only one such run may be in flight. */
static DWORD v9x_kick(const struct v9x_ga102_push *push)
{
    DWORD at = V9X_SETUP_BASE + V9X_DRAW_PUSH +
               v9x_put * V9X_DRAW_SLOT_BYTES;
    v9x_u32 entry[2];

    if (push->overflow != 0ul || push->count == 0ul) {
        v9x_draw_failed("TOO-MANY-WORDS");
    }
    if (push->count * 4ul > V9X_DRAW_SLOT_BYTES) {
        at = V9X_SETUP_BASE + V9X_DRAW_LONG;
    }
    v9x_video_words(at, push->words, push->count);
    v9x_ga102_gp_entry(at, push->count, entry);
    v9x_video_words(V9X_SETUP_BASE + V9X_GA102_GPFIFO + v9x_put * 8ul,
                    entry, 2ul);
    v9x_put = (v9x_put + 1ul) % V9X_GA102_GPFIFO_ENTRIES;
    at = V9X_SETUP_BASE + V9X_GA102_USERD + V9X_GA102_USERD_GP_PUT -
         V9X_WPR_SHADOW;
    v9x_op(V9X_OP_VIDEO_FILL, at, 1ul, v9x_put);
    /* A read back, so the engine cannot see the doorbell first. */
    v9x_op(V9X_OP_VIDEO_BLOCK, at, 1ul, 0ul);
    v9x_write(V9X_GR_RUNLIST + V9X_GA102_RL_DOORBELL, V9X_GR_CHANNEL);
    return v9x_op(V9X_OP_VIDEO_WAIT, V9X_SETUP_BASE + V9X_GA102_SEMAPHORE -
                                     V9X_WPR_SHADOW,
                  v9x_payload, V9X_DRAW_WAIT);
}

/* The host unit writes a word: the channel is scheduled and its memory
 * reached. */
static void v9x_draw_host(const char *section)
{
    v9x_u32 words[V9X_GA102_PUSH_MAX_WORDS];
    struct v9x_ga102_push push;
    DWORD waited;

    v9x_ga102_push_init(&push, words, V9X_GA102_PUSH_MAX_WORDS);
    ++v9x_payload;
    v9x_ga102_push_release(&push, V9X_SETUP_BASE + V9X_GA102_SEMAPHORE,
                           v9x_payload);
    v9x_begin();
    waited = v9x_kick(&push);
    v9x_run(section);
    v9x_key(section, "Wait", v9x_value(waited));
    if (v9x_value(waited) == V9X_OP_TIMEOUT) {
        v9x_draw_failed("HOST-TIMEOUT");
    }
    if (v9x_report_channel(section)) {
        v9x_draw_failed("HOST-ERROR");
    }
}

/* ---- Rectangles against the CPU's own. ---- */

static v9x_u32 v9x_random(void)
{
    static v9x_u32 seed = 0x2463534ul;

    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

/* n / 255 as a float's bits, rounded to nearest, for n up to 255: the clear
 * colour that gives the byte n. */
static v9x_u32 v9x_unorm(DWORD n)
{
    DWORD exponent = 127ul;
    DWORD mantissa = 0ul;
    DWORD index;

    if (n == 0ul) {
        return 0ul;
    }
    while (n < 255ul) {
        n <<= 1;
        --exponent;
    }
    n -= 255ul;
    for (index = 0ul; index < 23ul; ++index) {
        n <<= 1;
        mantissa <<= 1;
        if (n >= 255ul) {
            n -= 255ul;
            mantissa |= 1ul;
        }
    }
    if (n * 2ul >= 255ul) {
        ++mantissa;
    }
    return (exponent << 23) + mantissa;
}

static DWORD v9x_block_address(DWORD block)
{
    if (block >= V9X_DRAW_BLOCK_COUNT) {
        return V9X_SETUP_BASE + V9X_SETUP_STATE_A +
               (block - V9X_DRAW_BLOCK_COUNT) * V9X_GAFW_BLOCK * 4ul;
    }
    return V9X_SETUP_BASE + V9X_DRAW_BLOCKS + block * V9X_GAFW_BLOCK * 4ul;
}

/* A block filled with random words, which v9x_expect then holds. */
static void v9x_block_random(const char *stage, DWORD block)
{
    DWORD index;

    for (index = 0ul; index < V9X_GAFW_BLOCK; ++index) {
        v9x_expect[block][index] = v9x_random();
    }
    v9x_begin();
    v9x_video_words(v9x_block_address(block), v9x_expect[block],
                    V9X_GAFW_BLOCK);
    v9x_run(stage);
}

/* Compares every word of a block. Returns how many differ; the first goes
 * into the INI. */
static DWORD v9x_block_compare(const char *section, const char *name,
                               DWORD block)
{
    DWORD wrong = 0ul;
    DWORD index;
    char key[32];

    v9x_video_read(section, v9x_block_address(block) - V9X_WPR_SHADOW,
                   V9X_GAFW_BLOCK);
    for (index = 0ul; index < V9X_GAFW_BLOCK; ++index) {
        if (v9x_result.block[index] == v9x_expect[block][index]) {
            continue;
        }
        if (wrong == 0ul) {
            lstrcpyA(key, name);
            lstrcatA(key, "At");
            v9x_key(section, key, index * 4ul);
            lstrcpyA(key, name);
            lstrcatA(key, "Got");
            v9x_key(section, key, v9x_result.block[index]);
            lstrcpyA(key, name);
            lstrcatA(key, "Want");
            v9x_key(section, key, v9x_expect[block][index]);
        }
        ++wrong;
    }
    lstrcpyA(key, name);
    lstrcatA(key, "Wrong");
    v9x_number(section, key, wrong);
    return wrong;
}

/* One rectangle's words, by the 2D class or the 3D class, and the same
 * rectangle in v9x_expect. first names the class and sets its state. */
static void v9x_rect_words(struct v9x_ga102_push *push, int three, int first,
                           const struct v9x_ga102_rect *rect)
{
    DWORD block = three ? V9X_DRAW_BLOCK_3D : V9X_DRAW_BLOCK_2D;
    DWORD semaphore = V9X_SETUP_BASE + V9X_GA102_SEMAPHORE;
    struct v9x_ga102_target target;
    v9x_u32 rgba[4];
    v9x_u32 colour = v9x_random();
    v9x_status status;
    DWORD x;
    DWORD y;

    target.address = v9x_block_address(block);
    target.pitch = V9X_DRAW_PITCH;
    target.width = V9X_DRAW_SIDE;
    target.height = V9X_DRAW_SIDE;
    target.tiled = 0ul;
    ++v9x_payload;
    if (three) {
        rgba[0] = v9x_unorm((colour >> 16) & 0xfful);
        rgba[1] = v9x_unorm((colour >> 8) & 0xfful);
        rgba[2] = v9x_unorm(colour & 0xfful);
        rgba[3] = v9x_unorm(colour >> 24);
        if (first) {
            v9x_ga102_push_3d_setup(push);
        }
        status = v9x_ga102_push_target(push, &target);
        if (status == V9X_STATUS_OK) {
            status = v9x_ga102_push_clear_rect(push, &target, rect, rgba);
        }
        v9x_ga102_push_3d_release(push, semaphore, v9x_payload);
    } else {
        if (first) {
            v9x_ga102_push_2d_setup(push);
        }
        status = v9x_ga102_push_2d_fill(push, &target, rect, colour);
        v9x_ga102_push_release(push, semaphore, v9x_payload);
    }
    if (status != V9X_STATUS_OK) {
        v9x_draw_failed("RECTANGLE-NOT-BUILT");
    }
    for (y = rect->y0; y < rect->y1; ++y) {
        for (x = rect->x0; x < rect->x1; ++x) {
            v9x_expect[block][y * V9X_DRAW_SIDE + x] = colour;
        }
    }
}

static const struct {
    const char *name;
    struct v9x_ga102_rect rect;
} v9x_rects[] = {
    { "Middle", { 8ul, 4ul, 72ul, 68ul } },
    { "All", { 0ul, 0ul, 128ul, 128ul } },
    { "Odd", { 3ul, 7ul, 104ul, 67ul } },
    { "FirstPixel", { 0ul, 0ul, 1ul, 1ul } },
    { "LastPixel", { 127ul, 127ul, 128ul, 128ul } },
    { "Row", { 0ul, 64ul, 128ul, 65ul } },
    { "Column", { 77ul, 0ul, 78ul, 128ul } },
    { "Wide", { 1ul, 1ul, 127ul, 4ul } }
};
#define V9X_RECT_COUNT (sizeof(v9x_rects) / sizeof(v9x_rects[0]))

/* Every rectangle with one class, each on a fresh surface. */
static void v9x_draw_rects(const char *section, int three)
{
    v9x_u32 words[V9X_DRAW_LONG_WORDS];
    struct v9x_ga102_push push;
    DWORD block = three ? V9X_DRAW_BLOCK_3D : V9X_DRAW_BLOCK_2D;
    DWORD number;
    DWORD waited;
    DWORD wrong = 0ul;

    for (number = 0ul; number < V9X_RECT_COUNT; ++number) {
        v9x_block_random(section, block);
        v9x_ga102_push_init(&push, words, V9X_DRAW_LONG_WORDS);
        /* The class and its state stay from the first on. */
        v9x_rect_words(&push, three, number == 0ul, &v9x_rects[number].rect);
        v9x_begin();
        waited = v9x_kick(&push);
        v9x_run(section);
        if (v9x_value(waited) == V9X_OP_TIMEOUT) {
            v9x_text(section, "TimedOut", v9x_rects[number].name);
            v9x_draw_failed(three ? "CLEAR-TIMEOUT" : "FILL-TIMEOUT");
        }
        if (number == 0ul && v9x_report_channel(section)) {
            v9x_draw_failed(three ? "CLEAR-ERROR" : "FILL-ERROR");
        }
        wrong += v9x_block_compare(section, v9x_rects[number].name, block);
    }
    if (v9x_report_channel(section)) {
        v9x_draw_failed(three ? "CLEAR-ERROR" : "FILL-ERROR");
    }
    v9x_number(section, "Wrong", wrong);
    if (wrong != 0ul) {
        v9x_draw_failed(three ? "CLEAR-WRONG" : "FILL-WRONG");
    }
}

/* The three blocks nothing may write. */
static void v9x_draw_around(const char *section)
{
    DWORD wrong = v9x_block_compare(section, "Below", 0ul) +
                  v9x_block_compare(section, "Between", 2ul) +
                  v9x_block_compare(section, "Above", 4ul);

    if (wrong != 0ul) {
        v9x_draw_failed("DRAWN-OUTSIDE");
    }
}

/* Fills and clears in turn, one in flight at a time. A surface has 64 cells
 * of 16 x 16 pixels and a batch draws 40 of them, each in a cell of its own
 * and inset by up to 3 pixels, so nothing covers a wrong one before the
 * compare that follows every batch. */
static void v9x_draw_soak(void)
{
    v9x_u32 words[V9X_DRAW_SLOT_BYTES / 4ul];
    struct v9x_ga102_push push;
    struct v9x_ga102_rect rect;
    DWORD waits[V9X_DRAW_BATCH];
    DWORD number = 0ul;
    DWORD batch = 0ul;
    DWORD cell;
    DWORD ticks = 0ul;
    DWORD start;
    DWORD index;

    while (number < V9X_DRAW_SOAK) {
        v9x_begin();
        for (index = 0ul; index < V9X_DRAW_BATCH; ++index) {
            cell = number / 2ul % 64ul;
            rect.x0 = cell % 8ul * 16ul;
            rect.y0 = cell / 8ul * 16ul;
            rect.x1 = rect.x0 + 16ul - batch / 4ul % 4ul;
            rect.y1 = rect.y0 + 16ul;
            rect.x0 += batch % 4ul;
            v9x_ga102_push_init(&push, words, V9X_DRAW_SLOT_BYTES / 4ul);
            v9x_rect_words(&push, (number & 1ul) != 0ul, 0, &rect);
            waits[index] = v9x_kick(&push);
            ++number;
        }
        start = GetTickCount();
        v9x_run("Soak");
        ticks += GetTickCount() - start;
        for (index = 0ul; index < V9X_DRAW_BATCH; ++index) {
            if (v9x_value(waits[index]) == V9X_OP_TIMEOUT) {
                v9x_number("Soak", "TimedOutAt",
                           number - V9X_DRAW_BATCH + index);
                v9x_draw_failed("SOAK-TIMEOUT");
            }
        }
        ++batch;
        v9x_number("Soak", "Done", number);
        if (v9x_block_compare("Soak", "Fill", V9X_DRAW_BLOCK_2D) +
            v9x_block_compare("Soak", "Clear", V9X_DRAW_BLOCK_3D) != 0ul) {
            v9x_draw_failed("SOAK-WRONG");
        }
    }
    v9x_number("Soak", "Milliseconds", ticks);
    if (v9x_report_channel("Soak")) {
        v9x_draw_failed("SOAK-ERROR");
    }
}

/* Twice from nothing: a channel that starts again shows that the first one
 * stopped cleanly. */
static void v9x_draw(void)
{
    static const char *const names[2][6] = {
        { "Channel", "Host", "Fill", "Clear", "Around", "Stop" },
        { "Channel2", "Host2", "Fill2", "Clear2", "Around2", "Stop2" }
    };
    DWORD pass;
    DWORD block;

    if (v9x_report_channel("DrawBefore")) {
        v9x_draw_failed("ERROR-BEFORE-CHANNEL");
    }
    for (pass = 0ul; pass < 2ul; ++pass) {
        for (block = 0ul; block < V9X_DRAW_BLOCK_COUNT; ++block) {
            v9x_block_random("DrawBlocks", block);
        }
        v9x_channel_start(names[pass][0]);
        v9x_draw_host(names[pass][1]);
        v9x_draw_rects(names[pass][2], 0);
        v9x_draw_rects(names[pass][3], 1);
        if (pass == 0ul) {
            v9x_draw_soak();
        }
        v9x_draw_around(names[pass][4]);
        if (!v9x_channel_stop(names[pass][5])) {
            v9x_draw_failed("STOP-TIMEOUT");
        }
        if (v9x_report_channel(names[pass][5])) {
            v9x_draw_failed("STOP-ERROR");
        }
    }
    v9x_end("DRAWN", 0u);
}

/* ---- Triangles against the CPU's own (/triangle). ---- */

/* The shaders' own errors: per TPC a status, then what each part of it says
 * (gf100_gr_trap_tpc; the two shader processors as gr/gv100.c reads them).
 * Only what is not zero goes into the INI. */
static void v9x_report_shaders(const char *section)
{
    static const DWORD offsets[] = {
        0x508ul, 0x224ul, 0x084ul, 0x48cul, 0x430ul, 0x730ul, 0x734ul,
        0x7b0ul, 0x7b4ul
    };
    DWORD parts = sizeof(offsets) / sizeof(offsets[0]);
    DWORD base;
    DWORD gpc;
    DWORD tpc;
    DWORD index;
    DWORD used = 0ul;

    for (gpc = 0ul; gpc < v9x_gr.read.gpcs; ++gpc) {
        v9x_begin();
        for (tpc = 0ul; tpc < v9x_gr.read.tpcs[gpc]; ++tpc) {
            base = V9X_GA102_GPC(gpc, 0x4000ul + tpc * 0x800ul);
            for (index = 0ul; index < parts; ++index) {
                v9x_read(base + offsets[index]);
            }
        }
        v9x_run(section);
        for (index = 0ul; index < v9x_gr.read.tpcs[gpc] * parts; ++index) {
            if (v9x_value(index) == 0ul) {
                continue;
            }
            if (used < V9X_DIFFERENT_LISTED) {
                v9x_key_of(section, "Shader", used, "At",
                           V9X_GA102_GPC(gpc, 0x4000ul + index / parts *
                                         0x800ul) + offsets[index % parts]);
                v9x_key_of(section, "Shader", used, "Value",
                           v9x_value(index));
            }
            ++used;
        }
    }
    v9x_number(section, "ShaderNotZero", used);
}

static void v9x_triangle_failed(const char *result)
{
    v9x_report_shaders("Shaders");
    v9x_draw_failed(result);
}

/*
 * A corner: the place in eighths of a pixel, z in 1/256, and k, 4, 2 or 1,
 * for w = 1, 2 or 4. c holds the four colour bytes; for a texture, u and v
 * in 1/256.
 */
struct v9x_corner {
    long x;
    long y;
    DWORD z;
    DWORD k;
    DWORD c[4];
};

/* n / 2^shift as a float's bits. */
static v9x_u32 v9x_float(long n, DWORD shift)
{
    DWORD sign = n < 0 ? 0x80000000ul : 0ul;
    DWORD value = n < 0 ? (DWORD)-n : (DWORD)n;
    DWORD exponent = 127ul + 23ul - shift;

    if (value == 0ul) {
        return 0ul;
    }
    while (value < 0x00800000ul) {
        value <<= 1;
        --exponent;
    }
    return sign | (exponent << 23) | (value & 0x007ffffful);
}

/* The corners as the vertex program reads them, after those already there.
 * Every coordinate is exact in a float. Clip space is multiplied by w. */
static void v9x_corners_put(const struct v9x_corner *corners, DWORD count,
                            int textured)
{
    v9x_u32 *words;
    long w;
    DWORD index;
    DWORD part;

    for (index = 0ul; index < count; ++index) {
        words = v9x_expect[V9X_TRI_BLOCK_DATA] +
                (V9X_TRI_VERTICES + v9x_vertex * V9X_GA102_VERTEX_BYTES) /
                4ul;
        w = (long)(4ul / corners[index].k);
        words[0] = v9x_float((corners[index].x - 512l) * w, 9ul);
        words[1] = v9x_float((corners[index].y - 512l) * w, 9ul);
        words[2] = v9x_float((long)corners[index].z * w, 8ul);
        words[3] = v9x_float(w, 0ul);
        for (part = 0ul; part < 4ul; ++part) {
            words[4ul + part] = textured ?
                v9x_float((long)corners[index].c[part], 8ul) :
                v9x_unorm(corners[index].c[part]);
        }
        ++v9x_vertex;
    }
}

static long v9x_cross(const struct v9x_corner *a, const struct v9x_corner *b,
                      long x, long y)
{
    return (b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x);
}

/* Whether a pixel whose centre is on the edge belongs to the triangle, the
 * corners going round clockwise: Direct3D's top-left rule. */
static int v9x_edge_owns(const struct v9x_corner *a,
                         const struct v9x_corner *b)
{
    return b->y < a->y || (b->y == a->y && b->x > a->x);
}

/* sum / area in 2^-24, sum being in 2^-8 of area. */
static DWORD v9x_depth_of(DWORD sum, DWORD area)
{
    DWORD value = sum / area;
    DWORD rest = sum % area;
    DWORD index;

    for (index = 0ul; index < 16ul; ++index) {
        rest <<= 1;
        value <<= 1;
        if (rest >= area) {
            rest -= area;
            value |= 1ul;
        }
    }
    return value;
}

#define V9X_TRI_TEXTURED     1ul
#define V9X_TRI_DEPTH_TEST   2ul
#define V9X_TRI_DEPTH_WRITE  4ul

/* The colour of one pixel from the three weights, or the texel there. A
 * texel's edge within 1/256 of it is left uncompared: the chip's own
 * rounding decides there. */
static DWORD v9x_shade(const struct v9x_corner *const corner[3],
                       const DWORD weight[3], DWORD flags, DWORD *mark)
{
    DWORD all = weight[0] + weight[1] + weight[2];
    DWORD colour = 0ul;
    DWORD place[2];
    DWORD part;
    DWORD sum;

    *mark = V9X_MARK_DRAWN;
    if ((flags & V9X_TRI_TEXTURED) != 0ul) {
        all *= 256ul / V9X_TRI_TEXTURE_SIDE;
        for (part = 0ul; part < 2ul; ++part) {
            sum = weight[0] * corner[0]->c[part] +
                  weight[1] * corner[1]->c[part] +
                  weight[2] * corner[2]->c[part];
            place[part] = sum / all % V9X_TRI_TEXTURE_SIDE;
            sum %= all;
            if (sum <= all / 256ul || sum >= all - all / 256ul) {
                *mark = V9X_MARK_EDGE;
            }
        }
        return v9x_expect[V9X_TRI_BLOCK_DATA][V9X_TRI_TEXTURE / 4ul +
                   place[1] * V9X_TRI_TEXTURE_SIDE + place[0]];
    }
    /* Red, green, blue, alpha to alpha, red, green, blue. */
    for (part = 0ul; part < 4ul; ++part) {
        sum = weight[0] * corner[0]->c[part] +
              weight[1] * corner[1]->c[part] +
              weight[2] * corner[2]->c[part];
        colour |= (sum + all / 2ul) / all << ((2ul - part) % 4ul * 8ul);
    }
    return colour;
}

/* Draws one triangle into v9x_expect[block], and into v9x_deep. */
static void v9x_triangle_expect(DWORD block, const struct v9x_corner *three,
                                DWORD flags)
{
    const struct v9x_corner *corner[3];
    DWORD weight[3];
    long area = v9x_cross(three, three + 1, three[2].x, three[2].y);
    long value;
    long low_x = 1024l;
    long low_y = 1024l;
    long high_x = 0l;
    long high_y = 0l;
    long x;
    long y;
    DWORD z;
    DWORD at;
    DWORD index;
    DWORD mark;
    int inside;

    if (area == 0l) {
        return;
    }
    corner[0] = three;
    corner[1] = area > 0l ? three + 1 : three + 2;
    corner[2] = area > 0l ? three + 2 : three + 1;
    area = area > 0l ? area : -area;
    for (index = 0ul; index < 3ul; ++index) {
        low_x = three[index].x < low_x ? three[index].x : low_x;
        low_y = three[index].y < low_y ? three[index].y : low_y;
        high_x = three[index].x > high_x ? three[index].x : high_x;
        high_y = three[index].y > high_y ? three[index].y : high_y;
    }
    for (y = low_y / 8l; y * 8l < high_y; ++y) {
        for (x = low_x / 8l; x * 8l < high_x; ++x) {
            inside = 1;
            for (index = 0ul; index < 3ul; ++index) {
                /* The weight of a corner: the edge facing it. */
                value = v9x_cross(corner[(index + 1ul) % 3ul],
                                  corner[(index + 2ul) % 3ul],
                                  x * 8l + 4l, y * 8l + 4l);
                if (value < 0l ||
                    (value == 0l &&
                     !v9x_edge_owns(corner[(index + 1ul) % 3ul],
                                    corner[(index + 2ul) % 3ul]))) {
                    inside = 0;
                    break;
                }
                weight[index] = (DWORD)value;
            }
            if (!inside) {
                continue;
            }
            at = (DWORD)(y * (long)V9X_DRAW_SIDE + x);
            if ((flags & V9X_TRI_DEPTH_TEST) != 0ul) {
                /* z is linear on the screen whatever w does. */
                z = v9x_depth_of(weight[0] * corner[0]->z +
                                 weight[1] * corner[1]->z +
                                 weight[2] * corner[2]->z, (DWORD)area);
                if (z >= v9x_deep[at]) {
                    continue;
                }
                if ((flags & V9X_TRI_DEPTH_WRITE) != 0ul) {
                    v9x_deep[at] = z;
                }
            }
            for (index = 0ul; index < 3ul; ++index) {
                weight[index] *= corner[index]->k;
            }
            v9x_expect[block][at] = v9x_shade(corner, weight, flags, &mark);
            v9x_mark[at] = (BYTE)mark;
        }
    }
}

/* The CPU's address of a block, and the engine's: tiled blocks are reached
 * through the second mapping. */
static DWORD v9x_block_engine(DWORD block)
{
    return v9x_block_address(block) +
           (block == V9X_TRI_BLOCK_TILED || block == V9X_TRI_BLOCK_DEPTH ?
            V9X_TILED_SHIFT : 0ul);
}

static void v9x_surface(struct v9x_ga102_target *target, DWORD block)
{
    target->address = v9x_block_engine(block);
    target->pitch = V9X_DRAW_PITCH;
    target->width = V9X_DRAW_SIDE;
    target->height = V9X_DRAW_SIDE;
    target->tiled = block == V9X_TRI_BLOCK_TILED ? 1ul : 0ul;
}

/* Everything a draw reads: programs, tables, texture. Vertices come with
 * each picture. */
static void v9x_triangle_data(void)
{
    v9x_u32 *data = v9x_expect[V9X_TRI_BLOCK_DATA];
    struct v9x_ga102_target texture;
    DWORD base = v9x_block_address(V9X_TRI_BLOCK_DATA);
    DWORD index;

    for (index = 0ul; index < V9X_GAFW_BLOCK; ++index) {
        data[index] = 0ul;
    }
    for (index = 0ul; index < V9X_TRI_TEXTURE_SIDE * V9X_TRI_TEXTURE_SIDE;
         ++index) {
        data[V9X_TRI_TEXTURE / 4ul + index] = v9x_random();
    }
    /* Entry 0 of both tables stays empty: a handle that is not read shows
     * as nothing sampled. */
    texture.address = base + V9X_TRI_TEXTURE;
    texture.pitch = V9X_TRI_TEXTURE_SIDE * 4ul;
    texture.width = V9X_TRI_TEXTURE_SIDE;
    texture.height = V9X_TRI_TEXTURE_SIDE;
    texture.tiled = 0ul;
    if (v9x_ga102_program_vertex(data + V9X_TRI_VERTEX_CODE / 4ul,
                                 V9X_TRI_CODE_WORDS, &v9x_programs[0]) !=
            V9X_STATUS_OK ||
        v9x_ga102_program_pixel(data + V9X_TRI_PIXEL_CODE / 4ul,
                                V9X_TRI_CODE_WORDS, &v9x_programs[1]) !=
            V9X_STATUS_OK ||
        v9x_ga102_program_pixel_texture(data + V9X_TRI_TEXTURE_CODE / 4ul,
                                        V9X_TRI_CODE_WORDS,
                                        &v9x_programs[2]) !=
            V9X_STATUS_OK ||
        v9x_ga102_texture_header(data + V9X_TRI_HEADERS / 4ul +
                                 V9X_GA102_TABLE_WORDS, &texture) !=
            V9X_STATUS_OK) {
        v9x_triangle_failed("DATA-NOT-BUILT");
    }
    v9x_ga102_sampler_point(data + V9X_TRI_SAMPLERS / 4ul +
                            2ul * V9X_GA102_TABLE_WORDS);
    data[V9X_TRI_CONSTANTS / 4ul] = V9X_GA102_TEXTURE_HANDLE(1ul, 2ul);
    if (v9x_place("TriangleData", base, data, V9X_GAFW_BLOCK) != 0ul) {
        v9x_triangle_failed("DATA-WRONG");
    }
    v9x_vertex = 0ul;
}

/* A picture of 128 x 128 32-bit pixels, top line first. */
static void v9x_picture_save(const char *name)
{
    static DWORD header[14];
    char path[64];
    HANDLE file;
    DWORD written;
    DWORD bytes = V9X_GAFW_BLOCK * 4ul;

    /* BITMAPFILEHEADER without its first two bytes, BITMAPINFOHEADER. */
    header[0] = 54ul + bytes;
    header[1] = 0ul;
    header[2] = 54ul;
    header[3] = 40ul;
    header[4] = V9X_DRAW_SIDE;
    header[5] = (DWORD)-(long)V9X_DRAW_SIDE;
    header[6] = 1ul | (32ul << 16);
    header[7] = 0ul;
    header[8] = bytes;
    lstrcpyA(path, V9X_DIAG_DIR);
    lstrcatA(path, "\\");
    lstrcatA(path, name);
    lstrcatA(path, ".BMP");
    file = CreateFileA(path, GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, 0);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    WriteFile(file, "BM", 2ul, &written, 0);
    WriteFile(file, header, 52ul, &written, 0);
    WriteFile(file, v9x_got, bytes, &written, 0);
    CloseHandle(file);
}

/* A block read back in lines, whichever way it lies in memory. */
static void v9x_picture_read(const char *section, DWORD block, int tiled)
{
    DWORD x;
    DWORD y;

    v9x_video_read(section, v9x_block_address(block) - V9X_WPR_SHADOW,
                   V9X_GAFW_BLOCK);
    for (y = 0ul; y < V9X_DRAW_SIDE; ++y) {
        for (x = 0ul; x < V9X_DRAW_SIDE; ++x) {
            v9x_got[y * V9X_DRAW_SIDE + x] = v9x_result.block[tiled ?
                v9x_ga102_tiled_offset(V9X_DRAW_PITCH, x, y) / 4ul :
                y * V9X_DRAW_SIDE + x];
        }
    }
}

/* The largest difference of any of the four bytes. */
static DWORD v9x_channels_apart(DWORD a, DWORD b)
{
    DWORD most = 0ul;
    DWORD shift;
    DWORD one;
    DWORD two;

    for (shift = 0ul; shift < 32ul; shift += 8ul) {
        one = (a >> shift) & 0xfful;
        two = (b >> shift) & 0xfful;
        one = one > two ? one - two : two - one;
        most = one > most ? one : most;
    }
    return most;
}

/* v9x_got against v9x_expect[block]: a pixel no triangle covers and a texel
 * must be exact, an interpolated colour may be 1 out. Returns how many are
 * wrong. */
static DWORD v9x_picture_check(const char *section, DWORD block, DWORD flags)
{
    DWORD allowed;
    DWORD apart;
    DWORD index;
    DWORD wrong = 0ul;
    DWORD near_ones = 0ul;
    DWORD drawn = 0ul;
    DWORD edge = 0ul;
    DWORD most = 0ul;

    for (index = 0ul; index < V9X_GAFW_BLOCK; ++index) {
        if (v9x_mark[index] == V9X_MARK_EDGE) {
            ++edge;
            continue;
        }
        drawn += v9x_mark[index] == V9X_MARK_DRAWN ? 1ul : 0ul;
        allowed = v9x_mark[index] == V9X_MARK_DRAWN &&
                  (flags & V9X_TRI_TEXTURED) == 0ul ? 1ul : 0ul;
        apart = v9x_channels_apart(v9x_got[index], v9x_expect[block][index]);
        most = apart > most ? apart : most;
        if (apart == 0ul) {
            continue;
        }
        if (apart <= allowed) {
            ++near_ones;
            continue;
        }
        if (wrong < 4ul) {
            v9x_key_of(section, "Wrong", wrong, "At", index);
            v9x_key_of(section, "Wrong", wrong, "Got", v9x_got[index]);
            v9x_key_of(section, "Wrong", wrong, "Want",
                       v9x_expect[block][index]);
        }
        ++wrong;
    }
    v9x_number(section, "Drawn", drawn);
    v9x_number(section, "OneOut", near_ones);
    v9x_number(section, "NotCompared", edge);
    v9x_number(section, "MostApart", most);
    v9x_number(section, "Wrong", wrong);
    return wrong;
}

/* The words before a picture's draws: target, programs, texture. */
static void v9x_picture_begin(struct v9x_ga102_push *push, DWORD block,
                              DWORD flags)
{
    DWORD data = v9x_block_address(V9X_TRI_BLOCK_DATA);
    int textured = (flags & V9X_TRI_TEXTURED) != 0ul;
    struct v9x_ga102_target target;
    DWORD index;

    v9x_surface(&target, block);
    if (v9x_ga102_push_target(push, &target) != V9X_STATUS_OK ||
        v9x_ga102_push_programs(push, data + V9X_TRI_VERTEX_CODE,
                                &v9x_programs[0],
                                data + (textured ? V9X_TRI_TEXTURE_CODE :
                                                   V9X_TRI_PIXEL_CODE),
                                &v9x_programs[textured ? 2 : 1]) !=
            V9X_STATUS_OK ||
        (textured &&
         (v9x_ga102_push_textures(push, data + V9X_TRI_HEADERS,
                                  data + V9X_TRI_SAMPLERS,
                                  V9X_TRI_TABLE_ENTRIES) != V9X_STATUS_OK ||
          v9x_ga102_push_constants(push, data + V9X_TRI_CONSTANTS,
                                   V9X_TRI_CONSTANT_BYTES) !=
              V9X_STATUS_OK))) {
        v9x_triangle_failed("PICTURE-NOT-BUILT");
    }
    for (index = 0ul; index < V9X_GAFW_BLOCK; ++index) {
        v9x_mark[index] = 0u;
    }
}

/* Triangles into the words, the vertex list and the CPU's picture. */
static void v9x_picture_draw(struct v9x_ga102_push *push, DWORD block,
                             const struct v9x_corner *corners, DWORD count,
                             DWORD flags)
{
    DWORD first;
    DWORD index;

    if (v9x_vertex + count > V9X_TRI_VERTEX_MAX) {
        v9x_vertex = 0ul;
    }
    first = v9x_vertex;
    v9x_corners_put(corners, count, (flags & V9X_TRI_TEXTURED) != 0ul);
    if (v9x_ga102_push_triangles(push, v9x_block_address(V9X_TRI_BLOCK_DATA) +
                                 V9X_TRI_VERTICES +
                                 first * V9X_GA102_VERTEX_BYTES, count) !=
        V9X_STATUS_OK) {
        v9x_triangle_failed("PICTURE-NOT-BUILT");
    }
    /* In the op list, so ahead of the doorbell. */
    index = (V9X_TRI_VERTICES + first * V9X_GA102_VERTEX_BYTES) / 4ul;
    v9x_video_words(v9x_block_address(V9X_TRI_BLOCK_DATA) + index * 4ul,
                    v9x_expect[V9X_TRI_BLOCK_DATA] + index,
                    count * V9X_GA102_VERTEX_BYTES / 4ul);
    for (index = 0ul; index < count; index += 3ul) {
        v9x_triangle_expect(block, corners + index, flags);
    }
}

/* Sends the words and waits. */
static void v9x_picture_end(const char *section, struct v9x_ga102_push *push,
                            int two)
{
    DWORD waited;

    ++v9x_payload;
    if (two) {
        v9x_ga102_push_release(push, V9X_SETUP_BASE + V9X_GA102_SEMAPHORE,
                               v9x_payload);
    } else {
        v9x_ga102_push_3d_release(push,
                                  V9X_SETUP_BASE + V9X_GA102_SEMAPHORE,
                                  v9x_payload);
    }
    waited = v9x_kick(push);
    v9x_run(section);
    if (v9x_value(waited) == V9X_OP_TIMEOUT) {
        v9x_text(section, "TimedOut", "yes");
        v9x_triangle_failed("TRIANGLE-TIMEOUT");
    }
}

#define V9X_OPAQUE           255ul
/* x and y in pixels, w 1. */
#define V9X_CORNER(x, y, z, r, g, b) \
    { (x) * 8l, (y) * 8l, (z), 4ul, { (r), (g), (b), V9X_OPAQUE } }

static const struct v9x_corner v9x_flat[3] = {
    V9X_CORNER(20l, 100l, 128ul, 255ul, 128ul, 0ul),
    V9X_CORNER(60l, 12l, 128ul, 255ul, 128ul, 0ul),
    V9X_CORNER(110l, 90l, 128ul, 255ul, 128ul, 0ul)
};
static const struct v9x_corner v9x_smooth[3] = {
    V9X_CORNER(64l, 4l, 128ul, 255ul, 0ul, 0ul),
    V9X_CORNER(124l, 122l, 128ul, 0ul, 255ul, 0ul),
    V9X_CORNER(4l, 122l, 128ul, 0ul, 0ul, 255ul)
};
/* w 1, 2 and 4: the colours crowd toward the far corner. */
static const struct v9x_corner v9x_far[3] = {
    { 32l, 976l, 128ul, 4ul, { 255ul, 0ul, 0ul, 255ul } },
    { 512l, 32l, 128ul, 1ul, { 0ul, 255ul, 0ul, 0ul } },
    { 992l, 976l, 128ul, 2ul, { 0ul, 0ul, 255ul, 128ul } }
};
/* Two that share a diagonal through pixel centres, wound opposite ways:
 * the diagonal belongs to one of them. */
static const struct v9x_corner v9x_shared[6] = {
    V9X_CORNER(16l, 16l, 128ul, 255ul, 0ul, 0ul),
    V9X_CORNER(112l, 16l, 128ul, 255ul, 0ul, 0ul),
    V9X_CORNER(16l, 112l, 128ul, 255ul, 0ul, 0ul),
    V9X_CORNER(112l, 16l, 128ul, 0ul, 0ul, 255ul),
    V9X_CORNER(16l, 112l, 128ul, 0ul, 0ul, 255ul),
    V9X_CORNER(112l, 112l, 128ul, 0ul, 0ul, 255ul)
};
/* The whole texture over the surface, four pixels a texel. */
static const struct v9x_corner v9x_texture[3] = {
    { 0l, 0l, 128ul, 4ul, { 0ul, 0ul, 0ul, 0ul } },
    { 1024l, 0l, 128ul, 4ul, { 256ul, 0ul, 0ul, 0ul } },
    { 0l, 1024l, 128ul, 4ul, { 0ul, 256ul, 0ul, 0ul } }
};
/* The same as a floor would show it: the top corners four times as far. */
static const struct v9x_corner v9x_floor[6] = {
    { 320l, 160l, 128ul, 1ul, { 0ul, 0ul, 0ul, 0ul } },
    { 704l, 160l, 128ul, 1ul, { 256ul, 0ul, 0ul, 0ul } },
    { 0l, 1000l, 128ul, 4ul, { 0ul, 256ul, 0ul, 0ul } },
    { 704l, 160l, 128ul, 1ul, { 256ul, 0ul, 0ul, 0ul } },
    { 1024l, 1000l, 128ul, 4ul, { 256ul, 256ul, 0ul, 0ul } },
    { 0l, 1000l, 128ul, 4ul, { 0ul, 256ul, 0ul, 0ul } }
};
/* A slope from near at the left to far at the right. */
static const struct v9x_corner v9x_slope[6] = {
    V9X_CORNER(8l, 8l, 64ul, 255ul, 64ul, 0ul),
    V9X_CORNER(120l, 8l, 192ul, 255ul, 64ul, 0ul),
    V9X_CORNER(8l, 120l, 64ul, 255ul, 64ul, 0ul),
    V9X_CORNER(120l, 8l, 192ul, 255ul, 64ul, 0ul),
    V9X_CORNER(120l, 120l, 192ul, 255ul, 64ul, 0ul),
    V9X_CORNER(8l, 120l, 64ul, 255ul, 64ul, 0ul)
};
/* Through the middle of it. */
static const struct v9x_corner v9x_wall[3] = {
    V9X_CORNER(16l, 24l, 128ul, 0ul, 128ul, 255ul),
    V9X_CORNER(116l, 64l, 128ul, 0ul, 128ul, 255ul),
    V9X_CORNER(16l, 104l, 128ul, 0ul, 128ul, 255ul)
};
/* In front of the slope's near end; drawn without writing its Z. */
static const struct v9x_corner v9x_ghost[3] = {
    V9X_CORNER(30l, 40l, 16ul, 255ul, 255ul, 255ul),
    V9X_CORNER(60l, 64l, 16ul, 255ul, 255ul, 255ul),
    V9X_CORNER(30l, 88l, 16ul, 255ul, 255ul, 255ul)
};
/* Behind the ghost and before the slope: seen where the ghost was. */
static const struct v9x_corner v9x_after[3] = {
    V9X_CORNER(40l, 30l, 32ul, 0ul, 200ul, 0ul),
    V9X_CORNER(52l, 64l, 32ul, 0ul, 200ul, 0ul),
    V9X_CORNER(40l, 98l, 32ul, 0ul, 200ul, 0ul)
};
/* Behind everything, with the compare off. */
static const struct v9x_corner v9x_over[3] = {
    V9X_CORNER(96l, 96l, 250ul, 255ul, 0ul, 255ul),
    V9X_CORNER(124l, 96l, 250ul, 255ul, 0ul, 255ul),
    V9X_CORNER(110l, 124l, 250ul, 255ul, 0ul, 255ul)
};

static const struct {
    const char *name;
    const char *second;         /* the section on the second channel */
    const struct v9x_corner *corners;
    DWORD count;
    DWORD block;
    DWORD flags;
} v9x_pictures[] = {
    { "Flat", "Flat2", v9x_flat, 3ul, V9X_DRAW_BLOCK_3D, 0ul },
    { "Smooth", "Smooth2", v9x_smooth, 3ul, V9X_DRAW_BLOCK_3D, 0ul },
    { "Far", "Far2", v9x_far, 3ul, V9X_DRAW_BLOCK_3D, 0ul },
    { "Shared", "Shared2", v9x_shared, 6ul, V9X_DRAW_BLOCK_3D, 0ul },
    { "Texture", "Texture2", v9x_texture, 3ul, V9X_DRAW_BLOCK_3D,
      V9X_TRI_TEXTURED },
    { "Floor", "Floor2", v9x_floor, 6ul, V9X_DRAW_BLOCK_3D,
      V9X_TRI_TEXTURED },
    { "Tiled", "Tiled2", v9x_smooth, 3ul, V9X_TRI_BLOCK_TILED, 0ul }
};
#define V9X_PICTURE_COUNT (sizeof(v9x_pictures) / sizeof(v9x_pictures[0]))

/* Random words under a picture, the tiled block's in the order the chip
 * sees them. */
static void v9x_picture_background(const char *section, DWORD block)
{
    static v9x_u32 words[V9X_GAFW_BLOCK];
    DWORD x;
    DWORD y;

    if (block != V9X_TRI_BLOCK_TILED) {
        v9x_block_random(section, block);
        return;
    }
    for (y = 0ul; y < V9X_DRAW_SIDE; ++y) {
        for (x = 0ul; x < V9X_DRAW_SIDE; ++x) {
            v9x_expect[block][y * V9X_DRAW_SIDE + x] = v9x_random();
            words[v9x_ga102_tiled_offset(V9X_DRAW_PITCH, x, y) / 4ul] =
                v9x_expect[block][y * V9X_DRAW_SIDE + x];
        }
    }
    v9x_begin();
    v9x_video_words(v9x_block_address(block), words, V9X_GAFW_BLOCK);
    v9x_run(section);
}

static DWORD v9x_picture_finish(const char *section, const char *file,
                                DWORD block, DWORD flags)
{
    v9x_picture_read(section, block, block == V9X_TRI_BLOCK_TILED);
    if (file != 0) {
        v9x_picture_save(file);
    }
    return v9x_picture_check(section, block, flags);
}

/* Slope, wall, ghost, after and over, with a Z buffer. Everything in the
 * clear, then the Z memory itself, which the CPU knows too. */
static DWORD v9x_draw_depth(const char *section, const char *file)
{
    static const v9x_u32 grey[4] = {
        0x3e4ccccdul, 0x3e4ccccdul, 0x3e4ccccdul, 0x3f800000ul
    };                                      /* 0.2: 51 of 255 */
    static const struct {
        const struct v9x_corner *corners;
        DWORD count;
        DWORD flags;
    } draws[] = {
        { v9x_slope, 6ul, V9X_TRI_DEPTH_TEST | V9X_TRI_DEPTH_WRITE },
        { v9x_wall, 3ul, V9X_TRI_DEPTH_TEST | V9X_TRI_DEPTH_WRITE },
        { v9x_ghost, 3ul, V9X_TRI_DEPTH_TEST },
        { v9x_after, 3ul, V9X_TRI_DEPTH_TEST | V9X_TRI_DEPTH_WRITE },
        { v9x_over, 3ul, 0ul }
    };
    v9x_u32 words[V9X_DRAW_LONG_WORDS];
    struct v9x_ga102_push push;
    struct v9x_ga102_target target;
    DWORD index;
    DWORD got;
    DWORD apart;
    DWORD most = 0ul;
    DWORD wrong = 0ul;
    v9x_status status;

    v9x_picture_background(section, V9X_TRI_BLOCK_TILED);
    v9x_begin();
    v9x_ga102_push_init(&push, words, V9X_DRAW_LONG_WORDS);
    v9x_picture_begin(&push, V9X_TRI_BLOCK_TILED, 0ul);
    v9x_surface(&target, V9X_TRI_BLOCK_TILED);
    if (v9x_ga102_push_depth_target(&push, &target,
                                    v9x_block_engine(V9X_TRI_BLOCK_DEPTH)) !=
        V9X_STATUS_OK) {
        v9x_triangle_failed("DEPTH-NOT-BUILT");
    }
    v9x_ga102_push_clear(&push, grey);
    v9x_ga102_push_clear_depth(&push, V9X_FLOAT_ONE);
    for (index = 0ul; index < V9X_GAFW_BLOCK; ++index) {
        v9x_expect[V9X_TRI_BLOCK_TILED][index] = 0xff333333ul;
        v9x_deep[index] = V9X_DEPTH_ONE;
    }
    for (index = 0ul; index < sizeof(draws) / sizeof(draws[0]); ++index) {
        status = v9x_ga102_push_depth_state(&push,
            (draws[index].flags & V9X_TRI_DEPTH_TEST) != 0ul ?
                V9X_GA102_DEPTH_LESS : V9X_GA102_DEPTH_OFF,
            (draws[index].flags & V9X_TRI_DEPTH_WRITE) != 0ul ? 1ul : 0ul);
        if (status != V9X_STATUS_OK) {
            v9x_triangle_failed("DEPTH-NOT-BUILT");
        }
        v9x_picture_draw(&push, V9X_TRI_BLOCK_TILED, draws[index].corners,
                         draws[index].count, draws[index].flags);
    }
    v9x_picture_end(section, &push, 0);
    if (v9x_report_channel(section)) {
        v9x_triangle_failed("DEPTH-ERROR");
    }
    wrong = v9x_picture_finish(section, file, V9X_TRI_BLOCK_TILED, 0ul);

    /* The Z memory, floats taken to 2^-24. */
    v9x_picture_read(section, V9X_TRI_BLOCK_DEPTH, 1);
    apart = 0ul;
    for (index = 0ul; index < V9X_GAFW_BLOCK; ++index) {
        got = v9x_got[index] >> 23;
        if (got > 127ul || got < 104ul) {
            got = 0ul;
        } else if (got == 127ul) {
            got = ((v9x_got[index] & 0x007ffffful) | 0x00800000ul) << 1;
        } else {
            got = ((v9x_got[index] & 0x007ffffful) | 0x00800000ul) >>
                  (126ul - got);
        }
        got = got > v9x_deep[index] ? got - v9x_deep[index] :
                                      v9x_deep[index] - got;
        most = got > most ? got : most;
        if (got > V9X_DEPTH_NEAR) {
            if (apart == 0ul) {
                v9x_number(section, "DepthWrongAt", index);
                v9x_key(section, "DepthGot", v9x_got[index]);
                v9x_key(section, "DepthWant", v9x_deep[index]);
            }
            ++apart;
        }
    }
    v9x_number(section, "DepthMostApart", most);
    v9x_number(section, "DepthWrong", apart);

    /* The next picture has no Z buffer. */
    v9x_begin();
    v9x_ga102_push_init(&push, words, V9X_DRAW_LONG_WORDS);
    v9x_ga102_push_3d_setup(&push);
    v9x_picture_end(section, &push, 0);
    return wrong + apart;
}

/* The tiled picture onto a linear surface by the 2D class: all of it, then
 * an odd part of it over random words. */
static DWORD v9x_draw_copy(const char *section, const char *file)
{
    static const struct v9x_ga102_rect rects[2] = {
        { 0ul, 0ul, 128ul, 128ul }, { 5ul, 9ul, 100ul, 122ul }
    };
    v9x_u32 words[V9X_DRAW_SLOT_BYTES / 4ul];
    struct v9x_ga102_push push;
    struct v9x_ga102_target source;
    struct v9x_ga102_target dest;
    DWORD number;
    DWORD wrong = 0ul;
    DWORD x;
    DWORD y;

    v9x_surface(&source, V9X_TRI_BLOCK_TILED);
    v9x_surface(&dest, V9X_DRAW_BLOCK_2D);
    v9x_picture_read(section, V9X_TRI_BLOCK_TILED, 1);
    for (number = 0ul; number < V9X_GAFW_BLOCK; ++number) {
        /* What the card drew, so only the copy is judged. */
        v9x_expect[V9X_TRI_BLOCK_TILED][number] = v9x_got[number];
        v9x_mark[number] = 0u;
    }
    for (number = 0ul; number < 2ul; ++number) {
        v9x_block_random(section, V9X_DRAW_BLOCK_2D);
        v9x_begin();
        v9x_ga102_push_init(&push, words, V9X_DRAW_SLOT_BYTES / 4ul);
        if (number == 0ul) {
            v9x_ga102_push_2d_setup(&push);
        }
        if (v9x_ga102_push_2d_copy(&push, &source, &dest, &rects[number]) !=
            V9X_STATUS_OK) {
            v9x_triangle_failed("COPY-NOT-BUILT");
        }
        for (y = rects[number].y0; y < rects[number].y1; ++y) {
            for (x = rects[number].x0; x < rects[number].x1; ++x) {
                v9x_expect[V9X_DRAW_BLOCK_2D][y * V9X_DRAW_SIDE + x] =
                    v9x_expect[V9X_TRI_BLOCK_TILED][y * V9X_DRAW_SIDE + x];
            }
        }
        v9x_picture_end(section, &push, 1);
        if (v9x_report_channel(section)) {
            v9x_triangle_failed("COPY-ERROR");
        }
        wrong += v9x_picture_finish(section, number == 0ul ? file : 0,
                                    V9X_DRAW_BLOCK_2D, 0ul);
    }
    return wrong;
}

/* A hundred triangles in one draw, corners on quarter pixels, overlapping
 * in order; then ninety-nine more such pictures. Slivers under 16 square
 * pixels are left out: their colour ramps are steeper than a byte a pixel
 * can say anything about. */
static DWORD v9x_draw_many(void)
{
    static struct v9x_corner corners[V9X_TRI_MANY * 3ul];
    v9x_u32 words[V9X_DRAW_LONG_WORDS];
    struct v9x_ga102_push push;
    DWORD number;
    DWORD index;
    DWORD part;
    DWORD wrong = 0ul;
    DWORD one;
    long area;

    for (number = 0ul; number < V9X_TRI_PICTURES; ++number) {
        for (index = 0ul; index < V9X_TRI_MANY * 3ul; ++index) {
            corners[index].x = (long)(v9x_random() % 513ul) * 2l;
            corners[index].y = (long)(v9x_random() % 513ul) * 2l;
            corners[index].z = 128ul;
            corners[index].k = 4ul;
            for (part = 0ul; part < 4ul; ++part) {
                corners[index].c[part] = v9x_random() >> 24;
            }
            if (index % 3ul == 2ul) {
                area = v9x_cross(&corners[index - 2ul], &corners[index - 1ul],
                                 corners[index].x, corners[index].y);
                if (area > -2048l && area < 2048l) {
                    index -= 3ul;       /* wraps, and the loop adds 1 */
                }
            }
        }
        v9x_picture_background("Many", V9X_DRAW_BLOCK_3D);
        v9x_begin();
        v9x_ga102_push_init(&push, words, V9X_DRAW_LONG_WORDS);
        v9x_picture_begin(&push, V9X_DRAW_BLOCK_3D, 0ul);
        v9x_picture_draw(&push, V9X_DRAW_BLOCK_3D, corners,
                         V9X_TRI_MANY * 3ul, 0ul);
        v9x_picture_end("Many", &push, 0);
        one = v9x_picture_finish(number == 0ul ? "Many" : "ManyLast",
                                 number == 0ul ? "MANY" : 0,
                                 V9X_DRAW_BLOCK_3D, 0ul);
        if (one != 0ul && wrong == 0ul) {
            v9x_number("Many", "FirstWrongPicture", number);
            v9x_picture_save("MANYBAD");
        }
        wrong += one;
        v9x_number("Many", "Pictures", number + 1ul);
    }
    v9x_number("Many", "AllWrong", wrong);
    if (v9x_report_channel("Many")) {
        v9x_triangle_failed("MANY-ERROR");
    }
    return wrong;
}

/* Everything twice, on two channels, as /draw does. A wrong pixel does not
 * stop the run: each picture is worth having. An error or a wait that runs
 * out does. */
static void v9x_triangles(void)
{
    static const char *const names[2][6] = {
        { "Channel", "Host", "Depth", "Copy", "Around", "Stop" },
        { "Channel2", "Host2", "Depth2", "Copy2", "Around2", "Stop2" }
    };
    v9x_u32 words[V9X_DRAW_LONG_WORDS];
    struct v9x_ga102_push push;
    const char *section;
    DWORD pass;
    DWORD number;
    DWORD block;
    DWORD one;
    DWORD wrong = 0ul;

    if (v9x_report_channel("DrawBefore")) {
        v9x_draw_failed("ERROR-BEFORE-CHANNEL");
    }
    v9x_report_shaders("ShadersBefore");
    for (pass = 0ul; pass < 2ul; ++pass) {
        for (block = 0ul; block < V9X_BLOCK_COUNT; ++block) {
            v9x_block_random("DrawBlocks", block);
        }
        v9x_triangle_data();
        v9x_channel_start(names[pass][0]);
        v9x_draw_host(names[pass][1]);
        for (number = 0ul; number < V9X_PICTURE_COUNT; ++number) {
            section = pass == 0ul ? v9x_pictures[number].name :
                                    v9x_pictures[number].second;
            block = v9x_pictures[number].block;
            if (number == 0ul) {
                v9x_begin();
                v9x_ga102_push_init(&push, words, V9X_DRAW_LONG_WORDS);
                v9x_ga102_push_3d_setup(&push);
                v9x_picture_end(section, &push, 0);
            }
            v9x_picture_background(section, block);
            v9x_begin();
            v9x_ga102_push_init(&push, words, V9X_DRAW_LONG_WORDS);
            v9x_picture_begin(&push, block, v9x_pictures[number].flags);
            v9x_picture_draw(&push, block, v9x_pictures[number].corners,
                             v9x_pictures[number].count,
                             v9x_pictures[number].flags);
            v9x_picture_end(section, &push, 0);
            if (v9x_report_channel(section)) {
                v9x_triangle_failed("TRIANGLE-ERROR");
            }
            one = v9x_picture_finish(section, pass == 0ul ?
                                     v9x_pictures[number].name : 0, block,
                                     v9x_pictures[number].flags);
            wrong += one;
        }
        wrong += v9x_draw_depth(names[pass][2], pass == 0ul ? "DEPTH" : 0);
        wrong += v9x_draw_copy(names[pass][3], pass == 0ul ? "COPY" : 0);
        if (pass == 0ul) {
            wrong += v9x_draw_many();
        }
        v9x_draw_around(names[pass][4]);
        for (block = V9X_DRAW_BLOCK_COUNT; block < V9X_BLOCK_COUNT;
             ++block) {
            if (block != V9X_TRI_BLOCK_TILED &&
                block != V9X_TRI_BLOCK_DEPTH &&
                v9x_block_compare(names[pass][4], block ==
                                  V9X_TRI_BLOCK_DATA ? "Data" : "Guard",
                                  block) != 0ul) {
                v9x_triangle_failed("DRAWN-OUTSIDE");
            }
        }
        if (!v9x_channel_stop(names[pass][5])) {
            v9x_triangle_failed("STOP-TIMEOUT");
        }
        if (v9x_report_channel(names[pass][5])) {
            v9x_triangle_failed("STOP-ERROR");
        }
    }
    v9x_report_shaders("ShadersAfter");
    v9x_number("Report", "PixelsWrong", wrong);
    v9x_end(wrong != 0ul ? "TRIANGLES-WRONG" : "TRIANGLES-DRAWN", 0u);
}

/* Both states, one after the other, or for /draw only the first. The first
 * one's result is on the disk before the second starts. */
static void v9x_setup(int draw)
{
    static const char *const sections[V9X_STATES] = { "StateA", "StateB" };
    DWORD index;
    DWORD used = 0ul;
    DWORD different = 0ul;
    int bad = 0;

    v9x_number("Setup", "StateBytes", v9x_state_bytes);
    if (v9x_state_bytes == 0ul || v9x_state_bytes > V9X_STATE_ROOM ||
        (v9x_state_bytes & 3ul) != 0ul ||
        v9x_ga102_attribute_bytes(&v9x_gr.units) >
            V9X_SETUP_BYTES - V9X_SETUP_ATTRIBUTE) {
        v9x_setup_failed("STATE-TOO-LARGE");
    }
    bad = v9x_report_setup("SetupBefore");
    v9x_setup_memory();
    for (index = 0ul; index < (draw ? 1ul : V9X_STATES); ++index) {
        if (v9x_state_make(sections[index], index)) {
            bad = 1;
        }
        used = v9x_state_read(sections[index], index, &different);
        if (used == 0ul) {
            v9x_setup_failed("STATE-EMPTY");
        }
        v9x_text("Setup", sections[index], "SAVED");
    }
    if (bad) {
        v9x_setup_failed("STATE-WITH-ERRORS");
    }
    if (v9x_triangle_run) {
        v9x_triangles();
    }
    if (draw) {
        v9x_draw();
    }
    v9x_number("Compare", "Different", different);
    if (different != 0ul) {
        v9x_end("STATES-DIFFER", 0u);
    }
    v9x_end("STATE-MADE-TWICE", 0u);
}

/* BAR1's size, from the Resizable BAR capability in the card's own copy of
 * its PCI configuration: the control's size field is a power of two MiB
 * (PCI Express specification, 7.8.6). */
static void v9x_look_bar(void)
{
    DWORD at = 0x100ul;
    DWORD value;
    DWORD entries;
    DWORD index;
    DWORD hops;

    for (hops = 0ul; hops < 48ul && at >= 0x100ul; ++hops) {
        value = v9x_read_now("LookBar", V9X_PCI_MIRROR + at);
        if (value == 0ul || value == 0xfffffffful ||
            (value & 0xffff0000ul) == 0xbadf0000ul) {
            break;
        }
        if ((value & 0xfffful) == V9X_PCI_RESIZABLE) {
            entries = (v9x_read_now("LookBar", V9X_PCI_MIRROR + at + 8ul) >>
                       5) & 7ul;
            for (index = 0ul; index < entries &&
                              at + 8ul + index * 8ul < 0x1000ul; ++index) {
                value = v9x_read_now("LookBar", V9X_PCI_MIRROR + at + 8ul +
                                                index * 8ul);
                v9x_key_of("LookBar", "Bar", value & 7ul, "Control", value);
                v9x_key_of("LookBar", "Bar", value & 7ul, "MiBShift",
                           (value >> 8) & 0x3ful);
            }
            return;
        }
        at = (value >> 20) & 0xffcul;
    }
    v9x_text("LookBar", "Resizable", "NOT-FOUND");
}

/* Writes nothing to the card: the units, BAR1's size, the temperature,
 * which interrupts are allowed, and what lies between 16 and 144 MiB. */
static void v9x_look(void)
{
    DWORD mib;
    DWORD index;
    DWORD used;

    v9x_look_bar();
    v9x_text("LookUnits", "Result",
             v9x_units_read("LookUnits") ? "GOOD" : "NOT-READABLE");
    v9x_report_setup("LookState");
    v9x_begin();
    v9x_read(V9X_INTR_TOP_ALLOW);
    for (index = 0ul; index < V9X_INTR_LEAVES; ++index) {
        v9x_read(V9X_INTR_LEAF_ALLOW + index * 4ul);
    }
    v9x_run("LookInterrupts");
    v9x_key("LookInterrupts", "Top", v9x_value(0ul));
    for (index = 0ul; index < V9X_INTR_LEAVES; ++index) {
        v9x_key_of("LookInterrupts", "Leaf", index, "",
                   v9x_value(index + 1ul));
    }
    for (mib = V9X_LOOK_FIRST; mib < V9X_LOOK_LIMIT; mib += V9X_LOOK_STEP) {
        v9x_begin();
        for (index = 0ul; index < V9X_LOOK_STEP; ++index) {
            v9x_op(V9X_OP_LOOK, mib + index, 0ul, 0ul);
        }
        v9x_run("LookMemory");
        used = 0ul;
        for (index = 0ul; index < V9X_LOOK_STEP; ++index) {
            if (v9x_value(index) == V9X_OP_TIMEOUT) {
                v9x_end("LOOK-NOT-MAPPED", 7u);
            }
            used += v9x_value(index);
            if (v9x_value(index) != 0ul) {
                v9x_key_of("LookMemory", "Mib", mib + index, "",
                           v9x_value(index));
            }
        }
        v9x_key_of("LookMemory", "From", mib, "", used);
    }
    v9x_end("LOOKED", 0u);
}

/* The part of gf100_gr_init that comes before its processors start: the
 * engine off, the memory translation copied to the GPCs, the four lists.
 * What nouveau writes after the lists (depth culling, the shader maps,
 * which errors interrupt) is for drawing: only /setup, which sets full,
 * adds it. */
static void v9x_graphics_prepare(int full)
{
    static const DWORD copies[4][2] = {
        { 0x100c80ul, 0x418880ul }, { 0x100cc8ul, 0x4188b4ul },
        { 0x100cccul, 0x4188b8ul }, { 0x100cc4ul, 0x4188b0ul }
    };
    struct v9x_ga102_steps steps;
    const v9x_u32 *list;
    DWORD values[4];
    DWORD pairs;
    DWORD total = 0ul;
    DWORD id;
    DWORD at;
    DWORD index;
    DWORD waited;

    v9x_change("GraphicsOff", 0x400500ul, 0x00010001ul, 0ul);
    v9x_begin();
    for (index = 0ul; index < 4ul; ++index) {
        v9x_read(copies[index][0]);
    }
    v9x_run("GraphicsMemory");
    for (index = 0ul; index < 4ul; ++index) {
        values[index] = v9x_value(index);
    }
    values[0] &= 0xf8001ffful;
    v9x_begin();
    v9x_write(copies[0][1], values[0]);
    v9x_write(0x418894ul, 0ul);
    for (index = 1ul; index < 4ul; ++index) {
        v9x_write(copies[index][1], values[index]);
    }
    v9x_run("GraphicsMemory");
    for (id = 48ul; id <= 51ul; ++id) {
        list = v9x_net_list(id, &pairs);
        for (at = 0ul; at < pairs; ) {
            v9x_begin();
            for (index = 0ul; index < 256ul && at < pairs; ++index, ++at) {
                v9x_write(list[at * 2ul], list[at * 2ul + 1ul]);
            }
            v9x_run("GraphicsLists");
        }
        total += pairs;
    }
    v9x_number("Graphics", "ListWrites", total);
    v9x_begin();
    v9x_read(0x400700ul);
    waited = v9x_wait(0x40060cul, 1ul, 0ul);
    if (!full) {
        v9x_write(0x400500ul, 0x00010001ul);
    }
    v9x_run("GraphicsIdle");
    v9x_number("Graphics", "IdleWait", v9x_value(waited));
    if (full) {
        if (!v9x_units_read("Units")) {
            v9x_setup_failed("UNITS-WRONG");
        }
        v9x_ga102_steps_init(&steps, v9x_steps, V9X_STEPS_MAX);
        v9x_ga102_gr_init_steps(&v9x_gr, &steps);
        v9x_play("GraphicsFull", &steps);
        v9x_number("Graphics", "FullSteps", steps.count);
    }
}

/* nvkm_falcon_v1_start for one of the two. */
static void v9x_graphics_run(const char *key, DWORD base)
{
    DWORD control = v9x_read_now("GraphicsStart", base + V9X_FL_CPUCTL);

    v9x_key("Graphics", key, control);
    v9x_begin();
    v9x_write(base + ((control & V9X_FL_ALIAS) != 0ul ?
                      V9X_FL_CPUCTL_ALIAS : V9X_FL_CPUCTL), V9X_FL_START);
    v9x_run("GraphicsStart");
}

static void v9x_fecs_command(DWORD data, DWORD method)
{
    v9x_begin();
    v9x_write(0x409800ul, 0ul);
    v9x_write(0x409500ul, data);
    v9x_write(0x409504ul, method);
    v9x_run("FecsCommand");
}

/* gf100_gr_init_ctxctl_ext: both processors loaded by SEC2 and started,
 * then FECS asked how much memory a program's drawing state takes. An
 * answer shows it runs its program, not only that it started. */
static void v9x_graphics_start(int full)
{
    static const struct {
        DWORD method;
        const char *name;
    } sizes[] = {
        { 0x10ul, "ContextBytes" },
        { 0x16ul, "DepthCullBytes" },
        { 0x25ul, "CounterBytes" }
    };
    DWORD value;
    DWORD index;

    v9x_graphics_prepare(full);
    v9x_report_start("GraphicsPrepared");
    v9x_sec2_load("LoadFecs", V9X_FALCON_FECS, 0ul);
    v9x_sec2_load("LoadGpccs", V9X_FALCON_GPCCS, 1ul);
    v9x_report_start("GraphicsLoaded");
    v9x_begin();
    v9x_write(0x409800ul, 0ul);
    v9x_write(V9X_GPCCS + V9X_FL_DMACTL, 0ul);
    v9x_write(V9X_FECS + V9X_FL_DMACTL, 0ul);
    v9x_run("GraphicsStart");
    v9x_graphics_run("GpccsCpuctlBefore", V9X_GPCCS);
    v9x_graphics_run("FecsCpuctlBefore", V9X_FECS);
    if (!v9x_poll("GraphicsReady", 0x409800ul, 1ul, 0ul, &value)) {
        v9x_start_failed("GRAPHICS-NOT-READY");
    }
    v9x_key("Graphics", "Ready", value);
    v9x_fecs_command(0x7ffffffful, 0x21ul);     /* its watchdog */
    for (index = 0ul; index < 3ul; ++index) {
        v9x_fecs_command(0ul, sizes[index].method);
        if (!v9x_poll("FecsCommand", 0x409800ul, 0xfffffffful, 0ul,
                      &value)) {
            v9x_text("Graphics", "Unanswered", sizes[index].name);
            v9x_start_failed("FECS-NO-ANSWER");
        }
        v9x_key("Graphics", sizes[index].name, value);
        if (index == 0ul) {
            v9x_state_bytes = value;
        }
    }
    v9x_report_start("GraphicsRunning");
}

/* The two states a /setup of this boot left in video memory, each to a file.
 * The size is FECS's own answer on this card, as /setup is not run here. */
static void v9x_keep(void)
{
    static const char *const paths[V9X_STATES] = {
        V9X_DIAG_PATH("STATEA.BIN"), V9X_DIAG_PATH("STATEB.BIN")
    };
    HANDLE file;
    DWORD index;
    DWORD at;
    DWORD count;
    DWORD written;

    for (index = 0ul; index < V9X_STATES; ++index) {
        file = CreateFileA(paths[index], GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, 0);
        if (file == INVALID_HANDLE_VALUE) {
            v9x_end("FILE-NOT-WRITTEN", 6u);
        }
        for (at = 0ul; at < V9X_KEEP_BYTES; at += count) {
            count = V9X_KEEP_BYTES - at;
            if (count > V9X_GAFW_BLOCK * 4ul) {
                count = V9X_GAFW_BLOCK * 4ul;
            }
            v9x_video_read("Keep", v9x_state_data[index] +
                                   V9X_STATE_RESERVED + at -
                                   V9X_WPR_SHADOW, count / 4ul);
            written = 0ul;
            WriteFile(file, v9x_result.block, count, &written, 0);
            if (written != count) {
                CloseHandle(file);
                v9x_end("FILE-NOT-WRITTEN", 6u);
            }
        }
        CloseHandle(file);
    }
    v9x_end("KEPT", 0u);
}

void __stdcall V9xGa102FirmwareEntry(void)
{
    int triangle = v9x_switch_given("/triangle");
    int draw = triangle || v9x_switch_given("/draw");
    int setup = draw || v9x_switch_given("/setup");
    int look = v9x_switch_given("/look");
    int keep = v9x_switch_given("/keep");
    int start = setup || v9x_switch_given("/start");
    int acr = start || v9x_switch_given("/acr");
    int scrub = acr || v9x_switch_given("/scrub");
    static const DWORD state_lists[5] = {
        V9X_GA102_NET_STATE, V9X_GA102_NET_BUNDLES,
        V9X_GA102_NET_BUNDLES_VEID, V9X_GA102_NET_BUNDLES_64,
        V9X_GA102_NET_METHODS
    };
    DWORD index;
    DWORD pairs;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_GAFW_PATH);
    DeleteFileA(V9X_GAFW_LOG);
    v9x_text("Report", "Tool", "V9XGAFW");
    v9x_text("Report", "Build", V9X_BUILD_ID);
    v9x_triangle_run = triangle;
    if (v9x_switch_given("/parse")) {
        for (index = 0ul; index < 3ul; ++index) {
            v9x_unit = &v9x_units[index];
            v9x_load_file();
        }
        v9x_end("PARSED", 0u);
    }
    if (v9x_switch_given("/image")) {
        v9x_load_parts();
        v9x_key("Image", "FuseRegister",
                v9x_ga102_wpr_fuse_register(v9x_part));
        /* Fuse version 1, the only one SEC2's file has: a stand-in. */
        v9x_build_image(1ul);
        v9x_print_image();
        v9x_end("BUILT", 0u);
    }
    if (v9x_switch_given("/load")) {
        v9x_device = CreateFileA(V9X_GAFW_VXD, 0, 0, 0, CREATE_NEW,
                                 FILE_FLAG_DELETE_ON_CLOSE, 0);
        if (v9x_device == INVALID_HANDLE_VALUE) {
            v9x_key("Report", "LoadError", GetLastError());
            v9x_end("VXD-LOAD-FAILED", 2u);
        }
        v9x_begin();
        v9x_run("Load");
        v9x_end("LOADED", 0u);
    }
    if (!scrub && !look && !keep && !v9x_switch_given("/state")) {
        v9x_end("NOTHING-ASKED", 0u);
    }
    if (scrub) {
        /* A bad file ends the run before the card is touched. */
        for (index = 0ul; index < (acr ? 3ul : 1ul); ++index) {
            v9x_unit = &v9x_units[index];
            v9x_load_file();
        }
        if (acr) {
            v9x_load_parts();
            if (v9x_ga102_wpr_fuse_register(v9x_part) == 0ul) {
                v9x_end("BAD-FILE", 5u);
            }
            v9x_build_image(0ul);
            for (index = 48ul; index <= 51ul; ++index) {
                v9x_net_list(index, &pairs);
            }
            for (index = 0ul; index < 5ul; ++index) {
                v9x_net_region(state_lists[index],
                               v9x_ga102_net_entry(state_lists[index]) * 4ul,
                               &pairs);
            }
        }
    }
    v9x_open();
    if (keep && !scrub) {
        v9x_keep();
    }
    v9x_report_state("Before");
    if (look && !scrub) {
        v9x_look();
    }
    if (scrub) {
        if (start && (v9x_read_now("Precheck", V9X_WPR_END_REG) &
                      0xffffff00ul) == 0ul) {
            /* nouveau resets every engine before the first file runs. */
            v9x_begin();
            v9x_op(V9X_OP_RESET, V9X_RESET_GRAPHICS, 0ul, 0ul);
            v9x_op(V9X_OP_DELAY, 1000ul, 0ul, 0ul);
            v9x_op(V9X_OP_RESET, V9X_RESET_GRAPHICS + 1ul, 0ul, 0ul);
            v9x_run("GraphicsReset");
        }
        if (setup) {
            v9x_interrupts_check(draw);
        }
        v9x_scrub();
        if (!acr) {
            v9x_end("UNLOCKED", 0u);
        }
        v9x_acr();
        if (!start) {
            v9x_end("LOADERS-RAN", 0u);
        }
        v9x_sec2_start();
        v9x_graphics_start(setup);
        if (setup) {
            v9x_setup(draw);
        }
        v9x_end("GRAPHICS-PROCESSORS-RUN", 0u);
    }
    v9x_end("STATE-READ", 0u);
}
