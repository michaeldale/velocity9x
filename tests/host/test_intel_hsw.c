#include <stdio.h>

#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_gma.h"
#include "velocity9x/intel_hsw_wa.h"
#include "velocity9x/i9xx_pool.h"

static unsigned int failures = 0u;

#define CHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++failures; \
    } \
} while (0)

/*
 * The i5-4570 (Dell, IGD 8086:0412 rev 06, SUBSYS 05A41028), as V9XHSW
 * read it under Windows 98 on 2026-10-17: GGC 0209h (32 MB data-stolen,
 * 2 MB GTT-stolen, locked), BDSM DD200001, BGSM DD000001, MMIO F7800000,
 * a 256 MB aperture at E0000000. docs\probe\hsw-4570-config-2026-10-17.
 */
static void v9x_hsw_desktop(struct v9x_intel_hsw_config *config)
{
    config->ggc = (v9x_u16)0x0209u;
    config->bdsm = 0xdd200001ul;
    config->host_bgsm = 0xdd000001ul;
    config->bar0_low = 0xf7800004ul;
    config->bar0_high = 0ul;
    config->bar2_low = 0xe000000cul;
    config->bar2_high = 0ul;
    config->msac = (v9x_u8)0x02u; /* LHSASL: 256 MB */
}

static void test_ggc(void)
{
    struct v9x_intel_hsw_ggc ggc;

    /* The datasheet's reset value, 0028h: GMS 05h = 160 MB, GGMS 0. */
    CHECK(v9x_intel_hsw_decode_ggc(0x0028u, &ggc) == V9X_STATUS_OK);
    CHECK(ggc.gms == 5u && ggc.stolen_bytes == 160ul * 0x100000ul);
    CHECK(ggc.ggms == 0u && ggc.gtt_stolen_bytes == 0ul);
    CHECK(ggc.vga_disabled == 0u && ggc.locked == 0u);

    /* 10h is the last listed value: 512 MB. */
    CHECK(v9x_intel_hsw_decode_ggc((v9x_u16)((2u << 8) | (0x10u << 3)),
                                   &ggc) == V9X_STATUS_OK);
    CHECK(ggc.stolen_bytes == 0x20000000ul);
    CHECK(ggc.gtt_stolen_bytes == 0x00200000ul);

    /* 11h is not in the table, GGMS 3 is reserved. */
    CHECK(v9x_intel_hsw_decode_ggc((v9x_u16)(0x11u << 3), &ggc) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(ggc.stolen_bytes == 0ul);
    CHECK(v9x_intel_hsw_decode_ggc((v9x_u16)((3u << 8) | (1u << 3)),
                                   &ggc) == V9X_STATUS_UNSUPPORTED);

    CHECK(v9x_intel_hsw_decode_ggc(0x4003u, &ggc) == V9X_STATUS_OK);
    CHECK(ggc.versatile_mode != 0u && ggc.vga_disabled != 0u &&
          ggc.locked != 0u);

    CHECK(v9x_intel_hsw_decode_ggc(0u, 0) == V9X_STATUS_INVALID_ARGUMENT);
}

/*
 * The texture pool on the i5-4570 (docs\plans\intel-haswell-system-memory-
 * textures.md): its layout from the decoded config, then the Gen3 policy's
 * plan and page checks on Phase 0's numbers (docs\decisions\2026-11-19-
 * haswell-texture-pool-phase0.md: 2 GiB RAM, frames 151F2000-DB7D0000).
 */
static void test_pool_layout(void)
{
    struct v9x_intel_hsw_config config;
    struct v9x_intel_hsw_layout layout;
    struct v9x_i9xx_pool_layout pool;
    struct v9x_i9xx_pool_plan plan;

    v9x_hsw_desktop(&config);
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_pool_layout(&layout, 0x7ffff000ul, &pool) ==
          V9X_STATUS_OK);
    CHECK(pool.bsm == 0xdd200000ul);
    CHECK(pool.stolen_bytes == 0x02000000ul);
    CHECK(pool.aperture_bytes == 0x10000000ul);
    CHECK(pool.gtt_entries == 0x80000ul);
    CHECK(pool.mapped_bytes == V9X_INTEL_HSW_POOL_MAPPED_BYTES);
    CHECK(pool.ram_bytes == 0x7ffff000ul);
    /* The GTT's own 2 MB below BDSM. */
    CHECK(pool.excluded_count == 1u);
    CHECK(pool.excluded[0].base == 0xdd000000ul);
    CHECK(pool.excluded[0].bytes == 0x00200000ul);

    /* The plan Phase 0's probe printed: GMADR 32 MiB, 8,192 entries. */
    CHECK(v9x_i9xx_pool_size(&pool, &plan) == V9X_I9XX_POOL_OK);
    CHECK(plan.aperture_offset == 0x02000000ul);
    CHECK(plan.bytes == 0x02000000ul);
    CHECK(plan.first_entry == 0x2000ul);
    CHECK(plan.entry_count == 0x2000ul);
    CHECK(v9x_i9xx_pool_check_plan(&pool, &plan) == V9X_I9XX_POOL_OK);

    /* Phase 0's lowest and highest frames; the GTT's block and stolen
     * memory refused. */
    CHECK(v9x_i9xx_pool_check_page(&pool, 0x151f2000ul) ==
          V9X_I9XX_POOL_OK);
    CHECK(v9x_i9xx_pool_check_page(&pool, 0xdb7d0000ul) ==
          V9X_I9XX_POOL_OK);
    CHECK(v9x_i9xx_pool_check_page(&pool, 0xdd000000ul) ==
          V9X_I9XX_POOL_EXCLUDED);
    CHECK(v9x_i9xx_pool_check_page(&pool, 0xdd1ff000ul) ==
          V9X_I9XX_POOL_EXCLUDED);
    CHECK(v9x_i9xx_pool_check_page(&pool, 0xdd200000ul) ==
          V9X_I9XX_POOL_STOLEN);

    /* Haswell's uncached PTE below 4 GiB: frame | valid, bits 11:1 clear,
     * as the BIOS's own E1FFE=DF1FE001. */
    CHECK(v9x_i9xx_pool_pte(0xdb7d0000ul) == 0xdb7d0001ul);
    CHECK((v9x_i9xx_pool_pte(0xdb7d0000ul) & 0x00000ffeul) == 0ul);

    /* 128 MiB of RAM, no pool. */
    CHECK(v9x_intel_hsw_pool_layout(&layout, 0x08000000ul, &pool) ==
          V9X_STATUS_OK);
    CHECK(v9x_i9xx_pool_size(&pool, &plan) == V9X_I9XX_POOL_NO_RAM);

    /* 64 MB stolen: the pool would start at the 64 MiB mapping's end. */
    config.ggc = (v9x_u16)((2u << 8) | (2u << 3));
    config.bdsm = 0xdb200001ul;
    config.host_bgsm = 0xdb000001ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) == V9X_STATUS_OK);
    CHECK(v9x_intel_hsw_pool_layout(&layout, 0x7ffff000ul, &pool) ==
          V9X_STATUS_OK);
    CHECK(pool.stolen_bytes == 0x04000000ul);
    CHECK(v9x_i9xx_pool_size(&pool, &plan) == V9X_I9XX_POOL_NO_ROOM);

    /* A layout the decode refused gives no pool layout. */
    v9x_hsw_desktop(&config);
    config.host_bgsm = 0xdd100001ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_intel_hsw_pool_layout(&layout, 0x7ffff000ul, &pool) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(pool.stolen_bytes == 0ul && pool.excluded_count == 0u);
    CHECK(v9x_intel_hsw_pool_layout(0, 0x7ffff000ul, &pool) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void test_aperture(void)
{
    v9x_u32 bytes;

    CHECK(v9x_intel_hsw_aperture_bytes(0x00u, &bytes) == V9X_STATUS_OK &&
          bytes == 0x08000000ul);
    CHECK(v9x_intel_hsw_aperture_bytes(0x02u, &bytes) == V9X_STATUS_OK &&
          bytes == 0x10000000ul);
    CHECK(v9x_intel_hsw_aperture_bytes(0x06u, &bytes) == V9X_STATUS_OK &&
          bytes == 0x20000000ul);
    /* Scratch bits 7:4 do not change the size. */
    CHECK(v9x_intel_hsw_aperture_bytes(0xf2u, &bytes) == V9X_STATUS_OK &&
          bytes == 0x10000000ul);
    CHECK(v9x_intel_hsw_aperture_bytes(0x04u, &bytes) ==
          V9X_STATUS_UNSUPPORTED);
}

static void test_layout(void)
{
    struct v9x_intel_hsw_config config;
    struct v9x_intel_hsw_layout layout;

    v9x_hsw_desktop(&config);
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) == V9X_STATUS_OK);
    CHECK(layout.refused == 0u);
    CHECK(layout.mmio_base == 0xf7800000ul);
    CHECK(layout.gtt_base == 0xf7a00000ul);
    CHECK(layout.gtt_entries == 0x80000ul);
    CHECK(layout.aperture_base == 0xe0000000ul);
    CHECK(layout.aperture_bytes == 0x10000000ul);
    CHECK(layout.stolen_base == 0xdd200000ul);
    CHECK(layout.gtt_stolen_base == 0xdd000000ul);
    CHECK(layout.ggc.stolen_bytes == 0x02000000ul && layout.ggc.locked != 0u);

    /* Not reading BGSM is allowed; disagreeing with it is not. */
    config.host_bgsm = 0ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) == V9X_STATUS_OK);
    config.host_bgsm = 0xdd100001ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(layout.refused == V9X_INTEL_HSW_LAYOUT_BGSM_MISMATCH);

    /* 1 MB of GTT reaches 1 GB: enough for 512 MB, so this passes... */
    v9x_hsw_desktop(&config);
    config.ggc = (v9x_u16)((1u << 8) | (1u << 3));
    config.host_bgsm = 0xdd100001ul;
    config.msac = 0x06u;
    config.bar2_low = 0xc000000cul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) == V9X_STATUS_OK);
    CHECK(layout.gtt_entries == 0x40000ul);

    /* ...and none reaches nothing. */
    config.ggc = (v9x_u16)(1u << 3);
    config.host_bgsm = 0ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(layout.refused == V9X_INTEL_HSW_LAYOUT_GTT_TOO_SMALL);

    /* A BAR above 4 GB, an unassigned BAR0, an illegal MSAC. */
    v9x_hsw_desktop(&config);
    config.bar2_high = 0x00000004ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(layout.refused == V9X_INTEL_HSW_LAYOUT_ABOVE_4G);

    v9x_hsw_desktop(&config);
    config.bar0_low = 0x00000004ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(layout.refused == V9X_INTEL_HSW_LAYOUT_UNASSIGNED);
    CHECK(layout.gtt_base == 0ul);

    v9x_hsw_desktop(&config);
    config.msac = 0x04u;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK((layout.refused & V9X_INTEL_HSW_LAYOUT_MSAC_ILLEGAL) != 0u);

    /* A 32-bit BAR0 type is not the device the datasheet describes. */
    v9x_hsw_desktop(&config);
    config.bar0_low = 0xf7800000ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(layout.refused == V9X_INTEL_HSW_LAYOUT_BAR0_TYPE);

    /* GMS 0 with a GTT: nothing stolen to scan out of. */
    v9x_hsw_desktop(&config);
    config.ggc = (v9x_u16)(2u << 8);
    config.host_bgsm = 0ul;
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(layout.refused == V9X_INTEL_HSW_LAYOUT_NO_STOLEN);

    v9x_hsw_desktop(&config);
    config.ggc = (v9x_u16)(0x12u << 3);
    CHECK(v9x_intel_hsw_decode_layout(&config, &layout) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK((layout.refused & V9X_INTEL_HSW_LAYOUT_GMS_RESERVED) != 0u);

    CHECK(v9x_intel_hsw_decode_layout(0, &layout) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void test_pte(void)
{
    struct v9x_intel_hsw_pte pte;
    v9x_u32 raw;

    CHECK(v9x_intel_hsw_encode_pte(0x12345000ul, V9X_INTEL_HSW_CACHE_UC,
                                   &raw) == V9X_STATUS_OK);
    CHECK(raw == 0x12345001ul);
    CHECK(v9x_intel_hsw_encode_pte(0x12345000ul, V9X_INTEL_HSW_CACHE_WB_A3,
                                   &raw) == V9X_STATUS_OK);
    CHECK(raw == 0x12345801ul);
    /* 1011b, WB aged 0: bit 3 to PTE bit 11, bits 2:0 to PTE bits 3:1. */
    CHECK(v9x_intel_hsw_encode_pte(0x00001000ul, 0x0bu, &raw) ==
          V9X_STATUS_OK);
    CHECK(raw == 0x00001807ul);
    CHECK(v9x_intel_hsw_decode_pte(raw, &pte) == V9X_STATUS_OK);
    CHECK(pte.valid != 0u && pte.cache == 0x0bu);
    CHECK(pte.physical_low == 0x00001000ul && pte.physical_high == 0u);

    /* Address 38:32 in bits 10:4. */
    CHECK(v9x_intel_hsw_decode_pte(0xabcde070ul, &pte) == V9X_STATUS_OK);
    CHECK(pte.valid == 0u && pte.physical_high == 0x07u);
    CHECK(pte.physical_low == 0xabcde000ul && pte.cache == 0u);

    CHECK(v9x_intel_hsw_encode_pte(0x12345800ul, 0u, &raw) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_encode_pte(0x12345000ul, 0x10u, &raw) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_decode_pte(0ul, 0) == V9X_STATUS_INVALID_ARGUMENT);
}

static v9x_status v9x_heap(v9x_u32 stolen, v9x_u32 protected_bytes,
                           v9x_u32 mapped, v9x_u32 vbe, v9x_u32 visible,
                           struct v9x_intel_hsw_heap_plan *plan)
{
    struct v9x_intel_hsw_heap_inputs in;

    in.stolen_bytes = stolen;
    in.protected_bytes = protected_bytes;
    in.mapped_bytes = mapped;
    in.vbe_bytes = vbe;
    in.visible_bytes = visible;
    return v9x_intel_hsw_plan_heap(&in, plan);
}

static int v9x_heap_refused(const struct v9x_intel_hsw_heap_plan *plan)
{
    return plan->usable_top == 0ul && plan->reserve_offset == 0ul &&
           plan->probe_offset == 0ul && plan->heap_end == 0ul;
}

static void test_heap_plan(void)
{
    struct v9x_intel_hsw_heap_plan plan;

    /* The i5-4570: 32 MiB stolen, the top megabyte not writable, VBE's
     * 33,488,896 bytes, a 64 MiB mapping, 1024x768x32. */
    CHECK(v9x_heap(0x02000000ul, 0x00100000ul, 0x04000000ul, 0x01ff0000ul,
                   0x00300000ul, &plan) == V9X_STATUS_OK);
    CHECK(plan.usable_top == 0x01f00000ul);
    CHECK(plan.probe_offset == 0x01ef0000ul);
    CHECK(plan.reserve_offset == 0x01ca0000ul);
    CHECK(plan.heap_end == 0x01ca0000ul);
    CHECK(plan.reserve_offset + V9X_INTEL_HSW_RESERVE_BYTES ==
          plan.probe_offset);
    CHECK(plan.probe_offset + V9X_INTEL_HSW_PROBE_REGION_BYTES ==
          plan.usable_top);

    /* 64 MiB stolen, as the tester's 4F00h figure suggests. */
    CHECK(v9x_heap(0x04000000ul, 0x00100000ul, 0x04000000ul, 0x03ff0000ul,
                   0x00300000ul, &plan) == V9X_STATUS_OK);
    CHECK(plan.usable_top == 0x03f00000ul);
    CHECK(plan.heap_end == 0x03ca0000ul);

    /* A larger protected range moves everything down with it. */
    CHECK(v9x_heap(0x02000000ul, 0x00400000ul, 0x04000000ul, 0ul,
                   0x00300000ul, &plan) == V9X_STATUS_OK);
    CHECK(plan.usable_top == 0x01c00000ul);
    CHECK(plan.heap_end == 0x019a0000ul);

    /* None protected (the register reports nothing). */
    CHECK(v9x_heap(0x02000000ul, 0ul, 0x04000000ul, 0ul, 0x00300000ul,
                   &plan) == V9X_STATUS_OK);
    CHECK(plan.usable_top == 0x02000000ul);

    /* The mapping is smaller than stolen: it sets the top. */
    CHECK(v9x_heap(0x08000000ul, 0x00100000ul, 0x04000000ul, 0ul,
                   0x00300000ul, &plan) == V9X_STATUS_OK);
    CHECK(plan.usable_top == 0x04000000ul);
    CHECK(plan.heap_end == 0x03da0000ul);

    /* VBE claims less than either: it sets the top. */
    CHECK(v9x_heap(0x02000000ul, 0x00100000ul, 0x04000000ul, 0x01000000ul,
                   0x00300000ul, &plan) == V9X_STATUS_OK);
    CHECK(plan.usable_top == 0x01000000ul);

    /* A protected size off the 64 KB grid rounds the top down. */
    CHECK(v9x_heap(0x02000000ul, 0x00041000ul, 0x04000000ul, 0ul,
                   0x00300000ul, &plan) == V9X_STATUS_OK);
    CHECK(plan.usable_top == 0x01fb0000ul);
    CHECK(plan.reserve_offset == 0x01d50000ul);

    /* The desktop: one 64 KB block of heap is accepted, none refused. */
    CHECK(v9x_heap(0x00400000ul, 0x00100000ul, 0x04000000ul, 0ul,
                   0x00090000ul, &plan) == V9X_STATUS_OK);
    CHECK(plan.heap_end == 0x000a0000ul);
    CHECK(v9x_heap(0x00400000ul, 0x00100000ul, 0x04000000ul, 0ul,
                   0x000a0000ul, &plan) == V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_heap_refused(&plan));

    /* A top below the reserve and probe region does not wrap. */
    CHECK(v9x_heap(0x02000000ul, 0ul, 0x04000000ul, 0x00020000ul,
                   0x00001000ul, &plan) == V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_heap_refused(&plan));

    /* Protected is all of stolen, or more. */
    CHECK(v9x_heap(0x02000000ul, 0x02000000ul, 0x04000000ul, 0ul,
                   0x00300000ul, &plan) == V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_heap_refused(&plan));

    /* Zero where a size is required, and null pointers. */
    CHECK(v9x_heap(0ul, 0ul, 0x04000000ul, 0ul, 0x00300000ul, &plan) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_heap_refused(&plan));
    CHECK(v9x_heap(0x02000000ul, 0ul, 0ul, 0ul, 0x00300000ul, &plan) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_heap(0x02000000ul, 0ul, 0x04000000ul, 0ul, 0ul, &plan) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_heap(0x02000000ul, 0ul, 0x04000000ul, 0ul, 0x00300000ul, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_plan_heap(0, &plan) == V9X_STATUS_INVALID_ARGUMENT);
}

static void test_protected_bytes(void)
{
    v9x_u32 bytes;

    /* The i5-4570, 2026-10-20: BDSM DD200001, 32 MiB, 1082C0h DF100017. */
    CHECK(v9x_intel_hsw_protected_bytes(0xdd200001ul, 0x02000000ul,
                                        0xdf100017ul, &bytes) ==
          V9X_STATUS_OK);
    CHECK(bytes == 0x00100000ul);

    /* The low bits are not read: only the base sets the size. */
    CHECK(v9x_intel_hsw_protected_bytes(0xdd200001ul, 0x02000000ul,
                                        0xdf1ffffful, &bytes) ==
          V9X_STATUS_OK);
    CHECK(bytes == 0x00100000ul);

    /* Not enabled: nothing protected. */
    CHECK(v9x_intel_hsw_protected_bytes(0xdd200001ul, 0x02000000ul,
                                        0xdf100016ul, &bytes) ==
          V9X_STATUS_OK);
    CHECK(bytes == 0ul);

    /* 64 MiB stolen with the same megabyte at its top. */
    CHECK(v9x_intel_hsw_protected_bytes(0xdc000001ul, 0x04000000ul,
                                        0xdff00001ul, &bytes) ==
          V9X_STATUS_OK);
    CHECK(bytes == 0x00100000ul);

    /* A base at the bottom of stolen protects all of it; the heap plan
     * refuses that, not this decode. */
    CHECK(v9x_intel_hsw_protected_bytes(0xdd200001ul, 0x02000000ul,
                                        0xdd200001ul, &bytes) ==
          V9X_STATUS_OK);
    CHECK(bytes == 0x02000000ul);

    /* A base below stolen or at its top is not understood. */
    CHECK(v9x_intel_hsw_protected_bytes(0xdd200001ul, 0x02000000ul,
                                        0xdd100001ul, &bytes) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(bytes == 0ul);
    CHECK(v9x_intel_hsw_protected_bytes(0xdd200001ul, 0x02000000ul,
                                        0xdf200001ul, &bytes) ==
          V9X_STATUS_UNSUPPORTED);

    /* Stolen memory that would wrap past 4 GB. */
    CHECK(v9x_intel_hsw_protected_bytes(0xfff00001ul, 0x00200000ul,
                                        0xfff00001ul, &bytes) ==
          V9X_STATUS_UNSUPPORTED);

    CHECK(v9x_intel_hsw_protected_bytes(0xdd200001ul, 0ul, 0xdf100017ul,
                                        &bytes) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_intel_hsw_protected_bytes(0xdd200001ul, 0x02000000ul,
                                        0xdf100017ul, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

#define HSW V9X_INTEL_HSW_RPS_CHIP_HASWELL
#define IVB V9X_INTEL_HSW_RPS_CHIP_IVYBRIDGE
#define SNB V9X_INTEL_HSW_RPS_CHIP_SANDYBRIDGE

static void test_rps_request(void)
{
    v9x_u32 request;

    /* The i5-4570, 2026-11-14: RP_STATE_CAP 00040717 (RP0 1150, RP1 350,
     * RPn 200 MHz); RP0 is asked for, in RPNSWREQ's 31:24. */
    CHECK(v9x_intel_hsw_rps_request(HSW, 0x00040717ul, &request) ==
          V9X_STATUS_OK);
    CHECK(request == 0x17000000ul);

    /* Bits above RPn are not read. */
    CHECK(v9x_intel_hsw_rps_request(HSW, 0xff040717ul, &request) ==
          V9X_STATUS_OK);
    CHECK(request == 0x17000000ul);

    /* RP0 equal to RPn is a part with one clock: still asked for. */
    CHECK(v9x_intel_hsw_rps_request(HSW, 0x00040404ul, &request) ==
          V9X_STATUS_OK);
    CHECK(request == 0x04000000ul);

    /* A GT asleep or gone reads 0 or all ones: nothing asked for. */
    CHECK(v9x_intel_hsw_rps_request(HSW, 0ul, &request) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(request == 0ul);
    CHECK(v9x_intel_hsw_rps_request(HSW, 0xfffffffful, &request) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(request == 0ul);

    /* Out of order, a zero RPn, or an RP0 RPSTAT1's 7-bit field cannot
     * report: not understood. */
    CHECK(v9x_intel_hsw_rps_request(HSW, 0x00170704ul, &request) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_intel_hsw_rps_request(HSW, 0x00041707ul, &request) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_intel_hsw_rps_request(HSW, 0x00000717ul, &request) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(v9x_intel_hsw_rps_request(HSW, 0x00040780ul, &request) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(request == 0ul);

    CHECK(v9x_intel_hsw_rps_request(HSW, 0x00040717ul, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* Ivy Bridge: the same cap layout, RP0 in RPNSWREQ's 31:25 (i915's
     * GEN6_FREQUENCY); an HD 4000 cap of RP0 1150, RP1 650, RPn 350 MHz. */
    CHECK(v9x_intel_hsw_rps_request(IVB, 0x00070d17ul, &request) ==
          V9X_STATUS_OK);
    CHECK(request == 0x2e000000ul);
    CHECK(v9x_intel_hsw_rps_request(IVB, 0ul, &request) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(request == 0ul);

    /* Sandy Bridge: i915 asks with GEN6_FREQUENCY, as on Ivy Bridge. The
     * cap is the i3-2105's rated 850 and 1100 MHz over a 350 MHz RPn,
     * not a reading: M-NZHWBR's cap is unmeasured. */
    CHECK(v9x_intel_hsw_rps_request(SNB, 0x00071116ul, &request) ==
          V9X_STATUS_OK);
    CHECK(request == 0x2c000000ul);
    CHECK(v9x_intel_hsw_rps_request(SNB, 0xfffffffful, &request) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(request == 0ul);

    /* A chip none names: nothing asked for. */
    CHECK(v9x_intel_hsw_rps_request(3ul, 0x00040717ul, &request) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(request == 0ul);

    /* RPSTAT1 as read on the i5-4570: BIOS 400 MHz, then 1150 granted. */
    CHECK(v9x_intel_hsw_rps_actual_mhz(0x00040400ul) == 400ul);
    CHECK(v9x_intel_hsw_rps_actual_mhz(0x00048b88ul) == 1150ul);
    CHECK(v9x_intel_hsw_rps_actual_mhz(0x00040b88ul) == 1150ul);
    CHECK(v9x_intel_hsw_rps_request_mhz(0x17000000ul) == 1150ul);
    CHECK(v9x_intel_hsw_rps_request_mhz(0x08000000ul) == 400ul);

    /* MC_BIOS_REQ/DATA: DDR3-1600 at either reference, DDR3-1333's
     * 666.667 MHz rounded, and each way the pair is refused. */
    CHECK(v9x_intel_hsw_memory_khz(0x00000006ul, 0x00000006ul) == 800000ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000005ul, 0x00000005ul) == 666667ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000004ul, 0x00000004ul) == 533333ul);
    CHECK(v9x_intel_hsw_memory_khz(0x0000000aul, 0x0000000aul) == 1333333ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000018ul, 0x00000008ul) == 800000ul);
    CHECK(v9x_intel_hsw_memory_khz(0x0000001cul, 0x0000000cul) == 1200000ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000006ul, 0x00000005ul) == 0ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000026ul, 0x00000006ul) == 0ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000006ul, 0xfffffffful) == 0ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000002ul, 0x00000002ul) == 0ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000016ul, 0x00000006ul) == 0ul);
    CHECK(v9x_intel_hsw_memory_khz(0x00000000ul, 0x00000000ul) == 0ul);
    /* Each chip's decode refuses the other's 100 MHz reference bit:
     * Haswell's rejects Ivy Bridge's bit 8, Ivy Bridge's rejects bit 4. */
    CHECK(v9x_intel_hsw_memory_khz(0x0000010aul, 0x0000010aul) == 0ul);
    CHECK(v9x_intel_hsw_ivb_memory_khz(0x00000018ul, 0x00000008ul) == 0ul);

    /* Ivy Bridge, as read on a desktop HD 4000: RPSTAT1 41707h is RP0's
     * 1150 MHz at 14:8, and MC_BIOS 10Ah is ratio 10 at the 100 MHz
     * reference, DDR3-2000. */
    CHECK(v9x_intel_hsw_ivb_rps_actual_mhz(0x00041707ul) == 1150ul);
    CHECK(v9x_intel_hsw_ivb_rps_actual_mhz(0x00000800ul) == 400ul);
    CHECK(v9x_intel_hsw_ivb_memory_khz(0x0000010aul, 0x0000010aul) == 1000000ul);
    CHECK(v9x_intel_hsw_ivb_memory_khz(0x00000108ul, 0x00000008ul) == 800000ul);
    CHECK(v9x_intel_hsw_ivb_memory_khz(0x00000006ul, 0x00000006ul) == 800000ul);
    CHECK(v9x_intel_hsw_ivb_memory_khz(0x0000010aul, 0x00000009ul) == 0ul);
    CHECK(v9x_intel_hsw_ivb_memory_khz(0x8000010aul, 0x0000010aul) == 0ul);
    CHECK(v9x_intel_hsw_ivb_memory_khz(0x00000106ul, 0x00000006ul) == 0ul);
}

/* The Gen7 workaround lists against i915 v6.6's values, and the write each
 * kind makes (docs\issues\2026-12-04-ivb-3dmark99-fill-rate-hang.md). */
static const struct v9x_intel_hsw_wa *find_wa(const struct v9x_intel_hsw_wa *list,
                                              v9x_u32 count, v9x_u32 offset)
{
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        if (list[index].offset == offset) {
            return &list[index];
        }
    }
    return 0;
}

static void test_workarounds(void)
{
    struct v9x_intel_hsw_wa list[V9X_INTEL_HSW_WA_MAX];
    const struct v9x_intel_hsw_wa *wa;
    v9x_u32 count;
    v9x_u32 index;
    static const v9x_u32 ids[] = {
        0x0152ul, 0x0156ul,                     /* Ivy Bridge GT1 */
        0x0162ul, 0x0166ul, 0x0a0eul, 0x0126ul  /* not */
    };

    /* Ivy Bridge GT2, the HD 4000: the render-hang entries. */
    count = v9x_intel_hsw_workarounds(V9X_INTEL_HSW_WA_IVYBRIDGE, 0u, list,
                                      V9X_INTEL_HSW_WA_MAX);
    CHECK(count == 18ul);
    wa = find_wa(list, count, 0x7010ul);   /* COMMON_SLICE_CHICKEN1 */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0xfffffffful) == 0x04000000ul);
    wa = find_wa(list, count, 0x7000ul);   /* CACHE_MODE_0: RC op flush off */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0ul) == 0x00010000ul);
    wa = find_wa(list, count, 0xb01cul);   /* L3CNTLREG1 */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0ul) == 0x3c47ff8cul);
    wa = find_wa(list, count, 0xb030ul);
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0ul) == 0x20000000ul);
    wa = find_wa(list, count, 0xb034ul);   /* L3SQCREG4: bit 27 cleared */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0x08000001ul) == 0x00000001ul);
    wa = find_wa(list, count, 0x20a0ul);   /* FF_THREAD_MODE: dispatch HW */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0x00077ffful) == 0x00000f8ful);
    wa = find_wa(list, count, 0x7008ul);   /* GT_MODE: WIZ hashing 16x4 */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0ul) == 0x02800200ul);
    wa = find_wa(list, count, 0x229cul);   /* RING_MODE_GEN7 */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0ul) == 0x28002800ul);
    wa = find_wa(list, count, 0x900cul);   /* SNPCR: medium */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0x00600010ul) == 0x00200010ul);
    CHECK(find_wa(list, count, 0xf4f4ul) != 0);   /* GT2's second DOP */
    CHECK(find_wa(list, count, 0xe100ul) == 0);   /* GT1's only */
    CHECK(find_wa(list, count, 0xb038ul) == 0);   /* Haswell's only */

    /* Ivy Bridge GT1, the HD 2500. */
    count = v9x_intel_hsw_workarounds(V9X_INTEL_HSW_WA_IVYBRIDGE, 1u, list,
                                      V9X_INTEL_HSW_WA_MAX);
    CHECK(count == 18ul);
    CHECK(find_wa(list, count, 0xe100ul) != 0);
    CHECK(find_wa(list, count, 0xf4f4ul) == 0);

    /* Which ids are that GT1: the desktop's and the laptop's, not GT2's. */
    for (index = 0ul; index < sizeof(ids) / sizeof(ids[0]); ++index) {
        CHECK((V9X_INTEL_IS_IVB_GT1(ids[index]) != 0) == (index < 2ul));
    }

    /* Haswell, the HD 4600: the common six and its own, the PSD's single
     * port dispatch among them in both half slices (2026-12-21). */
    count = v9x_intel_hsw_workarounds(V9X_INTEL_HSW_WA_HASWELL, 0u, list,
                                      V9X_INTEL_HSW_WA_MAX);
    CHECK(count == 14ul);
    wa = find_wa(list, count, 0xe100ul);
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0ul) == 0x00080008ul);
    wa = find_wa(list, count, 0xf100ul);
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0ul) == 0x00080008ul);
    wa = find_wa(list, count, 0x20a0ul);   /* VS ref count FFME cleared */
    CHECK(wa != 0 && v9x_intel_hsw_wa_value(wa, 0x0000ffffu) == 0x00007ffful);
    CHECK(find_wa(list, count, 0x7010ul) == 0);

    /* Unknown chip, short list: nothing. */
    CHECK(v9x_intel_hsw_workarounds(7u, 0u, list,
                                    V9X_INTEL_HSW_WA_MAX) == 0ul);
    CHECK(v9x_intel_hsw_workarounds(V9X_INTEL_HSW_WA_IVYBRIDGE, 0u, list,
                                    4ul) == 0ul);

    /* Read-back: masked and RMW by their bits, WRITE whole. */
    wa = find_wa(list, count, 0x209cul);   /* MI_MODE async flip perf off */
    CHECK(wa != 0 && v9x_intel_hsw_wa_holds(wa, 0x00004000ul) == V9X_TRUE);
    CHECK(wa != 0 && v9x_intel_hsw_wa_holds(wa, 0x00000000ul) == V9X_FALSE);
}

unsigned int v9x_run_intel_hsw_tests(void)
{
    failures = 0u;
    test_workarounds();
    test_ggc();
    test_aperture();
    test_layout();
    test_pool_layout();
    test_pte();
    test_heap_plan();
    test_protected_bytes();
    test_rps_request();
    return failures;
}
