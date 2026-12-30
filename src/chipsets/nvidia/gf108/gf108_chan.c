/*
 * GF108 channel, page directory, runlist and copy engine words; see
 * include\velocity9x\gf108_chan.h. Pure policy, no I/O.
 */
#include "velocity9x/gf108_chan.h"

/* Instance block words by offset, all of them nouveau's
 * (fifo/gf100.c gf100_chan_ramfc_write). It names few of them; the ones it
 * does not name keep their offset as a name here. */
#define V9X_GF108_RAMFC_USERD        0x008ul
#define V9X_GF108_RAMFC_GP_LOW       0x048ul
#define V9X_GF108_RAMFC_GP_HIGH      0x04cul
#define V9X_GF108_RAMFC_GP_LOG2_SHIFT 16u
/* The copy engine's context pointer; bit 2 marks it valid
 * (gf100_ectx_bind). The microcode drops the low eight bits. */
#define V9X_GF108_RAMFC_COPY0        0x230ul
#define V9X_GF108_CONTEXT_VALID      0x00000004ul

/* The page directory pointer and the last address (vmmgf100.c
 * gf100_vmm_join_). Video memory is target 0. 512 entries of 64 MiB are
 * 32 GiB. */
#define V9X_GF108_INST_PDB           0x200ul
#define V9X_GF108_INST_LIMIT_LOW     0x208ul
#define V9X_GF108_INST_LIMIT_HIGH    0x20cul
#define V9X_GF108_LIMIT_LOW          0xfffffffful
#define V9X_GF108_LIMIT_HIGH         0x00000007ul

/* A directory entry: no large page table in the low word; in the high one
 * the small page table's address >> 8 and its target, video memory
 * (gf100_vmm_pgd_pde). */
#define V9X_GF108_PDE_VRAM           0x00000001ul
/* A page: address >> 8 and valid; the high word is 0 for video memory of
 * the linear kind (gf100_vmm_valid). */
#define V9X_GF108_PTE_VALID          0x00000001ul
#define V9X_GF108_PDE_SHIFT          26u
#define V9X_GF108_ENTRY_BYTES        8ul

/* gf100_runl_insert_chan's second word. */
#define V9X_GF108_RUNLIST_CHANNEL    0x00000004ul

/* Method header, incrementing (cl906f.h INC_METHOD). */
#define V9X_GF108_METHOD_INCR        0x20000000ul
#define V9X_GF108_METHOD_COUNT_SHIFT 16u
#define V9X_GF108_METHOD_SUBC_SHIFT  13u

/* Host methods (cl906f.h). */
#define V9X_GF108_SET_OBJECT         0x0000ul
#define V9X_GF108_SEMAPHORE_A        0x0010ul
/* RELEASE, no wait for idle, one 32-bit word. */
#define V9X_GF108_SEMAPHORE_RELEASE  0x01100002ul

/* The microcode's methods (ce/fuc/com.fuc's dispatch table). */
#define V9X_GF108_COPY_EXEC          0x0300ul
#define V9X_GF108_COPY_SOURCE_HIGH   0x030cul
#define V9X_GF108_COPY_FORMAT        0x032cul
#define V9X_GF108_COPY_QUERY_HIGH    0x0338ul
/* EXEC: both surfaces linear; swizzle by FORMAT; write the query's counter
 * when done, without the time. */
#define V9X_GF108_EXEC_LINEAR        0x00000110ul
#define V9X_GF108_EXEC_FORMAT        0x00000001ul
#define V9X_GF108_EXEC_QUERY         0x00003000ul
/* FORMAT: the one component written is constant 0; bytes a component, less
 * one, from bit 16; one component in and one out. */
#define V9X_GF108_FORMAT_CONST_0     0x00000004ul
#define V9X_GF108_FORMAT_SIZE_SHIFT  16u

static const struct {
    v9x_u16 offset;
    v9x_u32 value;
} v9x_gf108_ramfc[] = {
    { 0x010u, 0x0000faceul },
    { 0x030u, 0xfffff902ul },
    { 0x054u, 0x00000002ul },
    { 0x084u, 0x20400000ul },
    { 0x094u, 0x30000ffful },
    { 0x09cu, 0x00000100ul },
    { 0x0a4u, 0x1f1f1f1ful },
    { 0x0a8u, 0x1f1f1f1ful },
    { 0x0acu, 0x0000001ful },
    { 0x0b8u, 0xf8000000ul },
    { 0x0f8u, 0x10003080ul },
    { 0x0fcu, 0x10000010ul }
};
#define V9X_GF108_RAMFC_COUNT \
    (sizeof(v9x_gf108_ramfc) / sizeof(v9x_gf108_ramfc[0]))

static void v9x_gf108_put(v9x_u32 *region, v9x_u32 byte_offset, v9x_u32 value)
{
    region[byte_offset / 4ul] = value;
}

static v9x_u32 v9x_gf108_method(v9x_u32 subchannel, v9x_u32 method,
                                v9x_u32 count)
{
    return V9X_GF108_METHOD_INCR | (count << V9X_GF108_METHOD_COUNT_SHIFT) |
           (subchannel << V9X_GF108_METHOD_SUBC_SHIFT) | (method >> 2);
}

static void v9x_gf108_build_instance(v9x_u32 *region, v9x_u32 base,
                                     v9x_u32 channel)
{
    v9x_u16 index;

    for (index = 0u; index < V9X_GF108_RAMFC_COUNT; ++index) {
        v9x_gf108_put(region, v9x_gf108_ramfc[index].offset,
                      v9x_gf108_ramfc[index].value);
    }
    v9x_gf108_put(region, V9X_GF108_RAMFC_USERD,
                  base + V9X_GF108_USERD + channel * V9X_GF108_USERD_PAGE);
    v9x_gf108_put(region, V9X_GF108_RAMFC_GP_LOW, base + V9X_GF108_GPFIFO);
    v9x_gf108_put(region, V9X_GF108_RAMFC_GP_HIGH,
                  V9X_GF108_GPFIFO_LOG2 << V9X_GF108_RAMFC_GP_LOG2_SHIFT);
    v9x_gf108_put(region, V9X_GF108_RAMFC_COPY0,
                  (base + V9X_GF108_COPY_CONTEXT) | V9X_GF108_CONTEXT_VALID);
    v9x_gf108_put(region, V9X_GF108_INST_PDB, base + V9X_GF108_PGD);
    v9x_gf108_put(region, V9X_GF108_INST_LIMIT_LOW, V9X_GF108_LIMIT_LOW);
    v9x_gf108_put(region, V9X_GF108_INST_LIMIT_HIGH, V9X_GF108_LIMIT_HIGH);
}

static void v9x_gf108_build_entry(v9x_u32 *region, v9x_u32 directory,
                                  v9x_u32 address, v9x_u32 table)
{
    v9x_gf108_put(region, directory + (address >> V9X_GF108_PDE_SHIFT) *
                  V9X_GF108_ENTRY_BYTES + 4ul,
                  (table >> 8) | V9X_GF108_PDE_VRAM);
}

void v9x_gf108_pages(v9x_u32 first, v9x_u32 pages, v9x_u32 *entries)
{
    v9x_u32 page;

    for (page = 0ul; page < pages; ++page) {
        entries[page * 2ul] =
            ((first + (page << V9X_GF108_PAGE_SHIFT)) >> 8) |
            V9X_GF108_PTE_VALID;
        entries[page * 2ul + 1ul] = 0ul;
    }
}

v9x_status v9x_gf108_chan_build(v9x_u32 base, v9x_u32 channel,
                                v9x_u32 *region, v9x_u32 region_words)
{
    v9x_u32 index;

    if (region == 0 || channel >= V9X_GF108_CHANNEL_LIMIT ||
        (base & (V9X_GF108_PAGE_BYTES - 1ul)) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (region_words < V9X_GF108_STRUCT_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }

    for (index = 0ul; index < V9X_GF108_STRUCT_WORDS; ++index) {
        region[index] = 0ul;
    }
    v9x_gf108_build_instance(region, base, channel);
    v9x_gf108_build_entry(region, V9X_GF108_PGD, base, base + V9X_GF108_SPT);
    v9x_gf108_put(region, V9X_GF108_RUNLIST, channel);
    v9x_gf108_put(region, V9X_GF108_RUNLIST + 4ul,
                  V9X_GF108_RUNLIST_CHANNEL);
    return V9X_STATUS_OK;
}

v9x_status v9x_gf108_bar_build(v9x_u32 base, v9x_u32 bytes, v9x_u32 *region,
                               v9x_u32 region_words)
{
    v9x_u32 index;
    v9x_u32 address;

    if (region == 0 || ((base | bytes) & (V9X_GF108_PAGE_BYTES - 1ul)) !=
        0ul || bytes == 0ul || bytes > V9X_GF108_BAR_SPAN_MAX) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (region_words < V9X_GF108_BAR_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }

    for (index = 0ul; index < V9X_GF108_BAR_WORDS; ++index) {
        region[index] = 0ul;
    }
    v9x_gf108_put(region, V9X_GF108_BAR_INST + V9X_GF108_INST_PDB,
                  base + V9X_GF108_BAR_PGD);
    v9x_gf108_put(region, V9X_GF108_BAR_INST + V9X_GF108_INST_LIMIT_LOW,
                  bytes - 1ul);
    index = 0ul;
    for (address = 0ul; address < bytes; address += V9X_GF108_TABLE_REACH) {
        v9x_gf108_build_entry(region, V9X_GF108_BAR_PGD, address,
                              base + V9X_GF108_BAR_SPT +
                              index * V9X_GF108_TABLE_BYTES);
        ++index;
    }
    return V9X_STATUS_OK;
}

void v9x_gf108_gp_entry(v9x_u32 address, v9x_u32 words, v9x_u32 entry[2])
{
    /* nvif/chan506f.c: address, then the length in dwords from bit 10; main
     * level. */
    entry[0] = address & ~3ul;
    entry[1] = words << 10;
}

v9x_u32 v9x_gf108_push_host_release(v9x_u32 *push, v9x_u32 address,
                                    v9x_u32 payload)
{
    push[0] = v9x_gf108_method(0ul, V9X_GF108_SEMAPHORE_A, 4ul);
    push[1] = 0ul;
    push[2] = address;
    push[3] = payload;
    push[4] = V9X_GF108_SEMAPHORE_RELEASE;
    return 5ul;
}

v9x_u32 v9x_gf108_push_bind(v9x_u32 *push)
{
    push[0] = v9x_gf108_method(V9X_GF108_SUBC_COPY, V9X_GF108_SET_OBJECT,
                               1ul);
    push[1] = V9X_GF108_COPY_OBJECT;
    return 2ul;
}

/* The addresses, pitches and size, then the launch. length is in bytes, or
 * in pixels when a format is given. */
static v9x_u32 v9x_gf108_push_exec(v9x_u32 *push,
                                   const struct v9x_gf108_blt *blt,
                                   v9x_u32 length, v9x_u32 exec,
                                   v9x_u32 semaphore, v9x_u32 payload)
{
    v9x_u32 at = 0ul;

    push[at++] = v9x_gf108_method(V9X_GF108_SUBC_COPY,
                                  V9X_GF108_COPY_SOURCE_HIGH, 8ul);
    push[at++] = 0ul;
    push[at++] = blt->source;
    push[at++] = 0ul;
    push[at++] = blt->dest;
    push[at++] = blt->source_pitch;
    push[at++] = blt->dest_pitch;
    push[at++] = length;
    push[at++] = blt->height;
    if (semaphore != 0ul) {
        push[at++] = v9x_gf108_method(V9X_GF108_SUBC_COPY,
                                      V9X_GF108_COPY_QUERY_HIGH, 3ul);
        push[at++] = 0ul;
        push[at++] = semaphore;
        push[at++] = payload;
        exec |= V9X_GF108_EXEC_QUERY;
    }
    push[at++] = v9x_gf108_method(V9X_GF108_SUBC_COPY, V9X_GF108_COPY_EXEC,
                                  1ul);
    push[at++] = exec;
    return at;
}

static v9x_u16 v9x_gf108_blt_valid(const struct v9x_gf108_blt *blt)
{
    if (blt == 0 || blt->width == 0ul || blt->height == 0ul ||
        blt->height > V9X_GF108_COPY_LINES_MAX ||
        blt->source_pitch > V9X_GF108_COPY_PITCH_MAX ||
        blt->dest_pitch > V9X_GF108_COPY_PITCH_MAX) {
        return V9X_FALSE;
    }
    if (blt->bytes_per_pixel != 1ul && blt->bytes_per_pixel != 2ul &&
        blt->bytes_per_pixel != 4ul) {
        return V9X_FALSE;
    }
    /* In bytes for a fill too, whose method takes pixels: the microcode
     * multiplies, and what the hardware's own count register holds is not
     * published. */
    if (blt->width > V9X_GF108_COPY_WIDTH_MAX / blt->bytes_per_pixel) {
        return V9X_FALSE;
    }
    return V9X_TRUE;
}

v9x_u32 v9x_gf108_push_fill(v9x_u32 *push, const struct v9x_gf108_blt *blt,
                            v9x_u32 semaphore, v9x_u32 payload)
{
    struct v9x_gf108_blt fill;
    v9x_u32 at = 0ul;

    if (blt == 0) {
        return 0ul;
    }
    fill = *blt;
    /* No component comes from the source, but the engine is still given an
     * address it may read: the destination's. */
    fill.source = fill.dest;
    fill.source_pitch = fill.dest_pitch;
    if (v9x_gf108_blt_valid(&fill) == V9X_FALSE) {
        return 0ul;
    }

    push[at++] = v9x_gf108_method(V9X_GF108_SUBC_COPY, V9X_GF108_COPY_FORMAT,
                                  2ul);
    push[at++] = V9X_GF108_FORMAT_CONST_0 |
                 ((fill.bytes_per_pixel - 1ul) <<
                  V9X_GF108_FORMAT_SIZE_SHIFT);
    push[at++] = fill.colour;
    at += v9x_gf108_push_exec(push + at, &fill, fill.width,
                              V9X_GF108_EXEC_LINEAR | V9X_GF108_EXEC_FORMAT,
                              semaphore, payload);
    return at;
}

v9x_u32 v9x_gf108_push_copy(v9x_u32 *push, const struct v9x_gf108_blt *blt,
                            v9x_u32 semaphore, v9x_u32 payload)
{
    if (v9x_gf108_blt_valid(blt) == V9X_FALSE ||
        v9x_gf108_blt_overlaps(blt) != V9X_FALSE) {
        return 0ul;
    }
    return v9x_gf108_push_exec(push, blt, blt->width * blt->bytes_per_pixel,
                               V9X_GF108_EXEC_LINEAR, semaphore, payload);
}

v9x_u16 v9x_gf108_blt_overlaps(const struct v9x_gf108_blt *blt)
{
    v9x_u32 line = blt->width * blt->bytes_per_pixel;
    v9x_u32 source_end = blt->source + (blt->height - 1ul) *
                         blt->source_pitch + line;
    v9x_u32 dest_end = blt->dest + (blt->height - 1ul) * blt->dest_pitch +
                       line;

    /* Whole spans, not rectangles: two rectangles side by side on the same
     * lines count as overlapping, and go through scratch memory for it. */
    if (blt->source < dest_end && blt->dest < source_end) {
        return V9X_TRUE;
    }
    return V9X_FALSE;
}
