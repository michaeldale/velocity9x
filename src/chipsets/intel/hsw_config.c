/*
 * Haswell (Gen7.5) configuration-space decode. Pure arithmetic over words
 * read elsewhere; see include\velocity9x\intel_hsw.h for the sources and
 * for why this is not the Gen3 decode.
 */
#include "velocity9x/intel_hsw.h"
#include "velocity9x/i9xx_pool.h"
#include "velocity9x/leaf16.h"

/* GGMS 0, 1 and 2 are 0, 1 and 2 MB; 3 is reserved (datasheet 3.1.13). */
#define V9X_INTEL_HSW_GGMS_RESERVED ((v9x_u16)3u)
#define V9X_INTEL_HSW_ONE_MB        ((v9x_u32)0x00100000ul)

v9x_status V9X_I9XX_FAR v9x_intel_hsw_decode_ggc(
    v9x_u16 ggc, struct v9x_intel_hsw_ggc *out)
{
    v9x_u16 gms;
    v9x_u16 ggms;

    if (out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    gms = (v9x_u16)((ggc >> V9X_INTEL_HSW_GGC_GMS_SHIFT) &
                    V9X_INTEL_HSW_GGC_GMS_MASK);
    ggms = (v9x_u16)((ggc >> V9X_INTEL_HSW_GGC_GGMS_SHIFT) &
                     V9X_INTEL_HSW_GGC_GGMS_MASK);

    out->gms = gms;
    out->ggms = ggms;
    out->vga_disabled = (v9x_u16)((ggc & V9X_INTEL_HSW_GGC_IVD) != 0u);
    out->locked = (v9x_u16)((ggc & V9X_INTEL_HSW_GGC_LOCK) != 0u);
    out->versatile_mode = (v9x_u16)((ggc & V9X_INTEL_HSW_GGC_VAMEN) != 0u);
    out->stolen_bytes = 0ul;
    out->gtt_stolen_bytes = 0ul;

    /*
     * The datasheet lists 00h to 10h and nothing above. A BIOS that wrote
     * 11h has either a table this document does not describe or a bug, and
     * guessing "17 * 32 MB" would place the GTT-stolen block wrongly.
     */
    if (gms > V9X_INTEL_HSW_GGC_GMS_MAX) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (ggms == V9X_INTEL_HSW_GGMS_RESERVED) {
        return V9X_STATUS_UNSUPPORTED;
    }

    out->stolen_bytes = (v9x_u32)gms * V9X_INTEL_HSW_GMS_UNIT_BYTES;
    out->gtt_stolen_bytes = (v9x_u32)ggms * V9X_INTEL_HSW_ONE_MB;
    return V9X_STATUS_OK;
}

v9x_status V9X_I9XX_FAR v9x_intel_hsw_aperture_bytes(
    v9x_u8 msac, v9x_u32 *bytes)
{
    v9x_u8 size;

    if (bytes == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* LHSASH:LHSASL. 10b is "Illegal Programming" in Vol 12, not a size. */
    size = (v9x_u8)((msac >> V9X_INTEL_HSW_MSAC_SIZE_SHIFT) &
                    V9X_INTEL_HSW_MSAC_SIZE_MASK);
    if (size == 0u) {
        *bytes = 0x08000000ul;
        return V9X_STATUS_OK;
    }
    if (size == 1u) {
        *bytes = 0x10000000ul;
        return V9X_STATUS_OK;
    }
    if (size == 3u) {
        *bytes = 0x20000000ul;
        return V9X_STATUS_OK;
    }

    *bytes = 0ul;
    return V9X_STATUS_UNSUPPORTED;
}

v9x_status V9X_I9XX_FAR v9x_intel_hsw_decode_layout(
    const struct v9x_intel_hsw_config *config,
    struct v9x_intel_hsw_layout *out)
{
    v9x_u32 gtt_reach;

    if (config == 0 || out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    out->refused = 0u;
    out->mmio_base = 0ul;
    out->gtt_base = 0ul;
    out->gtt_entries = 0ul;
    out->aperture_base = 0ul;
    out->aperture_bytes = 0ul;
    out->stolen_base = 0ul;
    out->gtt_stolen_base = 0ul;

    if (v9x_intel_hsw_decode_ggc(config->ggc, &out->ggc) != V9X_STATUS_OK) {
        if (out->ggc.gms > V9X_INTEL_HSW_GGC_GMS_MAX) {
            out->refused |= V9X_INTEL_HSW_LAYOUT_GMS_RESERVED;
        }
        if (out->ggc.ggms == V9X_INTEL_HSW_GGMS_RESERVED) {
            out->refused |= V9X_INTEL_HSW_LAYOUT_GGMS_RESERVED;
        }
    }
    if (out->ggc.stolen_bytes == 0ul && out->refused == 0u) {
        out->refused |= V9X_INTEL_HSW_LAYOUT_NO_STOLEN;
    }

    /*
     * Both BARs are 64-bit by definition (MEMTYP 10b). A 32-bit type here
     * would mean this is not the device the datasheet describes; a nonzero
     * high dword puts it where a Windows 98 linear address cannot reach.
     */
    if ((config->bar0_low & V9X_INTEL_HSW_BAR_TYPE_MASK) !=
        V9X_INTEL_HSW_BAR_MEM64) {
        out->refused |= V9X_INTEL_HSW_LAYOUT_BAR0_TYPE;
    }
    if ((config->bar2_low & V9X_INTEL_HSW_BAR_TYPE_MASK) !=
        V9X_INTEL_HSW_BAR_MEM64) {
        out->refused |= V9X_INTEL_HSW_LAYOUT_BAR2_TYPE;
    }
    if (config->bar0_high != 0ul || config->bar2_high != 0ul) {
        out->refused |= V9X_INTEL_HSW_LAYOUT_ABOVE_4G;
    }

    out->mmio_base = config->bar0_low & V9X_INTEL_HSW_GTTMMADR_MASK;
    if (out->mmio_base != 0ul) {
        out->gtt_base = out->mmio_base + V9X_INTEL_HSW_GTT_OFFSET;
    }

    if (v9x_intel_hsw_aperture_bytes(config->msac, &out->aperture_bytes) !=
        V9X_STATUS_OK) {
        out->refused |= V9X_INTEL_HSW_LAYOUT_MSAC_ILLEGAL;
    } else {
        out->aperture_base = config->bar2_low &
                             ~(out->aperture_bytes - 1ul);
    }

    if (out->mmio_base == 0ul || out->aperture_base == 0ul) {
        out->refused |= V9X_INTEL_HSW_LAYOUT_UNASSIGNED;
    }

    /*
     * Every aperture page needs a PTE. GGMS bytes / 4 entries, each mapping
     * 4 KB: 2 MB of GTT reaches 2 GB, 1 MB reaches 1 GB, 0 reaches nothing.
     */
    out->gtt_entries = out->ggc.gtt_stolen_bytes / V9X_INTEL_HSW_PTE_BYTES;
    gtt_reach = out->gtt_entries * V9X_INTEL_HSW_PAGE_BYTES;
    if (out->gtt_entries == 0ul || gtt_reach < out->aperture_bytes) {
        out->refused |= V9X_INTEL_HSW_LAYOUT_GTT_TOO_SMALL;
    }

    out->stolen_base = config->bdsm & V9X_INTEL_HSW_BASE_MASK;
    if (out->stolen_base >= out->ggc.gtt_stolen_bytes) {
        out->gtt_stolen_base = out->stolen_base - out->ggc.gtt_stolen_bytes;
    }

    /*
     * A second, independent number for the same fact: the host bridge's
     * BGSM, which the BIOS computed from the same GGC. Zero means the
     * caller did not read it, not that it is zero.
     */
    if (config->host_bgsm != 0ul &&
        (config->host_bgsm & V9X_INTEL_HSW_BASE_MASK) !=
            out->gtt_stolen_base) {
        out->refused |= V9X_INTEL_HSW_LAYOUT_BGSM_MISMATCH;
    }

    if (out->refused != 0u) {
        return V9X_STATUS_UNSUPPORTED;
    }
    return V9X_STATUS_OK;
}

v9x_status V9X_I9XX_FAR v9x_intel_hsw_decode_pte(
    v9x_u32 raw, struct v9x_intel_hsw_pte *out)
{
    if (out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    out->valid = (v9x_u8)((raw & V9X_INTEL_HSW_PTE_VALID) != 0ul);
    out->physical_low = raw & V9X_INTEL_HSW_PTE_PAGE_MASK;
    out->physical_high = (v9x_u8)((raw & V9X_INTEL_HSW_PTE_HIGH_MASK) >>
                                  V9X_INTEL_HSW_PTE_HIGH_SHIFT);
    out->cache = (v9x_u8)((raw & V9X_INTEL_HSW_PTE_CC20_MASK) >> 1);
    if ((raw & V9X_INTEL_HSW_PTE_CC3) != 0ul) {
        out->cache = (v9x_u8)(out->cache | 0x8u);
    }
    return V9X_STATUS_OK;
}

v9x_status V9X_I9XX_FAR v9x_intel_hsw_encode_pte(
    v9x_u32 physical, v9x_u8 cache, v9x_u32 *raw)
{
    v9x_u32 value;

    if (raw == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if ((physical & ~V9X_INTEL_HSW_PTE_PAGE_MASK) != 0ul ||
        (cache & (v9x_u8)~V9X_INTEL_HSW_CACHE_MASK) != 0u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* Address 38:32 stays zero: the caller's physical is 32-bit. */
    value = physical | V9X_INTEL_HSW_PTE_VALID;
    value |= ((v9x_u32)(cache & 0x7u)) << 1;
    if ((cache & 0x8u) != 0u) {
        value |= V9X_INTEL_HSW_PTE_CC3;
    }
    *raw = value;
    return V9X_STATUS_OK;
}

v9x_status V9X_I9XX_FAR v9x_intel_hsw_plan_heap(
    const struct v9x_intel_hsw_heap_inputs *in,
    struct v9x_intel_hsw_heap_plan *out)
{
    v9x_u32 top;
    v9x_u32 carved;

    if (out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    out->usable_top = 0ul;
    out->reserve_offset = 0ul;
    out->probe_offset = 0ul;
    out->heap_end = 0ul;
    if (in == 0 || in->stolen_bytes == 0ul || in->mapped_bytes == 0ul ||
        in->visible_bytes == 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (in->protected_bytes >= in->stolen_bytes) {
        return V9X_STATUS_UNSUPPORTED;
    }

    /*
     * The lowest of the three ceilings. VBE's figure is last and optional:
     * on the 4570 it counts the protected megabyte, so it is never the
     * only bound, but a BIOS that claims less than stolen memory is taken
     * at its word.
     */
    top = in->stolen_bytes - in->protected_bytes;
    if (in->mapped_bytes < top) {
        top = in->mapped_bytes;
    }
    if (in->vbe_bytes != 0ul && in->vbe_bytes < top) {
        top = in->vbe_bytes;
    }
    top &= ~(V9X_INTEL_HSW_HEAP_ALIGN - 1ul);

    /* The reserve and the probe region come off the top; the heap must
     * keep at least one block above the desktop. */
    carved = V9X_INTEL_HSW_RESERVE_BYTES + V9X_INTEL_HSW_PROBE_REGION_BYTES;
    if (top < carved || top - carved <= in->visible_bytes) {
        return V9X_STATUS_UNSUPPORTED;
    }

    out->usable_top = top;
    out->probe_offset = top - V9X_INTEL_HSW_PROBE_REGION_BYTES;
    out->reserve_offset = top - carved;
    out->heap_end = out->reserve_offset;
    return V9X_STATUS_OK;
}

v9x_status V9X_I9XX_FAR v9x_intel_hsw_protected_bytes(
    v9x_u32 bdsm, v9x_u32 stolen_bytes, v9x_u32 reserved_reg,
    v9x_u32 *protected_bytes)
{
    v9x_u32 stolen_base;
    v9x_u32 stolen_top;
    v9x_u32 base;

    if (protected_bytes == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *protected_bytes = 0ul;
    if (stolen_bytes == 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if ((reserved_reg & V9X_INTEL_HSW_STOLEN_RSVD_ENABLE) == 0ul) {
        return V9X_STATUS_OK;
    }

    stolen_base = bdsm & V9X_INTEL_HSW_BASE_MASK;
    stolen_top = stolen_base + stolen_bytes;
    if (stolen_top < stolen_base) {
        return V9X_STATUS_UNSUPPORTED;
    }
    base = reserved_reg & V9X_INTEL_HSW_STOLEN_RSVD_BASE_MASK;
    if (base < stolen_base || base >= stolen_top) {
        return V9X_STATUS_UNSUPPORTED;
    }
    *protected_bytes = stolen_top - base;
    return V9X_STATUS_OK;
}

v9x_status V9X_I9XX_FAR v9x_intel_hsw_rps_request(v9x_u32 chip,
                                                  v9x_u32 rp_state_cap,
                                                  v9x_u32 *request)
{
    v9x_u32 rp0;
    v9x_u32 rp1;
    v9x_u32 rpn;

    if (request == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *request = 0ul;
    if (chip != V9X_INTEL_HSW_RPS_CHIP_HASWELL &&
        chip != V9X_INTEL_HSW_RPS_CHIP_IVYBRIDGE &&
        chip != V9X_INTEL_HSW_RPS_CHIP_SANDYBRIDGE) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    rp0 = rp_state_cap & 0xfful;
    rp1 = (rp_state_cap >> 8) & 0xfful;
    rpn = (rp_state_cap >> 16) & 0xfful;
    if (rpn == 0ul || rp1 < rpn || rp0 < rp1 ||
        rp0 > V9X_INTEL_HSW_RPS_CAGF_MASK) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (chip != V9X_INTEL_HSW_RPS_CHIP_HASWELL) {
        /* Ivy Bridge and Sandy Bridge: GEN6_FREQUENCY. */
        *request = rp0 << V9X_INTEL_IVB_RPS_REQ_SHIFT;
        return V9X_STATUS_OK;
    }
    *request = rp0 << V9X_INTEL_HSW_RPS_REQ_SHIFT;
    return V9X_STATUS_OK;
}

/*
 * Units to MHz in 16 bits: at most 255 x 50, and a 32-bit multiply in the
 * 16-bit driver is a near call to __U4M in _TEXT, which HSWCODE cannot
 * reach (wlink E2052; include\velocity9x\leaf16.h).
 */
static v9x_u32 v9x_intel_hsw_rps_mhz(v9x_u32 units)
{
    unsigned short small = (unsigned short)(units & 0xfful);

    return (v9x_u32)(unsigned short)(small *
                                     (unsigned short)V9X_INTEL_HSW_RPS_MHZ_UNIT);
}

v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_rps_actual_mhz(v9x_u32 rpstat1)
{
    return v9x_intel_hsw_rps_mhz((rpstat1 >> V9X_INTEL_HSW_RPS_CAGF_SHIFT) &
                                 V9X_INTEL_HSW_RPS_CAGF_MASK);
}

v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_ivb_rps_actual_mhz(v9x_u32 rpstat1)
{
    return v9x_intel_hsw_rps_mhz((rpstat1 >> V9X_INTEL_IVB_RPS_CAGF_SHIFT) &
                                 V9X_INTEL_HSW_RPS_CAGF_MASK);
}

v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_rps_request_mhz(v9x_u32 rpnswreq)
{
    return v9x_intel_hsw_rps_mhz((rpnswreq >> V9X_INTEL_HSW_RPS_REQ_SHIFT) &
                                 V9X_INTEL_HSW_RPS_REQ_MASK);
}

#define V9X_INTEL_HSW_MC_RATIO_MASK  0x0ful
#define V9X_INTEL_HSW_MC_REF_100     0x10ul
#define V9X_INTEL_IVB_MC_REF_100     0x100ul
#define V9X_INTEL_HSW_MC_100_MIN     7u
#define V9X_INTEL_HSW_MC_100_MAX     12u
#define V9X_INTEL_HSW_MC_133_MIN     3u
#define V9X_INTEL_HSW_MC_133_MAX     10u

/*
 * In 16-bit operations only, as v9x_intel_hsw_rps_mhz above: HSWCODE cannot
 * reach __U4M or __U4D. 133.33 MHz is 400/3 MHz, so the clock in kHz is
 * (ratio x 400 x 1000 + 1) / 3, rounded: the whole MHz part, then the
 * remainder's thirds of a MHz. REF_100 is the chip's reference bit.
 */
static v9x_u32 v9x_intel_mc_bios_khz(v9x_u32 request, v9x_u32 data,
                                     v9x_u32 ref_100)
{
    unsigned short ratio = (unsigned short)(data & V9X_INTEL_HSW_MC_RATIO_MASK);
    unsigned short thirds;

    if ((request & ~(ref_100 | V9X_INTEL_HSW_MC_RATIO_MASK)) != 0ul ||
        data == 0xfffffffful ||
        (request & V9X_INTEL_HSW_MC_RATIO_MASK) != (v9x_u32)ratio) {
        return 0ul;
    }
    if ((request & ref_100) != 0ul) {
        if (ratio < V9X_INTEL_HSW_MC_100_MIN || ratio > V9X_INTEL_HSW_MC_100_MAX) {
            return 0ul;
        }
        return V9X_LEAF_MUL16(ratio * 100u, 1000u);
    }
    if (ratio < V9X_INTEL_HSW_MC_133_MIN || ratio > V9X_INTEL_HSW_MC_133_MAX) {
        return 0ul;
    }
    thirds = (unsigned short)(ratio * 400u);
    return V9X_LEAF_MUL16(thirds / 3u, 1000u) +
           (v9x_u32)(unsigned short)(((thirds % 3u) * 1000u + 1u) / 3u);
}

v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_memory_khz(v9x_u32 request,
                                              v9x_u32 data)
{
    return v9x_intel_mc_bios_khz(request, data, V9X_INTEL_HSW_MC_REF_100);
}

v9x_u32 V9X_I9XX_FAR v9x_intel_hsw_ivb_memory_khz(v9x_u32 request,
                                              v9x_u32 data)
{
    return v9x_intel_mc_bios_khz(request, data, V9X_INTEL_IVB_MC_REF_100);
}

v9x_status V9X_I9XX_FAR v9x_intel_hsw_pool_layout(
    const struct v9x_intel_hsw_layout *layout, v9x_u32 ram_bytes,
    struct v9x_i9xx_pool_layout *out)
{
    v9x_u16 index;

    if (layout == 0 || out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    out->bsm = 0ul;
    out->stolen_bytes = 0ul;
    out->aperture_bytes = 0ul;
    out->gtt_entries = 0ul;
    out->mapped_bytes = 0ul;
    out->ram_bytes = 0ul;
    out->excluded_count = 0u;
    for (index = 0u; index < V9X_I9XX_POOL_MAX_EXCLUDED; ++index) {
        out->excluded[index].base = 0ul;
        out->excluded[index].bytes = 0ul;
    }
    if (layout->refused != 0u) {
        return V9X_STATUS_UNSUPPORTED;
    }

    out->bsm = layout->stolen_base;
    out->stolen_bytes = layout->ggc.stolen_bytes;
    out->aperture_bytes = layout->aperture_bytes;
    out->gtt_entries = layout->gtt_entries;
    out->mapped_bytes = V9X_INTEL_HSW_POOL_MAPPED_BYTES;
    out->ram_bytes = ram_bytes;

    /* The GTT lives in the GGMS bytes below BDSM: a page there would be
     * mapped by an entry of the table it overwrites. */
    if (layout->ggc.gtt_stolen_bytes != 0ul) {
        out->excluded[0].base = layout->gtt_stolen_base;
        out->excluded[0].bytes = layout->ggc.gtt_stolen_bytes;
        out->excluded_count = 1u;
    }
    return V9X_STATUS_OK;
}
