/*
 * Starts the RTX 3080's graphics engine. See velocity9x/ga102_start.h.
 *
 * The stages and their order are V9XGAFW.EXE's, which ran on M-Y594FB
 * (tools\diag\ga102_firmware_probe_win32.c and the records it names). They
 * follow Linux nouveau (MIT-licensed, read 2026-12-27); each function names
 * the one it follows. What differs from the probe: one drawing state is made
 * instead of two, and no register dumps are taken.
 *
 * Every wait is bounded, and the first thing to go wrong ends the start.
 */
#include "velocity9x/ga102_start.h"

/* ---- Registers. ---- */

#define V9X_GAS_BOOT_0           0x000000ul
#define V9X_GAS_BOOT_MASK        0x1ff00000ul
#define V9X_GAS_BOOT_GA102       0x17200000ul
#define V9X_GAS_TIMER            0x009400ul
/* Engines out of reset (mc/ga100.c); the bits are the card's own device
 * table's (docs\probe\m-y594fb-ga102-2026-12-27\V9XNVG.INI). */
#define V9X_GAS_ENGINES          0x000600ul
#define V9X_GAS_ENGINE_GRAPHICS  0x00001000ul
#define V9X_GAS_ENGINE_NVDEC     0x00008000ul
#define V9X_GAS_ENGINE_SEC2      0x00000002ul
#define V9X_GAS_BAR_FLUSH        0x070000ul
#define V9X_GAS_BAR_FLUSH_BUSY   0x00000002ul
/* Set: BAR1 goes through a page table and is not video memory as it is. */
#define V9X_GAS_BAR1_TABLE       0xb80f40ul
#define V9X_GAS_BAR1_TABLE_ON    0x80000000ul
#define V9X_GAS_MEMORY_LOCK      0x1fa80cul
#define V9X_GAS_MEMORY_LOCKED    0x00000010ul
#define V9X_GAS_REGION_START     0x1fa81cul
#define V9X_GAS_REGION_END       0x1fa820ul
#define V9X_GAS_REGION_MASK      0xffffff00ul
/* Interrupts allowed, 32 a register (vfn/tu102.c). */
#define V9X_GAS_INTR_ALLOW       0xb81200ul
#define V9X_GAS_INTR_LEAVES      16ul
#define V9X_GAS_FAULT            0xb83080ul
#define V9X_GAS_FAULT_WORDS      6ul
/* What the bus answers for a register the CPU may not read. */
#define V9X_GAS_REFUSED_MASK     0xffff0000ul
#define V9X_GAS_REFUSED          0xbadf0000ul

/* A falcon processor, from its base (falcon/gm200.c, gp102.c, ga102.c). */
#define V9X_GAS_FL_IRQ_SEEN      0x004ul
#define V9X_GAS_FL_IRQ           0x008ul
#define V9X_GAS_FL_IRQ_OFF       0x014ul
#define V9X_GAS_FL_MAILBOX0      0x040ul
#define V9X_GAS_FL_INTERFACE     0x048ul
#define V9X_GAS_FL_IDENTITY      0x084ul
#define V9X_GAS_FL_HWCFG2        0x0f4ul
#define V9X_GAS_FL_CLEARING      0x00001000ul
#define V9X_GAS_FL_CONTROL       0x100ul
#define V9X_GAS_FL_START         0x00000002ul
#define V9X_GAS_FL_HALTED        0x00000010ul
#define V9X_GAS_FL_ALIASED       0x00000040ul
#define V9X_GAS_FL_BOOT_VECTOR   0x104ul
#define V9X_GAS_FL_DMA_CONTROL   0x10cul
#define V9X_GAS_FL_DMA_SOURCE    0x110ul
#define V9X_GAS_FL_DMA_DEST      0x114ul
#define V9X_GAS_FL_DMA_COMMAND   0x118ul
#define V9X_GAS_FL_DMA_IDLE      0x00000002ul
#define V9X_GAS_FL_DMA_OFFSET    0x11cul
#define V9X_GAS_FL_DMA_HIGH      0x128ul
#define V9X_GAS_FL_ALIAS         0x130ul
#define V9X_GAS_FL_RESET         0x3c0ul
#define V9X_GAS_FL_TARGET        0x600ul
#define V9X_GAS_FL_TARGET_MASK   0x00010007ul
#define V9X_GAS_FL_TARGET_SYSTEM 0x00000005ul  /* physical, coherent */
#define V9X_GAS_FL_624           0x624ul
/* 256 bytes a transfer: into code memory, marked secure, or into data. */
#define V9X_GAS_DMA_BYTES        256ul
#define V9X_GAS_DMA_CODE         0x00000614ul
#define V9X_GAS_DMA_DATA         0x00000600ul
/* Its second block of registers. */
#define V9X_GAS_F2_ALGORITHM     0x180ul
#define V9X_GAS_F2_UCODE         0x198ul
#define V9X_GAS_F2_ENGINE        0x19cul
#define V9X_GAS_F2_SIGNATURE     0x210ul
#define V9X_GAS_F2_SELECT        0x668ul
#define V9X_GAS_F2_SELECT_OTHER  0x00000010ul

#define V9X_GAS_SEC2             0x840000ul
#define V9X_GAS_COMMAND_HEAD     0x840c00ul
#define V9X_GAS_MESSAGE_HEAD     0x840c80ul
#define V9X_GAS_SEC2_MESSAGE     0x00000040ul
/* The memory it shares with the host, as its program addresses it. */
#define V9X_GAS_SEC2_SHARED      0x01000000ul
#define V9X_GAS_SEC2_LOADER      7ul           /* its unit that loads */
#define V9X_GAS_LOAD_BYTES       24ul

#define V9X_GAS_FECS             0x409000ul
#define V9X_GAS_GPCCS            0x41a000ul
#define V9X_GAS_FALCON_FECS      2ul
#define V9X_GAS_FALCON_GPCCS     3ul
#define V9X_GAS_FECS_ANSWER      0x409800ul
#define V9X_GAS_FECS_DATA        0x409500ul
#define V9X_GAS_FECS_METHOD      0x409504ul
#define V9X_GAS_FECS_CHANNEL     0x409b00ul

#define V9X_GAS_GR_INTR          0x400100ul
#define V9X_GAS_GR_TRAP          0x400108ul
#define V9X_GAS_GR_VECTOR        0x400154ul
#define V9X_GAS_GR_VECTOR_2      0x400160ul
#define V9X_GAS_GR_ENABLE        0x400500ul
#define V9X_GAS_GR_ENABLED       0x00010001ul
#define V9X_GAS_GR_POWER         0x404170ul

/* The graphics runlist, from the card's device table and the runlist's own
 * registers (V9XNVG.INI): its channel table at C20000h, two host units. */
#define V9X_GAS_RUNLIST          0xc00000ul
#define V9X_GAS_RUNLIST_VECTOR   (V9X_GAS_RUNLIST + 0x160ul)
#define V9X_GAS_CHANNEL          1ul
#define V9X_GAS_CHANNEL_TABLE    0x00c2000bul
#define V9X_GAS_CHANNEL_ENTRY    (0xc20000ul + V9X_GAS_CHANNEL * 4ul)
#define V9X_GAS_HOST_A           0x040000ul
#define V9X_GAS_HOST_B           0x040800ul
#define V9X_GAS_HOST_INTR_0      0x108ul
#define V9X_GAS_HOST_INTR_1      0x148ul

/* ---- Limits. A read across the bus takes about 1 us. ---- */

#define V9X_GAS_WAIT_READS       1000000ul
#define V9X_GAS_POLLS            2000ul
#define V9X_GAS_POLL_DELAY       1000ul
/* An engine that stays busy is waited for this often, then no longer:
 * nouveau goes on too. */
#define V9X_GAS_IDLE_PATIENCE    3ul

/* ---- The three signed files that run first. ---- */

#define V9X_GAS_FILE_MAGIC       0x000010deul

struct v9x_gas_unit {
    v9x_u32 base;
    v9x_u32 second;
    v9x_u32 engine_bit;      /* its reset, or 0 */
    v9x_u32 has_select;      /* two cores, and a reset of its own */
    v9x_u32 fuses;
    v9x_u32 engine;          /* what the file must say it is for */
    v9x_u32 ucode;
};

/* By file number: NVDEC runs the scrubber, SEC2 the first half of the
 * secure loader, the GSP the second. */
static const struct v9x_gas_unit v9x_gas_units[3] = {
    { 0x848000ul, 0x849c00ul, V9X_GAS_ENGINE_NVDEC, 0ul, 0x824100ul,
      4ul, 14ul },
    { V9X_GAS_SEC2, 0x841000ul, V9X_GAS_ENGINE_SEC2, 1ul, 0x824140ul,
      1ul, 1ul },
    { 0x110000ul, 0x111000ul, 0ul, 1ul, 0x8241c0ul, 0x400ul, 1ul }
};
#define V9X_GAS_FILE_SCRUBBER    0u
#define V9X_GAS_FILE_AHESASC     1u
#define V9X_GAS_FILE_ASB         2u
/* The rest are ga102_wpr.h's, in its order. */
#define V9X_GAS_FILE_IMAGE       3u

struct v9x_gas_parts {
    v9x_u32 image;
    v9x_u32 image_bytes;
    v9x_u32 signature_at;    /* in the image */
    v9x_u32 signatures;
    v9x_u32 signature_count;
    v9x_u32 signature_bytes;
    v9x_u32 version;
    v9x_u32 code;
    v9x_u32 code_bytes;
    v9x_u32 data;
    v9x_u32 data_bytes;
};

/* ---- The card. ---- */

/* Keeps the first reason. Always false, so a caller can return it. */
static int v9x_gas_fail(struct v9x_ga102_start *start, const char *bad)
{
    if (start->bad == 0) {
        start->bad = bad;
    }
    return 0;
}

static void v9x_gas_note(struct v9x_ga102_start *start, const char *name,
                         v9x_u32 value)
{
    if (start->card->note != 0) {
        start->card->note(name, value);
    }
}

static v9x_u32 v9x_gas_read(struct v9x_ga102_start *start, v9x_u32 offset)
{
    return start->card->read(offset);
}

/* Read back across the bus, as the probe did, so each write has reached the
 * card before the next. */
static void v9x_gas_write(struct v9x_ga102_start *start, v9x_u32 offset,
                          v9x_u32 value)
{
    start->card->write(offset, value);
    (void)start->card->read(V9X_GAS_BOOT_0);
}

static void v9x_gas_mask(struct v9x_ga102_start *start, v9x_u32 offset,
                         v9x_u32 mask, v9x_u32 value)
{
    v9x_gas_write(start, offset,
                  (v9x_gas_read(start, offset) & ~mask) | value);
}

static int v9x_gas_refused(v9x_u32 value)
{
    return (value & V9X_GAS_REFUSED_MASK) == V9X_GAS_REFUSED;
}

static void v9x_gas_delay(struct v9x_ga102_start *start, v9x_u32 reads)
{
    while (reads-- != 0ul) {
        (void)v9x_gas_read(start, V9X_GAS_TIMER);
    }
}

static int v9x_gas_wait(struct v9x_ga102_start *start, v9x_u32 offset,
                        v9x_u32 mask, v9x_u32 value)
{
    v9x_u32 reads;

    for (reads = 0ul; reads < V9X_GAS_WAIT_READS; ++reads) {
        if ((v9x_gas_read(start, offset) & mask) == value) {
            return 1;
        }
    }
    return 0;
}

/* Until the bits under mask are no longer avoid, a few seconds. The bus's
 * error value is no answer. */
static int v9x_gas_poll(struct v9x_ga102_start *start, v9x_u32 offset,
                        v9x_u32 mask, v9x_u32 avoid, v9x_u32 *value)
{
    v9x_u32 polls;

    for (polls = 0ul; polls < V9X_GAS_POLLS; ++polls) {
        *value = v9x_gas_read(start, offset);
        if (!v9x_gas_refused(*value) && (*value & mask) != avoid) {
            return 1;
        }
        v9x_gas_delay(start, V9X_GAS_POLL_DELAY);
    }
    return 0;
}

static volatile v9x_u32 *v9x_gas_memory(struct v9x_ga102_start *start,
                                        v9x_u32 address)
{
    return start->card->memory + (address - V9X_GA102_3D_MEMORY) / 4ul;
}

static void v9x_gas_clear(struct v9x_ga102_start *start, v9x_u32 address,
                          v9x_u32 bytes)
{
    volatile v9x_u32 *to = v9x_gas_memory(start, address);
    v9x_u32 index;

    for (index = 0ul; index < bytes / 4ul; ++index) {
        to[index] = 0ul;
    }
}

/* Words into video memory, and whether they read back. */
static int v9x_gas_place(struct v9x_ga102_start *start, v9x_u32 address,
                         const v9x_u32 *words, v9x_u32 count)
{
    volatile v9x_u32 *to = v9x_gas_memory(start, address);
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        to[index] = words[index];
    }
    for (index = 0ul; index < count; ++index) {
        if (to[index] != words[index]) {
            return v9x_gas_fail(start, "video memory does not hold data");
        }
    }
    return 1;
}

/* The page table flush, after what the CPU wrote through BAR1 has arrived
 * (vmmtu102.c). */
static int v9x_gas_flush(struct v9x_ga102_start *start)
{
    v9x_gas_write(start, V9X_GAS_BAR_FLUSH, 1ul);
    if (!v9x_gas_wait(start, V9X_GAS_BAR_FLUSH, V9X_GAS_BAR_FLUSH_BUSY,
                      0ul)) {
        return v9x_gas_fail(start, "memory flush never ended");
    }
    v9x_gas_write(start, V9X_GA102_FLUSH_PDB_LOW,
                  (V9X_GA102_3D_WORK + V9X_GA102_PD3) >> 8);
    v9x_gas_write(start, V9X_GA102_FLUSH_PDB_HIGH, 0ul);
    v9x_gas_write(start, V9X_GA102_FLUSH_TRIGGER,
                  V9X_GA102_FLUSH_GO | V9X_GA102_FLUSH_PAGE_ALL);
    if (!v9x_gas_wait(start, V9X_GA102_FLUSH_TRIGGER, V9X_GA102_FLUSH_GO,
                      0ul)) {
        return v9x_gas_fail(start, "page table flush never ended");
    }
    return 1;
}

/* ---- The files. ---- */

/* A dword of a file; every offset comes from the file. */
static v9x_u32 v9x_gas_at(struct v9x_ga102_start *start, v9x_u16 number,
                          v9x_u32 offset)
{
    const struct v9x_wpr_file *file = &start->file[number];

    if ((offset & 3ul) != 0ul || file->bytes < 4ul ||
        offset > file->bytes - 4ul) {
        (void)v9x_gas_fail(start, "a signed file is damaged");
        return 0ul;
    }
    return file->words[offset / 4ul];
}

static int v9x_gas_inside(v9x_u32 at, v9x_u32 count, v9x_u32 limit)
{
    return at <= limit && count <= limit - at;
}

/* The container nouveau's nvkm_falcon_fw_ctor_hs_v2 reads. */
static int v9x_gas_parse(struct v9x_ga102_start *start, v9x_u16 number,
                         struct v9x_gas_parts *parts)
{
    const struct v9x_gas_unit *unit = &v9x_gas_units[number];
    v9x_u32 bytes = start->file[number].bytes;
    v9x_u32 header = v9x_gas_at(start, number, 12ul);
    v9x_u32 meta = v9x_gas_at(start, number, header + 16ul);
    v9x_u32 load = v9x_gas_at(start, number, header + 28ul);

    parts->image = v9x_gas_at(start, number, 16ul);
    parts->image_bytes = v9x_gas_at(start, number, 20ul);
    parts->signature_at = v9x_gas_at(start, number,
        v9x_gas_at(start, number, header + 8ul));
    parts->signature_count = v9x_gas_at(start, number,
        v9x_gas_at(start, number, header + 24ul));
    parts->signatures = v9x_gas_at(start, number, header) +
        v9x_gas_at(start, number, v9x_gas_at(start, number, header + 12ul));
    parts->version = v9x_gas_at(start, number, meta);
    parts->data = v9x_gas_at(start, number, load + 8ul);
    parts->data_bytes = v9x_gas_at(start, number, load + 12ul);
    parts->code = v9x_gas_at(start, number, load + 20ul);
    parts->code_bytes = v9x_gas_at(start, number, load + 24ul);
    if (start->bad != 0) {
        return 0;
    }
    if (parts->signature_count == 0ul || parts->signature_count > 32ul) {
        return v9x_gas_fail(start, "a signed file is damaged");
    }
    parts->signature_bytes = v9x_gas_at(start, number, header + 4ul) /
                             parts->signature_count;
    if (v9x_gas_at(start, number, 0ul) != V9X_GAS_FILE_MAGIC ||
        v9x_gas_at(start, number, meta + 4ul) != unit->engine ||
        v9x_gas_at(start, number, meta + 8ul) != unit->ucode ||
        ((parts->image | parts->image_bytes | parts->signatures |
          parts->signature_at | parts->signature_bytes) & 3ul) != 0ul ||
        parts->signature_bytes == 0ul ||
        parts->signature_bytes > 0x1000ul ||
        !v9x_gas_inside(parts->image, parts->image_bytes, bytes) ||
        parts->image_bytes > V9X_GA102_RECORD ||
        !v9x_gas_inside(parts->signatures,
                        parts->signature_bytes * parts->signature_count,
                        bytes) ||
        !v9x_gas_inside(parts->signature_at, parts->signature_bytes,
                        parts->image_bytes) ||
        parts->code_bytes == 0ul || parts->data_bytes == 0ul ||
        ((parts->code | parts->code_bytes | parts->data |
          parts->data_bytes) & (V9X_GAS_DMA_BYTES - 1ul)) != 0ul ||
        !v9x_gas_inside(parts->code, parts->code_bytes,
                        parts->image_bytes) ||
        !v9x_gas_inside(parts->data, parts->data_bytes,
                        parts->image_bytes) ||
        parts->signature_at < parts->data ||
        (number == V9X_GAS_FILE_AHESASC && parts->data_bytes < 0x240ul)) {
        return v9x_gas_fail(start, "a signed file is damaged");
    }
    return 1;
}

/* One list of gr/NET_img, in entries of entry_bytes. */
static const v9x_u32 *v9x_gas_list(struct v9x_ga102_start *start, v9x_u32 id,
                                   v9x_u32 entry_bytes, v9x_u32 *entries)
{
    const struct v9x_wpr_file *net =
        &start->file[V9X_GAS_FILE_IMAGE + V9X_WPR_NET];
    const v9x_u32 *row;
    v9x_u32 index;

    *entries = 0ul;
    if (net->bytes < 8ul || net->words[1] > (net->bytes - 8ul) / 12ul) {
        (void)v9x_gas_fail(start, "NET_img.bin is damaged");
        return 0;
    }
    for (index = 0ul; index < net->words[1]; ++index) {
        row = net->words + 2ul + index * 3ul;
        if (row[0] == id) {
            if ((row[2] & 3ul) != 0ul || row[1] % entry_bytes != 0ul ||
                !v9x_gas_inside(row[2], row[1], net->bytes)) {
                break;
            }
            *entries = row[1] / entry_bytes;
            return net->words + row[2] / 4ul;
        }
    }
    (void)v9x_gas_fail(start, "NET_img.bin is damaged");
    return 0;
}

/* The register lists the engine takes before its processors start. */
#define V9X_GAS_LIST_FIRST       48ul
#define V9X_GAS_LIST_LAST        51ul

const char *v9x_ga102_start_files(struct v9x_ga102_start *start)
{
    static const v9x_u32 lists[5] = {
        V9X_GA102_NET_STATE, V9X_GA102_NET_BUNDLES,
        V9X_GA102_NET_BUNDLES_VEID, V9X_GA102_NET_BUNDLES_64,
        V9X_GA102_NET_METHODS
    };
    struct v9x_gas_parts parts;
    struct v9x_wpr_layout layout;
    const char *bad;
    v9x_u32 entries;
    v9x_u32 index;

    start->bad = 0;
    for (index = 0ul; index < V9X_GA102_FILE_COUNT; ++index) {
        if (start->file[index].words == 0 || start->file[index].bytes == 0ul) {
            return "a file is missing";
        }
    }
    for (index = 0ul; index < 3ul; ++index) {
        if (!v9x_gas_parse(start, (v9x_u16)index, &parts)) {
            return start->bad;
        }
    }
    if (v9x_ga102_wpr_fuse_register(start->file + V9X_GAS_FILE_IMAGE) ==
        0ul) {
        return "hs_bl_sig.bin is damaged";
    }
    /* A stand-in fuse: every part is found and fits. */
    bad = v9x_ga102_wpr_build(start->file + V9X_GAS_FILE_IMAGE,
                              V9X_GA102_3D_REGION, 0ul, start->image,
                              &layout);
    if (bad != 0) {
        return bad;
    }
    for (index = V9X_GAS_LIST_FIRST; index <= V9X_GAS_LIST_LAST; ++index) {
        (void)v9x_gas_list(start, index, 8ul, &entries);
    }
    for (index = 0ul; index < 5ul; ++index) {
        (void)v9x_gas_list(start, lists[index],
                           v9x_ga102_net_entry(lists[index]) * 4ul,
                           &entries);
    }
    return start->bad;
}

/* ga100_flcn_fw_signature: the card's version is the number of its fuse's
 * highest set bit, and the signatures run from the file's version down. */
static int v9x_gas_sign(struct v9x_ga102_start *start, v9x_u16 number,
                        const struct v9x_gas_parts *parts, v9x_u32 fuse)
{
    v9x_u32 *words = (v9x_u32 *)start->file[number].words;
    v9x_u32 version = 0ul;
    v9x_u32 chosen;
    v9x_u32 index;

    while (fuse != 0ul) {
        ++version;
        fuse >>= 1;
    }
    if (version > parts->version) {
        return v9x_gas_fail(start, "the files are too old for this card");
    }
    chosen = version == 0ul ? parts->signature_count - 1ul :
                              parts->version - version;
    if (chosen >= parts->signature_count) {
        return v9x_gas_fail(start, "no signature for this card");
    }
    for (index = 0ul; index < parts->signature_bytes / 4ul; ++index) {
        words[(parts->image + parts->signature_at) / 4ul + index] =
            words[(parts->signatures + chosen * parts->signature_bytes) /
                  4ul + index];
    }
    return 1;
}

/* ---- Running a signed file. ---- */

/* An engine's reset bit; read twice, as ga100_mc_device_disable does. */
static void v9x_gas_engine(struct v9x_ga102_start *start, v9x_u32 bit,
                           int on)
{
    v9x_gas_mask(start, V9X_GAS_ENGINES, bit, on ? bit : 0ul);
    (void)v9x_gas_read(start, V9X_GAS_ENGINES);
    (void)v9x_gas_read(start, V9X_GAS_ENGINES);
}

/* ga102_flcn_select: the core that runs these files. */
static int v9x_gas_select(struct v9x_ga102_start *start,
                          const struct v9x_gas_unit *unit)
{
    v9x_u32 offset = unit->second + V9X_GAS_F2_SELECT;

    if (unit->has_select == 0ul ||
        (v9x_gas_read(start, offset) & V9X_GAS_F2_SELECT_OTHER) == 0ul) {
        return 1;
    }
    v9x_gas_write(start, offset, 0ul);
    if (!v9x_gas_wait(start, offset, 1ul, 1ul)) {
        return v9x_gas_fail(start, "a processor's core was not chosen");
    }
    return 1;
}

/* nvkm_falcon_reset, in the probe's order. */
static int v9x_gas_reset(struct v9x_ga102_start *start,
                         const struct v9x_gas_unit *unit)
{
    v9x_u32 own;

    if (!v9x_gas_select(start, unit)) {
        return 0;
    }
    v9x_gas_mask(start, unit->base + V9X_GAS_FL_INTERFACE, 0x3ul, 0ul);
    v9x_gas_write(start, unit->base + V9X_GAS_FL_IRQ_OFF, 0xfffffffful);
    (void)v9x_gas_read(start, unit->base + V9X_GAS_FL_HWCFG2);
    v9x_gas_delay(start, 1000ul);
    if (unit->engine_bit != 0ul) {
        v9x_gas_engine(start, unit->engine_bit, 0);
        v9x_gas_engine(start, unit->engine_bit, 1);
    }
    if (unit->has_select != 0ul) {
        own = v9x_gas_read(start, unit->base + V9X_GAS_FL_RESET);
        (void)v9x_gas_read(start, unit->base + V9X_GAS_FL_HWCFG2);
        v9x_gas_delay(start, 1000ul);
        v9x_gas_write(start, unit->base + V9X_GAS_FL_RESET, own | 1ul);
        v9x_gas_delay(start, 100ul);
        v9x_gas_write(start, unit->base + V9X_GAS_FL_RESET, own & ~1ul);
        (void)v9x_gas_wait(start, unit->base + V9X_GAS_FL_HWCFG2,
                           V9X_GAS_FL_CLEARING, 0ul);
        if (!v9x_gas_select(start, unit)) {
            return 0;
        }
    }
    if (!v9x_gas_wait(start, unit->base + V9X_GAS_FL_HWCFG2,
                      V9X_GAS_FL_CLEARING, 0ul)) {
        return v9x_gas_fail(start, "a processor's reset never ended");
    }
    v9x_gas_write(start, unit->base + V9X_GAS_FL_IDENTITY,
                  v9x_gas_read(start, V9X_GAS_BOOT_0));
    return 1;
}

/* bytes of the buffer, from first on, into the start of one of the
 * processor's memories. base is what the source register holds. */
static int v9x_gas_transfer(struct v9x_ga102_start *start,
                            const struct v9x_gas_unit *unit, v9x_u32 base,
                            v9x_u32 first, v9x_u32 bytes, v9x_u32 command)
{
    v9x_u32 at;

    v9x_gas_write(start, unit->base + V9X_GAS_FL_DMA_SOURCE,
                  (start->card->buffer_physical + base) >> 8);
    v9x_gas_write(start, unit->base + V9X_GAS_FL_DMA_HIGH, 0ul);
    for (at = 0ul; at < bytes; at += V9X_GAS_DMA_BYTES) {
        v9x_gas_write(start, unit->base + V9X_GAS_FL_DMA_DEST, at);
        v9x_gas_write(start, unit->base + V9X_GAS_FL_DMA_OFFSET,
                      first + at);
        v9x_gas_write(start, unit->base + V9X_GAS_FL_DMA_COMMAND, command);
        if (!v9x_gas_wait(start, unit->base + V9X_GAS_FL_DMA_COMMAND,
                          V9X_GAS_FL_DMA_IDLE, V9X_GAS_FL_DMA_IDLE)) {
            return v9x_gas_fail(start, "a processor did not take its file");
        }
    }
    return 1;
}

/* gp102_acr_load_setup: where the loader finds the image and where the
 * protected region goes, in its own data (struct flcn_acr_desc_v1). */
static void v9x_gas_loader_data(struct v9x_ga102_start *start,
                                const struct v9x_gas_parts *parts)
{
    v9x_u32 *desc = (v9x_u32 *)start->file[V9X_GAS_FILE_AHESASC].words +
                    (parts->image + parts->data) / 4ul;

    desc[0x210 / 4] = 1ul;                              /* region */
    desc[0x21c / 4] = 2ul;                              /* regions */
    desc[0x220 / 4] = V9X_GA102_3D_REGION >> 8;
    desc[0x224 / 4] = (V9X_GA102_3D_REGION + V9X_WPR_BYTES) >> 8;
    desc[0x228 / 4] = 1ul;
    desc[0x22c / 4] = 0xful;                            /* read */
    desc[0x230 / 4] = 0xcul;                            /* write */
    desc[0x234 / 4] = 2ul;                              /* clients */
    desc[0x238 / 4] = V9X_GA102_3D_IMAGE >> 8;
}

/* Signs, loads and starts a file and waits for it to halt. */
static int v9x_gas_run_file(struct v9x_ga102_start *start, v9x_u16 number)
{
    const struct v9x_gas_unit *unit = &v9x_gas_units[number];
    const v9x_u32 *words = start->file[number].words;
    volatile v9x_u32 *buffer = start->card->buffer;
    struct v9x_gas_parts parts;
    v9x_u32 fuse;
    v9x_u32 index;
    v9x_u32 mailbox;

    if (!v9x_gas_parse(start, number, &parts) ||
        !v9x_gas_select(start, unit)) {
        return 0;
    }
    fuse = v9x_gas_read(start, unit->fuses + (unit->ucode - 1ul) * 4ul);
    if (v9x_gas_refused(fuse) ||
        v9x_gas_refused(v9x_gas_read(start,
                                     unit->base + V9X_GAS_FL_CONTROL))) {
        return v9x_gas_fail(start, "a processor cannot be read");
    }
    if (!v9x_gas_sign(start, number, &parts, fuse)) {
        return 0;
    }
    if (number == V9X_GAS_FILE_AHESASC) {
        v9x_gas_loader_data(start, &parts);
    }
    for (index = 0ul; index < parts.image_bytes / 4ul; ++index) {
        buffer[index] = words[parts.image / 4ul + index];
    }
    for (index = 0ul; index < parts.image_bytes / 4ul; ++index) {
        if (buffer[index] != words[parts.image / 4ul + index]) {
            return v9x_gas_fail(start, "the buffer does not hold data");
        }
    }

    if (!v9x_gas_reset(start, unit)) {
        return 0;
    }
    v9x_gas_mask(start, unit->base + V9X_GAS_FL_624, 0x80ul, 0x80ul);
    v9x_gas_write(start, unit->base + V9X_GAS_FL_DMA_CONTROL, 0ul);
    v9x_gas_mask(start, unit->base + V9X_GAS_FL_TARGET,
                 V9X_GAS_FL_TARGET_MASK, V9X_GAS_FL_TARGET_SYSTEM);
    if (!v9x_gas_transfer(start, unit, 0ul, parts.code, parts.code_bytes,
                          V9X_GAS_DMA_CODE) ||
        !v9x_gas_transfer(start, unit, parts.data, 0ul, parts.data_bytes,
                          V9X_GAS_DMA_DATA)) {
        return 0;
    }

    v9x_gas_write(start, unit->second + V9X_GAS_F2_SIGNATURE,
                  parts.signature_at - parts.data);
    v9x_gas_write(start, unit->second + V9X_GAS_F2_ENGINE, unit->engine);
    v9x_gas_write(start, unit->second + V9X_GAS_F2_UCODE, unit->ucode);
    v9x_gas_write(start, unit->second + V9X_GAS_F2_ALGORITHM, 1ul);
    /* Not 0, which is the file's word for success. */
    v9x_gas_write(start, unit->base + V9X_GAS_FL_MAILBOX0, 0xcafebeeful);
    v9x_gas_write(start, unit->base + V9X_GAS_FL_BOOT_VECTOR, parts.code);
    v9x_gas_write(start, unit->base + V9X_GAS_FL_CONTROL, V9X_GAS_FL_START);
    /* The probe waits twice; a file that has not halted by then may still
     * have finished, and the mailbox says so. */
    if (!v9x_gas_wait(start, unit->base + V9X_GAS_FL_CONTROL,
                      V9X_GAS_FL_HALTED, V9X_GAS_FL_HALTED)) {
        (void)v9x_gas_wait(start, unit->base + V9X_GAS_FL_CONTROL,
                           V9X_GAS_FL_HALTED, V9X_GAS_FL_HALTED);
    }
    mailbox = v9x_gas_read(start, unit->base + V9X_GAS_FL_MAILBOX0);
    v9x_gas_note(start, number == V9X_GAS_FILE_SCRUBBER ? "Scrubber" :
                 number == V9X_GAS_FILE_AHESASC ? "Ahesasc" : "Asb",
                 mailbox);
    if (mailbox == 0xcafebeeful) {
        return v9x_gas_fail(start, "a signed file did not run");
    }
    if (mailbox != 0ul) {
        return v9x_gas_fail(start, "a signed file was refused");
    }
    return 1;
}

/* ---- The protected region. ---- */

static int v9x_gas_region_ready(struct v9x_ga102_start *start)
{
    v9x_u32 first = v9x_gas_read(start, V9X_GAS_REGION_START);
    v9x_u32 end = v9x_gas_read(start, V9X_GAS_REGION_END);

    /* ga100_acr_wpr_check: 256-byte units, the end 128 KiB short. */
    return (first & V9X_GAS_REGION_MASK) == V9X_GA102_3D_REGION >> 8 &&
           (end & V9X_GAS_REGION_MASK) ==
               (V9X_GA102_3D_REGION + V9X_WPR_BYTES - 0x20000ul) >> 8;
}

/* tu102_acr_init: the first file, on SEC2, checks the image, copies it into
 * the region and protects it; the second, on the GSP, starts SEC2's own
 * program from there. */
static int v9x_gas_protect(struct v9x_ga102_start *start)
{
    const struct v9x_wpr_file *files = start->file + V9X_GAS_FILE_IMAGE;
    struct v9x_wpr_layout layout;
    const char *bad;
    v9x_u32 fuse;

    fuse = v9x_gas_read(start, v9x_ga102_wpr_fuse_register(files));
    if (v9x_gas_refused(fuse)) {
        return v9x_gas_fail(start, "a fuse cannot be read");
    }
    bad = v9x_ga102_wpr_build(files, V9X_GA102_3D_REGION, fuse,
                              start->image, &layout);
    if (bad != 0) {
        return v9x_gas_fail(start, bad);
    }
    if (!v9x_gas_place(start, V9X_GA102_3D_IMAGE, start->image,
                       V9X_WPR_BYTES / 4ul) ||
        !v9x_gas_run_file(start, V9X_GAS_FILE_AHESASC)) {
        return 0;
    }
    if (!v9x_gas_region_ready(start)) {
        return v9x_gas_fail(start, "no protected region was made");
    }
    if (!v9x_gas_run_file(start, V9X_GAS_FILE_ASB)) {
        return 0;
    }
    if (!v9x_gas_region_ready(start)) {
        return v9x_gas_fail(start, "the protected region was lost");
    }
    return 1;
}

/* ---- SEC2's queues. ---- */

/* nvkm_falcon_pio: the memory shared with the host, or SEC2's data. */
static v9x_u32 v9x_gas_queue_port(v9x_u32 position, v9x_u32 *address)
{
    if (position >= V9X_GAS_SEC2_SHARED) {
        *address = position - V9X_GAS_SEC2_SHARED;
        return V9X_GAS_SEC2 + 0xac0ul;
    }
    *address = position;
    return V9X_GAS_SEC2 + 0x1c0ul;
}

static void v9x_gas_queue_read(struct v9x_ga102_start *start,
                               v9x_u32 position, v9x_u32 count)
{
    v9x_u32 address;
    v9x_u32 port = v9x_gas_queue_port(position, &address);
    v9x_u32 index;

    v9x_gas_write(start, port, 0x02000000ul | address);
    for (index = 0ul; index < count; ++index) {
        start->message[index] = v9x_gas_read(start, port + 4ul);
    }
}

/* One message into start->message (nvkm_falcon_msgq_read). The first dword
 * is unit, size, flags and sequence. */
static int v9x_gas_receive(struct v9x_ga102_start *start)
{
    v9x_u32 position = v9x_gas_read(start, start->messages.tail);
    v9x_u32 head;
    v9x_u32 bytes;

    if (!v9x_gas_poll(start, start->messages.head, 0xfffffffful, position,
                      &head)) {
        return v9x_gas_fail(start, "SEC2 did not answer");
    }
    if (head < position) {
        position = start->messages.offset;
    }
    v9x_gas_queue_read(start, position, 1ul);
    bytes = (start->message[0] >> 8) & 0xfful;
    if (bytes < 4ul || bytes > V9X_GA102_MESSAGE_WORDS * 4ul ||
        head - position < bytes) {
        return v9x_gas_fail(start, "SEC2's answer makes no sense");
    }
    bytes = (bytes + 3ul) & ~3ul;
    v9x_gas_queue_read(start, position, bytes / 4ul);
    v9x_gas_write(start, start->messages.tail, position + bytes);
    v9x_gas_write(start, V9X_GAS_SEC2 + V9X_GAS_FL_IRQ_SEEN,
                  V9X_GAS_SEC2_MESSAGE);
    return 1;
}

/* A processor's start, through the alias where it asks for that
 * (nvkm_falcon_v1_start). */
static void v9x_gas_go(struct v9x_ga102_start *start, v9x_u32 base)
{
    v9x_u32 control = v9x_gas_read(start, base + V9X_GAS_FL_CONTROL);

    v9x_gas_write(start, base + ((control & V9X_GAS_FL_ALIASED) != 0ul ?
                                 V9X_GAS_FL_ALIAS : V9X_GAS_FL_CONTROL),
                  V9X_GAS_FL_START);
}

/* nvkm_sec2_init and ga102_sec2_initmsg: starts the program the loader left
 * and takes from its first message where its queues are. */
static int v9x_gas_sec2(struct v9x_ga102_start *start)
{
    struct v9x_ga102_queue *queue;
    v9x_u32 value;
    v9x_u32 number;
    v9x_u32 index;

    v9x_gas_write(start, V9X_GAS_SEC2 + V9X_GAS_FL_IRQ_OFF, 0xfffffffful);
    v9x_gas_go(start, V9X_GAS_SEC2);
    if (!v9x_gas_poll(start, V9X_GAS_SEC2 + V9X_GAS_FL_IRQ,
                      V9X_GAS_SEC2_MESSAGE, 0ul, &value)) {
        return v9x_gas_fail(start, "SEC2 did not start");
    }
    start->commands.head = 0ul;
    start->messages.head = V9X_GAS_MESSAGE_HEAD;
    start->messages.tail = V9X_GAS_MESSAGE_HEAD + 4ul;
    start->messages.offset = v9x_gas_read(start, start->messages.tail);
    if (!v9x_gas_receive(start)) {
        return 0;
    }
    if ((start->message[0] & 0xfffful) != 0x4001ul ||
        (start->message[1] & 0xfful) != 0ul) {
        return v9x_gas_fail(start, "SEC2's answer makes no sense");
    }
    for (index = 0ul; index < 2ul; ++index) {
        value = start->message[3ul + index * 2ul];
        number = (value >> 16) & 0xfful;
        if (number >= 8ul) {
            return v9x_gas_fail(start, "SEC2's answer makes no sense");
        }
        queue = (value >> 24) == 1ul ? &start->messages : &start->commands;
        queue->head = ((value >> 24) == 1ul ? V9X_GAS_MESSAGE_HEAD :
                                              V9X_GAS_COMMAND_HEAD) +
                      number * 8ul;
        queue->tail = queue->head + 4ul;
        queue->offset = start->message[2ul + index * 2ul];
        queue->bytes = value & 0xfffful;
    }
    if (start->commands.head == 0ul) {
        return v9x_gas_fail(start, "SEC2's answer makes no sense");
    }
    return 1;
}

/* ga102_sec2_acr_bootstrap_falcon: SEC2 resets a processor and loads it
 * from the protected region. */
static int v9x_gas_load(struct v9x_ga102_start *start, v9x_u32 falcon,
                        v9x_u32 sequence)
{
    v9x_u32 head = v9x_gas_read(start, start->commands.head);
    v9x_u32 tail = v9x_gas_read(start, start->commands.tail);
    v9x_u32 port;
    v9x_u32 address;

    /* Two commands after a fresh start never reach the queue's end, so
     * going back to its beginning is not written. */
    if (head != tail || head < start->commands.offset ||
        head - start->commands.offset + V9X_GAS_LOAD_BYTES + 4ul >
            start->commands.bytes) {
        return v9x_gas_fail(start, "SEC2's queue is not where it said");
    }
    port = v9x_gas_queue_port(head, &address);
    v9x_gas_write(start, port, 0x01000000ul | address);
    /* The unit, the size, answer with status and interrupt, the number;
     * then: load a processor, resetting it, which one. */
    v9x_gas_write(start, port + 4ul,
                  V9X_GAS_SEC2_LOADER | (V9X_GAS_LOAD_BYTES << 8) |
                  0x00030000ul | (sequence << 24));
    v9x_gas_write(start, port + 4ul, 0ul);
    v9x_gas_write(start, port + 4ul, 0ul);
    v9x_gas_write(start, port + 4ul, falcon);
    v9x_gas_write(start, port + 4ul, 0ul);
    v9x_gas_write(start, port + 4ul, 0ul);
    v9x_gas_write(start, start->commands.head, head + V9X_GAS_LOAD_BYTES);
    if (!v9x_gas_receive(start)) {
        return 0;
    }
    if ((start->message[0] & 0xfful) != V9X_GAS_SEC2_LOADER ||
        (start->message[0] >> 24) != sequence ||
        ((start->message[0] >> 8) & 0xfful) < 16ul ||
        start->message[3] != falcon) {
        return v9x_gas_fail(start, "SEC2's answer makes no sense");
    }
    if (start->message[2] != 0ul) {
        v9x_gas_note(start, "LoadRefused", start->message[2]);
        return v9x_gas_fail(start, "SEC2 refused a graphics processor");
    }
    return 1;
}

/* ---- The graphics engine. ---- */

static void v9x_gas_idle(struct v9x_ga102_start *start)
{
    if (start->idle_timeouts < V9X_GAS_IDLE_PATIENCE) {
        (void)v9x_gas_read(start, V9X_GA102_GR_STATUS);
        if (!v9x_gas_wait(start, V9X_GA102_GR_BUSY, V9X_GA102_GR_BUSY_BIT,
                          0ul)) {
            ++start->idle_timeouts;
        }
    }
}

/* Runs steps from ga102_gr.h. A bundle never taken ends the start. */
static int v9x_gas_play(struct v9x_ga102_start *start,
                        const struct v9x_ga102_steps *list)
{
    const struct v9x_ga102_step *step;
    v9x_u32 index;

    if (list->overflow != 0ul) {
        return v9x_gas_fail(start, "a register list is too long");
    }
    for (index = 0ul; index < list->count; ++index) {
        step = &list->steps[index];
        switch (step->op) {
        case V9X_GA102_STEP_WRITE:
            v9x_gas_write(start, step->address, step->value);
            break;
        case V9X_GA102_STEP_MASK:
            v9x_gas_mask(start, step->address, step->mask, step->value);
            break;
        case V9X_GA102_STEP_COPY:
            v9x_gas_write(start, step->address,
                          v9x_gas_read(start, step->mask) | step->value);
            break;
        case V9X_GA102_STEP_IDLE:
            v9x_gas_idle(start);
            break;
        default:
            if (!v9x_gas_wait(start, V9X_GA102_GR_STATUS,
                              V9X_GA102_GR_STATUS_BUNDLE, 0ul)) {
                return v9x_gas_fail(start, "the engine took no state");
            }
            break;
        }
    }
    return 1;
}

static int v9x_gas_play_list(struct v9x_ga102_start *start, v9x_u32 id)
{
    struct v9x_ga102_net_cursor cursor;
    struct v9x_ga102_steps list;
    const v9x_u32 *words;
    v9x_u32 entries;

    cursor.entry = 0ul;
    cursor.repeat = 0ul;
    cursor.low = 0ul;
    cursor.high = 0ul;
    cursor.done = 0ul;
    words = v9x_gas_list(start, id, v9x_ga102_net_entry(id) * 4ul, &entries);
    if (words == 0) {
        return 0;
    }
    for (;;) {
        v9x_ga102_steps_init(&list, start->steps, V9X_GA102_INIT_MAX_STEPS);
        if (!v9x_ga102_net_steps(id, words, entries, &cursor, &list)) {
            return 1;
        }
        if (!v9x_gas_play(start, &list)) {
            return 0;
        }
    }
}

/* The units present, for v9x_ga102_gr_units. */
static int v9x_gas_units_read(struct v9x_ga102_start *start)
{
    struct v9x_ga102_gr_read read;
    v9x_u32 value = v9x_gas_read(start, V9X_GA102_GR_GPCS);
    v9x_u32 gpc;
    v9x_u32 ppc;
    int good = !v9x_gas_refused(value);

    read.gpcs = value & V9X_GA102_GR_GPCS_MASK;
    if (!good || read.gpcs == 0ul || read.gpcs > V9X_GA102_MAX_GPCS) {
        return v9x_gas_fail(start, "the card's units cannot be counted");
    }
    for (gpc = 0ul; gpc < read.gpcs; ++gpc) {
        value = v9x_gas_read(start, V9X_GA102_GPC(gpc, V9X_GA102_GPC_TPCS));
        good = good && !v9x_gas_refused(value);
        read.tpcs[gpc] = value & 0xfful;
        read.pes[gpc] =
            v9x_gas_read(start, V9X_GA102_GPC(gpc, V9X_GA102_GPC_PES));
        good = good && !v9x_gas_refused(read.pes[gpc]);
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            value = v9x_gas_read(start,
                V9X_GA102_GPC(gpc, V9X_GA102_GPC_PPC_MASK + ppc * 4ul));
            good = good && !v9x_gas_refused(value);
            read.masks[gpc][ppc] = value & 0xfful;
        }
    }
    if (!good || v9x_ga102_gr_units(&read, &start->gr) != V9X_STATUS_OK) {
        return v9x_gas_fail(start, "the card's units cannot be counted");
    }
    return 1;
}

/* gf100_gr_init up to where its processors start: the memory settings the
 * GPCs keep a copy of, NVIDIA's register lists, the unit maps. */
static int v9x_gas_prepare(struct v9x_ga102_start *start)
{
    static const v9x_u32 copies[4][2] = {
        { 0x100c80ul, 0x418880ul }, { 0x100cc8ul, 0x4188b4ul },
        { 0x100cccul, 0x4188b8ul }, { 0x100cc4ul, 0x4188b0ul }
    };
    struct v9x_ga102_steps steps;
    const v9x_u32 *list;
    v9x_u32 values[4];
    v9x_u32 pairs;
    v9x_u32 id;
    v9x_u32 index;

    v9x_gas_mask(start, V9X_GAS_GR_ENABLE, V9X_GAS_GR_ENABLED, 0ul);
    for (index = 0ul; index < 4ul; ++index) {
        values[index] = v9x_gas_read(start, copies[index][0]);
    }
    v9x_gas_write(start, copies[0][1], values[0] & 0xf8001ffful);
    v9x_gas_write(start, 0x418894ul, 0ul);
    for (index = 1ul; index < 4ul; ++index) {
        v9x_gas_write(start, copies[index][1], values[index]);
    }
    for (id = V9X_GAS_LIST_FIRST; id <= V9X_GAS_LIST_LAST; ++id) {
        list = v9x_gas_list(start, id, 8ul, &pairs);
        if (list == 0) {
            return 0;
        }
        for (index = 0ul; index < pairs; ++index) {
            v9x_gas_write(start, list[index * 2ul], list[index * 2ul + 1ul]);
        }
    }
    v9x_gas_idle(start);
    if (!v9x_gas_units_read(start)) {
        return 0;
    }
    v9x_ga102_steps_init(&steps, start->steps, V9X_GA102_INIT_MAX_STEPS);
    v9x_ga102_gr_init_steps(&start->gr, &steps);
    return v9x_gas_play(start, &steps);
}

static void v9x_gas_fecs(struct v9x_ga102_start *start, v9x_u32 data,
                         v9x_u32 method)
{
    v9x_gas_write(start, V9X_GAS_FECS_ANSWER, 0ul);
    v9x_gas_write(start, V9X_GAS_FECS_DATA, data);
    v9x_gas_write(start, V9X_GAS_FECS_METHOD, method);
}

/* gf100_gr_init_ctxctl_ext: both processors loaded and started, then FECS
 * asked how much memory a drawing state takes, and the two sizes nouveau
 * asks for after it. */
static int v9x_gas_processors(struct v9x_ga102_start *start)
{
    static const v9x_u32 sizes[3] = { 0x10ul, 0x16ul, 0x25ul };
    v9x_u32 value;
    v9x_u32 index;

    if (!v9x_gas_load(start, V9X_GAS_FALCON_FECS, 0ul) ||
        !v9x_gas_load(start, V9X_GAS_FALCON_GPCCS, 1ul)) {
        return 0;
    }
    v9x_gas_write(start, V9X_GAS_FECS_ANSWER, 0ul);
    v9x_gas_write(start, V9X_GAS_GPCCS + V9X_GAS_FL_DMA_CONTROL, 0ul);
    v9x_gas_write(start, V9X_GAS_FECS + V9X_GAS_FL_DMA_CONTROL, 0ul);
    v9x_gas_go(start, V9X_GAS_GPCCS);
    v9x_gas_go(start, V9X_GAS_FECS);
    if (!v9x_gas_poll(start, V9X_GAS_FECS_ANSWER, 1ul, 0ul, &value)) {
        return v9x_gas_fail(start, "the graphics processors did not start");
    }
    v9x_gas_fecs(start, 0x7ffffffful, 0x21ul);          /* its watchdog */
    for (index = 0ul; index < 3ul; ++index) {
        v9x_gas_fecs(start, 0ul, sizes[index]);
        if (!v9x_gas_poll(start, V9X_GAS_FECS_ANSWER, 0xfffffffful, 0ul,
                          &value)) {
            return v9x_gas_fail(start, "FECS did not answer");
        }
        if (index == 0ul) {
            start->state_bytes = value;
        }
    }
    v9x_gas_note(start, "StateBytes", start->state_bytes);
    if (start->state_bytes > V9X_GA102_3D_STATE_ROOM ||
        start->state_bytes < V9X_GA102_STATE_HEAD_WORDS * 4ul ||
        (start->state_bytes & 3ul) != 0ul ||
        v9x_ga102_attribute_bytes(&start->gr.units) >
            V9X_GA102_3D_WORK_BYTES - V9X_GA102_3D_ATTRIBUTE) {
        return v9x_gas_fail(start, "the drawing state does not fit");
    }
    return 1;
}

/* ---- The drawing state. ---- */

/* A command to FECS with a pointer to an instance block. done is the bit it
 * sets when finished; the one above says it refused. */
static int v9x_gas_fecs_pointer(struct v9x_ga102_start *start,
                                v9x_u32 instance, v9x_u32 method,
                                v9x_u32 done)
{
    v9x_u32 value;

    v9x_gas_mask(start, V9X_GAS_FECS_ANSWER, done * 3ul, 0ul);
    v9x_gas_write(start, V9X_GAS_FECS_DATA, 0x80000000ul | (instance >> 12));
    v9x_gas_write(start, V9X_GAS_FECS_METHOD, method);
    if (!v9x_gas_poll(start, V9X_GAS_FECS_ANSWER, done * 3ul, 0ul, &value)) {
        return v9x_gas_fail(start, "FECS did not answer");
    }
    if ((value & (done * 2ul)) != 0ul) {
        return v9x_gas_fail(start, "FECS refused a drawing state");
    }
    return 1;
}

static void v9x_gas_buffers(struct v9x_ga102_buffers *buffers)
{
    buffers->pagepool = V9X_GA102_3D_WORK + V9X_GA102_3D_PAGEPOOL;
    buffers->bundle = V9X_GA102_3D_WORK + V9X_GA102_3D_BUNDLE;
    buffers->attribute = V9X_GA102_3D_WORK + V9X_GA102_3D_ATTRIBUTE;
    buffers->unknown = V9X_GA102_3D_WORK + V9X_GA102_3D_UNKNOWN;
}

/* The channel's structures with the state at address, into video memory. */
static int v9x_gas_structures(struct v9x_ga102_start *start,
                              v9x_u32 vector, v9x_u32 state)
{
    if (v9x_ga102_chan_build(V9X_GA102_3D_WORK, V9X_GA102_3D_WORK,
                             V9X_GA102_3D_WORK_BYTES, V9X_GAS_CHANNEL,
                             vector, start->region, V9X_GA102_STRUCT_WORDS) !=
            V9X_STATUS_OK ||
        v9x_ga102_channel_graphics(start->region, V9X_GA102_STRUCT_WORDS,
                                   state) != V9X_STATUS_OK) {
        return v9x_gas_fail(start, "the channel cannot be built");
    }
    return v9x_gas_place(start, V9X_GA102_3D_WORK, start->region,
                         V9X_GA102_STRUCT_WORDS);
}

/* gf100_grctx_generate: the engine set from the lists, then saved by FECS,
 * and read back into start->state. */
static int v9x_gas_state(struct v9x_ga102_start *start)
{
    struct v9x_ga102_buffers buffers;
    struct v9x_ga102_steps list;
    v9x_u32 memory = V9X_GA102_3D_WORK + V9X_GA102_3D_FIRST;
    volatile v9x_u32 *saved =
        v9x_gas_memory(start, memory + V9X_GA102_3D_RESERVED);
    v9x_u32 limit;
    v9x_u32 used = 0ul;
    v9x_u32 index;

    v9x_gas_clear(start, V9X_GA102_3D_WORK, V9X_GA102_3D_WORK_BYTES);
    if (!v9x_gas_structures(start, 0ul, memory + V9X_GA102_3D_RESERVED) ||
        !v9x_gas_flush(start)) {
        return 0;
    }

    v9x_gas_write(start, V9X_GAS_GR_POWER, 0x12ul);     /* forced on */
    (void)v9x_gas_wait(start, V9X_GAS_GR_POWER, 0x10ul, 0ul);
    v9x_gas_write(start, 0x409614ul, 0x10ul);           /* ga102_gr_fecs_reset */
    v9x_gas_write(start, 0x41a614ul, 0x20ul);
    v9x_gas_delay(start, 1000ul);
    v9x_gas_write(start, 0x409614ul, 0x110ul);
    v9x_gas_write(start, 0x41a614ul, 0xa20ul);
    v9x_gas_delay(start, 1000ul);
    (void)v9x_gas_read(start, 0x409614ul);
    (void)v9x_gas_read(start, 0x41a614ul);
    v9x_gas_write(start, V9X_GAS_GR_POWER, 0x10ul);     /* automatic */
    (void)v9x_gas_wait(start, V9X_GAS_GR_POWER, 0x10ul, 0ul);
    v9x_gas_write(start, 0x40802cul, 1ul);

    if (!v9x_gas_fecs_pointer(start, V9X_GA102_3D_WORK, 3ul, 0x10ul)) {
        return 0;
    }
    /* nouveau writes these at the start of the memory, not at the state's;
     * the zeros after the 1 are there already. */
    *v9x_gas_memory(start, memory + 0x1cul) = 1ul;

    v9x_gas_buffers(&buffers);
    if (!v9x_gas_play_list(start, V9X_GA102_NET_STATE)) {
        return 0;
    }
    limit = v9x_gas_read(start, V9X_GA102_GR_IDLE_LIMIT);
    v9x_ga102_steps_init(&list, start->steps, V9X_GA102_INIT_MAX_STEPS);
    if (v9x_ga102_gr_state_begin(&start->gr, &buffers, &list) !=
        V9X_STATUS_OK) {
        return v9x_gas_fail(start, "the drawing state cannot be built");
    }
    if (!v9x_gas_play(start, &list) ||
        !v9x_gas_play_list(start, V9X_GA102_NET_BUNDLES) ||
        !v9x_gas_play_list(start, V9X_GA102_NET_BUNDLES_VEID) ||
        !v9x_gas_play_list(start, V9X_GA102_NET_BUNDLES_64)) {
        return 0;
    }
    v9x_ga102_steps_init(&list, start->steps, V9X_GA102_INIT_MAX_STEPS);
    v9x_ga102_gr_state_end(limit, &list);
    if (!v9x_gas_play(start, &list) ||
        !v9x_gas_play_list(start, V9X_GA102_NET_METHODS)) {
        return 0;
    }
    v9x_gas_idle(start);

    if (!v9x_gas_fecs_pointer(start, V9X_GA102_3D_WORK, 9ul, 1ul)) {
        return 0;
    }
    v9x_gas_mask(start, V9X_GAS_FECS_CHANNEL, 0x80000000ul, 0ul);
    if (v9x_gas_read(start, V9X_GAS_GR_INTR) != 0ul ||
        v9x_gas_read(start, V9X_GAS_GR_TRAP) != 0ul) {
        return v9x_gas_fail(start, "the engine reports an error");
    }
    for (index = 0ul; index < start->state_bytes / 4ul; ++index) {
        start->state[index] = saved[index];
        used |= start->state[index];
    }
    if (used == 0ul) {
        return v9x_gas_fail(start, "FECS saved no drawing state");
    }
    return 1;
}

/* ---- The channel. ---- */

/* ga100_chan_stop and the runlist emptied, as on the copy engine. The page
 * table flush register goes back to 0, as the BIOS leaves it. */
static void v9x_gas_channel_stop(struct v9x_ga102_start *start)
{
    v9x_gas_write(start, V9X_GAS_CHANNEL_ENTRY, V9X_GA102_CHAN_STOP);
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_PREEMPT,
                  V9X_GA102_RL_PREEMPT_GROUP | V9X_GAS_CHANNEL);
    (void)v9x_gas_wait(start, V9X_GAS_RUNLIST + V9X_GA102_RL_PREEMPT,
                       V9X_GA102_RL_PREEMPT_PENDING, 0ul);
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_COUNT, 0ul);
    (void)v9x_gas_wait(start, V9X_GAS_RUNLIST + V9X_GA102_RL_INFO,
                       V9X_GA102_RL_INFO_PENDING, 0ul);
    v9x_gas_write(start, V9X_GAS_CHANNEL_ENTRY, V9X_GA102_CHAN_UNBIND);
    v9x_gas_mask(start, V9X_GAS_RUNLIST + V9X_GA102_RL_DOORBELL_EN,
                 V9X_GA102_RL_DOORBELL_ON, 0ul);
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_ADDR_LOW, 0ul);
    v9x_gas_write(start, V9X_GA102_FLUSH_PDB_LOW, 0ul);
}

/* The state bound to a channel of its own, and the channel put on the
 * graphics runlist: ga100_runl_init without its interrupt enables, in the
 * order that ran on the copy engine. */
static int v9x_gas_channel(struct v9x_ga102_start *start)
{
    struct v9x_ga102_buffers buffers;
    v9x_u32 list = V9X_GA102_3D_WORK + V9X_GA102_3D_LIST;
    v9x_u32 state = V9X_GA102_3D_WORK + V9X_GA102_3D_STATE +
                    V9X_GA102_3D_RESERVED;
    v9x_u32 vector = v9x_gas_read(start, V9X_GAS_GR_VECTOR_2);
    v9x_u32 pairs;
    v9x_u32 host;

    if (v9x_gas_refused(vector) ||
        v9x_gas_read(start, V9X_GAS_RUNLIST + V9X_GA102_RL_CHANNELS) !=
            V9X_GAS_CHANNEL_TABLE) {
        return v9x_gas_fail(start, "the runlist is not the one known");
    }
    v9x_gas_buffers(&buffers);
    /* start->image is free by now, and the list needs a place. */
    if (v9x_ga102_buffer_list(&start->gr.units, &buffers, start->image,
                              V9X_GA102_BUFFER_MAX_PAIRS, &pairs) !=
            V9X_STATUS_OK ||
        v9x_ga102_state_bind(start->state, start->state_bytes / 4ul, list,
                             pairs) != V9X_STATUS_OK) {
        return v9x_gas_fail(start, "the channel cannot be built");
    }
    if (!v9x_gas_place(start, state, start->state,
                       start->state_bytes / 4ul) ||
        !v9x_gas_place(start, list, start->image, pairs * 2ul) ||
        !v9x_gas_structures(start, vector, state) ||
        !v9x_gas_flush(start)) {
        return 0;
    }

    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_COUNT, 0ul);
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_PREEMPT, 0ul);
    if (!v9x_gas_wait(start, V9X_GAS_RUNLIST + V9X_GA102_RL_PREEMPT,
                      V9X_GA102_RL_PREEMPT_PENDING, 0ul)) {
        return v9x_gas_fail(start, "the runlist did not take the channel");
    }
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_INTR, 0xfffffffful);
    for (host = V9X_GAS_HOST_A; host <= V9X_GAS_HOST_B;
         host += V9X_GAS_HOST_B - V9X_GAS_HOST_A) {
        v9x_gas_write(start, host + V9X_GAS_HOST_INTR_0, 0xfffffffful);
        v9x_gas_write(start, host + V9X_GAS_HOST_INTR_1, 0xfffffffful);
    }
    v9x_gas_mask(start, V9X_GAS_RUNLIST + V9X_GA102_RL_DOORBELL_EN,
                 V9X_GA102_RL_DOORBELL_ON, V9X_GA102_RL_DOORBELL_ON);
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_ADDR_LOW,
                  V9X_GA102_3D_WORK + V9X_GA102_RUNLIST);
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_ADDR_HIGH, 0ul);
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_COUNT,
                  V9X_GA102_RUNLIST_COUNT);
    if (!v9x_gas_wait(start, V9X_GAS_RUNLIST + V9X_GA102_RL_INFO,
                      V9X_GA102_RL_INFO_PENDING, 0ul)) {
        return v9x_gas_fail(start, "the runlist did not take the channel");
    }
    v9x_gas_write(start, V9X_GAS_CHANNEL_ENTRY, V9X_GA102_CHAN_START);
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_DOORBELL,
                  V9X_GAS_CHANNEL);
    return 1;
}

/* Queues start->words and waits for payload. One run at a time. */
static int v9x_gas_kick(struct v9x_ga102_start *start,
                        const struct v9x_ga102_push *push, v9x_u32 payload)
{
    volatile v9x_u32 *put = v9x_gas_memory(start, V9X_GA102_3D_WORK +
        V9X_GA102_USERD + V9X_GA102_USERD_GP_PUT);
    volatile v9x_u32 *semaphore = v9x_gas_memory(start, V9X_GA102_3D_WORK +
        V9X_GA102_SEMAPHORE);
    volatile v9x_u32 *ring;
    v9x_u32 entry[2];
    v9x_u32 at = *put % V9X_GA102_GPFIFO_ENTRIES;
    v9x_u32 reads;

    if (push->overflow != 0ul || push->count == 0ul) {
        return v9x_gas_fail(start, "too many method words");
    }
    if (!v9x_gas_place(start, V9X_GA102_3D_WORK + V9X_GA102_3D_WORDS,
                       push->words, push->count)) {
        return 0;
    }
    v9x_ga102_gp_entry(V9X_GA102_3D_WORK + V9X_GA102_3D_WORDS, push->count,
                       entry);
    ring = v9x_gas_memory(start, V9X_GA102_3D_WORK + V9X_GA102_GPFIFO +
                                 at * 8ul);
    ring[0] = entry[0];
    ring[1] = entry[1];
    *put = (at + 1ul) % V9X_GA102_GPFIFO_ENTRIES;
    /* Read back, so the engine cannot see the doorbell first. */
    (void)*put;
    v9x_gas_write(start, V9X_GAS_RUNLIST + V9X_GA102_RL_DOORBELL,
                  V9X_GAS_CHANNEL);
    for (reads = 0ul; reads < V9X_GAS_WAIT_READS; ++reads) {
        if (*semaphore == payload) {
            return 1;
        }
    }
    return v9x_gas_fail(start, "the engine did not finish a draw");
}

/* A 128 x 128 surface and the rectangle drawn in it: not aligned to
 * anything, so a wrong corner shows. */
#define V9X_GAS_SIDE             128ul
#define V9X_GAS_PITCH            512ul
static const struct v9x_ga102_rect v9x_gas_rect = { 3ul, 7ul, 104ul, 67ul };

/* One rectangle with one class, over a pattern, and every pixel of the
 * surface compared. The colour's bytes are 0 or 255, which the float clear
 * gives exactly. */
static int v9x_gas_rectangle(struct v9x_ga102_start *start, int three)
{
    v9x_u32 address = V9X_GA102_3D_WORK + (three ? V9X_GA102_3D_CHECK_3D :
                                                   V9X_GA102_3D_CHECK_2D);
    v9x_u32 semaphore = V9X_GA102_3D_WORK + V9X_GA102_SEMAPHORE;
    volatile v9x_u32 *pixels = v9x_gas_memory(start, address);
    v9x_u32 payload = *v9x_gas_memory(start, semaphore) + 1ul;
    v9x_u32 colour = (payload & 2ul) != 0ul ? 0xff00ff00ul : 0xffff00fful;
    struct v9x_ga102_target target;
    struct v9x_ga102_push push;
    v9x_u32 rgba[4];
    v9x_u32 expect;
    v9x_u32 x;
    v9x_u32 y;

    for (x = 0ul; x < V9X_GAS_SIDE * V9X_GAS_SIDE; ++x) {
        pixels[x] = payload * 0x01000193ul + x;
    }
    target.address = address;
    target.pitch = V9X_GAS_PITCH;
    target.width = V9X_GAS_SIDE;
    target.height = V9X_GAS_SIDE;
    target.tiled = 0ul;
    v9x_ga102_push_init(&push, start->words, V9X_GA102_START_WORDS);
    if (three) {
        rgba[0] = (colour & 0x00ff0000ul) != 0ul ? 0x3f800000ul : 0ul;
        rgba[1] = (colour & 0x0000ff00ul) != 0ul ? 0x3f800000ul : 0ul;
        rgba[2] = (colour & 0x000000fful) != 0ul ? 0x3f800000ul : 0ul;
        rgba[3] = 0x3f800000ul;
        v9x_ga102_push_3d_setup(&push);
        if (v9x_ga102_push_target(&push, &target) != V9X_STATUS_OK ||
            v9x_ga102_push_clear_rect(&push, &target, &v9x_gas_rect,
                                      rgba) != V9X_STATUS_OK) {
            return v9x_gas_fail(start, "the check cannot be built");
        }
        v9x_ga102_push_3d_release(&push, semaphore, payload);
    } else {
        v9x_ga102_push_2d_setup(&push);
        if (v9x_ga102_push_2d_fill(&push, &target, &v9x_gas_rect, colour) !=
            V9X_STATUS_OK) {
            return v9x_gas_fail(start, "the check cannot be built");
        }
        v9x_ga102_push_release(&push, semaphore, payload);
    }
    if (!v9x_gas_kick(start, &push, payload)) {
        return 0;
    }
    for (y = 0ul; y < V9X_GAS_SIDE; ++y) {
        for (x = 0ul; x < V9X_GAS_SIDE; ++x) {
            expect = payload * 0x01000193ul + y * V9X_GAS_SIDE + x;
            if (x >= v9x_gas_rect.x0 && x < v9x_gas_rect.x1 &&
                y >= v9x_gas_rect.y0 && y < v9x_gas_rect.y1) {
                expect = colour;
            }
            if (pixels[y * V9X_GAS_SIDE + x] != expect) {
                return v9x_gas_fail(start, three ?
                                    "the 3D class drew a wrong pixel" :
                                    "the 2D class drew a wrong pixel");
            }
        }
    }
    return 1;
}

/* No error on the engine or its host units. */
static int v9x_gas_quiet(struct v9x_ga102_start *start)
{
    static const struct {
        v9x_u32 offset;
        const char *name;
    } errors[6] = {
        { V9X_GAS_GR_INTR, "GrInterrupt" },
        { V9X_GAS_GR_TRAP, "GrTrap" },
        { V9X_GAS_HOST_A + V9X_GAS_HOST_INTR_0, "HostAIntr0" },
        { V9X_GAS_HOST_A + V9X_GAS_HOST_INTR_1, "HostAIntr1" },
        { V9X_GAS_HOST_B + V9X_GAS_HOST_INTR_0, "HostBIntr0" },
        { V9X_GAS_HOST_B + V9X_GAS_HOST_INTR_1, "HostBIntr1" }
    };
    v9x_u32 value;
    v9x_u32 index;
    int quiet = 1;

    for (index = 0ul; index < 6ul; ++index) {
        value = v9x_gas_read(start, errors[index].offset);
        if (value != 0ul) {
            v9x_gas_note(start, errors[index].name, value);
            quiet = 0;
        }
    }
    return quiet ? 1 : v9x_gas_fail(start, "the engine reports an error");
}

/* The channel is still the one this start-up put there. */
static int v9x_gas_channel_holds(struct v9x_ga102_start *start)
{
    return v9x_gas_region_ready(start) &&
           v9x_gas_read(start, V9X_GAS_RUNLIST + V9X_GA102_RL_ADDR_LOW) ==
               V9X_GA102_3D_WORK + V9X_GA102_RUNLIST &&
           v9x_gas_read(start, V9X_GAS_RUNLIST + V9X_GA102_RL_COUNT) ==
               V9X_GA102_RUNLIST_COUNT &&
           (v9x_gas_read(start, V9X_GAS_ENGINES) &
            V9X_GAS_ENGINE_GRAPHICS) != 0ul;
}

static int v9x_gas_is_card(struct v9x_ga102_start *start)
{
    return (v9x_gas_read(start, V9X_GAS_BOOT_0) & V9X_GAS_BOOT_MASK) ==
               V9X_GAS_BOOT_GA102 &&
           (v9x_gas_read(start, V9X_GAS_BAR1_TABLE) &
            V9X_GAS_BAR1_TABLE_ON) == 0ul;
}

const char *v9x_ga102_start_check(struct v9x_ga102_start *start)
{
    v9x_u32 fault[V9X_GAS_FAULT_WORDS];
    v9x_u32 index;

    start->bad = 0;
    if (!v9x_gas_is_card(start)) {
        return "this is not the card, or its memory is hidden";
    }
    if (!v9x_gas_channel_holds(start)) {
        return "the channel is gone";
    }
    for (index = 0ul; index < V9X_GAS_FAULT_WORDS; ++index) {
        fault[index] = v9x_gas_read(start, V9X_GAS_FAULT + index * 4ul);
    }
    if (v9x_gas_quiet(start) && v9x_gas_rectangle(start, 0) &&
        v9x_gas_rectangle(start, 1) && v9x_gas_quiet(start)) {
        for (index = 0ul; index < V9X_GAS_FAULT_WORDS; ++index) {
            if (v9x_gas_read(start, V9X_GAS_FAULT + index * 4ul) !=
                fault[index]) {
                (void)v9x_gas_fail(start, "the engine made a memory fault");
            }
        }
    }
    if (start->bad != 0) {
        for (index = 0ul; index < V9X_GAS_FAULT_WORDS; ++index) {
            v9x_gas_note(start, "Fault",
                         v9x_gas_read(start, V9X_GAS_FAULT + index * 4ul));
        }
        v9x_gas_channel_stop(start);
    }
    return start->bad;
}

/* Nothing in Windows 98 answers this engine's interrupts, and the set-up
 * turns its error reports on. So nothing starts if the chip would pass one
 * of its vectors on. */
static int v9x_gas_interrupts_off(struct v9x_ga102_start *start)
{
    static const v9x_u32 vectors[3] = {
        V9X_GAS_GR_VECTOR, V9X_GAS_GR_VECTOR_2, V9X_GAS_RUNLIST_VECTOR
    };
    v9x_u32 vector;
    v9x_u32 index;

    for (index = 0ul; index < 3ul; ++index) {
        vector = v9x_gas_read(start, vectors[index]);
        if (v9x_gas_refused(vector) ||
            (vector & 0xffful) >= V9X_GAS_INTR_LEAVES * 32ul) {
            return v9x_gas_fail(start, "an interrupt number is unknown");
        }
        vector &= 0xffful;
        if ((v9x_gas_read(start, V9X_GAS_INTR_ALLOW + vector / 32ul * 4ul) &
             (1ul << (vector % 32ul))) != 0ul) {
            return v9x_gas_fail(start, "the engine's interrupts are on");
        }
    }
    return 1;
}

/* Returns when the memory is unlocked, by this start or before it. */
static int v9x_gas_scrub(struct v9x_ga102_start *start)
{
    if ((v9x_gas_read(start, V9X_GAS_MEMORY_LOCK) &
         V9X_GAS_MEMORY_LOCKED) == 0ul) {
        return 1;
    }
    if (!v9x_gas_run_file(start, V9X_GAS_FILE_SCRUBBER)) {
        return 0;
    }
    if ((v9x_gas_read(start, V9X_GAS_MEMORY_LOCK) &
         V9X_GAS_MEMORY_LOCKED) != 0ul) {
        return v9x_gas_fail(start, "the memory stayed locked");
    }
    return 1;
}

/* The stages, each named in the log before it runs: a machine that stops
 * leaves the number of the one it stopped in. */
static int (*const v9x_gas_stages[7])(struct v9x_ga102_start *start) = {
    v9x_gas_scrub,           /* 1: the memory unlocked */
    v9x_gas_protect,         /* 2: the protected region */
    v9x_gas_sec2,            /* 3: SEC2's own program */
    v9x_gas_prepare,         /* 4: the engine's registers */
    v9x_gas_processors,      /* 5: FECS and the GPCCS */
    v9x_gas_state,           /* 6: the first drawing state */
    v9x_gas_channel          /* 7: the channel */
};
#define V9X_GAS_STAGES           7ul
#define V9X_GAS_STAGE_CHANNEL    7ul

const char *v9x_ga102_start_run(struct v9x_ga102_start *start)
{
    v9x_u32 stage;

    if (v9x_ga102_start_files(start) != 0) {
        return start->bad != 0 ? start->bad : "a file is damaged";
    }
    start->idle_timeouts = 0ul;
    if (!v9x_gas_is_card(start)) {
        return "this is not the card, or its memory is hidden";
    }
    if ((v9x_gas_read(start, V9X_GAS_REGION_END) & V9X_GAS_REGION_MASK) !=
        0ul) {
        return "a protected region exists already";
    }
    if (!v9x_gas_interrupts_off(start)) {
        return start->bad;
    }

    /* nouveau resets every engine before the first file runs. */
    v9x_gas_engine(start, V9X_GAS_ENGINE_GRAPHICS, 0);
    v9x_gas_delay(start, 1000ul);
    v9x_gas_engine(start, V9X_GAS_ENGINE_GRAPHICS, 1);
    for (stage = 1ul; stage <= V9X_GAS_STAGES; ++stage) {
        v9x_gas_note(start, "Stage", stage);
        if (!v9x_gas_stages[stage - 1ul](start)) {
            if (stage == V9X_GAS_STAGE_CHANNEL) {
                v9x_gas_channel_stop(start);
            }
            return start->bad;
        }
    }
    v9x_gas_note(start, "IdleTimeouts", start->idle_timeouts);
    return v9x_ga102_start_check(start);
}
