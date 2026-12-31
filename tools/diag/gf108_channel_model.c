/*
 * A model of the parts of a GF108 that V9XGFCH.EXE uses, for /selftest: the
 * op list runs against plain memory, and a write of GP_PUT makes the model
 * find its work as the chip has to, from the runlist entry to the instance
 * block, the page directory, the ring and the method words, which it takes
 * as the copy engine's microcode does. It proves the probe's sequence, its
 * structures and its comparisons agree with one another. It proves nothing
 * about the chip: the model reads nouveau the same way the builder does.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "gf108_channel_probe.h"

#define V9X_MODEL_WORDS      (V9X_WINDOW_BYTES / 4ul)
#define V9X_MODEL_BAD        0xfffffffful
/* Any set bit in a host unit's second interrupt register; which bit the
 * chip would set is not modelled. */
#define V9X_MODEL_ERROR      0x80000000ul

/* Allocated for a self-test only: in the program file it would be 8 MiB of
 * zeros, sent over a slow link to a machine that never reads them. */
static v9x_u32 *v9x_vram;
static v9x_u32 v9x_pramin = 0x3ff0ul;
static v9x_u32 v9x_enable = 0xe011213dul;
static v9x_u32 v9x_units;
static v9x_u32 v9x_fifo_units;
static v9x_u32 v9x_fifo_control;
static v9x_u32 v9x_userd_base;
static v9x_u32 v9x_rl_address;
static v9x_u32 v9x_rl_count;
static v9x_u32 v9x_channel_inst;
static v9x_u32 v9x_channel_control;
static v9x_u32 v9x_flush_pdb;
static v9x_u32 v9x_flushed;
static v9x_u32 v9x_gp_get;
static v9x_u32 v9x_intr_1;
static v9x_u32 v9x_bound;
static v9x_u32 v9x_wrong;
static v9x_u32 v9x_directory;
static v9x_u32 v9x_bar_table;
/* The microcontroller: its memories, their ports and whether it runs. */
#define V9X_MODEL_CODE_WORDS 0x800ul
#define V9X_MODEL_DATA_WORDS 0x400ul
static v9x_u32 v9x_code[V9X_MODEL_CODE_WORDS];
static v9x_u32 v9x_data[V9X_MODEL_DATA_WORDS];
static v9x_u32 v9x_tags[V9X_MODEL_CODE_WORDS / 64ul];
static v9x_u32 v9x_code_at;
static v9x_u32 v9x_data_at;
static v9x_u32 v9x_running;
static v9x_u32 v9x_access;
/* The microcode's methods, by offset / 4. */
static v9x_u32 v9x_methods[0x800ul / 4ul];

/* The graphics engine: its registers from 400000h to cluster 0's last, its
 * two microcontrollers' memories and the 2D class's methods. */
#define V9X_MODEL_GR         0x400000ul
#define V9X_MODEL_GR_BYTES   0x108000ul
#define V9X_MODEL_CONTEXT    0x9000ul
struct v9x_model_falcon {
    v9x_u32 code[V9X_MODEL_CODE_WORDS];
    v9x_u32 data[V9X_MODEL_DATA_WORDS];
    v9x_u32 code_at;
    v9x_u32 data_at;
};
static v9x_u32 *v9x_gr;
static struct v9x_model_falcon *v9x_gr_falcon;
static v9x_u32 v9x_gr_bound;
static v9x_u32 v9x_gr_loaded;
static v9x_u32 v9x_gr_methods[0x900ul / 4ul];
/* An overlapping copy's source, held whole: 8 MiB is more than any. */
#define V9X_MODEL_HELD_BYTES 0x00800000ul
static BYTE *v9x_gr_held;
#define V9X_GR_AT(offset)    v9x_gr[((offset) - V9X_MODEL_GR) / 4ul]

static v9x_u32 v9x_phys_read(v9x_u32 address)
{
    if ((address & 3ul) != 0ul || address < V9X_WINDOW_VRAM ||
        address - V9X_WINDOW_VRAM >= V9X_WINDOW_BYTES) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return 0ul;
    }
    return v9x_vram[(address - V9X_WINDOW_VRAM) / 4ul];
}

static void v9x_phys_write(v9x_u32 address, v9x_u32 value)
{
    if ((address & 3ul) != 0ul || address < V9X_WINDOW_VRAM ||
        address - V9X_WINDOW_VRAM >= V9X_WINDOW_BYTES) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    v9x_vram[(address - V9X_WINDOW_VRAM) / 4ul] = value;
}

/* The walk: a directory of 64 MiB entries, then a table of 4 KiB pages. */
static v9x_u32 v9x_translate(v9x_u32 address)
{
    v9x_u32 at = v9x_directory + (address >> 26) * 8ul;
    v9x_u32 entry = v9x_phys_read(at + 4ul);

    if ((entry & 0xful) != 1ul || v9x_phys_read(at) != 0ul) {
        return V9X_MODEL_BAD;
    }
    entry = v9x_phys_read(((entry & ~0xful) << 8) +
                          ((address >> 12) & 0x3ffful) * 8ul);
    if ((entry & 0xful) != 1ul) {
        return V9X_MODEL_BAD;
    }
    return ((entry & ~0xful) << 8) | (address & 0xffful);
}

static v9x_u32 v9x_virtual_read(v9x_u32 address)
{
    v9x_u32 at = v9x_translate(address);

    if (at == V9X_MODEL_BAD) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return 0ul;
    }
    return v9x_phys_read(at);
}

static void v9x_virtual_write(v9x_u32 address, v9x_u32 value)
{
    v9x_u32 at = v9x_translate(address);

    if (at == V9X_MODEL_BAD) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    v9x_phys_write(at, value);
}

static v9x_u32 v9x_byte_read(v9x_u32 address)
{
    return (v9x_virtual_read(address & ~3ul) >> ((address & 3ul) * 8ul)) &
           0xfful;
}

static void v9x_byte_write(v9x_u32 address, v9x_u32 value)
{
    v9x_u32 shift = (address & 3ul) * 8ul;
    v9x_u32 word = v9x_virtual_read(address & ~3ul);

    word = (word & ~(0xfful << shift)) | ((value & 0xfful) << shift);
    v9x_virtual_write(address & ~3ul, word);
}

static v9x_u32 v9x_method_value(v9x_u32 method)
{
    return v9x_methods[method / 4ul];
}

/* com.fuc's cmd_exec, for linear surfaces. */
static void v9x_exec(v9x_u32 exec)
{
    v9x_u32 source = v9x_method_value(0x310ul);
    v9x_u32 dest = v9x_method_value(0x318ul);
    v9x_u32 count = v9x_method_value(0x324ul);
    v9x_u32 size = 1ul;
    v9x_u32 value;
    v9x_u32 x;
    v9x_u32 y;

    if ((exec & 0x110ul) != 0x110ul || (exec & ~0x3111ul) != 0ul ||
        v9x_method_value(0x30cul) != 0ul ||
        v9x_method_value(0x314ul) != 0ul) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    if ((exec & 1ul) != 0ul) {
        /* One component, constant 0. */
        if ((v9x_method_value(0x32cul) & 0x0330000ful) != 4ul) {
            v9x_intr_1 |= V9X_MODEL_ERROR;
            return;
        }
        size = ((v9x_method_value(0x32cul) >> 16) & 3ul) + 1ul;
    }
    count *= size;
    for (y = 0ul; y < v9x_method_value(0x328ul) && v9x_intr_1 == 0ul; ++y) {
        for (x = 0ul; x < count; ++x) {
            if ((exec & 1ul) != 0ul) {
                value = v9x_method_value(0x330ul) >> ((x % size) * 8ul);
                if (v9x_wrong == V9X_MODEL_COLOUR && x == 0ul && y == 0ul) {
                    value ^= 1ul;
                }
            } else {
                value = v9x_byte_read(source + x);
            }
            v9x_byte_write(dest + x, value);
        }
        if (v9x_wrong == V9X_MODEL_STRAY && (exec & 1ul) == 0ul &&
            y == 0ul) {
            v9x_byte_write(dest + count, ~v9x_byte_read(dest + count));
        }
        source += v9x_method_value(0x31cul);
        dest += v9x_method_value(0x320ul);
    }
    if ((exec & 0x3000ul) == 0x3000ul) {
        v9x_virtual_write(v9x_method_value(0x33cul),
                          v9x_method_value(0x340ul));
    }
}

/* The dispatch table in the microcode's own data, as loaded: the entry for
 * method / 4, or 0 for one it refuses. */
static int v9x_dispatch_ok(v9x_u32 method, v9x_u32 value)
{
    v9x_u32 at = 0x100ul / 4ul;
    v9x_u32 first;
    v9x_u32 count;

    method /= 4ul;
    while (at < V9X_MODEL_DATA_WORDS) {
        first = v9x_data[at] & 0xfffful;
        count = v9x_data[at] >> 16;
        ++at;
        if (method < first) {
            return 0;
        }
        if (method < first + count) {
            return (v9x_data[at + (method - first) * 2ul + 1ul] & value) ==
                   0ul;
        }
        at += count * 2ul;
    }
    return 0;
}

/* What FECS saves: made from a register the start-up has to have set, so a
 * state saved too early differs. */
static v9x_u32 v9x_state_word(v9x_u32 index)
{
    return (index * 0x01000193ul) ^ V9X_GR_AT(0x40800cul);
}

/* The engine takes a channel: its state has to be the saved one with the
 * list of buffers at its head, naming what the registers already hold. */
static int v9x_gr_load(v9x_u32 instance)
{
    v9x_u32 context = v9x_phys_read(instance + V9X_GF108_INST_CONTEXT);
    v9x_u32 pairs;
    v9x_u32 list;
    v9x_u32 at;
    v9x_u32 index;

    if ((context & 0xffful) != 4ul ||
        (V9X_GR_AT(0x409800ul) & 0x80000000ul) == 0ul) {
        return 0;
    }
    context &= ~0xffful;
    for (index = 2ul; index < V9X_MODEL_CONTEXT / 4ul; ++index) {
        if (v9x_virtual_read(context + index * 4ul) !=
            v9x_state_word(index)) {
            return 0;
        }
    }
    pairs = v9x_virtual_read(context);
    list = v9x_virtual_read(context + 4ul) << 8;
    if (pairs == 0ul || pairs > V9X_GF108_BUFFER_PAIRS) {
        return 0;
    }
    for (index = 0ul; index < pairs; ++index) {
        at = v9x_virtual_read(list + index * 8ul);
        if (at < V9X_MODEL_GR || at - V9X_MODEL_GR >= V9X_MODEL_GR_BYTES ||
            v9x_virtual_read(list + index * 8ul + 4ul) != V9X_GR_AT(at)) {
            return 0;
        }
    }
    return v9x_intr_1 == 0ul;
}

/* Bytes a pixel of the 2D class's formats used here, or 0. */
static v9x_u32 v9x_2d_size(v9x_u32 format)
{
    return format == 0xf3ul ? 1ul : format == 0xe8ul ? 2ul :
           format == 0xcful || format == 0xe6ul ? 4ul : 0ul;
}

static v9x_u32 v9x_2d(v9x_u32 method)
{
    return v9x_gr_methods[method / 4ul];
}

/* A rectangle of the destination, solid or from the source. Overlapping
 * copies come out right, as the class promises with 0888h set. */
static void v9x_2d_write(v9x_u32 address, v9x_u32 value, v9x_u32 byte)
{
    /* X8R8G8B8 loses its top byte, as on the card. */
    if (v9x_2d(0x200ul) == 0xe6ul && (byte & 3ul) == 3ul) {
        value = 0ul;
    }
    v9x_byte_write(address, value);
}

static void v9x_2d_draw(int copy)
{
    BYTE *held = v9x_gr_held;
    v9x_u32 size = v9x_2d_size(v9x_2d(0x200ul));
    v9x_u32 x = v9x_2d(copy ? 0x8b0ul : 0x600ul);
    v9x_u32 y = v9x_2d(copy ? 0x8b4ul : 0x604ul);
    v9x_u32 width = copy ? v9x_2d(0x8b8ul) : v9x_2d(0x608ul) - x;
    v9x_u32 height = copy ? v9x_2d(0x8bcul) : v9x_2d(0x60cul) - y;
    v9x_u32 dest = v9x_2d(0x224ul) + y * v9x_2d(0x214ul) + x * size;
    v9x_u32 source = v9x_2d(0x254ul) +
                     v9x_2d(0x8dcul) * v9x_2d(0x244ul) +
                     v9x_2d(0x8d4ul) * size;
    v9x_u32 pass;
    v9x_u32 row;
    v9x_u32 at;
    v9x_u32 value;

    width *= size;
    if (size == 0ul || v9x_2d(0x204ul) != 1ul || v9x_2d(0x20cul) != 1ul ||
        v9x_2d(0x220ul) != 0ul || v9x_2d(0x2acul) != 3ul ||
        v9x_2d(0x290ul) != 0ul || v9x_2d(0x29cul) != 0ul ||
        width * height > V9X_MODEL_HELD_BYTES ||
        (x * size + width) > v9x_2d(0x218ul) * size ||
        y + height > v9x_2d(0x21cul) ||
        (copy && (v9x_2d(0x230ul) != v9x_2d(0x200ul) ||
                  v9x_2d(0x234ul) != 1ul || v9x_2d(0x250ul) != 0ul ||
                  v9x_2d(0x888ul) != 1ul || v9x_2d(0x8c4ul) != 1ul ||
                  v9x_2d(0x8ccul) != 1ul || v9x_2d(0x8c0ul) != 0ul ||
                  v9x_2d(0x8c8ul) != 0ul)) ||
        (!copy && (v9x_2d(0x580ul) != 4ul ||
                   v9x_2d(0x584ul) != v9x_2d(0x200ul)))) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    /* What the card refuses, as it did on M-WR8B90: it draws nothing, says so
     * and takes no more methods until told to. The model goes on. */
    if ((v9x_2d(0x224ul) & 127ul) != 0ul ||
        (v9x_2d(0x214ul) & 127ul) != 0ul ||
        x * size + width > v9x_2d(0x214ul) ||
        (copy && ((v9x_2d(0x254ul) & 63ul) != 0ul ||
                  (v9x_2d(0x244ul) & 31ul) != 0ul))) {
        V9X_GR_AT(0x400100ul) |= 0x00100000ul;
        V9X_GR_AT(0x400500ul) = 0ul;
        return;
    }
    for (pass = 0ul; pass < 2ul; ++pass) {
        for (row = 0ul; row < height; ++row) {
            for (at = 0ul; at < width && v9x_intr_1 == 0ul; ++at) {
                if (!copy) {
                    if (pass != 0ul) {
                        break;
                    }
                    value = v9x_2d(0x588ul) >> ((at % size) * 8ul);
                    if (v9x_wrong == V9X_MODEL_COLOUR && at == 0ul &&
                        row == 0ul) {
                        value ^= 1ul;
                    }
                    v9x_2d_write(dest + row * v9x_2d(0x214ul) + at, value,
                                 at);
                } else if (pass == 0ul) {
                    held[row * width + at] = (BYTE)v9x_byte_read(
                        source + row * v9x_2d(0x244ul) + at);
                } else {
                    v9x_2d_write(dest + row * v9x_2d(0x214ul) + at,
                                 held[row * width + at], at);
                }
            }
        }
    }
    if (copy && v9x_wrong == V9X_MODEL_STRAY) {
        v9x_byte_write(dest + width, ~v9x_byte_read(dest + width));
    }
}

static void v9x_method(v9x_u32 subchannel, v9x_u32 method, v9x_u32 value)
{
    static v9x_u32 semaphore[3];

    if (subchannel == V9X_GF108_SUBC_2D && v9x_gr_loaded != 0ul) {
        if (method == 0ul) {
            v9x_gr_bound = value;
        } else if (method >= 0x100ul && method < 0x900ul &&
                   v9x_gr_bound == V9X_GF108_2D_OBJECT) {
            v9x_gr_methods[method / 4ul] = value;
            if (method == 0x60cul || method == 0x8dcul) {
                v9x_2d_draw(method == 0x8dcul);
            }
        } else {
            v9x_intr_1 |= V9X_MODEL_ERROR;
        }
        return;
    }
    if (method == 0ul) {
        v9x_bound = subchannel == V9X_GF108_SUBC_COPY ? value : 0ul;
    } else if (method >= 0x10ul && method <= 0x18ul) {
        semaphore[(method - 0x10ul) / 4ul] = value;
    } else if (method == 0x1cul) {
        if ((value & 0xful) == 2ul && semaphore[0] == 0ul) {
            v9x_virtual_write(semaphore[1], semaphore[2]);
        } else {
            v9x_intr_1 |= V9X_MODEL_ERROR;
        }
    } else if (method >= 0x100ul && method < 0x800ul &&
               subchannel == V9X_GF108_SUBC_COPY && v9x_running != 0ul &&
               v9x_access == 3ul && v9x_bound == V9X_GF108_COPY_OBJECT &&
               v9x_dispatch_ok(method, value)) {
        v9x_methods[method / 4ul] = value;
        if (method == 0x300ul) {
            v9x_exec(value);
        }
    } else {
        v9x_intr_1 |= V9X_MODEL_ERROR;
    }
}

static void v9x_segment(v9x_u32 address, v9x_u32 words)
{
    v9x_u32 header;
    v9x_u32 count;
    v9x_u32 index;

    while (words != 0ul && v9x_intr_1 == 0ul) {
        header = v9x_virtual_read(address);
        address += 4ul;
        --words;
        count = (header >> 16) & 0x1ffful;
        if ((header >> 29) != 1ul || count > words) {
            v9x_intr_1 |= V9X_MODEL_ERROR;
            return;
        }
        for (index = 0ul; index < count; ++index) {
            v9x_method((header >> 13) & 7ul,
                       ((header & 0xffful) + index) * 4ul,
                       v9x_virtual_read(address));
            address += 4ul;
        }
        words -= count;
    }
}

/* GP_PUT written: everything from the runlist down, read afresh. */
static void v9x_schedule(void)
{
    v9x_u32 runlist = v9x_rl_address << 12;
    v9x_u32 instance;
    v9x_u32 userd;
    v9x_u32 ring;
    v9x_u32 entries;
    v9x_u32 low;
    v9x_u32 high;

    if (v9x_wrong == V9X_MODEL_DOORBELL || v9x_rl_count != 1ul ||
        (v9x_channel_control & 0xfffful) != 1ul ||
        (v9x_channel_inst & 0xc0000000ul) != 0xc0000000ul ||
        v9x_fifo_control != 1ul || v9x_units == 0ul ||
        v9x_fifo_units != v9x_units ||
        v9x_userd_base != (0x10000000ul |
                           ((V9X_WINDOW_VRAM + V9X_REGION_AT +
                             V9X_GF108_USERD) >> 12))) {
        return;
    }
    instance = (v9x_channel_inst & 0x0ffffffful) << 12;
    userd = v9x_phys_read(instance + 0x08ul);
    if (v9x_phys_read(runlist) != V9X_CHANNEL ||
        v9x_phys_read(runlist + 4ul) != 4ul ||
        userd != V9X_WINDOW_VRAM + V9X_USERD_AT ||
        v9x_phys_read(instance + 0x10ul) != 0xfaceul ||
        (v9x_phys_read(instance + 0x230ul) & 0xfful) != 4ul) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    v9x_directory = v9x_phys_read(instance + 0x200ul) & ~0xffful;
    /* Entries not flushed for this directory are not to be trusted. */
    if (v9x_flushed != v9x_directory ||
        v9x_translate(v9x_phys_read(instance + 0x230ul) & ~0xfful) ==
        V9X_MODEL_BAD) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    /* A channel with a graphics state goes to that engine first. */
    if (v9x_phys_read(instance + V9X_GF108_INST_CONTEXT) != 0ul &&
        v9x_gr_loaded == 0ul) {
        if (v9x_gr == 0 || (v9x_enable & V9X_GF108_PMC_GRAPH) == 0ul ||
            !v9x_gr_load(instance)) {
            v9x_intr_1 |= V9X_MODEL_ERROR;
            return;
        }
        v9x_gr_loaded = 1ul;
    }
    ring = v9x_phys_read(instance + 0x48ul);
    entries = 1ul << (v9x_phys_read(instance + 0x4cul) >> 16);
    while (v9x_gp_get != v9x_phys_read(userd + V9X_GF108_USERD_GP_PUT) &&
           v9x_intr_1 == 0ul) {
        low = v9x_virtual_read(ring + v9x_gp_get * 8ul);
        high = v9x_virtual_read(ring + v9x_gp_get * 8ul + 4ul);
        v9x_segment(low & ~3ul, (high >> 10) & 0x1ffffful);
        v9x_gp_get = (v9x_gp_get + 1ul) % entries;
        v9x_phys_write(userd + V9X_GF108_USERD_GP_GET, v9x_gp_get);
    }
}

static v9x_u32 v9x_pramin_at(v9x_u32 offset)
{
    offset = (v9x_pramin << 16) + (offset - V9X_PRAMIN) - V9X_WINDOW_VRAM;
    return offset < V9X_WINDOW_BYTES ? offset / 4ul : V9X_MODEL_BAD;
}

static struct v9x_model_falcon *v9x_falcon_at(v9x_u32 offset)
{
    if (offset >= 0x409180ul && offset < 0x4091c8ul) {
        return &v9x_gr_falcon[0];
    }
    if (offset >= 0x41a180ul && offset < 0x41a1c8ul) {
        return &v9x_gr_falcon[1];
    }
    return 0;
}

static v9x_u32 v9x_gr_read(v9x_u32 offset)
{
    struct v9x_model_falcon *falcon = v9x_falcon_at(offset);
    v9x_u32 at;

    if (v9x_gr == 0 || (v9x_enable & V9X_GF108_PMC_GRAPH) == 0ul) {
        return 0xbadf1000ul;
    }
    if (falcon != 0 && (offset & 0xffful) == 0x184ul) {
        at = (falcon->code_at & 0xfffful) / 4ul;
        falcon->code_at += 4ul;
        return at < V9X_MODEL_CODE_WORDS ? falcon->code[at] : 0ul;
    }
    if (falcon != 0 && (offset & 0xffful) == 0x1c4ul) {
        at = (falcon->data_at & 0xfffful) / 4ul;
        falcon->data_at += 4ul;
        return at < V9X_MODEL_DATA_WORDS ? falcon->data[at] : 0ul;
    }
    if (offset == 0x409604ul) {
        return 0x00010001ul;
    }
    if (offset == 0x502608ul) {
        return 0x00040002ul;
    }
    if (offset == 0x404170ul) {
        return V9X_GR_AT(offset) & ~0x10ul;
    }
    return V9X_GR_AT(offset);
}

/* FECS and GPCCS run only as nouveau's code, whole, with the lists of what
 * to save behind their data. */
static void v9x_gr_start(void)
{
    v9x_u32 index;

    for (index = 0ul; index < V9X_GF108_FECS_CODE_WORDS; ++index) {
        if (v9x_gr_falcon[0].code[index] != v9x_gf108_fecs_code[index]) {
            return;
        }
    }
    for (index = 0ul; index < V9X_GF108_GPCCS_CODE_WORDS; ++index) {
        if (v9x_gr_falcon[1].code[index] != v9x_gf108_gpccs_code[index]) {
            return;
        }
    }
    if (v9x_gr_falcon[0].data[1] <= v9x_gr_falcon[0].data[0] ||
        v9x_gr_falcon[1].data[1] <= v9x_gr_falcon[1].data[0] ||
        v9x_gr_falcon[1].data[2] <= v9x_gr_falcon[1].data[1] ||
        (v9x_enable & V9X_GF108_PMC_FFB) == 0ul ||
        v9x_wrong == V9X_MODEL_FECS) {
        return;
    }
    V9X_GR_AT(0x409800ul) |= 0x80000000ul;
    V9X_GR_AT(0x409804ul) = V9X_MODEL_CONTEXT;
}

/* The two commands the start-up gives FECS. */
static void v9x_gr_set_channel(void)
{
    v9x_u32 instance = (V9X_GR_AT(0x409500ul) & 0x0ffffffful) << 12;

    v9x_directory = v9x_phys_read(instance + 0x200ul) & ~0xffful;
    if (v9x_flushed != v9x_directory ||
        (v9x_phys_read(instance + V9X_GF108_INST_CONTEXT) & 0xffful) !=
        4ul || v9x_intr_1 != 0ul) {
        return;
    }
    V9X_GR_AT(0x409b00ul) = V9X_GR_AT(0x409500ul);
    V9X_GR_AT(0x409b04ul) = V9X_GR_AT(0x409500ul);
    V9X_GR_AT(0x409800ul) |= 0x80000000ul;
}

static void v9x_gr_save(void)
{
    v9x_u32 instance = (V9X_GR_AT(0x409b00ul) & 0x0ffffffful) << 12;
    v9x_u32 context = v9x_phys_read(instance + V9X_GF108_INST_CONTEXT) &
                      ~0xffful;
    v9x_u32 index;

    if ((V9X_GR_AT(0x409b04ul) & 0x80000000ul) != 0ul) {
        return;
    }
    for (index = 0ul; index < V9X_MODEL_CONTEXT / 4ul; ++index) {
        v9x_virtual_write(context + index * 4ul, v9x_state_word(index));
    }
    if (v9x_wrong == V9X_MODEL_STATE) {
        v9x_virtual_write(context + 0x100ul, 0ul);
    }
    V9X_GR_AT(0x409b00ul) &= 0x7ffffffful;
}

static void v9x_gr_write(v9x_u32 offset, v9x_u32 value)
{
    struct v9x_model_falcon *falcon = v9x_falcon_at(offset);
    v9x_u32 at;

    if (v9x_gr == 0 || (v9x_enable & V9X_GF108_PMC_GRAPH) == 0ul) {
        return;
    }
    if (falcon != 0) {
        switch (offset & 0xffful) {
        case 0x180ul:
            falcon->code_at = value;
            return;
        case 0x184ul:
            at = (falcon->code_at & 0xfffful) / 4ul;
            falcon->code_at += 4ul;
            if (at < V9X_MODEL_CODE_WORDS) {
                falcon->code[at] = value;
            }
            return;
        case 0x1c0ul:
            falcon->data_at = value;
            return;
        case 0x1c4ul:
            at = (falcon->data_at & 0xfffful) / 4ul;
            falcon->data_at += 4ul;
            if (at < V9X_MODEL_DATA_WORDS) {
                falcon->data[at] = value;
            }
            return;
        default:
            break;
        }
    }
    if (offset == 0x409840ul) {
        V9X_GR_AT(0x409800ul) &= ~value;
        return;
    }
    /* Errors are cleared by writing them. */
    if (offset == 0x400100ul || offset == 0x400108ul) {
        V9X_GR_AT(offset) &= ~value;
        return;
    }
    V9X_GR_AT(offset) = value;
    if (offset == 0x409100ul && value == 2ul) {
        v9x_gr_start();
    } else if (offset == 0x409504ul && value == 1ul) {
        v9x_gr_set_channel();
    } else if (offset == 0x409000ul && value == 0x100ul) {
        v9x_gr_save();
    }
}

static v9x_u32 v9x_mmio_read(v9x_u32 offset)
{
    v9x_u32 at;

    if (offset >= V9X_PRAMIN && offset < V9X_PRAMIN + V9X_PRAMIN_BYTES) {
        at = v9x_pramin_at(offset);
        return at == V9X_MODEL_BAD ? 0ul : v9x_vram[at];
    }
    if (offset >= V9X_MODEL_GR &&
        offset < V9X_MODEL_GR + V9X_MODEL_GR_BYTES) {
        return v9x_gr_read(offset);
    }
    if (offset >= V9X_CE && offset < V9X_CE + 0x1000ul &&
        (v9x_enable & V9X_GF108_PMC_COPY0) == 0ul) {
        return 0xbadf1000ul;
    }
    switch (offset) {
    case 0ul:
        return 0x0c1000a1ul;
    case V9X_GF108_PMC_ENABLE:
        return v9x_enable;
    case V9X_GF108_PBDMA_ENABLE:
        return v9x_units;
    case V9X_PRAMIN_WINDOW:
        return v9x_pramin;
    case V9X_GF108_RL_ADDRESS:
        return v9x_rl_address;
    case V9X_GF108_FIFO_CONTROL:
        return v9x_fifo_control;
    case V9X_GF108_CHAN_INST(V9X_CHANNEL):
        return v9x_channel_inst;
    case V9X_GF108_CHAN_CONTROL(V9X_CHANNEL):
        return v9x_channel_control;
    case V9X_PBDMA(0ul) + V9X_PBDMA_INTR:
        return v9x_intr_1;
    case V9X_GF108_MMU_CONTROL:
        return 0x00208001ul;
    case V9X_CE_SIZES:
        return (V9X_MODEL_CODE_WORDS * 4ul >> 8) |
               (V9X_MODEL_DATA_WORDS * 4ul << 1);
    case V9X_CE_VERSION:
        return 3ul;
    case 0x022430ul:
        return 1ul;
    case 0x022434ul:
        return 2ul;
    case V9X_CE_INTR_ROUTE:
        return v9x_running != 0ul ? V9X_CE_ROUTE_RUNNING : 0ul;
    case V9X_CE_ACCESS:
        return v9x_access;
    case V9X_CE_CODE_PORT:
        at = (v9x_code_at & 0xfffful) / 4ul;
        if ((v9x_code_at & V9X_CE_STEP_READ) != 0ul) {
            v9x_code_at += 4ul;
        }
        return at < V9X_MODEL_CODE_WORDS ? v9x_code[at] : 0ul;
    case V9X_CE_DATA_PORT:
        at = (v9x_data_at & 0xfffful) / 4ul;
        if ((v9x_data_at & V9X_CE_STEP_READ) != 0ul) {
            v9x_data_at += 4ul;
        }
        return at < V9X_MODEL_DATA_WORDS ? v9x_data[at] : 0ul;
    default:
        return 0ul;
    }
}

/* Code runs only if it is nouveau's, whole and under the right tags. */
static void v9x_start(void)
{
    v9x_u32 index;

    v9x_running = 0ul;
    for (index = 0ul; index < V9X_GF108_CE_CODE_WORDS; ++index) {
        if (v9x_code[index] != v9x_gf108_ce_code[index] ||
            v9x_tags[index / 64ul] != index / 64ul) {
            return;
        }
    }
    v9x_running = 1ul;
}

static void v9x_enable_write(v9x_u32 bits, v9x_u32 value)
{
    v9x_u32 at;

    if (v9x_wrong == V9X_MODEL_WRITES) {
        return;
    }
    v9x_enable = (v9x_enable & ~bits) | (value & bits);
    if ((v9x_enable & V9X_GF108_PMC_COPY0) == 0ul) {
        v9x_running = 0ul;
        v9x_access = 0ul;
        v9x_bound = 0ul;
    }
    if ((v9x_enable & V9X_GF108_PMC_GRAPH) == 0ul && v9x_gr != 0) {
        for (at = 0ul; at < V9X_MODEL_GR_BYTES / 4ul; ++at) {
            v9x_gr[at] = 0ul;
        }
        v9x_gr_loaded = 0ul;
        v9x_gr_bound = 0ul;
    }
    if ((v9x_enable & V9X_GF108_PMC_FIFO) == 0ul) {
        v9x_units = 0ul;
        v9x_fifo_units = 0ul;
        v9x_fifo_control = 0ul;
        v9x_userd_base = 0ul;
        v9x_rl_count = 0ul;
        v9x_rl_address = 0ul;
        v9x_channel_inst = 0x40000000ul;
        v9x_gp_get = 0ul;
    }
}

static void v9x_mmio_write(v9x_u32 offset, v9x_u32 value)
{
    v9x_u32 at;

    if (v9x_wrong == V9X_MODEL_WRITES) {
        return;
    }
    if (offset >= V9X_PRAMIN && offset < V9X_PRAMIN + V9X_PRAMIN_BYTES) {
        at = v9x_pramin_at(offset);
        if (at != V9X_MODEL_BAD) {
            v9x_vram[at] = value;
        }
        return;
    }
    if (offset >= V9X_MODEL_GR &&
        offset < V9X_MODEL_GR + V9X_MODEL_GR_BYTES) {
        v9x_gr_write(offset, value);
        return;
    }
    switch (offset) {
    case V9X_PRAMIN_WINDOW:
        v9x_pramin = value;
        break;
    case V9X_GF108_PBDMA_ENABLE:
        v9x_units = value & 1ul;
        break;
    case V9X_GF108_FIFO_PBDMAS:
        v9x_fifo_units = value;
        break;
    case V9X_GF108_FIFO_CONTROL:
        v9x_fifo_control = value;
        break;
    case V9X_GF108_USERD_BASE:
        v9x_userd_base = value;
        break;
    case V9X_GF108_RL_ADDRESS:
        v9x_rl_address = value;
        break;
    case V9X_GF108_RL_COUNT:
        v9x_rl_count = value & 0xffffful;
        break;
    case V9X_GF108_CHAN_INST(V9X_CHANNEL):
        v9x_channel_inst = value;
        v9x_gp_get = 0ul;
        break;
    case V9X_GF108_CHAN_CONTROL(V9X_CHANNEL):
        v9x_channel_control = value;
        break;
    case V9X_PBDMA(0ul) + V9X_PBDMA_INTR:
        v9x_intr_1 &= ~value;
        break;
    case V9X_GF108_MMU_FLUSH_PDB:
        v9x_flush_pdb = value;
        break;
    case V9X_GF108_MMU_FLUSH_GO:
        /* One directory at a time: a flush of BAR1's leaves the
         * channel's as it was. */
        if (value == V9X_GF108_MMU_FLUSH_ALL) {
            v9x_flushed = v9x_flush_pdb << 8;
        }
        break;
    case V9X_CE_CODE_AT:
        v9x_code_at = value;
        break;
    case V9X_CE_CODE_TAG:
        v9x_tags[((v9x_code_at & 0xfffful) / 256ul) %
                 (V9X_MODEL_CODE_WORDS / 64ul)] = value;
        break;
    case V9X_CE_CODE_PORT:
        at = (v9x_code_at & 0xfffful) / 4ul;
        if (at < V9X_MODEL_CODE_WORDS) {
            v9x_code[at] = value;
        }
        if ((v9x_code_at & V9X_CE_STEP_WRITE) != 0ul) {
            v9x_code_at += 4ul;
        }
        break;
    case V9X_CE_DATA_AT:
        v9x_data_at = value;
        break;
    case V9X_CE_DATA_PORT:
        at = (v9x_data_at & 0xfffful) / 4ul;
        if (at < V9X_MODEL_DATA_WORDS) {
            v9x_data[at] = value;
        }
        if ((v9x_data_at & V9X_CE_STEP_WRITE) != 0ul) {
            v9x_data_at += 4ul;
        }
        break;
    case V9X_CE_START:
        if (value == 2ul) {
            v9x_start();
        }
        break;
    case V9X_CE_ACCESS:
        v9x_access = value;
        break;
    default:
        break;
    }
}

/* The graphics engine's part of the model; 0 without the memory for it. */
static int v9x_model_graphics(void)
{
    v9x_gr = (v9x_u32 *)VirtualAlloc(0, V9X_MODEL_GR_BYTES, MEM_COMMIT,
                                     PAGE_READWRITE);
    v9x_gr_falcon = (struct v9x_model_falcon *)VirtualAlloc(
        0, 2ul * sizeof(struct v9x_model_falcon), MEM_COMMIT,
        PAGE_READWRITE);
    v9x_gr_held = (BYTE *)VirtualAlloc(0, V9X_MODEL_HELD_BYTES, MEM_COMMIT,
                                       PAGE_READWRITE);
    return v9x_gr != 0 && v9x_gr_falcon != 0 && v9x_gr_held != 0;
}

static v9x_u32 v9x_span_ok(v9x_u32 offset, v9x_u32 words)
{
    return (offset & 3ul) == 0ul && words != 0ul &&
           words <= V9X_MODEL_WORDS && offset < V9X_WINDOW_BYTES &&
           offset + words * 4ul <= V9X_WINDOW_BYTES;
}

/* One op; returns 0 if the VxD would refuse it. */
static int v9x_model_op(const struct v9x_gfch_request *request,
                        struct v9x_gfch_result *result, v9x_u32 at)
{
    const v9x_u32 *op = request->ops[at];
    v9x_u32 value = 0ul;
    v9x_u32 index;

    switch (op[0]) {
    case V9X_OP_MMIO_READ:
        value = v9x_mmio_read(op[1]);
        break;
    case V9X_OP_MMIO_WRITE:
        v9x_mmio_write(op[1], op[2]);
        break;
    case V9X_OP_VRAM_DATA:
        if (!v9x_span_ok(op[1], op[3]) ||
            op[2] >= request->data_count ||
            op[3] > request->data_count - op[2]) {
            return 0;
        }
        for (index = 0ul; index < op[3]; ++index) {
            v9x_vram[op[1] / 4ul + index] = request->data[op[2] + index];
        }
        break;
    case V9X_OP_VRAM_READ:
        if (!v9x_span_ok(op[1], 1ul)) {
            return 0;
        }
        value = v9x_vram[op[1] / 4ul];
        break;
    case V9X_OP_VRAM_FILL:
        if (!v9x_span_ok(op[1], op[2])) {
            return 0;
        }
        for (index = 0ul; index < op[2]; ++index) {
            v9x_vram[op[1] / 4ul + index] = op[3];
        }
        if (op[1] == V9X_USERD_AT + V9X_GF108_USERD_GP_PUT) {
            v9x_schedule();
        }
        break;
    case V9X_OP_VRAM_BLOCK:
        if (!v9x_span_ok(op[1], op[2]) ||
            result->block_used + op[2] > V9X_GFCH_BLOCK) {
            return 0;
        }
        value = result->block_used;
        for (index = 0ul; index < op[2]; ++index) {
            result->block[value + index] = v9x_vram[op[1] / 4ul + index];
        }
        result->block_used += op[2];
        break;
    case V9X_OP_WAIT_MMIO:
        if ((v9x_mmio_read(op[1]) & op[2]) != op[3]) {
            value = V9X_OP_TIMEOUT;
        }
        break;
    case V9X_OP_WAIT_VRAM:
        if (!v9x_span_ok(op[1], 1ul)) {
            return 0;
        }
        if (v9x_vram[op[1] / 4ul] != op[2]) {
            value = V9X_OP_TIMEOUT;
        }
        break;
    case V9X_OP_DELAY:
        break;
    case V9X_OP_ENABLE:
        if (op[1] == 0ul ||
            (op[1] & ~V9X_ENABLE_BITS & 0xe011213dul) != 0ul) {
            return 0;
        }
        v9x_enable_write(op[1], op[2]);
        value = v9x_enable;
        break;
    case V9X_OP_BAR1_TABLE:
        v9x_bar_table = op[1] == 0ul ? 0ul : V9X_GF108_BAR1_TABLE_ON |
                        ((V9X_WINDOW_VRAM + op[2]) >> 12);
        value = v9x_bar_table;
        break;
    case V9X_OP_STREAM_WRITE:
        if ((op[1] != V9X_CE_CODE_PORT && op[1] != V9X_CE_DATA_PORT) ||
            op[3] == 0ul || op[2] >= request->data_count ||
            op[3] > request->data_count - op[2]) {
            return 0;
        }
        for (index = 0ul; index < op[3]; ++index) {
            v9x_mmio_write(op[1], request->data[op[2] + index]);
        }
        break;
    case V9X_OP_STREAM_READ:
        if ((op[1] != V9X_CE_CODE_PORT && op[1] != V9X_CE_DATA_PORT) ||
            op[2] == 0ul || result->block_used + op[2] > V9X_GFCH_BLOCK) {
            return 0;
        }
        value = result->block_used;
        for (index = 0ul; index < op[2]; ++index) {
            result->block[value + index] = v9x_mmio_read(op[1]);
        }
        result->block_used += op[2];
        break;
    default:
        return 0;
    }
    if (value == V9X_OP_TIMEOUT &&
        (op[0] == V9X_OP_WAIT_MMIO || op[0] == V9X_OP_WAIT_VRAM)) {
        result->status |= V9X_ST_TIMEOUT;
    }
    result->results[at] = value;
    return 1;
}

void v9x_gfch_model_run(const struct v9x_gfch_request *request,
                        struct v9x_gfch_result *result, v9x_u32 wrong)
{
    v9x_u32 at;

    v9x_wrong = wrong;
    if (v9x_vram == 0) {
        v9x_vram = (v9x_u32 *)VirtualAlloc(0, V9X_WINDOW_BYTES, MEM_COMMIT,
                                           PAGE_READWRITE);
        if (v9x_vram == 0 || !v9x_model_graphics()) {
            result->status = V9X_ST_REFUSED;
            return;
        }
    }
    result->magic = V9X_GFCH_MAGIC;
    result->status = V9X_ST_FOUND | V9X_ST_MAPPED | V9X_ST_IDENTITY;
    result->id = 0x0f0010deul;
    result->boot0 = 0x0c1000a1ul;
    result->block_used = 0ul;
    for (at = 0ul; at < request->count; ++at) {
        if (!v9x_model_op(request, result, at)) {
            result->status |= V9X_ST_REFUSED;
            result->refused_at = at;
            return;
        }
        result->done = at + 1ul;
        if ((result->status & V9X_ST_TIMEOUT) != 0ul) {
            break;
        }
    }
    result->status |= V9X_ST_COMPLETE;
}
