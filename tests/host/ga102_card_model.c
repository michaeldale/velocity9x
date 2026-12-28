/*
 * A model of the RTX 3080 for test_ga102_start.c, which includes it: the
 * registers, the three processors that run signed files, SEC2's queues,
 * FECS, the page directory and enough of the 2D and 3D classes for one
 * rectangle each. It is written from the same public sources as the driver
 * and from what the card did (docs\decisions\2026-12-28-ga102-3d-triangle-
 * probe.md). It checks the order of the steps and where each byte lands;
 * it cannot show that a source was read rightly.
 *
 * Method numbers are those of NVIDIA's published cl902d.h, clc797.h and
 * clc56f.h, written out again here rather than taken from the builders.
 */

/* What goes wrong in a run. */
#define FAULT_NONE               0
#define FAULT_NOT_THE_CARD       1
#define FAULT_BAR1_TABLE         2
#define FAULT_REGION_EXISTS      3
#define FAULT_INTERRUPTS_ON      4
#define FAULT_VECTOR_REFUSED     5
#define FAULT_FUSE_REFUSED       6
#define FAULT_FUSE_TOO_NEW       7
#define FAULT_FILE_REFUSED       8   /* the scrubber says no */
#define FAULT_STAYS_LOCKED       9
#define FAULT_NO_REGION          10
#define FAULT_TRANSFER_STUCK     11
#define FAULT_FILE_NOT_RUN       12  /* the GSP's */
#define FAULT_SEC2_SILENT        13
#define FAULT_SEC2_REFUSES       14
#define FAULT_UNITS_WRONG        15
#define FAULT_FECS_SILENT        16
#define FAULT_FECS_REFUSES       17
#define FAULT_FECS_NO_SAVE       18
#define FAULT_STATE_EMPTY        19
#define FAULT_BUNDLE_STUCK       20
#define FAULT_ENGINE_TRAP        21
#define FAULT_FLUSH_STUCK        22
#define FAULT_RUNLIST_UNKNOWN    23
#define FAULT_PREEMPT_STUCK      24
#define FAULT_DOORBELL_LOST      25
#define FAULT_2D_WRONG           26
#define FAULT_3D_WRONG           27
#define FAULT_HOST_ERROR         28
#define FAULT_MEMORY_FAULT       29
#define FAULT_ALWAYS_BUSY        30  /* not fatal: nouveau goes on too */
#define FAULT_COUNT              31

#define MODEL_REG_BYTES          0x01000000ul
#define MODEL_BUFFER_PHYSICAL    0x7e9a0000ul
#define MODEL_TRACE_MAX          400000ul
#define MODEL_STATE_BYTES        0x00129b00ul

struct model_write {
    v9x_u32 offset;
    v9x_u32 value;
};

static int model_fault;
static v9x_u32 *model_regs;
static v9x_u32 *model_video;
static v9x_u32 *model_buffer;
static struct model_write *model_trace;
static v9x_u32 model_traced;
/* The first thing the driver did in the wrong order or place. */
static const char *model_wrong;
static v9x_u32 model_wrong_value;

static v9x_u32 model_code[3][0x10000 / 4];
static v9x_u32 model_data[3][0x10000 / 4];
static v9x_u32 model_signature[3];
static v9x_u32 model_shared[0x2000 / 4];
static v9x_u32 model_port;
static int model_fecs_loaded;
static int model_gpccs_state;
static int model_fecs_runs;
static v9x_u32 model_bound;
static v9x_u32 model_flushed;
static v9x_u32 model_instance;
static v9x_u32 model_get;
static v9x_u32 model_rung;
static int model_dead;
static v9x_u32 model_class[8];
static v9x_u32 model_host_words[4];
static v9x_u32 model_2d[0x400];
static v9x_u32 model_3d[0x1000];

static const v9x_u32 model_base[3] = { 0x848000ul, 0x840000ul, 0x110000ul };
static const v9x_u32 model_second[3] = { 0x849c00ul, 0x841000ul,
                                         0x111000ul };

#define REG(offset)      model_regs[(offset) / 4ul]
#define VIDEO(address)   model_video[((address) - 0x08000000ul) / 4ul]

static void model_bad(const char *what, v9x_u32 value)
{
    if (model_wrong == 0) {
        model_wrong = what;
        model_wrong_value = value;
    }
}

static int model_make(void)
{
    if (model_regs == 0) {
        model_regs = (v9x_u32 *)malloc(MODEL_REG_BYTES);
        model_video = (v9x_u32 *)malloc(V9X_GA102_3D_MEMORY_BYTES);
        model_buffer = (v9x_u32 *)malloc(V9X_GA102_BUFFER_BYTES);
        model_trace = (struct model_write *)
            malloc(MODEL_TRACE_MAX * sizeof(struct model_write));
    }
    return model_regs != 0 && model_video != 0 && model_buffer != 0 &&
           model_trace != 0;
}

/* The card as M-Y594FB's was found after a restart. */
static void model_reset(int fault)
{
    v9x_u32 index;
    v9x_u32 gpc;

    model_fault = fault;
    memset(model_regs, 0, MODEL_REG_BYTES);
    memset(model_video, 0, V9X_GA102_3D_MEMORY_BYTES);
    memset(model_buffer, 0, V9X_GA102_BUFFER_BYTES);
    memset(model_code, 0x5a, sizeof model_code);
    memset(model_data, 0x5a, sizeof model_data);
    memset(model_signature, 0, sizeof model_signature);
    memset(model_class, 0, sizeof model_class);
    memset(model_host_words, 0, sizeof model_host_words);
    memset(model_2d, 0, sizeof model_2d);
    memset(model_3d, 0, sizeof model_3d);
    model_traced = 0ul;
    model_wrong = 0;
    model_fecs_loaded = 0;
    model_gpccs_state = 0;
    model_fecs_runs = 0;
    model_instance = 0ul;
    model_get = 0ul;
    model_rung = 0ul;
    model_dead = 0;

    REG(0x000000ul) = fault == FAULT_NOT_THE_CARD ? 0xb76000a1ul :
                                                    0xb72000a1ul;
    REG(0x000600ul) = 0xfffffffful;
    REG(0xb80f40ul) = fault == FAULT_BAR1_TABLE ? 0x80000001ul : 0ul;
    REG(0x1fa80cul) = 0x38ul;
    REG(0x1fa81cul) = 0x1ffffe00ul;
    REG(0x1fa820ul) = fault == FAULT_REGION_EXISTS ? 0x00080600ul : 0ul;
    for (index = 0ul; index < 16ul; ++index) {
        REG(0x824100ul + index * 4ul) = 3ul;
        REG(0x824140ul + index * 4ul) = 3ul;
        REG(0x8241c0ul + index * 4ul) = 3ul;
    }
    if (fault == FAULT_FUSE_TOO_NEW) {
        REG(0x8241c0ul) = 0xful;
    }
    if (fault == FAULT_FUSE_REFUSED) {
        REG(0x824140ul) = 0xbadf5040ul;
    }
    for (index = 0ul; index < 3ul; ++index) {
        REG(model_base[index] + 0x100ul) = 0x10ul;
        REG(model_base[index] + 0x118ul) = 2ul;
        REG(model_base[index] + 0x0f4ul) = 0x67f7ul & ~0x1000ul;
    }
    /* SEC2 is on its other core, whose registers the CPU may not read. */
    REG(0x841668ul) = 0x110ul;
    REG(0x840100ul) = 0xbadf5620ul;
    REG(0x111668ul) = 1ul;
    REG(0x409604ul) = 0x0a050006ul;
    REG(0x400154ul) = 0x2aul;
    REG(0x400160ul) = fault == FAULT_VECTOR_REFUSED ? 0xbadf1100ul : 0x2bul;
    REG(0xc00160ul) = 0x20ul;
    REG(0xb81204ul) = fault == FAULT_INTERRUPTS_ON ? 0x400ul : 0x10ul;
    REG(0x404154ul) = 0x800ul;
    REG(0x400088ul) = 0x77777777ul;
    REG(0xc00004ul) = fault == FAULT_RUNLIST_UNKNOWN ? 0x00c3000bul :
                                                       0x00c2000bul;
    for (gpc = 0ul; gpc < 6ul; ++gpc) {
        index = 0x500000ul + gpc * 0x8000ul;
        REG(index + 0x2608ul) = gpc < 4ul ? 6ul : 5ul;
        REG(index + 0xc30ul) = 0x03ul;
        REG(index + 0xc34ul) = 0x0cul;
        REG(index + 0xc38ul) = gpc < 4ul ? 0x30ul : 0x10ul;
        REG(index + 0xc50ul) = 7ul;
    }
    if (fault == FAULT_UNITS_WRONG) {
        REG(0x500c34ul) = 0x0dul;
    }
}

/* ---- The processors. ---- */

static void model_run_file(int unit)
{
    const v9x_u32 *desc = model_data[unit];
    v9x_u32 base = model_base[unit];
    v9x_u32 region;
    v9x_u32 index;

    REG(base + 0x100ul) = 0x10ul;
    if (REG(model_second[unit] + 0x180ul) != 1ul ||
        (REG(base + 0x600ul) & 0x10007ul) != 5ul ||
        (REG(base + 0x624ul) & 0x80ul) == 0ul ||
        REG(base + 0x084ul) != REG(0ul)) {
        model_bad("a file started without its set-up", (v9x_u32)unit);
        return;
    }
    /* Without its reset a processor keeps what was in it. */
    if (model_code[unit][0x10000 / 4 - 1] != 0ul ||
        model_data[unit][0x10000 / 4 - 1] != 0ul) {
        model_bad("a file started without a reset", (v9x_u32)unit);
        return;
    }
    model_signature[unit] =
        model_data[unit][REG(model_second[unit] + 0x210ul) / 4ul];
    if (unit == 0) {
        if (model_fault == FAULT_FILE_REFUSED) {
            REG(base + 0x040ul) = 0x17ul;
            return;
        }
        if (model_fault != FAULT_STAYS_LOCKED) {
            REG(0x1fa80cul) = 0x28ul;
        }
    } else if (unit == 1) {
        region = desc[0x220 / 4] << 8;
        if (desc[0x210 / 4] != 1ul || desc[0x21c / 4] != 2ul ||
            desc[0x238 / 4] != 0x80000ul || region != 0x08040000ul ||
            desc[0x224 / 4] != 0x80800ul ||
            (REG(0x1fa80cul) & 0x10ul) != 0ul) {
            model_bad("the loader was told wrongly", region);
            return;
        }
        for (index = 0ul; index < 0x40000ul; index += 4ul) {
            VIDEO(region + index) = VIDEO(0x08000000ul + index);
        }
        if (model_fault != FAULT_NO_REGION) {
            REG(0x1fa81cul) = desc[0x220 / 4];
            REG(0x1fa820ul) = desc[0x224 / 4] - 0x200ul;
        }
    } else {
        if (VIDEO(0x08040000ul) != 0x00020002ul ||
            VIDEO(0x08040048ul) != 7ul) {
            model_bad("no image in the region", VIDEO(0x08040048ul));
            return;
        }
        /* SEC2's own program is in place; the host may start it. */
        REG(0x840100ul) = 0x50ul;
    }
    REG(base + 0x040ul) = 0ul;
}

/* Video memory behind an address the engine uses, or 0: our page directory
 * from an instance block, 2 MiB pages (vmmgp100.c). */
static v9x_u32 model_walk(v9x_u32 instance, v9x_u32 address)
{
    v9x_u32 table = VIDEO(instance + 0x200ul) & 0xfffff000ul;
    v9x_u32 entry;
    v9x_u32 level;

    for (level = 0ul; level < 3ul; ++level) {
        if (table < 0x08200000ul || table >= 0x09000000ul) {
            return 0ul;
        }
        entry = VIDEO(table + (level == 2ul ? (address >> 29) * 8ul : 0ul));
        if ((entry & 6ul) != 2ul) {
            return 0ul;
        }
        table = (entry & 0xffffff00ul) << 4;
    }
    if (table < 0x08200000ul || table >= 0x09000000ul) {
        return 0ul;
    }
    entry = VIDEO(table + ((address >> 21) & 255ul) * 16ul);
    if ((entry & 1ul) == 0ul) {
        return 0ul;
    }
    return ((entry & 0xffffff00ul) << 4) + (address & 0x1ffffful);
}

static void model_fecs(v9x_u32 method)
{
    v9x_u32 instance = (REG(0x409500ul) & 0x0ffffffful) << 12;
    v9x_u32 state;
    v9x_u32 index;

    if (method == 0x10ul) {
        REG(0x409800ul) = MODEL_STATE_BYTES;
    } else if (method == 0x16ul) {
        REG(0x409800ul) = 0x5600ul;
    } else if (method == 0x25ul) {
        REG(0x409800ul) = 0x7800ul;
    } else if (method == 3ul) {
        if ((REG(0x409800ul) & 0x30ul) != 0ul ||
            (REG(0x404170ul) & ~0x10ul) != 0ul ||
            REG(0x40802cul) != 1ul || REG(0x409614ul) != 0x110ul ||
            REG(0x41a614ul) != 0xa20ul ||
            model_flushed != (VIDEO(instance + 0x200ul) & 0xfffff000ul)) {
            model_bad("a state begun without its set-up", instance);
            return;
        }
        if (model_fault == FAULT_FECS_REFUSES) {
            REG(0x409800ul) |= 0x20ul;
            return;
        }
        model_bound = REG(0x409500ul);
        REG(0x409b00ul) = 0x80000000ul | (instance >> 12);
        REG(0x409800ul) |= 0x10ul;
    } else if (method == 9ul) {
        state = model_walk(instance, VIDEO(instance + 0x210ul) & ~0xffful);
        if (REG(0x409500ul) != model_bound || state == 0ul ||
            (REG(0x409800ul) & 3ul) != 0ul) {
            model_bad("a state saved wrongly", state);
            return;
        }
        if (model_fault == FAULT_FECS_NO_SAVE) {
            return;
        }
        if (model_fault != FAULT_STATE_EMPTY) {
            for (index = 0ul; index < 0x120000ul; index += 4ul) {
                VIDEO(state + index) = 0x3da00000ul + index;
            }
        }
        if (model_fault == FAULT_ENGINE_TRAP) {
            REG(0x400108ul) = 2ul;
            REG(0x400100ul) = 0x00200000ul;
        }
        REG(0x409800ul) |= 1ul;
    }
}

static void model_say(const v9x_u32 *words, v9x_u32 count)
{
    v9x_u32 at = REG(0x840c80ul) - 0x01000000ul;
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        model_shared[at / 4ul + index] = words[index];
    }
    REG(0x840c80ul) += count * 4ul;
    REG(0x840008ul) |= 0x40ul;
}

/* SEC2's program says where its queues are, then loads what it is told. */
static void model_sec2_start(void)
{
    static const v9x_u32 hello[16] = {
        0x00004001ul, 0x00000200ul, 0x01001000ul, 0x00000080ul,
        0x01001080ul, 0x01000080ul
    };

    if (REG(0x840100ul) != 0x50ul) {
        model_bad("SEC2 started too early", REG(0x840100ul));
        return;
    }
    REG(0x840100ul) = 0x40ul;
    if (model_fault == FAULT_SEC2_SILENT) {
        return;
    }
    REG(0x840c00ul) = 0x01001000ul;
    REG(0x840c04ul) = 0x01001000ul;
    REG(0x840c80ul) = 0x01001080ul;
    REG(0x840c84ul) = 0x01001080ul;
    model_say(hello, 16ul);
}

static void model_sec2_command(v9x_u32 head)
{
    const v9x_u32 *command =
        model_shared + (REG(0x840c04ul) - 0x01000000ul) / 4ul;
    v9x_u32 answer[5];
    v9x_u32 falcon = command[3];

    if (head - REG(0x840c04ul) != 24ul ||
        (command[0] & 0x00fffffful) != 0x00031807ul || command[1] != 0ul ||
        command[2] != 0ul || (falcon != 2ul && falcon != 3ul)) {
        model_bad("a command SEC2 does not know", command[0]);
        return;
    }
    REG(0x840c04ul) = head;
    answer[0] = 0x00001407ul | (command[0] & 0xff000000ul);
    answer[1] = 0ul;
    answer[2] = model_fault == FAULT_SEC2_REFUSES && falcon == 3ul ?
                0x1ful : 0ul;
    answer[3] = falcon;
    answer[4] = 0ul;
    if (answer[2] == 0ul) {
        if (falcon == 2ul) {
            model_fecs_loaded = 1;
            REG(0x409100ul) = 0x50ul;
        } else {
            model_gpccs_state = 1;
            REG(0x41a100ul) = 0x50ul;
        }
    }
    model_say(answer, 5ul);
}

/* ---- The channel. ---- */

static void model_error(const char *what, v9x_u32 value)
{
    model_bad(what, value);
    model_dead = 1;
    REG(0x400100ul) = 0x10ul;
}

static v9x_u32 model_reach(v9x_u32 address)
{
    v9x_u32 at = model_walk(model_instance, address);

    if (at < 0x08200000ul || at >= 0x09000000ul) {
        model_error("the channel reached outside", address);
        return 0x08fffffcul;
    }
    return at;
}

static void model_fill(v9x_u32 surface, v9x_u32 x0, v9x_u32 y0, v9x_u32 x1,
                       v9x_u32 y1, v9x_u32 colour)
{
    v9x_u32 x;
    v9x_u32 y;

    if (x1 > 128ul || y1 > 128ul || x0 >= x1 || y0 >= y1) {
        model_error("a rectangle outside its surface", x1);
        return;
    }
    for (y = y0; y < y1; ++y) {
        for (x = x0; x < x1; ++x) {
            VIDEO(model_reach(surface + y * 512ul + x * 4ul)) = colour;
        }
    }
}

static void model_method_2d(v9x_u32 method, v9x_u32 value)
{
    const v9x_u32 *state = model_2d;
    v9x_u32 right;

    model_2d[method / 4ul] = value;
    if (method != 0x60cul) {
        return;
    }
    if (state[0x200 / 4] != 0xcful || state[0x204 / 4] != 1ul ||
        state[0x214 / 4] != 512ul || state[0x218 / 4] != 128ul ||
        state[0x21c / 4] != 128ul || state[0x220 / 4] != 0ul ||
        state[0x2ac / 4] != 3ul || state[0x580 / 4] != 4ul ||
        state[0x584 / 4] != 0xcful) {
        model_error("a 2D fill without its state", 0ul);
        return;
    }
    right = state[0x608 / 4] + (model_fault == FAULT_2D_WRONG ? 1ul : 0ul);
    model_fill(state[0x224 / 4], state[0x600 / 4], state[0x604 / 4], right,
               value, state[0x588 / 4]);
}

static void model_method_3d(v9x_u32 method, v9x_u32 value)
{
    const v9x_u32 *state = model_3d;
    v9x_u32 colour;
    v9x_u32 index;
    v9x_u32 channel;

    model_3d[method / 4ul] = value;
    if (method == 0x1b0cul) {
        if (value != 0x1000f010ul || state[0x1b00 / 4] != 0ul) {
            model_error("a release of the wrong kind", value);
            return;
        }
        VIDEO(model_reach(state[0x1b04 / 4])) = state[0x1b08 / 4];
        return;
    }
    if (method != 0x19d0ul) {
        return;
    }
    if (value != 0x3cul || state[0x800 / 4] != 0ul ||
        state[0x808 / 4] != 512ul || state[0x80c / 4] != 128ul ||
        state[0x810 / 4] != 0xcful || state[0x814 / 4] != 0x1000ul ||
        state[0x10f8 / 4] != 0x10ul || state[0x121c / 4] != 1ul) {
        model_error("a 3D clear without its state", value);
        return;
    }
    /* Red, green, blue, alpha as floats, here 0.0 or 1.0 each. */
    colour = 0ul;
    for (index = 0ul; index < 4ul; ++index) {
        static const v9x_u32 masks[4] = {
            0x00ff0000ul, 0x0000ff00ul, 0x000000fful, 0xff000000ul
        };

        channel = state[0xd80 / 4 + index];
        if (channel == 0x3f800000ul) {
            colour |= masks[index];
        } else if (channel != 0ul) {
            model_error("a clear value not 0 or 1", channel);
            return;
        }
    }
    if (model_fault == FAULT_3D_WRONG) {
        colour ^= 1ul;
    }
    model_fill(state[0x804 / 4], state[0xd6c / 4] & 0xfffful,
               state[0xd70 / 4] & 0xfffful, state[0xd6c / 4] >> 16,
               state[0xd70 / 4] >> 16, colour);
}

static void model_method(v9x_u32 subchannel, v9x_u32 method, v9x_u32 value)
{
    if (method == 0ul) {
        if (!(subchannel == 3ul && value == 0x902dul) &&
            !(subchannel == 0ul && value == 0xc797ul)) {
            model_error("a class of the wrong name", value);
            return;
        }
        model_class[subchannel] = value;
    } else if (method >= 0x5cul && method <= 0x68ul) {
        model_host_words[(method - 0x5cul) / 4ul] = value;
    } else if (method == 0x6cul) {
        if (value != 0x00100001ul || model_host_words[1] != 0ul) {
            model_error("a host release of the wrong kind", value);
            return;
        }
        VIDEO(model_reach(model_host_words[0])) = model_host_words[2];
    } else if (method < 0x100ul || model_class[subchannel] == 0ul) {
        model_error("a method without a class", method);
    } else if (subchannel == 3ul && method < 0x1000ul) {
        model_method_2d(method, value);
    } else if (subchannel == 0ul) {
        model_method_3d(method, value);
    } else {
        model_error("a method past its class", method);
    }
}

/* What FECS does when a channel first runs: plays the state's own list. */
static void model_load_state(void)
{
    v9x_u32 state = VIDEO(model_instance + 0x210ul);
    v9x_u32 pairs;
    v9x_u32 list;
    v9x_u32 index;
    v9x_u32 offset;

    if ((state & 0xffful) != 4ul) {
        model_error("an instance block without a state", state);
        return;
    }
    state = model_reach(state & ~0xffful);
    pairs = VIDEO(state + 0x10ul);
    list = VIDEO(state + 0x14ul);
    if (pairs == 0ul || pairs > 512ul || (list & 0xfful) != 0ul ||
        VIDEO(state + 0x18ul) != 0ul || VIDEO(state + 0x1cul) != 1ul) {
        model_error("a state without its list", pairs);
        return;
    }
    for (index = 0x100ul; index < 0x120000ul; index += 4ul) {
        if (VIDEO(state + index) != 0x3da00000ul + index) {
            model_error("a state copied wrongly", index);
            return;
        }
    }
    for (index = 0ul; index < pairs; ++index) {
        offset = VIDEO(model_reach(list + index * 8ul));
        if (REG(offset) != VIDEO(model_reach(list + index * 8ul + 4ul))) {
            model_error("a list the engine was not set to", offset);
            return;
        }
    }
}

static void model_submission(v9x_u32 ring)
{
    v9x_u32 at = VIDEO(model_reach(ring + model_get * 8ul));
    v9x_u32 words = VIDEO(model_reach(ring + model_get * 8ul + 4ul)) >> 10;
    v9x_u32 header;
    v9x_u32 count;
    v9x_u32 method;

    while (words != 0ul && !model_dead) {
        header = VIDEO(model_reach(at));
        at += 4ul;
        --words;
        count = (header >> 16) & 0x1ffful;
        method = (header & 0xffful) * 4ul;
        if (header >> 29 != 1ul || count == 0ul || count > words) {
            model_error("a header of the wrong kind", header);
            return;
        }
        for (; count != 0ul && !model_dead; --count) {
            model_method((header >> 13) & 7ul, method,
                         VIDEO(model_reach(at)));
            method += 4ul;
            at += 4ul;
            --words;
        }
    }
}

static void model_doorbell(v9x_u32 channel)
{
    v9x_u32 runlist = REG(0xc00080ul);
    v9x_u32 instance;
    v9x_u32 user;

    ++model_rung;
    if (model_fault == FAULT_DOORBELL_LOST || model_dead) {
        return;
    }
    if (channel != 1ul || REG(0xc20004ul) != 2ul ||
        REG(0xc00088ul) != 2ul || (REG(0xc00300ul) & 0x80000000ul) == 0ul ||
        runlist < 0x08200000ul || runlist >= 0x09000000ul) {
        model_error("a doorbell too early", channel);
        return;
    }
    instance = VIDEO(runlist + 0x18ul);
    user = VIDEO(runlist + 0x10ul);
    if (VIDEO(runlist) != 0x80030001ul || (instance & 0xffful) != 1ul) {
        model_error("a runlist of the wrong kind", VIDEO(runlist));
        return;
    }
    instance &= ~0xffful;
    if (model_instance != instance) {
        model_instance = instance;
        if (model_flushed != (VIDEO(instance + 0x200ul) & 0xfffff000ul)) {
            model_error("a channel without a flush", model_flushed);
            return;
        }
        model_get = 0ul;
        model_load_state();
    }
    while (!model_dead && model_get != VIDEO(user + 0x8cul)) {
        if (model_get >= 512ul) {
            model_error("a ring past its end", model_get);
            return;
        }
        model_submission(VIDEO(instance + 0x48ul));
        model_get = (model_get + 1ul) % 512ul;
        if (model_fault == FAULT_HOST_ERROR) {
            REG(0x040108ul) = 0x800ul;
        }
        if (model_fault == FAULT_MEMORY_FAULT) {
            REG(0xb83080ul) = 0x12345000ul;
        }
    }
}

/* ---- What the driver calls. ---- */

static v9x_u32 model_read(v9x_u32 offset)
{
    v9x_u32 value;

    if ((offset & 3ul) != 0ul || offset >= MODEL_REG_BYTES) {
        model_bad("a read outside the registers", offset);
        return 0ul;
    }
    if (offset == 0x840ac4ul) {
        if ((REG(0x840ac0ul) & 0x02000000ul) == 0ul) {
            model_bad("a queue read without its mode", 0ul);
        }
        value = model_shared[model_port / 4ul];
        model_port += 4ul;
        return value;
    }
    return REG(offset);
}

static void model_forget(int unit)
{
    memset(model_code[unit], 0, sizeof model_code[unit]);
    memset(model_data[unit], 0, sizeof model_data[unit]);
    REG(model_base[unit] + 0x100ul) = 0x10ul;
}

static void model_transfer(int unit, v9x_u32 command)
{
    v9x_u32 base = model_base[unit];
    v9x_u32 from = (REG(base + 0x110ul) << 8) - MODEL_BUFFER_PHYSICAL +
                   REG(base + 0x11cul);
    v9x_u32 to = REG(base + 0x114ul);

    if (from > V9X_GA102_RECORD - 256ul || to > 0x10000ul - 256ul ||
        (command != 0x614ul && command != 0x600ul)) {
        model_bad("a transfer outside the buffer", from);
        return;
    }
    memcpy((command == 0x614ul ? model_code : model_data)[unit] + to / 4ul,
           model_buffer + from / 4ul, 256u);
    if (model_fault != FAULT_TRANSFER_STUCK || unit != 1) {
        REG(base + 0x118ul) = command | 2ul;
    }
}

static void model_write_processor(int unit, v9x_u32 offset, v9x_u32 value)
{
    if (offset == 0x3c0ul && value == 1ul) {
        model_forget(unit);
    } else if (offset == 0x118ul) {
        model_transfer(unit, value);
    } else if (offset == 0x100ul && value == 2ul) {
        if (model_fault == FAULT_FILE_NOT_RUN && unit == 2) {
            REG(model_base[unit] + 0x100ul) = 0ul;
        } else {
            model_run_file(unit);
        }
    }
}

static void model_write(v9x_u32 offset, v9x_u32 value)
{
    int unit;

    if ((offset & 3ul) != 0ul || offset >= MODEL_REG_BYTES) {
        model_bad("a write outside the registers", offset);
        return;
    }
    if (model_traced < MODEL_TRACE_MAX) {
        model_trace[model_traced].offset = offset;
        model_trace[model_traced].value = value;
        ++model_traced;
    }
    if (offset >= 0x400000ul && offset < 0x600000ul &&
        (REG(0x000600ul) & 0x1000ul) == 0ul) {
        model_bad("the graphics engine is off", offset);
    }
    REG(offset) = value;
    for (unit = 0; unit < 3; ++unit) {
        if (offset >= model_base[unit] &&
            offset < model_base[unit] + 0x400ul) {
            model_write_processor(unit, offset - model_base[unit], value);
        }
        if (offset == model_second[unit] + 0x668ul) {
            REG(offset) = 1ul;
            REG(model_base[unit] + 0x100ul) = 0x10ul;
        }
    }
    switch (offset) {
    case 0x000600ul:
        if ((value & 0x8000ul) == 0ul) {
            model_forget(0);
        }
        break;
    case 0x840004ul:
        REG(0x840008ul) &= ~value;
        break;
    case 0x840130ul:
        model_sec2_start();
        break;
    case 0x840ac0ul:
        model_port = value & 0x1ffful;
        break;
    case 0x840ac4ul:
        if ((REG(0x840ac0ul) & 0x01000000ul) == 0ul) {
            model_bad("a queue write without its mode", value);
        }
        model_shared[model_port / 4ul] = value;
        model_port += 4ul;
        break;
    case 0x840c00ul:
        model_sec2_command(value);
        break;
    case 0x41a130ul:
        model_gpccs_state |= 2;
        break;
    case 0x409130ul:
        if (model_gpccs_state != 3 || !model_fecs_loaded) {
            model_bad("FECS started too early", 0ul);
        } else if (model_fault != FAULT_FECS_SILENT) {
            model_fecs_runs = 1;
            REG(0x409800ul) = 1ul;
        }
        break;
    case 0x409504ul:
        if (model_fecs_runs) {
            model_fecs(value);
        }
        break;
    case 0x400200ul:
        if (model_fault == FAULT_BUNDLE_STUCK) {
            REG(0x400700ul) = 4ul;
        }
        break;
    case 0x40060cul:
        break;
    case 0x404170ul:
        REG(offset) = value & ~0x10ul;
        break;
    case 0x400100ul:
    case 0x400108ul:
    case 0x040108ul:
    case 0x040148ul:
    case 0x040908ul:
    case 0x040948ul:
    case 0xc00100ul:
        REG(offset) = 0ul;
        break;
    case 0xb830b0ul:
        model_flushed = REG(0xb830a0ul) << 8;
        if (model_fault != FAULT_FLUSH_STUCK) {
            REG(offset) = value & ~0x80000000ul;
        }
        break;
    case 0xc00098ul:
        if (model_fault == FAULT_PREEMPT_STUCK) {
            REG(offset) = value | 0x00100000ul;
        }
        break;
    case 0xc20004ul:
        if (value == 0xfffffffful) {
            model_instance = 0ul;
        }
        break;
    case 0xc00090ul:
        model_doorbell(value);
        break;
    default:
        break;
    }
    if (model_fault == FAULT_ALWAYS_BUSY) {
        REG(0x40060cul) = 1ul;
    }
}
