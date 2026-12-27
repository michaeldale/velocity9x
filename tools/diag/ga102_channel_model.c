/*
 * A model of the parts of a GA102 that V9XGACH.EXE uses, for /selftest: the
 * op list runs against plain memory, and a doorbell makes the model find
 * its work as the chip has to, from the runlist entry to the instance
 * block, the page directory, the ring and the method words. It proves the
 * probe's sequence, its structures and its comparisons agree with one
 * another. It proves nothing about the chip: the model reads nouveau and
 * NVIDIA's headers the same way the builder does.
 */
#include "ga102_channel_probe.h"

#define V9X_MODEL_WORDS      (V9X_WINDOW_BYTES / 4ul)
#define V9X_MODEL_BAD        0xfffffffful
/* Any set bit in a host unit's second interrupt register; which bit the
 * chip would set is not modelled. */
#define V9X_MODEL_ERROR      0x80000000ul

static v9x_u32 v9x_vram[V9X_MODEL_WORDS];
static v9x_u32 v9x_pramin;
static v9x_u32 v9x_rl_address;
static v9x_u32 v9x_rl_count;
static v9x_u32 v9x_doorbell_enable = 0x000007fful;
static v9x_u32 v9x_channel_state;
static v9x_u32 v9x_flush_low;
static v9x_u32 v9x_flushed;
static v9x_u32 v9x_gp_get;
static v9x_u32 v9x_intr_1;
static v9x_u32 v9x_bound;
static v9x_u32 v9x_wrong;
static v9x_u32 v9x_directory;
/* The copy class's methods, by offset / 4. */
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

/* The page directory walk: three directories, then a 2 MiB page. */
static v9x_u32 v9x_translate(v9x_u32 address)
{
    v9x_u32 at = v9x_directory;
    v9x_u32 entry;
    v9x_u32 level;

    for (level = 0ul; level < 3ul; ++level) {
        if (level == 2ul) {
            at += (address >> 29) * 8ul;
        }
        entry = v9x_phys_read(at);
        if ((entry & 0xful) != 2ul || v9x_phys_read(at + 4ul) != 0ul) {
            return V9X_MODEL_BAD;
        }
        at = (entry & ~0xfful) << 4;
    }
    at += ((address >> 21) & 0xfful) * 16ul;
    entry = v9x_phys_read(at);
    if ((entry & 7ul) != 1ul || v9x_phys_read(at + 4ul) != 0ul ||
        v9x_phys_read(at + 8ul) != 0ul || v9x_phys_read(at + 12ul) != 0ul) {
        return V9X_MODEL_BAD;
    }
    return ((entry & ~0xfful) << 4) | (address & 0x1ffffful);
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

static void v9x_launch(v9x_u32 launch)
{
    v9x_u32 source = v9x_method_value(0x404ul);
    v9x_u32 dest = v9x_method_value(0x40cul);
    v9x_u32 bytes = v9x_method_value(0x418ul);
    v9x_u32 size = 1ul;
    v9x_u32 value;
    v9x_u32 x;
    v9x_u32 y;

    /* Pitch both ways, several lines, flushed: all this probe asks for. */
    if ((launch & 0x386ul) != 0x386ul || v9x_method_value(0x400ul) != 0ul ||
        v9x_method_value(0x408ul) != 0ul) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    if ((launch & 0x400ul) != 0ul) {
        if ((v9x_method_value(0x708ul) & 0x03300007ul) != 4ul) {
            v9x_intr_1 |= V9X_MODEL_ERROR;
            return;
        }
        size = ((v9x_method_value(0x708ul) >> 16) & 3ul) + 1ul;
        bytes *= size;
    }
    for (y = 0ul; y < v9x_method_value(0x41cul) && v9x_intr_1 == 0ul; ++y) {
        for (x = 0ul; x < bytes; ++x) {
            if ((launch & 0x400ul) != 0ul) {
                value = v9x_method_value(0x700ul) >> ((x % size) * 8ul);
                if (v9x_wrong == V9X_MODEL_COLOUR && x == 0ul && y == 0ul) {
                    value ^= 1ul;
                }
            } else {
                value = v9x_byte_read(source + x);
            }
            v9x_byte_write(dest + x, value);
        }
        if (v9x_wrong == V9X_MODEL_STRAY && (launch & 0x400ul) == 0ul &&
            y == 0ul) {
            v9x_byte_write(dest + bytes, ~v9x_byte_read(dest + bytes));
        }
        source += v9x_method_value(0x410ul);
        dest += v9x_method_value(0x414ul);
    }
    if ((launch & 0x18ul) == 0x08ul) {
        v9x_virtual_write(v9x_method_value(0x244ul),
                          v9x_method_value(0x248ul));
    }
}

static void v9x_method(v9x_u32 subchannel, v9x_u32 method, v9x_u32 value)
{
    static v9x_u32 semaphore[4];

    if (method == 0ul) {
        v9x_bound = subchannel == V9X_GA102_SUBC_COPY ? value : 0ul;
    } else if (method >= 0x5cul && method <= 0x68ul) {
        semaphore[(method - 0x5cul) / 4ul] = value;
    } else if (method == 0x6cul) {
        if ((value & 7ul) == 1ul && semaphore[1] == 0ul) {
            v9x_virtual_write(semaphore[0], semaphore[2]);
        } else {
            v9x_intr_1 |= V9X_MODEL_ERROR;
        }
    } else if (method >= 0x100ul && method < 0x800ul &&
               subchannel == V9X_GA102_SUBC_COPY &&
               v9x_bound == V9X_GA102_COPY_CLASS) {
        v9x_methods[method / 4ul] = value;
        if (method == 0x300ul) {
            v9x_launch(value);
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

/* A doorbell: everything from the runlist down, read afresh. */
static void v9x_schedule(v9x_u32 channel)
{
    v9x_u32 entry = v9x_rl_address + 16ul;
    v9x_u32 instance;
    v9x_u32 userd;
    v9x_u32 ring;
    v9x_u32 entries;
    v9x_u32 low;
    v9x_u32 high;

    if (v9x_wrong == V9X_MODEL_DOORBELL || v9x_rl_count != 2ul ||
        channel != V9X_CHANNEL || v9x_channel_state != 2ul ||
        (v9x_doorbell_enable & V9X_GA102_RL_DOORBELL_ON) == 0ul) {
        return;
    }
    if ((v9x_phys_read(v9x_rl_address) & 1ul) == 0ul ||
        v9x_phys_read(v9x_rl_address + 4ul) != 1ul) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    userd = v9x_phys_read(entry) & ~0x1fful;
    instance = v9x_phys_read(entry + 8ul) & ~0xffful;
    if ((v9x_phys_read(entry + 8ul) & 0xffful) != channel ||
        v9x_phys_read(instance + 0x10ul) != 0xfaceul ||
        v9x_phys_read(instance + 0xe8ul) != channel ||
        (v9x_phys_read(instance + 0xacul) & 0x20000ul) == 0ul ||
        v9x_phys_read(instance + 0x200ul) !=
        v9x_phys_read(instance + 0x2a0ul)) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    v9x_directory = v9x_phys_read(instance + 0x200ul) & ~0xffful;
    /* Entries not flushed for this directory are not to be trusted. */
    if (v9x_flushed != v9x_directory) {
        v9x_intr_1 |= V9X_MODEL_ERROR;
        return;
    }
    ring = v9x_phys_read(instance + 0x48ul);
    entries = 1ul << (v9x_phys_read(instance + 0x4cul) >> 16);
    while (v9x_gp_get != v9x_phys_read(userd + V9X_GA102_USERD_GP_PUT) &&
           v9x_intr_1 == 0ul) {
        low = v9x_virtual_read(ring + v9x_gp_get * 8ul);
        high = v9x_virtual_read(ring + v9x_gp_get * 8ul + 4ul);
        v9x_segment(low & ~3ul, (high >> 10) & 0x1ffffful);
        v9x_gp_get = (v9x_gp_get + 1ul) % entries;
        v9x_phys_write(userd + V9X_GA102_USERD_GP_GET, v9x_gp_get);
    }
}

static v9x_u32 v9x_mmio_read(v9x_u32 offset)
{
    if (offset >= V9X_PRAMIN && offset < V9X_PRAMIN + V9X_PRAMIN_BYTES) {
        offset = (v9x_pramin << 16) + (offset - V9X_PRAMIN);
        if (offset >= V9X_WINDOW_VRAM &&
            offset - V9X_WINDOW_VRAM < V9X_WINDOW_BYTES) {
            return v9x_vram[(offset - V9X_WINDOW_VRAM) / 4ul];
        }
        return 0ul;
    }
    switch (offset) {
    case 0ul:
        return 0xb72000a1ul;
    case V9X_PRAMIN_WINDOW:
        return v9x_pramin;
    case V9X_RUNLIST + V9X_GA102_RL_CHANNELS:
        return 0x00c2200bul;
    case V9X_RUNLIST + V9X_GA102_RL_PBDMA:
        return 0x80041002ul;
    case V9X_RUNLIST + V9X_GA102_RL_ADDR_LOW:
        return v9x_rl_address;
    case V9X_RUNLIST + V9X_GA102_RL_COUNT:
        return v9x_rl_count;
    case V9X_RUNLIST + V9X_GA102_RL_DOORBELL_EN:
        return v9x_doorbell_enable;
    case V9X_CHANNEL_ENTRY:
        return v9x_channel_state;
    case V9X_PBDMA_INTR_1:
        return v9x_intr_1;
    case V9X_GA102_FLUSH_PDB_LOW:
        return v9x_flush_low;
    case 0x104524ul:
        return 0xc0000007ul;
    default:
        return 0ul;
    }
}

static void v9x_mmio_write(v9x_u32 offset, v9x_u32 value)
{
    if (v9x_wrong == V9X_MODEL_WRITES) {
        return;
    }
    switch (offset) {
    case V9X_PRAMIN_WINDOW:
        v9x_pramin = value;
        break;
    case V9X_RUNLIST + V9X_GA102_RL_ADDR_LOW:
        v9x_rl_address = value;
        break;
    case V9X_RUNLIST + V9X_GA102_RL_COUNT:
        v9x_rl_count = value;
        break;
    case V9X_RUNLIST + V9X_GA102_RL_DOORBELL_EN:
        v9x_doorbell_enable = value;
        break;
    case V9X_CHANNEL_ENTRY:
        /* A stopped channel forgets its place: the next one reads GP_GET
         * from a new instance block. */
        v9x_channel_state = value == V9X_GA102_CHAN_UNBIND ? 0ul : value;
        if (value == V9X_GA102_CHAN_UNBIND) {
            v9x_gp_get = 0ul;
            v9x_bound = 0ul;
        }
        break;
    case V9X_PBDMA_INTR_1:
        v9x_intr_1 &= ~value;
        break;
    case V9X_GA102_FLUSH_PDB_LOW:
        v9x_flush_low = value;
        break;
    case V9X_GA102_FLUSH_TRIGGER:
        if ((value & V9X_GA102_FLUSH_GO) != 0ul) {
            v9x_flushed = v9x_flush_low << 8;
        }
        break;
    case V9X_RUNLIST + V9X_GA102_RL_DOORBELL:
        v9x_schedule(value);
        break;
    case V9X_USER_DOORBELL:
        v9x_schedule(value & 0xfffful);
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
static int v9x_model_op(const struct v9x_gach_request *request,
                        struct v9x_gach_result *result, v9x_u32 at)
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
        break;
    case V9X_OP_VRAM_BLOCK:
        if (!v9x_span_ok(op[1], op[2]) ||
            result->block_used + op[2] > V9X_GACH_BLOCK) {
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

void v9x_gach_model_run(const struct v9x_gach_request *request,
                        struct v9x_gach_result *result, v9x_u32 wrong)
{
    v9x_u32 at;

    v9x_wrong = wrong;
    result->magic = V9X_GACH_MAGIC;
    result->status = V9X_ST_FOUND | V9X_ST_MAPPED | V9X_ST_IDENTITY;
    result->id = 0x221610deul;
    result->boot0 = 0xb72000a1ul;
    result->block_used = 0ul;
    for (at = 0ul; at < request->count; ++at) {
        if (!v9x_model_op(request, result, at)) {
            result->status |= V9X_ST_REFUSED;
            result->refused_at = at;
            return;
        }
        result->done = at + 1ul;
    }
    result->status |= V9X_ST_COMPLETE;
}
