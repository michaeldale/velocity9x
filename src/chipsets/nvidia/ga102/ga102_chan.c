/*
 * GA102 channel, page directory, runlist and copy engine words; see
 * include\velocity9x\ga102_chan.h. Pure policy, no I/O.
 */
#include "velocity9x/ga102_chan.h"

/* Instance block words (fifo/ga100.c ga100_chan_ramfc_write), by offset. */
#define V9X_GA102_RAMFC_010          0x010ul
#define V9X_GA102_RAMFC_010_VALUE    0x0000faceul
#define V9X_GA102_RAMFC_030          0x030ul
#define V9X_GA102_RAMFC_030_VALUE    0x7ffff902ul
#define V9X_GA102_RAMFC_GP_LOW       0x048ul
#define V9X_GA102_RAMFC_GP_HIGH      0x04cul
#define V9X_GA102_RAMFC_GP_LOG2_SHIFT 16u
#define V9X_GA102_RAMFC_084          0x084ul
#define V9X_GA102_RAMFC_084_VALUE    0x20400000ul
/* 30000000h | the class default devm, FFFh. */
#define V9X_GA102_RAMFC_DEVM         0x094ul
#define V9X_GA102_RAMFC_DEVM_VALUE   0x30000ffful
/* Bit 17: the copy engine context at 220h is valid (gv100_ectx_ce_bind). */
#define V9X_GA102_RAMFC_ENGINES      0x0acul
#define V9X_GA102_RAMFC_ENGINES_COPY 0x00020000ul
#define V9X_GA102_RAMFC_CHANNEL      0x0e8ul
/* Without nouveau's privileged bits (0E4h 20h, 0F4h 100h): a copy needs
 * neither, and an unprivileged channel can reach less. */
#define V9X_GA102_RAMFC_0F4          0x0f4ul
#define V9X_GA102_RAMFC_0F4_VALUE    0x00001000ul
#define V9X_GA102_RAMFC_VECTOR       0x0f8ul
#define V9X_GA102_RAMFC_VECTOR_ON    0x80000000ul
#define V9X_GA102_VECTOR_MASK        0x00000ffful
#define V9X_GA102_RAMFC_COPY_CONTEXT 0x220ul

/* The page directory pointer: Pascal layout, 64 KiB big pages
 * (vmmgp100.c gp100_vmm_join); video memory is target 0. */
#define V9X_GA102_INST_PDB_LOW       0x200ul
#define V9X_GA102_INST_PDB_FLAGS     0x00000c00ul
/* The last address, 2^49 - 1. */
#define V9X_GA102_INST_LIMIT_LOW     0x208ul
#define V9X_GA102_INST_LIMIT_HIGH    0x20cul
#define V9X_GA102_LIMIT_LOW          0xfffffffful
#define V9X_GA102_LIMIT_HIGH         0x0001fffful
/* Volta's per-context pointers: 64 of them, only the first used
 * (vmmgv100.c gv100_vmm_join). */
#define V9X_GA102_INST_SUBCONTEXTS   0x298ul
#define V9X_GA102_INST_SUBCONTEXT    0x2a0ul
#define V9X_GA102_SUBCONTEXT_COUNT   64ul
#define V9X_GA102_SUBCONTEXT_UNUSED  0x00000001ul

/* A directory entry: address >> 4, target video memory in bits 2:1. */
#define V9X_GA102_PDE_VRAM           0x00000002ul
/* A 2 MiB page: address >> 4, valid, target video memory (0), kind 0. */
#define V9X_GA102_PTE_VALID          0x00000001ul
/* Memory of the host's that its caches are asked about (aperture 2 in bits
 * 2:1), not kept in the chip's own (vmmgp100.c gp100_vmm_valid). */
#define V9X_GA102_PTE_HOST_COHERENT  0x00000004ul
#define V9X_GA102_PTE_VOLATILE       0x00000008ul
/* The kind, bits 63:56 of the entry. */
#define V9X_GA102_PTE_KIND_SHIFT     24u
#define V9X_GA102_PD0_SHIFT          21u
#define V9X_GA102_PD0_MASK           0x000000fful
#define V9X_GA102_PD1_SHIFT          29u
#define V9X_GA102_PD0_ENTRY_BYTES    16ul
#define V9X_GA102_PDE_BYTES          8ul

/* The group entry: timeslice 128 << 3, a group (gv100_runl_insert_cgrp). */
#define V9X_GA102_RUNLIST_GROUP      0x80030001ul

#define V9X_GA102_CHANNEL_LIMIT      2048ul

/* Method header, incrementing (clc56f.h DMA_INCR). */
#define V9X_GA102_METHOD_INCR        0x20000000ul
#define V9X_GA102_METHOD_COUNT_SHIFT 16u
#define V9X_GA102_METHOD_SUBC_SHIFT  13u

/* Host methods. */
#define V9X_GA102_SET_OBJECT         0x0000ul
#define V9X_GA102_SEM_ADDR_LO        0x005cul
/* RELEASE, wait for idle first, one 32-bit word. */
#define V9X_GA102_SEM_RELEASE        0x00100001ul

/* Copy class methods (clc7b5.h). */
#define V9X_GA102_SET_SEMAPHORE_A    0x0240ul
#define V9X_GA102_LAUNCH_DMA         0x0300ul
#define V9X_GA102_OFFSET_IN_UPPER    0x0400ul
#define V9X_GA102_SET_REMAP_CONST_A  0x0700ul
#define V9X_GA102_SET_REMAP_COMPONENTS 0x0708ul
/* X from the constant; one component in, one out. */
#define V9X_GA102_REMAP_CONST_A      0x00000004ul
#define V9X_GA102_REMAP_SIZE_SHIFT   16u
/* Not pipelined, flush, pitch in, pitch out, several lines. */
#define V9X_GA102_LAUNCH_BASE        0x00000386ul
#define V9X_GA102_LAUNCH_SEMAPHORE   0x00000008ul
#define V9X_GA102_LAUNCH_REMAP       0x00000400ul

static void v9x_ga102_put(v9x_u32 *region, v9x_u32 byte_offset, v9x_u32 value)
{
    region[byte_offset / 4ul] = value;
}

static v9x_u32 v9x_ga102_method(v9x_u32 subchannel, v9x_u32 method,
                                v9x_u32 count)
{
    return V9X_GA102_METHOD_INCR | (count << V9X_GA102_METHOD_COUNT_SHIFT) |
           (subchannel << V9X_GA102_METHOD_SUBC_SHIFT) | (method >> 2);
}

static void v9x_ga102_build_instance(v9x_u32 *region, v9x_u32 base,
                                     v9x_u32 channel, v9x_u32 vector)
{
    v9x_u32 pdb = (base + V9X_GA102_PD3) | V9X_GA102_INST_PDB_FLAGS;
    v9x_u32 index;
    v9x_u32 at;

    v9x_ga102_put(region, V9X_GA102_RAMFC_010, V9X_GA102_RAMFC_010_VALUE);
    v9x_ga102_put(region, V9X_GA102_RAMFC_030, V9X_GA102_RAMFC_030_VALUE);
    v9x_ga102_put(region, V9X_GA102_RAMFC_GP_LOW, base + V9X_GA102_GPFIFO);
    v9x_ga102_put(region, V9X_GA102_RAMFC_GP_HIGH,
                  V9X_GA102_GPFIFO_LOG2 << V9X_GA102_RAMFC_GP_LOG2_SHIFT);
    v9x_ga102_put(region, V9X_GA102_RAMFC_084, V9X_GA102_RAMFC_084_VALUE);
    v9x_ga102_put(region, V9X_GA102_RAMFC_DEVM, V9X_GA102_RAMFC_DEVM_VALUE);
    v9x_ga102_put(region, V9X_GA102_RAMFC_CHANNEL, channel);
    v9x_ga102_put(region, V9X_GA102_RAMFC_0F4, V9X_GA102_RAMFC_0F4_VALUE);
    v9x_ga102_put(region, V9X_GA102_RAMFC_VECTOR,
                  V9X_GA102_RAMFC_VECTOR_ON |
                  (vector & V9X_GA102_VECTOR_MASK));

    /* The copy engine's context is only a buffer for methods caught by a
     * fault. nouveau gives its BAR2 address; BAR2 has no page table on this
     * card (B80F48h bit 31 clear), so it is the video memory address. */
    v9x_ga102_put(region, V9X_GA102_RAMFC_COPY_CONTEXT,
                  base + V9X_GA102_FAULT_BUFFER);
    v9x_ga102_put(region, V9X_GA102_RAMFC_ENGINES,
                  V9X_GA102_RAMFC_ENGINES_COPY);

    v9x_ga102_put(region, V9X_GA102_INST_PDB_LOW, pdb);
    v9x_ga102_put(region, V9X_GA102_INST_LIMIT_LOW, V9X_GA102_LIMIT_LOW);
    v9x_ga102_put(region, V9X_GA102_INST_LIMIT_HIGH, V9X_GA102_LIMIT_HIGH);
    v9x_ga102_put(region, V9X_GA102_INST_SUBCONTEXTS, 1ul);
    v9x_ga102_put(region, V9X_GA102_INST_SUBCONTEXT, pdb);
    for (index = 1ul; index < V9X_GA102_SUBCONTEXT_COUNT; ++index) {
        at = V9X_GA102_INST_SUBCONTEXT + index * 16ul;
        v9x_ga102_put(region, at, V9X_GA102_SUBCONTEXT_UNUSED);
        v9x_ga102_put(region, at + 4ul, V9X_GA102_SUBCONTEXT_UNUSED);
    }
}

/* Addresses below 4 GiB use entry 0 of the two top directories. */
static void v9x_ga102_build_directory(v9x_u32 *region, v9x_u32 base,
                                      v9x_u32 map_start,
                                      v9x_u32 map_bytes)
{
    v9x_u32 page;
    v9x_u32 address;
    v9x_u32 index;

    v9x_ga102_put(region, V9X_GA102_PD3,
                  ((base + V9X_GA102_PD2) >> 4) | V9X_GA102_PDE_VRAM);
    v9x_ga102_put(region, V9X_GA102_PD2,
                  ((base + V9X_GA102_PD1) >> 4) | V9X_GA102_PDE_VRAM);
    for (page = 0ul; page < map_bytes / V9X_GA102_PAGE_BYTES; ++page) {
        address = map_start + page * V9X_GA102_PAGE_BYTES;
        index = address >> V9X_GA102_PD1_SHIFT;
        v9x_ga102_put(region, V9X_GA102_PD1 + index * V9X_GA102_PDE_BYTES,
                      ((base + V9X_GA102_PD0) >> 4) | V9X_GA102_PDE_VRAM);
        index = (address >> V9X_GA102_PD0_SHIFT) & V9X_GA102_PD0_MASK;
        v9x_ga102_put(region,
                      V9X_GA102_PD0 + index * V9X_GA102_PD0_ENTRY_BYTES,
                      (address >> 4) | V9X_GA102_PTE_VALID);
    }
}

/* gv100.c gv100_runl_insert_cgrp and _chan; the group has the channel's
 * id, and both memories are video memory (target 0). */
static void v9x_ga102_build_runlist(v9x_u32 *region, v9x_u32 base,
                                    v9x_u32 channel)
{
    v9x_ga102_put(region, V9X_GA102_RUNLIST, V9X_GA102_RUNLIST_GROUP);
    v9x_ga102_put(region, V9X_GA102_RUNLIST + 0x04ul, 1ul);
    v9x_ga102_put(region, V9X_GA102_RUNLIST + 0x08ul, channel);
    v9x_ga102_put(region, V9X_GA102_RUNLIST + 0x10ul,
                  base + V9X_GA102_USERD);
    v9x_ga102_put(region, V9X_GA102_RUNLIST + 0x18ul,
                  (base + V9X_GA102_INST) | channel);
}

v9x_status v9x_ga102_chan_build(v9x_u32 base, v9x_u32 map_start,
                                v9x_u32 map_bytes, v9x_u32 channel,
                                v9x_u32 vector, v9x_u32 *region,
                                v9x_u32 region_words)
{
    v9x_u32 index;
    v9x_u32 last;

    if (region == 0 || channel == 0ul || channel >= V9X_GA102_CHANNEL_LIMIT ||
        ((base | map_start | map_bytes) &
         (V9X_GA102_PAGE_BYTES - 1ul)) != 0ul || map_bytes == 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    last = map_start + (map_bytes - 1ul);
    if (last < map_start) {
        return V9X_STATUS_INTEGER_OVERFLOW;
    }
    /* One PD0 covers 512 MiB; the map must not cross into a second. */
    if ((map_start >> V9X_GA102_PD1_SHIFT) !=
        (last >> V9X_GA102_PD1_SHIFT) ||
        base < map_start || base > last) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (region_words < V9X_GA102_STRUCT_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }

    for (index = 0ul; index < V9X_GA102_STRUCT_WORDS; ++index) {
        region[index] = 0ul;
    }
    v9x_ga102_build_instance(region, base, channel, vector);
    v9x_ga102_build_directory(region, base, map_start, map_bytes);
    v9x_ga102_build_runlist(region, base, channel);
    return V9X_STATUS_OK;
}

v9x_status v9x_ga102_chan_alias(v9x_u32 *region, v9x_u32 region_words,
                                v9x_u32 memory, v9x_u32 bytes,
                                v9x_u32 address, v9x_u32 kind)
{
    v9x_u32 pages = bytes / V9X_GA102_PAGE_BYTES;
    v9x_u32 page;
    v9x_u32 from;
    v9x_u32 to;

    if (region_words < V9X_GA102_STRUCT_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    from = (memory >> V9X_GA102_PD0_SHIFT) & V9X_GA102_PD0_MASK;
    to = (address >> V9X_GA102_PD0_SHIFT) & V9X_GA102_PD0_MASK;
    /* One PD0, and room in it for both runs of pages. */
    if (((memory | bytes | address) & (V9X_GA102_PAGE_BYTES - 1ul)) != 0ul ||
        pages == 0ul || pages > V9X_GA102_PD0_MASK + 1ul - from ||
        pages > V9X_GA102_PD0_MASK + 1ul - to || kind > 0xfful ||
        (memory >> V9X_GA102_PD1_SHIFT) !=
        (address >> V9X_GA102_PD1_SHIFT)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (page = 0ul; page < pages; ++page) {
        if (region[(V9X_GA102_PD0 + (from + page) *
                    V9X_GA102_PD0_ENTRY_BYTES) / 4ul] == 0ul ||
            region[(V9X_GA102_PD0 + (to + page) *
                    V9X_GA102_PD0_ENTRY_BYTES) / 4ul] != 0ul) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
    }
    for (page = 0ul; page < pages; ++page) {
        v9x_ga102_put(region, V9X_GA102_PD0 + (to + page) *
                      V9X_GA102_PD0_ENTRY_BYTES,
                      ((memory + page * V9X_GA102_PAGE_BYTES) >> 4) |
                      V9X_GA102_PTE_VALID);
        v9x_ga102_put(region, V9X_GA102_PD0 + (to + page) *
                      V9X_GA102_PD0_ENTRY_BYTES + 4ul,
                      kind << V9X_GA102_PTE_KIND_SHIFT);
    }
    return V9X_STATUS_OK;
}

void v9x_ga102_page_large(v9x_u32 memory, v9x_u32 kind, v9x_u32 entry[4])
{
    entry[0] = (memory >> 4) | V9X_GA102_PTE_VALID;
    entry[1] = kind << V9X_GA102_PTE_KIND_SHIFT;
    entry[2] = 0ul;
    entry[3] = 0ul;
}

/* NVIDIA's dev_mmu.h, DUAL_PDE: the first half names a table of 64 KiB
 * pages, none here, the second one of 4 KiB pages. */
void v9x_ga102_page_table(v9x_u32 table, v9x_u32 entry[4])
{
    entry[0] = 0ul;
    entry[1] = 0ul;
    entry[2] = (table >> 4) | V9X_GA102_PDE_VRAM;
    entry[3] = 0ul;
}

/* Kind 0: the host's memory is never tiled. */
void v9x_ga102_page_host(v9x_u32 physical, v9x_u32 entry[2])
{
    entry[0] = ((physical & ~(V9X_GA102_SMALL_PAGE - 1ul)) >> 4) |
               V9X_GA102_PTE_VALID | V9X_GA102_PTE_HOST_COHERENT |
               V9X_GA102_PTE_VOLATILE;
    entry[1] = 0ul;
}

void v9x_ga102_gp_entry(v9x_u32 address, v9x_u32 words, v9x_u32 entry[2])
{
    /* clc56f.h GP_ENTRY: address, then the length in dwords from bit 10;
     * main level, no wait. */
    entry[0] = address & ~3ul;
    entry[1] = words << 10;
}

v9x_u32 v9x_ga102_push_host_release(v9x_u32 *push, v9x_u32 address,
                                    v9x_u32 payload)
{
    push[0] = v9x_ga102_method(0ul, V9X_GA102_SEM_ADDR_LO, 5ul);
    push[1] = address;
    push[2] = 0ul;
    push[3] = payload;
    push[4] = 0ul;
    push[5] = V9X_GA102_SEM_RELEASE;
    return 6ul;
}

v9x_u32 v9x_ga102_push_bind(v9x_u32 *push)
{
    push[0] = v9x_ga102_method(V9X_GA102_SUBC_COPY, V9X_GA102_SET_OBJECT,
                               1ul);
    push[1] = V9X_GA102_COPY_CLASS;
    return 2ul;
}

/* The addresses, pitches and size, then the launch. length is in bytes, or
 * in pixels when the launch remaps. */
static v9x_u32 v9x_ga102_push_launch(v9x_u32 *push,
                                     const struct v9x_ga102_blt *blt,
                                     v9x_u32 length, v9x_u32 launch,
                                     v9x_u32 semaphore, v9x_u32 payload)
{
    v9x_u32 at = 0ul;

    push[at++] = v9x_ga102_method(V9X_GA102_SUBC_COPY,
                                  V9X_GA102_OFFSET_IN_UPPER, 8ul);
    push[at++] = 0ul;
    push[at++] = blt->source;
    push[at++] = 0ul;
    push[at++] = blt->dest;
    push[at++] = blt->source_pitch;
    push[at++] = blt->dest_pitch;
    push[at++] = length;
    push[at++] = blt->height;
    if (semaphore != 0ul) {
        push[at++] = v9x_ga102_method(V9X_GA102_SUBC_COPY,
                                      V9X_GA102_SET_SEMAPHORE_A, 3ul);
        push[at++] = 0ul;
        push[at++] = semaphore;
        push[at++] = payload;
        launch |= V9X_GA102_LAUNCH_SEMAPHORE;
    }
    push[at++] = v9x_ga102_method(V9X_GA102_SUBC_COPY, V9X_GA102_LAUNCH_DMA,
                                  1ul);
    push[at++] = launch;
    return at;
}

/* A fill's colour is one constant of 32 bits. */
#define V9X_GA102_FILL_BYTES_MAX     4ul

static v9x_u16 v9x_ga102_blt_valid(const struct v9x_ga102_blt *blt)
{
    if (blt == 0 || blt->width == 0ul || blt->height == 0ul) {
        return V9X_FALSE;
    }
    if (blt->bytes_per_pixel != 1ul && blt->bytes_per_pixel != 2ul &&
        blt->bytes_per_pixel != 4ul && blt->bytes_per_pixel != 8ul &&
        blt->bytes_per_pixel != 16ul) {
        return V9X_FALSE;
    }
    return V9X_TRUE;
}

v9x_u32 v9x_ga102_push_fill(v9x_u32 *push, const struct v9x_ga102_blt *blt,
                            v9x_u32 semaphore, v9x_u32 payload)
{
    struct v9x_ga102_blt fill;
    v9x_u32 at = 0ul;

    if (v9x_ga102_blt_valid(blt) == V9X_FALSE ||
        blt->bytes_per_pixel > V9X_GA102_FILL_BYTES_MAX) {
        return 0ul;
    }
    fill = *blt;
    /* No component comes from the source, but the engine is still given an
     * address it may read: the destination's. */
    fill.source = fill.dest;
    fill.source_pitch = fill.dest_pitch;

    push[at++] = v9x_ga102_method(V9X_GA102_SUBC_COPY,
                                  V9X_GA102_SET_REMAP_CONST_A, 1ul);
    push[at++] = fill.colour;
    push[at++] = v9x_ga102_method(V9X_GA102_SUBC_COPY,
                                  V9X_GA102_SET_REMAP_COMPONENTS, 1ul);
    push[at++] = V9X_GA102_REMAP_CONST_A |
                 ((fill.bytes_per_pixel - 1ul) << V9X_GA102_REMAP_SIZE_SHIFT);
    at += v9x_ga102_push_launch(push + at, &fill, fill.width,
                                V9X_GA102_LAUNCH_BASE |
                                V9X_GA102_LAUNCH_REMAP,
                                semaphore, payload);
    return at;
}

v9x_u32 v9x_ga102_push_copy(v9x_u32 *push, const struct v9x_ga102_blt *blt,
                            v9x_u32 semaphore, v9x_u32 payload)
{
    if (v9x_ga102_blt_valid(blt) == V9X_FALSE ||
        v9x_ga102_blt_overlaps(blt) != V9X_FALSE) {
        return 0ul;
    }
    return v9x_ga102_push_launch(push, blt,
                                 blt->width * blt->bytes_per_pixel,
                                 V9X_GA102_LAUNCH_BASE, semaphore, payload);
}

v9x_u16 v9x_ga102_blt_overlaps(const struct v9x_ga102_blt *blt)
{
    v9x_u32 line = blt->width * blt->bytes_per_pixel;
    v9x_u32 source_end = blt->source + (blt->height - 1ul) *
                         blt->source_pitch + line;
    v9x_u32 dest_end = blt->dest + (blt->height - 1ul) * blt->dest_pitch +
                       line;

    /* Whole spans, not rectangles: two rectangles side by side on the same
     * lines count as overlapping. The scratch path is right for them too,
     * only slower. */
    if (blt->source < dest_end && blt->dest < source_end) {
        return V9X_TRUE;
    }
    return V9X_FALSE;
}

/* The scratch's pitch, 256-byte steps: the pitches the card has run are
 * multiples of it. */
#define V9X_GA102_SCRATCH_ALIGN 256ul

v9x_u16 v9x_ga102_band(const struct v9x_ga102_blt *blt,
                       v9x_u32 scratch_bytes, v9x_u32 index,
                       struct v9x_ga102_blt *band,
                       v9x_u32 *scratch_pitch)
{
    v9x_u32 line;
    v9x_u32 lines;
    v9x_u32 first;

    if (v9x_ga102_blt_valid(blt) == V9X_FALSE ||
        blt->source_pitch != blt->dest_pitch) {
        return V9X_FALSE;
    }
    line = blt->width * blt->bytes_per_pixel;
    if (line > blt->source_pitch) {
        return V9X_FALSE;
    }
    line = (line + V9X_GA102_SCRATCH_ALIGN - 1ul) &
           ~(V9X_GA102_SCRATCH_ALIGN - 1ul);
    lines = scratch_bytes / line;
    if (lines == 0ul || index > (blt->height - 1ul) / lines) {
        return V9X_FALSE;
    }

    first = index * lines;
    if (lines > blt->height - first) {
        lines = blt->height - first;
    }
    if (blt->dest > blt->source) {
        first = blt->height - first - lines;
    }
    *band = *blt;
    band->source += first * blt->source_pitch;
    band->dest += first * blt->dest_pitch;
    band->height = lines;
    *scratch_pitch = line;
    return V9X_TRUE;
}
