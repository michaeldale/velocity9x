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

/* Allocated for a self-test only: in the program file it would be 4 MiB of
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

static void v9x_method(v9x_u32 subchannel, v9x_u32 method, v9x_u32 value)
{
    static v9x_u32 semaphore[3];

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

/* BAR1's table as M-WR8B90 needs it before the host sees GP_PUT: on, and
 * sending the USERD page to itself. */
static int v9x_bar_ok(void)
{
    v9x_u32 instance = (v9x_bar_table & 0x0ffffffful) << 12;
    v9x_u32 at = V9X_WINDOW_VRAM + V9X_USERD_AT;
    v9x_u32 kept = v9x_directory;
    v9x_u32 seen;

    if ((v9x_bar_table & V9X_GF108_BAR1_TABLE_ON) == 0ul) {
        return 0;
    }
    v9x_directory = v9x_phys_read(instance + 0x200ul);
    seen = v9x_translate(at);
    v9x_directory = kept;
    return seen == at && v9x_phys_read(instance + 0x208ul) >= at;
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

    if (v9x_wrong == V9X_MODEL_DOORBELL || !v9x_bar_ok() ||
        v9x_rl_count != 1ul ||
        (v9x_channel_control & 0xfffful) != 1ul ||
        (v9x_channel_inst & 0xc0000000ul) != 0xc0000000ul ||
        v9x_fifo_control != 1ul || v9x_units == 0ul ||
        v9x_fifo_units != v9x_units ||
        v9x_userd_base != (0x10000000ul |
                           ((V9X_WINDOW_VRAM + V9X_GF108_USERD) >> 12))) {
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

static v9x_u32 v9x_mmio_read(v9x_u32 offset)
{
    v9x_u32 at;

    if (offset >= V9X_PRAMIN && offset < V9X_PRAMIN + V9X_PRAMIN_BYTES) {
        at = v9x_pramin_at(offset);
        return at == V9X_MODEL_BAD ? 0ul : v9x_vram[at];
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
    if (v9x_wrong == V9X_MODEL_WRITES) {
        return;
    }
    v9x_enable = (v9x_enable & ~bits) | (value & bits);
    if ((v9x_enable & V9X_GF108_PMC_COPY0) == 0ul) {
        v9x_running = 0ul;
        v9x_access = 0ul;
        v9x_bound = 0ul;
    }
    if ((v9x_enable & V9X_GF108_PMC_FIFO) == 0ul) {
        v9x_units = 0ul;
        v9x_fifo_units = 0ul;
        v9x_fifo_control = 0ul;
        v9x_userd_base = 0ul;
        v9x_rl_count = 0ul;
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
        if (op[1] == 0ul || (op[1] & ~V9X_ENABLE_BITS) != 0ul) {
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
        if (v9x_vram == 0) {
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
