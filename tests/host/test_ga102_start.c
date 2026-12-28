#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "velocity9x/ga102_start.h"

/*
 * The RTX 3080's 3D start-up (src\chipsets\nvidia\ga102\ga102_start.c)
 * against a model of the card, with files made here: NVIDIA's are not ours
 * to put in this tree. A clean start, then one start for each way the card
 * or a file can fail, each of which must end with its own reason and with
 * the display and the copy engine never written.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#include "ga102_card_model.c"

/* ---- Files with the layout of NVIDIA's and none of their content. ---- */

#define FILE_ROOM                0x4000ul
static v9x_u32 file_words[V9X_GA102_FILE_COUNT][FILE_ROOM / 4];
static v9x_u32 file_bytes[V9X_GA102_FILE_COUNT];

#define SIGNATURE(file, which)   (0x51600000ul | ((v9x_u32)(file) << 8) | \
                                  (v9x_u32)(which))

/* nouveau's nvfw_bin_hdr, nvfw_hs_header_v2 and what they point at. Two
 * signatures, for fuse versions 2 and 1. */
static void make_signed(unsigned int file, v9x_u32 engine, v9x_u32 ucode)
{
    v9x_u32 *words = file_words[file];
    v9x_u32 index;

    file_bytes[file] = 0x1000ul;
    words[0] = 0x000010deul;
    words[3] = 24ul;                     /* header */
    words[4] = 0x400ul;                  /* image and its size */
    words[5] = 0xc00ul;
    words[6] = 0x200ul;                  /* signatures and their size */
    words[7] = 128ul;
    words[8] = 64ul;                     /* where the next three are */
    words[9] = 68ul;
    words[10] = 76ul;                    /* meta */
    words[11] = 12ul;
    words[12] = 72ul;
    words[13] = 88ul;                    /* load header */
    words[14] = 36ul;
    words[16] = 0x480ul;                 /* the signature's, in the image */
    words[17] = 0ul;
    words[18] = 2ul;
    words[19] = 2ul;                     /* fuse version */
    words[20] = engine;
    words[21] = ucode;
    words[24] = 0x200ul;                 /* data */
    words[25] = 0x300ul;
    words[27] = 0x100ul;                 /* code */
    words[28] = 0x100ul;
    for (index = 0ul; index < 16ul; ++index) {
        words[0x200 / 4 + index] = SIGNATURE(file, 0);
        words[0x240 / 4 + index] = SIGNATURE(file, 1);
    }
    for (index = 0x100ul; index < 0x480ul; index += 4ul) {
        words[(0x400ul + index) / 4ul] = 0xc0de0000ul + index;
    }
}

static const v9x_u32 list_ids[13] = {
    0ul, 1ul, 2ul, 3ul, 48ul, 49ul, 50ul, 51ul,
    V9X_GA102_NET_STATE, V9X_GA102_NET_BUNDLES, V9X_GA102_NET_BUNDLES_VEID,
    V9X_GA102_NET_BUNDLES_64, V9X_GA102_NET_METHODS
};

static void make_net(void)
{
    v9x_u32 *words = file_words[3u + V9X_WPR_NET];
    v9x_u32 at = 0x100ul;
    v9x_u32 list;
    v9x_u32 index;
    v9x_u32 size;

    words[1] = 13ul;
    for (list = 0ul; list < 13ul; ++list) {
        /* Twelve words divide into entries of two and of three. */
        size = list < 4ul ? 0x100ul : 48ul;
        words[2ul + list * 3ul] = list_ids[list];
        words[3ul + list * 3ul] = size;
        words[4ul + list * 3ul] = at;
        for (index = 0ul; index < size / 4ul; ++index) {
            words[at / 4ul + index] = 0x00404400ul + list * 0x40ul +
                                      (index & ~1ul) * 2ul +
                                      (index & 1ul) * 0x11000000ul;
        }
        if (list_ids[list] == V9X_GA102_NET_STATE) {
            for (index = 0ul; index < 4ul; ++index) {
                words[at / 4ul + index * 3ul] = 0x00404800ul + index * 4ul;
                words[at / 4ul + index * 3ul + 2ul] = 0x77ul + index;
            }
        }
        at += size;
    }
    file_bytes[3u + V9X_WPR_NET] = at;
}

static void make_files(struct v9x_ga102_start *start)
{
    v9x_u32 *words;
    v9x_u32 index;
    v9x_u32 each;
    static const unsigned int signatures[3] = {
        3u + V9X_WPR_FECS_SIG, 3u + V9X_WPR_GPCCS_SIG, 3u + V9X_WPR_SEC2_SIG
    };
    static const unsigned int boots[2] = {
        3u + V9X_WPR_FECS_BL, 3u + V9X_WPR_GPCCS_BL
    };

    memset(file_words, 0, sizeof file_words);
    make_signed(0u, 4ul, 14ul);
    make_signed(1u, 1ul, 1ul);
    make_signed(2u, 0x400ul, 1ul);
    make_signed(3u + V9X_WPR_SEC2_HSBL, 1ul, 3ul);
    make_net();
    for (index = 0ul; index < 2ul; ++index) {
        words = file_words[boots[index]];
        words[3] = 32ul;
        words[4] = 256ul;
        for (each = 8ul; each < 72ul; ++each) {
            words[each] = 0xb0070000ul + each;
        }
        file_bytes[boots[index]] = 288ul;
    }
    for (index = 0ul; index < 3ul; ++index) {
        file_words[signatures[index]][2176 / 4] = 1ul;
        file_bytes[signatures[index]] = 2248ul;
    }
    /* struct nvfw_ls_desc_v2: a start-up program, code and data. */
    words = file_words[3u + V9X_WPR_SEC2_DESC];
    words[80 / 4] = 1ul;
    words[88 / 4] = 0x100ul;
    words[100 / 4] = 0x100ul;
    words[104 / 4] = 0x300ul;
    words[124 / 4] = 0x200ul;
    words[128 / 4] = 0x200ul;
    words[132 / 4] = 0x100ul;
    file_bytes[3u + V9X_WPR_SEC2_DESC] = 660ul;
    file_bytes[3u + V9X_WPR_SEC2_IMAGE] = 0x400ul;
    for (index = 0ul; index < V9X_GA102_FILE_COUNT; ++index) {
        start->file[index].words = file_words[index];
        start->file[index].bytes = file_bytes[index];
    }
}

/* ---- A run. ---- */

static struct v9x_ga102_card card;
static v9x_u32 noted_state;
static v9x_u32 noted_idle;

static void note(const char *name, v9x_u32 value)
{
    if (strcmp(name, "StateBytes") == 0) {
        noted_state = value;
    }
    if (strcmp(name, "IdleTimeouts") == 0) {
        noted_idle = value;
    }
}

static void prepare(struct v9x_ga102_start *start, int fault)
{
    model_reset(fault);
    memset(start, 0, sizeof *start);
    make_files(start);
    card.read = model_read;
    card.write = model_write;
    card.memory = model_video;
    card.buffer = model_buffer;
    card.buffer_physical = MODEL_BUFFER_PHYSICAL;
    card.note = note;
    start->card = &card;
    noted_state = 0ul;
    noted_idle = 0ul;
}

/* Where a write first happened at or after from; model_traced if never. */
static v9x_u32 written(v9x_u32 from, v9x_u32 offset, v9x_u32 value)
{
    for (; from < model_traced; ++from) {
        if (model_trace[from].offset == offset &&
            model_trace[from].value == value) {
            break;
        }
    }
    return from;
}

/* Nothing of the display (610000h), of the driver's copy engine channel
 * (eng_ga102.c) or of the interrupt enables was written. */
static int kept_away(void)
{
    v9x_u32 index;
    v9x_u32 offset;

    for (index = 0ul; index < model_traced; ++index) {
        offset = model_trace[index].offset;
        if ((offset >= 0x600000ul && offset < 0x700000ul) ||
            (offset >= 0x041000ul && offset < 0x041800ul) ||
            (offset >= 0xc00400ul && offset < 0xc01000ul) ||
            (offset >= 0xc22000ul && offset < 0xc24000ul) ||
            (offset >= 0xb81000ul && offset < 0xb82000ul)) {
            printf("wrote %08lX\n", (unsigned long)offset);
            return 0;
        }
    }
    return 1;
}

static int channel_stopped(void)
{
    return written(0ul, 0xc20004ul, 3ul) < model_traced &&
           REG(0xc20004ul) == 0xfffffffful && REG(0xc00088ul) == 0ul &&
           REG(0xc00080ul) == 0ul &&
           (REG(0xc00300ul) & 0x80000000ul) == 0ul &&
           REG(0xb830a0ul) == 0ul;
}

static void test_clean(struct v9x_ga102_start *start)
{
    /* The stages in their order, each by a write only it makes. */
    static const struct model_write order[12] = {
        { 0x848100ul, 2ul }, { 0x840100ul, 2ul }, { 0x110100ul, 2ul },
        { 0x840130ul, 2ul }, { 0x404500ul, 0x11404500ul },
        { 0x41a130ul, 2ul }, { 0x409130ul, 2ul }, { 0x409504ul, 3ul },
        { 0x404800ul, 0x77ul }, { 0x409504ul, 9ul }, { 0xc20004ul, 2ul },
        { 0xc00090ul, 1ul }
    };
    const char *bad;
    v9x_u32 at = 0ul;
    v9x_u32 index;

    prepare(start, FAULT_NONE);
    CHECK(v9x_ga102_start_files(start) == 0);
    CHECK(model_traced == 0ul);
    bad = v9x_ga102_start_run(start);
    if (bad != 0) {
        printf("the clean start ended: %s\n", bad);
    }
    CHECK(bad == 0);
    CHECK(noted_state == MODEL_STATE_BYTES && noted_idle == 0ul);
    CHECK(kept_away());
    CHECK(REG(0xc20004ul) == 2ul && model_rung == 3ul);
    for (index = 0ul; index < 12ul; ++index) {
        at = written(at, order[index].offset, order[index].value);
        CHECK(at < model_traced);
    }
    /* Fuse 3 is version 2, the file's own: its first signature. */
    for (index = 0ul; index < 3ul; ++index) {
        CHECK(model_signature[index] == SIGNATURE(index, 0));
    }

    /* Later uses, past the end of the ring. */
    for (index = 0ul; index < 300ul && bad == 0; ++index) {
        bad = v9x_ga102_start_check(start);
    }
    CHECK(bad == 0 && model_get == (2ul + 600ul) % 512ul);
    CHECK(kept_away());

    /* The channel another program or a restart of the engine took away:
     * found before anything is drawn. */
    REG(0xc00088ul) = 0ul;
    index = model_rung;
    bad = v9x_ga102_start_check(start);
    CHECK(bad != 0 && strcmp(bad, "the channel is gone") == 0);
    CHECK(model_rung == index);
}

struct fault_case {
    int fault;
    const char *reason;
    int channel;             /* there was one, so it must be stopped */
};

static const struct fault_case faults[] = {
    { FAULT_NOT_THE_CARD,
      "this is not the card, or its memory is hidden", 0 },
    { FAULT_BAR1_TABLE,
      "this is not the card, or its memory is hidden", 0 },
    { FAULT_REGION_EXISTS, "a protected region exists already", 0 },
    { FAULT_INTERRUPTS_ON, "the engine's interrupts are on", 0 },
    { FAULT_VECTOR_REFUSED, "an interrupt number is unknown", 0 },
    { FAULT_FUSE_REFUSED, "a processor cannot be read", 0 },
    { FAULT_FUSE_TOO_NEW, "the files are too old for this card", 0 },
    { FAULT_FILE_REFUSED, "a signed file was refused", 0 },
    { FAULT_STAYS_LOCKED, "the memory stayed locked", 0 },
    { FAULT_NO_REGION, "no protected region was made", 0 },
    { FAULT_TRANSFER_STUCK, "a processor did not take its file", 0 },
    { FAULT_FILE_NOT_RUN, "a signed file did not run", 0 },
    { FAULT_SEC2_SILENT, "SEC2 did not start", 0 },
    { FAULT_SEC2_REFUSES, "SEC2 refused a graphics processor", 0 },
    { FAULT_UNITS_WRONG, "the card's units cannot be counted", 0 },
    { FAULT_FECS_SILENT, "the graphics processors did not start", 0 },
    { FAULT_FECS_REFUSES, "FECS refused a drawing state", 0 },
    { FAULT_FECS_NO_SAVE, "FECS did not answer", 0 },
    { FAULT_STATE_EMPTY, "FECS saved no drawing state", 0 },
    { FAULT_BUNDLE_STUCK, "the engine took no state", 0 },
    { FAULT_ENGINE_TRAP, "the engine reports an error", 0 },
    { FAULT_FLUSH_STUCK, "page table flush never ended", 0 },
    { FAULT_RUNLIST_UNKNOWN, "the runlist is not the one known", 0 },
    { FAULT_PREEMPT_STUCK, "the runlist did not take the channel", 1 },
    { FAULT_DOORBELL_LOST, "the engine did not finish a draw", 1 },
    { FAULT_2D_WRONG, "the 2D class drew a wrong pixel", 1 },
    { FAULT_3D_WRONG, "the 3D class drew a wrong pixel", 1 },
    { FAULT_HOST_ERROR, "the engine reports an error", 1 },
    { FAULT_MEMORY_FAULT, "the engine made a memory fault", 1 }
};

static void test_faults(struct v9x_ga102_start *start)
{
    const char *bad;
    unsigned int index;
    unsigned int before;

    for (index = 0u; index < sizeof faults / sizeof faults[0]; ++index) {
        before = failures;
        prepare(start, faults[index].fault);
        bad = v9x_ga102_start_run(start);
        CHECK(bad != 0 && strcmp(bad, faults[index].reason) == 0);
        CHECK(kept_away());
        CHECK(!faults[index].channel || channel_stopped());
        CHECK(faults[index].channel || model_rung == 0ul);
        CHECK(model_wrong == 0);
        /* The five that are seen first are seen before any write. */
        CHECK(faults[index].fault > FAULT_VECTOR_REFUSED ||
              model_traced == 0ul);
        if (failures != before) {
            printf("fault %d ended: %s\n", faults[index].fault,
                   bad != 0 ? bad : "well");
        }
    }

    /* An engine that never says it is idle is not waited for for ever. */
    prepare(start, FAULT_ALWAYS_BUSY);
    CHECK(v9x_ga102_start_run(start) == 0 && noted_idle == 3ul);
}

/* A file cut short, or with any of its first words changed, never makes
 * the reader leave it, and what it refuses is refused before a write. */
static void test_damaged(struct v9x_ga102_start *start)
{
    static const v9x_u32 values[4] = {
        0ul, 3ul, 0x7ffffffcul, 0xfffffffcul
    };
    v9x_u32 file;
    v9x_u32 word;
    v9x_u32 value;

    for (file = 0ul; file < V9X_GA102_FILE_COUNT; ++file) {
        prepare(start, FAULT_NONE);
        start->file[file].bytes = 0ul;
        CHECK(v9x_ga102_start_run(start) != 0);
        CHECK(model_traced == 0ul);
    }
    for (file = 0ul; file < 3ul; ++file) {
        for (word = 0ul; word < 32ul; ++word) {
            for (value = 0ul; value < 4ul; ++value) {
                make_files(start);
                file_words[file][word] = values[value];
                (void)v9x_ga102_start_files(start);
            }
        }
    }
    /* The scrubber where the loader should be. */
    prepare(start, FAULT_NONE);
    start->file[1] = start->file[0];
    CHECK(v9x_ga102_start_run(start) != 0);
    CHECK(model_traced == 0ul);
}

unsigned int v9x_run_ga102_start_tests(void)
{
    struct v9x_ga102_start *start;

    failures = 0u;
    start = (struct v9x_ga102_start *)malloc(sizeof *start);
    CHECK(start != 0 && model_make());
    if (failures == 0u) {
        test_clean(start);
        CHECK(model_wrong == 0);
        if (model_wrong != 0) {
            printf("the card saw %s: %08lX\n", model_wrong,
                   (unsigned long)model_wrong_value);
        }
        test_faults(start);
        test_damaged(start);
    }
    free(start);
    free(model_regs);
    free(model_video);
    free(model_buffer);
    free(model_trace);
    return failures;
}
