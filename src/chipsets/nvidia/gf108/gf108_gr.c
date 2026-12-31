/*
 * GF108 graphics engine start-up and 2D words; see
 * include\velocity9x\gf108_gr.h. No I/O of its own.
 *
 * The functions follow nouveau's one for one and cite them, because the
 * order is all there is to go by: most of these registers have no published
 * name. What nouveau works out for any number of clusters is reduced here to
 * the one this chip has.
 */
#include "velocity9x/gf108_gr.h"

/* Cluster 0 and its shader units (gr/gf100.h GPC_UNIT, TPC_UNIT); all
 * clusters at once are at 418000h. */
#define V9X_GR_GPC(offset)           (0x500000ul + (offset))
#define V9X_GR_TPC(tpc, offset)      (0x504000ul + (tpc) * 0x800ul + (offset))
#define V9X_GR_ROP(rop, offset)      (0x410000ul + (rop) * 0x400ul + (offset))
#define V9X_GR_ROP_MAX               8ul

#define V9X_GR_ENABLE                0x000200ul
#define V9X_GR_ENABLE_BIT            0x00001000ul
#define V9X_GR_MC_260                0x000260ul
#define V9X_GR_MMU_CONTROL           0x100c80ul
#define V9X_GR_LTC_COUNT             0x100800ul
#define V9X_GR_STATUS                0x400700ul
#define V9X_GR_BUSY                  0x40060cul
#define V9X_GR_FIFO_ACCESS           0x400500ul
#define V9X_GR_FIFO_ACCESS_ON        0x00010001ul

/* The two microcontrollers: FECS, one, and GPCCS, one a cluster, here
 * through the address that reaches all. Ports as the copy engine's. */
#define V9X_GR_FECS                  0x409000ul
#define V9X_GR_GPCCS                 0x41a000ul
#define V9X_GR_CODE_AT               0x180ul
#define V9X_GR_CODE_PORT             0x184ul
#define V9X_GR_CODE_TAG              0x188ul
#define V9X_GR_DATA_AT               0x1c0ul
#define V9X_GR_DATA_PORT             0x1c4ul
#define V9X_GR_STEP_WRITE            0x01000000ul
#define V9X_GR_STEP_READ             0x02000000ul
#define V9X_GR_TAG_WORDS             64u

#define V9X_GR_FECS_UNITS            0x409604ul
#define V9X_GR_FECS_COMMAND_DATA     0x409500ul
#define V9X_GR_FECS_COMMAND          0x409504ul
#define V9X_GR_FECS_SET_CHANNEL      1ul
#define V9X_GR_FECS_DONE             0x409800ul
#define V9X_GR_FECS_CONTEXT_BYTES    0x409804ul
#define V9X_GR_FECS_DONE_CLEAR       0x409840ul
#define V9X_GR_FECS_CHANNEL          0x409b00ul
#define V9X_GR_FECS_CHANNEL_NEXT     0x409b04ul
#define V9X_GR_FECS_INTR_SET         0x409000ul
#define V9X_GR_FECS_INTR_SWITCH      0x00000100ul
#define V9X_GR_TOP_BIT               0x80000000ul

/* gf108_grctx. */
#define V9X_GR_ATTRIBUTE_MAX         0x324ul
#define V9X_GR_ATTRIBUTE             0x218ul

/* ---- Small helpers. ---- */

static void v9x_gf108_note(const struct v9x_gf108_card *card,
                           const char *step)
{
    if (card->note != 0) {
        card->note(step);
    }
}

/* nvkm_mask. */
static void v9x_gf108_change(const struct v9x_gf108_card *card,
                             v9x_u32 offset, v9x_u32 mask, v9x_u32 value)
{
    card->write(offset, (card->read(offset) & ~mask) | value);
}

/* gf100_gr_wait_idle. The status is read first, which nouveau says brings
 * the host's idea of this engine up to date. */
static v9x_u16 v9x_gf108_idle(const struct v9x_gf108_card *card)
{
    (void)card->read(V9X_GR_STATUS);
    return card->wait(V9X_GR_BUSY, 1ul, 0ul);
}

/* gf100_gr_mmio. */
static void v9x_gf108_play(const struct v9x_gf108_card *card, v9x_u16 number)
{
    const struct v9x_gf108_list *list = &v9x_gf108_lists[number];
    const struct v9x_gf108_row *row;
    v9x_u16 index;
    v9x_u16 step;

    for (index = 0u; index < list->count; ++index) {
        row = &list->rows[index];
        for (step = 0u; step < row->count; ++step) {
            card->write(row->address + (v9x_u32)step * row->pitch,
                        row->value);
        }
    }
}

/* gf100_gr_icmd: state inside the engine, by number. */
static v9x_u16 v9x_gf108_play_internal(const struct v9x_gf108_card *card)
{
    const struct v9x_gf108_list *list = &v9x_gf108_lists[V9X_GF108_LIST_ICMD];
    const struct v9x_gf108_row *row;
    v9x_u32 address;
    v9x_u16 index;
    v9x_u16 step;

    card->write(0x400208ul, V9X_GR_TOP_BIT);
    for (index = 0u; index < list->count; ++index) {
        row = &list->rows[index];
        if (index == 0u || row->value != row[-1].value) {
            card->write(0x400204ul, row->value);
        }
        for (step = 0u; step < row->count; ++step) {
            address = row->address + (v9x_u32)step * row->pitch;
            card->write(0x400200ul, address);
            /* This one asks for the engine to be idle. */
            if ((address & 0xfffful) == 0xe100ul &&
                v9x_gf108_idle(card) == V9X_FALSE) {
                return V9X_FALSE;
            }
            if (card->wait(V9X_GR_STATUS, 4ul, 0ul) == V9X_FALSE) {
                return V9X_FALSE;
            }
        }
    }
    card->write(0x400208ul, 0ul);
    return V9X_TRUE;
}

/* gf100_gr_mthd: the classes' first state. */
static void v9x_gf108_play_methods(const struct v9x_gf108_card *card)
{
    const struct v9x_gf108_list *list;
    const struct v9x_gf108_row *row;
    v9x_u32 last = 0ul;
    v9x_u16 number;
    v9x_u16 index;
    v9x_u16 step;

    for (number = V9X_GF108_LIST_METHODS; number < V9X_GF108_LISTS;
         ++number) {
        list = &v9x_gf108_lists[number];
        for (index = 0u; index < list->count; ++index) {
            row = &list->rows[index];
            if ((number == V9X_GF108_LIST_METHODS && index == 0u) ||
                row->value != last) {
                card->write(0x40448cul, row->value);
                last = row->value;
            }
            for (step = 0u; step < row->count; ++step) {
                card->write(0x404488ul, V9X_GR_TOP_BIT | list->object |
                            ((row->address + (v9x_u32)step * row->pitch) <<
                             14));
            }
        }
    }
}

/* ---- The units. ---- */

const char *v9x_gf108_gr_units(const struct v9x_gf108_card *card,
                               struct v9x_gf108_gr *gr)
{
    v9x_u32 units;

    if ((card->read(V9X_GR_ENABLE) & V9X_GR_ENABLE_BIT) == 0ul) {
        return "graphics is off";
    }
    units = card->read(V9X_GR_FECS_UNITS);
    gr->rops = (units >> 16) & 0x1ful;
    gr->tpcs = 0ul;
    gr->context_bytes = 0ul;
    /* An engine that does not answer reads as BADFxxxxh. */
    if ((units & 0xffff0000ul) == 0xbadf0000ul || (units & 0x1ful) != 1ul ||
        gr->rops == 0ul || gr->rops > V9X_GR_ROP_MAX) {
        return "unexpected clusters or ROPs";
    }
    /* The microcode takes these five bits; M-WR8B90 reads 00040002h. */
    gr->tpcs = card->read(V9X_GR_GPC(0x2608ul)) & 0x1ful;
    if (gr->tpcs == 0ul || gr->tpcs > V9X_GF108_TPC_MAX) {
        return "unexpected shader units";
    }
    return 0;
}

/* ---- The registers set once. ---- */

/* gf100_gr_init_gpc_mmu. */
static void v9x_gf108_init_mmu(const struct v9x_gf108_card *card,
                               const struct v9x_gf108_gr_buffers *buffers)
{
    card->write(0x418880ul, card->read(V9X_GR_MMU_CONTROL) & 1ul);
    card->write(0x4188a4ul, 0x03000000ul);
    card->write(0x418888ul, 0ul);
    card->write(0x41888cul, 0ul);
    card->write(0x418890ul, 0ul);
    card->write(0x418894ul, 0ul);
    card->write(0x4188b4ul, buffers->fault_write >> 8);
    card->write(0x4188b8ul, buffers->fault_read >> 8);
}

/* gf100_gr_init_zcull, for one cluster: screen tiles go to its units in
 * turn, and the row offset nouveau picks for 1 or 2 units is 1. */
static void v9x_gf108_init_zcull(const struct v9x_gf108_card *card,
                                 const struct v9x_gf108_gr *gr)
{
    v9x_u32 share = (0x00800000ul + gr->tpcs - 1ul) / gr->tpcs;
    v9x_u32 index;

    card->write(0x418980ul, gr->tpcs == 2ul ? 0x10ul : 0ul);
    for (index = 1ul; index < 4ul; ++index) {
        card->write(0x418980ul + index * 4ul, 0ul);
    }
    card->write(V9X_GR_GPC(0x0914ul), (1ul << 8) | gr->tpcs);
    card->write(V9X_GR_GPC(0x0910ul), 0x00040000ul | gr->tpcs);
    card->write(V9X_GR_GPC(0x0918ul), share);
    card->write(0x419bd4ul, share);
}

/* The second half of gf100_gr_init: errors acknowledged and reported to the
 * engine's own status registers. Nothing passes 000140h, which is 0. */
static void v9x_gf108_init_errors(const struct v9x_gf108_card *card,
                                  const struct v9x_gf108_gr *gr)
{
    v9x_u32 index;

    card->write(V9X_GR_FIFO_ACCESS, V9X_GR_FIFO_ACCESS_ON);
    card->write(0x400100ul, 0xfffffffful);
    card->write(0x40013cul, 0xfffffffful);
    card->write(0x400124ul, 0x00000002ul);
    card->write(0x409c24ul, 0x000e0001ul);
    card->write(0x404000ul, 0xc0000000ul);
    card->write(0x404600ul, 0xc0000000ul);
    card->write(0x408030ul, 0xc0000000ul);
    card->write(0x40601cul, 0xc0000000ul);
    card->write(0x406018ul, 0xc0000000ul);
    card->write(0x404490ul, 0xc0000000ul);
    card->write(0x405840ul, 0xc0000000ul);
    card->write(0x405844ul, 0x00fffffful);
    v9x_gf108_change(card, 0x419cc0ul, 0x00000008ul, 0x00000008ul);
    for (index = 0ul; index < gr->tpcs; ++index) {
        card->write(V9X_GR_TPC(index, 0x48cul), 0xc0000000ul);
    }
    v9x_gf108_change(card, 0x419eb4ul, 0x00001000ul, 0x00001000ul);

    card->write(V9X_GR_GPC(0x0420ul), 0xc0000000ul);
    card->write(V9X_GR_GPC(0x0900ul), 0xc0000000ul);
    card->write(V9X_GR_GPC(0x1028ul), 0xc0000000ul);
    card->write(V9X_GR_GPC(0x0824ul), 0xc0000000ul);
    for (index = 0ul; index < gr->tpcs; ++index) {
        card->write(V9X_GR_TPC(index, 0x508ul), 0xfffffffful);
        card->write(V9X_GR_TPC(index, 0x50cul), 0xfffffffful);
        card->write(V9X_GR_TPC(index, 0x224ul), 0xc0000000ul);
        card->write(V9X_GR_TPC(index, 0x084ul), 0xc0000000ul);
        card->write(V9X_GR_TPC(index, 0x644ul), 0x001ffffeul);
        card->write(V9X_GR_TPC(index, 0x64cul), 0x0000000ful);
    }
    card->write(V9X_GR_GPC(0x2c90ul), 0xfffffffful);
    card->write(V9X_GR_GPC(0x2c94ul), 0xfffffffful);

    for (index = 0ul; index < gr->rops; ++index) {
        card->write(V9X_GR_ROP(index, 0x144ul), 0x40000000ul);
        card->write(V9X_GR_ROP(index, 0x070ul), 0x40000000ul);
        card->write(V9X_GR_ROP(index, 0x204ul), 0xfffffffful);
        card->write(V9X_GR_ROP(index, 0x208ul), 0xfffffffful);
    }

    card->write(0x400108ul, 0xfffffffful);
    card->write(0x400138ul, 0xfffffffful);
    card->write(0x400118ul, 0xfffffffful);
    card->write(0x400130ul, 0xfffffffful);
    card->write(0x40011cul, 0xfffffffful);
    card->write(0x400134ul, 0xfffffffful);
    card->write(0x400054ul, 0x34ce3464ul);
}

/* ---- The microcontrollers. ---- */

/* nvkm_falcon_v1_load_dmem and _imem. */
static void v9x_gf108_load(const struct v9x_gf108_card *card, v9x_u32 base,
                           const v9x_u32 *data, v9x_u16 data_words,
                           const v9x_u32 *code, v9x_u16 code_words)
{
    v9x_u16 index;

    card->write(base + V9X_GR_DATA_AT, V9X_GR_STEP_WRITE);
    for (index = 0u; index < data_words; ++index) {
        card->write(base + V9X_GR_DATA_PORT, data[index]);
    }
    card->write(base + V9X_GR_CODE_AT, V9X_GR_STEP_WRITE);
    for (index = 0u; index < code_words; ++index) {
        if (index % V9X_GR_TAG_WORDS == 0u) {
            card->write(base + V9X_GR_CODE_TAG, index / V9X_GR_TAG_WORDS);
        }
        card->write(base + V9X_GR_CODE_PORT, code[index]);
    }
}

/* Not nouveau's: code that did not arrive is not started. */
static v9x_u16 v9x_gf108_same(const struct v9x_gf108_card *card,
                              struct v9x_gf108_gr *gr, v9x_u32 at,
                              v9x_u32 port, const v9x_u32 *words,
                              v9x_u16 count)
{
    v9x_u16 index;
    v9x_u32 value;

    card->write(at, V9X_GR_STEP_READ);
    for (index = 0u; index < count; ++index) {
        value = card->read(port);
        if (value != words[index]) {
            gr->load_port = port;
            gr->load_word = index;
            gr->load_value = value;
            return V9X_FALSE;
        }
    }
    return V9X_TRUE;
}

static v9x_u16 v9x_gf108_loaded(const struct v9x_gf108_card *card,
                                struct v9x_gf108_gr *gr, v9x_u32 base,
                                const v9x_u32 *data, v9x_u16 data_words,
                                const v9x_u32 *code, v9x_u16 code_words)
{
    if (v9x_gf108_same(card, gr, base + V9X_GR_DATA_AT,
                       base + V9X_GR_DATA_PORT, data, data_words) ==
        V9X_FALSE) {
        return V9X_FALSE;
    }
    return v9x_gf108_same(card, gr, base + V9X_GR_CODE_AT,
                          base + V9X_GR_CODE_PORT, code, code_words);
}

/*
 * gf100_gr_init_csdata: which registers the microcode saves with a channel,
 * added behind what is in its data memory. An entry is an offset and, from
 * bit 26, how many registers follow on. head is where the memory keeps the
 * list's start and, a word later, its end.
 */
static void v9x_gf108_save_list(const struct v9x_gf108_card *card,
                                v9x_u16 number, v9x_u32 base, v9x_u32 head,
                                v9x_u32 origin)
{
    const struct v9x_gf108_list *list = &v9x_gf108_lists[number];
    const struct v9x_gf108_row *row;
    v9x_u32 end;
    v9x_u32 other;
    v9x_u32 offset;
    v9x_u32 first = 0ul;
    v9x_u32 next = 0ul;
    v9x_u32 run = 0ul;
    v9x_u16 index;
    v9x_u16 step;

    card->write(base + V9X_GR_DATA_AT, V9X_GR_STEP_READ + head);
    end = card->read(base + V9X_GR_DATA_PORT);
    other = card->read(base + V9X_GR_DATA_PORT);
    if (other > end) {
        end = other;
    }
    card->write(base + V9X_GR_DATA_AT, V9X_GR_STEP_WRITE + end);
    for (index = 0u; index < list->count; ++index) {
        row = &list->rows[index];
        for (step = 0u; step < row->count; ++step) {
            offset = row->address - origin + (v9x_u32)step * row->pitch;
            if (run != 0ul && (offset != next || run >= 32ul)) {
                card->write(base + V9X_GR_DATA_PORT,
                            ((run - 1ul) << 26) | first);
                end += 4ul;
                run = 0ul;
            }
            if (run == 0ul) {
                first = offset;
            }
            ++run;
            next = offset + 4ul;
        }
    }
    card->write(base + V9X_GR_DATA_PORT, ((run - 1ul) << 26) | first);
    card->write(base + V9X_GR_DATA_AT, V9X_GR_STEP_WRITE + 4ul + head);
    card->write(base + V9X_GR_DATA_PORT, end + 4ul);
}

/* gf100_gr_init_ctxctl_int. */
static const char *v9x_gf108_start_microcode(
    const struct v9x_gf108_card *card, struct v9x_gf108_gr *gr)
{
    v9x_u16 good;

    v9x_gf108_note(card, "microcode");
    card->write(V9X_GR_MC_260, 0ul);
    v9x_gf108_load(card, V9X_GR_FECS, v9x_gf108_fecs_data,
                   V9X_GF108_FECS_DATA_WORDS, v9x_gf108_fecs_code,
                   V9X_GF108_FECS_CODE_WORDS);
    v9x_gf108_load(card, V9X_GR_GPCCS, v9x_gf108_gpccs_data,
                   V9X_GF108_GPCCS_DATA_WORDS, v9x_gf108_gpccs_code,
                   V9X_GF108_GPCCS_CODE_WORDS);
    good = v9x_gf108_loaded(card, gr, V9X_GR_FECS, v9x_gf108_fecs_data,
                            V9X_GF108_FECS_DATA_WORDS, v9x_gf108_fecs_code,
                            V9X_GF108_FECS_CODE_WORDS);
    if (good != V9X_FALSE) {
        good = v9x_gf108_loaded(card, gr, V9X_GR_GPCCS,
                                v9x_gf108_gpccs_data,
                                V9X_GF108_GPCCS_DATA_WORDS,
                                v9x_gf108_gpccs_code,
                                V9X_GF108_GPCCS_CODE_WORDS);
    }
    card->write(V9X_GR_MC_260, 1ul);
    if (good == V9X_FALSE) {
        return "microcode did not arrive";
    }

    v9x_gf108_save_list(card, V9X_GF108_LIST_HUB, V9X_GR_FECS, 0ul, 0ul);
    v9x_gf108_save_list(card, V9X_GF108_LIST_GPC_0, V9X_GR_GPCCS, 0ul,
                        0x418000ul);
    v9x_gf108_save_list(card, V9X_GF108_LIST_GPC_1, V9X_GR_GPCCS, 0ul,
                        0x418000ul);
    v9x_gf108_save_list(card, V9X_GF108_LIST_TPC, V9X_GR_GPCCS, 4ul,
                        0x419800ul);

    /* FECS starts GPCCS itself. */
    v9x_gf108_note(card, "FECS");
    card->write(V9X_GR_FECS + 0x10cul, 0ul);
    card->write(V9X_GR_FECS + 0x100ul, 2ul);
    if (card->wait(V9X_GR_FECS_DONE, V9X_GR_TOP_BIT, V9X_GR_TOP_BIT) ==
        V9X_FALSE) {
        return "FECS did not start";
    }
    gr->context_bytes = card->read(V9X_GR_FECS_CONTEXT_BYTES);
    return 0;
}

const char *v9x_gf108_gr_start(const struct v9x_gf108_card *card,
                               struct v9x_gf108_gr *gr,
                               const struct v9x_gf108_gr_buffers *buffers)
{
    v9x_gf108_note(card, "registers");
    v9x_gf108_change(card, V9X_GR_FIFO_ACCESS, V9X_GR_FIFO_ACCESS_ON, 0ul);
    v9x_gf108_init_mmu(card, buffers);
    v9x_gf108_play(card, V9X_GF108_LIST_INIT);
    if (v9x_gf108_idle(card) == V9X_FALSE) {
        return "busy after the first registers";
    }
    card->write(0x405a14ul, V9X_GR_TOP_BIT);
    v9x_gf108_change(card, V9X_GR_TPC(0ul, 0x05cul), 1ul, 1ul);
    v9x_gf108_init_zcull(card, gr);
    card->write(0x4188acul, card->read(V9X_GR_LTC_COUNT));
    v9x_gf108_init_errors(card, gr);
    return v9x_gf108_start_microcode(card, gr);
}

/* ---- The first state. ---- */

v9x_u32 v9x_gf108_gr_buffer_list(const struct v9x_gf108_gr *gr,
                                 const struct v9x_gf108_gr_buffers *buffers,
                                 v9x_u32 *list)
{
    v9x_u32 at = 0ul;
    v9x_u32 tpc;
    v9x_u32 alpha = V9X_GR_ATTRIBUTE_MAX * gr->tpcs;

    /* gf100_grctx_generate_pagepool. */
    list[at++] = 0x40800cul;
    list[at++] = buffers->pagepool >> 8;
    list[at++] = 0x408010ul;
    list[at++] = V9X_GR_TOP_BIT;
    list[at++] = 0x419004ul;
    list[at++] = buffers->pagepool >> 8;
    list[at++] = 0x419008ul;
    list[at++] = 0ul;
    /* gf100_grctx_generate_bundle. */
    list[at++] = 0x408004ul;
    list[at++] = buffers->bundle >> 8;
    list[at++] = 0x408008ul;
    list[at++] = V9X_GR_TOP_BIT | (V9X_GF108_BUNDLE_BYTES >> 8);
    list[at++] = 0x418808ul;
    list[at++] = buffers->bundle >> 8;
    list[at++] = 0x41880cul;
    list[at++] = V9X_GR_TOP_BIT | (V9X_GF108_BUNDLE_BYTES >> 8);
    /* gf100_grctx_generate_attrib_cb. */
    list[at++] = 0x418810ul;
    list[at++] = V9X_GR_TOP_BIT | (buffers->attribute >> 12);
    list[at++] = 0x419848ul;
    list[at++] = 0x10000000ul | (buffers->attribute >> 12);
    /* gf108_grctx_generate_attrib: each unit's share, one kind after the
     * other. */
    list[at++] = 0x405830ul;
    list[at++] = (V9X_GR_ATTRIBUTE << 16) | V9X_GR_ATTRIBUTE;
    list[at++] = 0x4064c4ul;
    list[at++] = ((V9X_GR_ATTRIBUTE / 4ul) << 16) | 0xfffful;
    for (tpc = 0ul; tpc < gr->tpcs; ++tpc) {
        list[at++] = V9X_GR_TPC(tpc, 0x520ul);
        list[at++] = 0x10000000ul | (V9X_GR_ATTRIBUTE << 16) |
                     (V9X_GR_ATTRIBUTE_MAX * tpc);
        list[at++] = V9X_GR_TPC(tpc, 0x544ul);
        list[at++] = (V9X_GR_ATTRIBUTE << 16) |
                     (alpha + V9X_GR_ATTRIBUTE_MAX * tpc);
    }
    return at / 2ul;
}

/* gf108_grctx_generate_unkn. */
static void v9x_gf108_context_bits(const struct v9x_gf108_card *card)
{
    v9x_gf108_change(card, 0x418c6cul, 0x00000001ul, 0x00000001ul);
    v9x_gf108_change(card, 0x41980cul, 0x00000010ul, 0x00000010ul);
    v9x_gf108_change(card, 0x419814ul, 0x00000004ul, 0x00000004ul);
    v9x_gf108_change(card, 0x4064c0ul, 0x80000000ul, 0x80000000ul);
    v9x_gf108_change(card, 0x405800ul, 0x08000000ul, 0x08000000ul);
    v9x_gf108_change(card, 0x419c00ul, 0x00000008ul, 0x00000008ul);
}

/* gf100_grctx_generate_rop_mapping: 32 screen tiles, three bits each, six a
 * word. The one cluster is number 0; the tiles past its units keep
 * nouveau's filler, 7. */
static void v9x_gf108_tile_map(const struct v9x_gf108_card *card,
                               const struct v9x_gf108_gr *gr)
{
    v9x_u32 words[6];
    v9x_u32 spread = gr->tpcs;
    v9x_u32 shift = 0ul;
    v9x_u32 first = (gr->tpcs << 8) | 1ul;
    v9x_u32 powers = 0ul;
    v9x_u32 index;

    for (index = 0ul; index < 6ul; ++index) {
        words[index] = 0ul;
    }
    for (index = gr->tpcs; index < 32ul; ++index) {
        words[index / 6ul] |= 7ul << ((index % 6ul) * 5ul);
    }
    while ((spread & 0x10ul) == 0ul) {
        spread <<= 1;
        ++shift;
    }
    for (index = 1ul; index < 7ul; ++index) {
        powers |= ((1ul << (index + 5ul)) % spread) << ((index - 1ul) * 5ul);
    }

    card->write(0x418bb8ul, first);
    for (index = 0ul; index < 6ul; ++index) {
        card->write(0x418b08ul + index * 4ul, words[index]);
    }
    card->write(0x419bd0ul, first | (spread << 16) | (shift << 21) |
                ((32ul % spread) << 24));
    card->write(0x419be4ul, powers);
    for (index = 0ul; index < 6ul; ++index) {
        card->write(0x419b00ul + index * 4ul, words[index]);
    }
    card->write(0x4078bcul, first);
    for (index = 0ul; index < 6ul; ++index) {
        card->write(0x40780cul + index * 4ul, words[index]);
    }
}

/* gf100_grctx_generate_floorsweep: which units there are. */
static const char *v9x_gf108_context_units(const struct v9x_gf108_card *card,
                                           const struct v9x_gf108_gr *gr)
{
    v9x_u32 index;
    v9x_u32 at;
    v9x_u32 word;
    v9x_u32 most;

    for (index = 0ul; index < gr->tpcs; ++index) {
        card->write(V9X_GR_TPC(index, 0x698ul), index);
        card->write(V9X_GR_TPC(index, 0x4e8ul), index);
        card->write(V9X_GR_GPC(0x0c10ul + index * 4ul), index);
        card->write(V9X_GR_TPC(index, 0x088ul), index);
        card->write(V9X_GR_GPC(0x0c08ul), gr->tpcs);
        card->write(V9X_GR_GPC(0x0c8cul), gr->tpcs);
    }
    for (index = 0ul; index < 4ul; ++index) {
        card->write(0x405870ul + index * 4ul, index == 0ul ? gr->tpcs : 0ul);
    }
    for (index = 0ul; index < 4ul; ++index) {
        card->write(0x406028ul + index * 4ul, index == 0ul ? gr->tpcs : 0ul);
    }

    /* gf100_grctx_generate_r4060a8: every unit's cluster, a byte each, for
     * as many as the design allows; 1Fh for one that is not there. */
    most = (card->read(0x022430ul) & 0xfful) *
           (card->read(0x022434ul) & 0xfful);
    if (most < gr->tpcs || most > 32ul) {
        return "unexpected unit limits";
    }
    for (index = 0ul; index < most; index += 4ul) {
        word = 0ul;
        for (at = 0ul; at < 4ul; ++at) {
            if (index + at >= gr->tpcs) {
                word |= 0x1ful << (at * 8ul);
            }
        }
        card->write(0x4060a8ul + index, word);
    }

    v9x_gf108_tile_map(card, gr);

    /* gf100_grctx_generate_alpha_beta_tables: for 1 or 2 units, the first
     * for one kind of work and the rest for the other, 32 times over. */
    for (index = 0ul; index < 32ul; ++index) {
        card->write(0x406800ul + index * 0x20ul, 1ul);
        card->write(0x406c00ul + index * 0x20ul, gr->tpcs == 2ul ? 2ul : 0ul);
    }
    /* gf100_grctx_generate_max_ways_evict. */
    if (card->read(0x121c74ul) == 1ul) {
        v9x_gf108_change(card, 0x17e91cul, 0x001f0000ul, 0x00090000ul);
    }
    return 0;
}

/* gf100_grctx_generate_main. */
static const char *v9x_gf108_context_registers(
    const struct v9x_gf108_card *card, const struct v9x_gf108_gr *gr,
    const struct v9x_gf108_gr_buffers *buffers)
{
    v9x_u32 list[V9X_GF108_BUFFER_PAIRS * 2ul];
    v9x_u32 pairs;
    v9x_u32 index;
    v9x_u32 idle_limit;
    const char *bad;

    card->write(V9X_GR_MC_260, 0ul);
    v9x_gf108_play(card, V9X_GF108_LIST_HUB);
    v9x_gf108_play(card, V9X_GF108_LIST_GPC_0);
    v9x_gf108_play(card, V9X_GF108_LIST_ZCULL);
    v9x_gf108_play(card, V9X_GF108_LIST_GPC_1);
    v9x_gf108_play(card, V9X_GF108_LIST_TPC);
    if (v9x_gf108_idle(card) == V9X_FALSE) {
        return "busy after the state's registers";
    }

    idle_limit = card->read(0x404154ul);
    card->write(0x404154ul, 0ul);
    pairs = v9x_gf108_gr_buffer_list(gr, buffers, list);
    for (index = 0ul; index < pairs; ++index) {
        card->write(list[index * 2ul], list[index * 2ul + 1ul]);
    }
    v9x_gf108_context_bits(card);
    bad = v9x_gf108_context_units(card, gr);
    if (bad != 0) {
        return bad;
    }
    if (v9x_gf108_idle(card) == V9X_FALSE) {
        return "busy after the unit tables";
    }

    v9x_gf108_note(card, "internal state");
    if (v9x_gf108_play_internal(card) == V9X_FALSE) {
        return "busy in the internal state";
    }
    card->write(0x404154ul, idle_limit);
    v9x_gf108_note(card, "class state");
    v9x_gf108_play_methods(card);
    card->write(V9X_GR_MC_260, 1ul);
    /* gf100_grctx_generate_r419cb8. */
    v9x_gf108_change(card, 0x419cb8ul, 0x00007c00ul, 0ul);
    if (v9x_gf108_idle(card) == V9X_FALSE) {
        return "busy after the class state";
    }
    return 0;
}

/* gf100_grctx_generate. */
const char *v9x_gf108_gr_first_context(
    const struct v9x_gf108_card *card, const struct v9x_gf108_gr *gr,
    const struct v9x_gf108_gr_buffers *buffers, v9x_u32 instance)
{
    const char *bad;

    v9x_gf108_note(card, "set channel");
    card->write(0x404170ul, 0x00000012ul);
    if (card->wait(0x404170ul, 0x10ul, 0ul) == V9X_FALSE) {
        return "power mode did not take";
    }
    /* gf100_gr_fecs_reset: the units' power and enable switches. */
    card->write(0x409614ul, 0x00000070ul);
    card->pause();
    v9x_gf108_change(card, 0x409614ul, 0x00000700ul, 0x00000700ul);
    card->pause();
    (void)card->read(0x409614ul);
    card->write(0x404170ul, 0x00000010ul);
    if (card->wait(0x404170ul, 0x10ul, 0ul) == V9X_FALSE) {
        return "power mode did not go back";
    }
    card->write(0x40802cul, 0x00000001ul);

    card->write(V9X_GR_FECS_DONE_CLEAR, V9X_GR_TOP_BIT);
    card->write(V9X_GR_FECS_COMMAND_DATA, V9X_GR_TOP_BIT | (instance >> 12));
    card->write(V9X_GR_FECS_COMMAND, V9X_GR_FECS_SET_CHANNEL);
    /* nouveau goes on without an answer. Nothing it does after that can
     * work, so this stops. */
    if (card->wait(V9X_GR_FECS_DONE, V9X_GR_TOP_BIT, V9X_GR_TOP_BIT) ==
        V9X_FALSE) {
        return "FECS did not take the channel";
    }

    v9x_gf108_note(card, "state registers");
    bad = v9x_gf108_context_registers(card, gr, buffers);
    if (bad != 0) {
        return bad;
    }

    /* A switch to no channel, which saves this one. */
    v9x_gf108_note(card, "save");
    v9x_gf108_change(card, V9X_GR_FECS_CHANNEL_NEXT, V9X_GR_TOP_BIT, 0ul);
    card->write(V9X_GR_FECS_INTR_SET, V9X_GR_FECS_INTR_SWITCH);
    if (card->wait(V9X_GR_FECS_CHANNEL, V9X_GR_TOP_BIT, 0ul) == V9X_FALSE) {
        return "FECS did not save the state";
    }
    return 0;
}

/* ---- A channel's own state. ---- */

/* gf100_ectx_bind: valid is bit 2. */
void v9x_gf108_gr_instance(v9x_u32 *region, v9x_u32 context)
{
    region[V9X_GF108_INST_CONTEXT / 4ul] =
        context == 0ul ? 0ul : context | 4ul;
    region[V9X_GF108_INST_CONTEXT / 4ul + 1ul] = 0ul;
}

/* gf100_gr_chan_bind. */
void v9x_gf108_gr_context_head(v9x_u32 head[2], v9x_u32 list, v9x_u32 pairs)
{
    head[0] = pairs;
    head[1] = list >> 8;
}
