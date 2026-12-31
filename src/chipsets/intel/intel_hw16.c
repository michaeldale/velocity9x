#include "velocity9x/hw16.h"
#include "velocity9x/intel16.h"
#include "velocity9x/intel_hsw_gamma.h"
#include "velocity9x/intel_hsw_mmio16.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/types.h"

/* src\display16\intel_panel16.c, in LEAFCODE. */
extern void V9X_LEAF_FAR v9x_intel_plan_panel(unsigned short device_id);
extern void V9X_LEAF_FAR v9x_intel_plan_monitor(unsigned short device_id,
                                                v9x_u16 listed);
extern const V9X_HW16_MODE *v9x_modes16_edid_mode(
    unsigned short bits_per_pixel);
extern void V9X_LEAF_FAR v9x_intel_pool_setup(unsigned short device_id);
extern void V9X_LEAF_FAR v9x_intel_after_mode_set(
    const V9X_HW16_DEVICE *device);

extern unsigned long v9x_vbe_vram_reported;
extern const V9X_HW16_DEVICE v9x_gma950_device;
extern const V9X_HW16_DEVICE v9x_gma950_mobile_device;
extern const V9X_HW16_DEVICE v9x_gma950_desktop_device;
extern const V9X_HW16_DEVICE v9x_gma900_device;
extern const V9X_HW16_DEVICE v9x_gma900_desktop_device;
extern const V9X_HW16_DEVICE v9x_gma3150_device;
extern const V9X_HW16_DEVICE v9x_g33_gma3100_device;
extern const V9X_HW16_DEVICE v9x_gm965_device;
extern const V9X_HW16_DEVICE v9x_ilk_hd_device;
extern const V9X_HW16_DEVICE v9x_ilk_hd_mobile_device;
extern const V9X_HW16_DEVICE v9x_g45_x4500_device;
extern const V9X_HW16_DEVICE v9x_q45_gma4500_device;
extern const V9X_HW16_DEVICE v9x_g41_x4500_device;
extern const V9X_HW16_DEVICE v9x_gm45_gma4500mhd_device;
extern const V9X_HW16_DEVICE v9x_hsw_hd4600_device;
extern const V9X_HW16_DEVICE v9x_hsw_hd4400_device;
extern const V9X_HW16_DEVICE v9x_hsw_hd4600_mobile_device;
extern const V9X_HW16_DEVICE v9x_hsw_ult_gt1_device;
extern const V9X_HW16_DEVICE v9x_ivb_hd4000_device;
extern const V9X_HW16_DEVICE v9x_ivb_hd4000_mobile_device;
extern const V9X_HW16_DEVICE v9x_ivb_hd2500_device;
extern const V9X_HW16_DEVICE v9x_ivb_gt1_mobile_device;
extern const V9X_HW16_DEVICE v9x_snb_hd3000_device;
extern const V9X_HW16_DEVICE v9x_snb_hd3000_0122_device;
extern const V9X_HW16_DEVICE v9x_snb_hd3000_0126_device;
extern unsigned long v9x_gma950_reserve_video_memory(
    unsigned long usable_bytes, unsigned long visible_bytes);
extern const char *v9x_hsw_engine_status_text(void);
extern void v9x_hsw_engine_close(void);
extern unsigned long v9x_hsw_heap_end(void);
extern void v9x_hsw_publish_layout(v9x_hw16_write_fn write);
extern void v9x_hsw_clocks(unsigned long *core_khz, unsigned long *memory_khz);

/*
 * Haswell shares this family and none of its Gen3 machinery. Every hook in
 * this table is family-wide, so each one that would run a Gen3 path asks
 * this first: the Gen3 MMIO fingerprint reads 945 offsets including pipe B
 * (the register class that hung the 945 with its pipe off), the GTT
 * inventory expects BAR3, and the ring plan and sandbox are Gen3's layout.
 * Inventory of those paths: docs\plans\intel-haswell-direct3d.md, Phase B2.
 * Ivy Bridge runs the Haswell path (hsw_hw16.c), so it answers here too, and
 * so does Sandy Bridge, whose Gen6 GT runs that path's 2D: the name means
 * the path, not the generation.
 */
static int v9x_intel_is_gen7(void)
{
    /* One call: five cost _TEXT bytes it does not have. */
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();

    return device == &v9x_hsw_hd4600_device ||
           device == &v9x_hsw_hd4400_device ||
           device == &v9x_hsw_hd4600_mobile_device ||
           device == &v9x_hsw_ult_gt1_device ||
           device == &v9x_ivb_hd4000_device ||
           device == &v9x_ivb_hd4000_mobile_device ||
           device == &v9x_ivb_hd2500_device ||
           device == &v9x_ivb_gt1_mobile_device ||
           device == &v9x_snb_hd3000_device ||
           device == &v9x_snb_hd3000_0122_device ||
           device == &v9x_snb_hd3000_0126_device;
}

/*
 * The hook tables are near and live in _TEXT, by the four-family convention
 * (docs\plans\multi-chip-restructure.md). v9x_intel_publish_event lives in
 * the I9XXCODE segment, so its address cannot go in the near publish_event
 * slot - a near pointer to it would be an offset into the wrong segment. The
 * slot holds this forwarder instead, which makes the far call. See
 * velocity9x/intel16.h for the rule this is the one instance of.
 */
static void v9x_intel_publish_event_near(unsigned short kind,
                                         unsigned short context)
{
    /* Haswell: no Gen3 event capture; a Disable gives the BCS ring and
     * forcewake back before the VBIOS or a DOS box has the display. */
    if (v9x_intel_is_gen7()) {
        if (kind == V9X_HW16_EVENT_DISABLE) {
            v9x_hsw_engine_close();
        }
        return;
    }
    v9x_intel_publish_event(kind, context);
}

static const V9X_HW16_DEVICE * const v9x_intel_devices[] = {
    &v9x_gma950_device,
    &v9x_gma950_mobile_device,
    &v9x_gma950_desktop_device,
    &v9x_gma900_device,
    &v9x_gma900_desktop_device,
    &v9x_gma3150_device,
    &v9x_g33_gma3100_device,
    &v9x_gm965_device,
    &v9x_ilk_hd_device,
    &v9x_ilk_hd_mobile_device,
    &v9x_g45_x4500_device,
    &v9x_q45_gma4500_device,
    &v9x_g41_x4500_device,
    &v9x_gm45_gma4500mhd_device,
    &v9x_hsw_hd4600_device,
    &v9x_hsw_hd4400_device,
    &v9x_hsw_hd4600_mobile_device,
    &v9x_hsw_ult_gt1_device,
    &v9x_ivb_hd4000_device,
    &v9x_ivb_hd4000_mobile_device,
    &v9x_ivb_hd2500_device,
    &v9x_ivb_gt1_mobile_device,
    &v9x_snb_hd3000_device,
    &v9x_snb_hd3000_0122_device,
    &v9x_snb_hd3000_0126_device
};

/*
 * The Gen3 sandbox comes out of the heap. Haswell's reserve sits above the
 * heap, at the top of the stolen memory the CPU can write, so its heap ends
 * where hsw_hw16.c's layout says, or lower if VBE's figure or the mapping
 * is (docs\plans\intel-haswell-heap-beyond-16-mib.md). A desktop that
 * reaches the reserve gets no off-screen heap rather than one over it.
 */
static unsigned long v9x_intel_reserve_video_memory(
    unsigned long usable_bytes, unsigned long visible_bytes)
{
    unsigned long heap_end;

    if (v9x_intel_is_gen7()) {
        heap_end = v9x_hsw_heap_end();
        if (usable_bytes < heap_end) {
            heap_end = usable_bytes;
        }
        if (heap_end < visible_bytes) {
            return visible_bytes;
        }
        return heap_end;
    }
    return v9x_gma950_reserve_video_memory(usable_bytes, visible_bytes);
}

/*
 * Measured on the 1024x576 LVDS target; 0160/0161 are this VBIOS's OEM rows.
 * The 915GM's BIOS leaves both undescribed (its survey), so on that part the
 * runtime VBE scan hides them and publishes the BIOS's own rows instead.
 */
static const V9X_HW16_MODE v9x_intel_modes[] = {
    {  640u, 480u,  8u,  640u, 0x0101u, 254, 127 },
    { 1024u, 576u,  8u, 1024u, 0x0160u, 407, 203 },
    {  640u, 480u, 16u, 1280u, 0x0111u, 254, 127 },
    { 1024u, 576u, 16u, 2048u, 0x0161u, 407, 203 }
};

static void v9x_intel_format_u32(char *text, unsigned long value)
{
    char digits[11];
    unsigned short count = 0u;
    unsigned short at = 0u;

    do {
        digits[count++] = (char)('0' + (unsigned short)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul && count < (unsigned short)sizeof(digits));
    while (count != 0u) {
        text[at++] = digits[--count];
    }
    text[at] = '\0';
}

/* The chip's own word, or the family default when it carries none. Both keys
 * were literals here, which is how a chip that had gained an engine went on
 * publishing "not-advertised" from a second copy nobody updated. */
static const char *v9x_intel_word(const char *value, const char *fallback)
{
    return value != 0 ? value : fallback;
}

extern const char *v9x_gma950_engine_status_text(void);

/*
 * ClockStatus and the clocks themselves. Haswell's and Ivy Bridge's rows
 * report the render clock and the DRAM clock (hsw_hw16.c, docs\
 * specifications\hardware-diagnostics.md); Sandy Bridge's share the path
 * but are not decoded until one is measured. Each key is written only when
 * its clock was read, and the status is valid when either was. Every other
 * chip here reads none.
 */
static void v9x_intel_publish_clocks(v9x_hw16_write_fn write)
{
    char number[11];
    unsigned long core_khz = 0ul;
    unsigned long memory_khz = 0ul;

    if (v9x_intel_is_gen7()) {
        v9x_hsw_clocks(&core_khz, &memory_khz);
    }
    if (core_khz == 0ul && memory_khz == 0ul) {
        write("ClockStatus", "unavailable");
        return;
    }
    write("ClockStatus", "valid");
    if (core_khz != 0ul) {
        v9x_intel_format_u32(number, core_khz);
        write("CoreClockKHz", number);
        write("CoreClockRelation", "independent");
    }
    if (memory_khz != 0ul) {
        v9x_intel_format_u32(number, memory_khz);
        write("MemoryClockKHz", number);
    }
}

static void v9x_intel_publish_diagnostics(const V9X_HW16_DEVICE *device,
                                          v9x_hw16_write_fn write)
{
    char number[11];

    write("SchemaVersion", "1");
    write("Adapter", device->adapter);
    write("VendorId", device->vendor_text);
    write("DeviceId", device->device_text);
    write("ClockDetector", device->clock_detector);
    v9x_intel_publish_clocks(write);
    write("ModeSwitching", device->mode_switching);
    write("Acceleration", v9x_intel_word(device->acceleration, "none"));
    /*
     * THE CHIP'S WORD, not a literal.
     *
     * This wrote "not-advertised" unconditionally while v9x_gma950_device
     * carried "hardware-gen3" one file away, so the settings page - which
     * reads this key - offered no Hardware entry on the card the Gen3 engine
     * was written for. Photographed on the netbook 2026-09-16, build a2b9c27,
     * after the chip word had already been fixed and check-tree had already
     * been taught to compare the manifest against it: the rule asked whether
     * the string was PRESENT in the chip's source, and it was. It was simply
     * not the string that reached the file.
     *
     * The s3 publisher has written device->direct3d since it was written.
     * Three of the five families duplicated the literal instead.
     */
    write("Direct3D", v9x_intel_word(device->direct3d, "not-advertised"));
    /*
     * And why the engine descriptor answered as it did, which nothing
     * published before: a capture showing Direct3DMode=none could not say
     * whether the mapping, the permission or the ring was what stopped it.
     *
     * NAMED FOR ITS MOMENT. This file is written at Enable, and on this family
     * that is before the mini-VDD's capture paths have mapped BAR0 and BAR3 -
     * so "map-refused" here is the NORMAL reading on a first enable and says
     * nothing about whether the engine came up. It was called EngineStatus,
     * which invited exactly that misreading, and did: intel50 was read as a
     * failure on the strength of it while the event capture showed the ring
     * enabled. The answer that matters is EngineStamp=, written by dd16.c when
     * the shared block is stamped.
     */
    write("EngineStatusEnable", v9x_intel_is_gen7() ?
          v9x_hsw_engine_status_text() : v9x_gma950_engine_status_text());
    if (v9x_vbe_vram_reported != 0ul) {
        v9x_intel_format_u32(number, v9x_vbe_vram_reported);
        write("VbeVramBytes", number);
    } else {
        write("VbeVramBytes", "unavailable");
    }
    /* The panel-mode plan for the mini-VDD's next Device_Init. It rides this
     * hook because the hook is where the matched chip is known and the
     * family's own code runs; it writes its VbiosPanel= key here itself
     * (velocity9x\vbios_panel.h). The chip test is inside: one chip so far. */
    v9x_intel_plan_panel(device->device_id);
    /* The three Gen3 captures below read 945 registers and BAR3; on the
     * GM965 the GTT window is BAR0 + 512 KiB, on G4x and Ironlake BAR0 + 2 MiB
     * (V9xPciReadIntelGttConfig). The 945 registers they read are pipe and
     * plane configuration, timing and source words, at offsets Ironlake's
     * CPU display keeps; no counter. */
    if (v9x_intel_is_gen7()) {
        /* 8 bpp stands for all three depths: the smallest of them. */
        v9x_intel_plan_monitor(device->device_id,
                               v9x_modes16_edid_mode(8u) != 0 ?
                               V9X_TRUE : V9X_FALSE);
        v9x_hsw_publish_layout(write);
        /* The texture pool, after HSW_ENGINE_OPEN has mapped the GTT its
         * PTEs go into (docs\plans\intel-haswell-system-memory-
         * textures.md). The device test is inside: the HD 4600 only. */
        v9x_intel_pool_setup(device->device_id);
        return;
    }
    v9x_intel_publish_mmio_fingerprint();
    v9x_intel_publish_gtt_inventory();
    /* After the inventory, which maps the GTT the pool's PTEs go into and
     * records the table as the VBIOS left it. The device test is inside:
     * one gated chip so far. */
    v9x_intel_pool_setup(device->device_id);
    v9x_intel_publish_ring_plan();
}

/* The gamma hooks: near stubs for hsw_gamma.c, in LEAFCODE. The window
 * arguments are not used (ddi.c, V9X_GAMMA_OWN_WINDOW). */
static unsigned short v9x_intel_load_gamma(volatile unsigned char *registers,
                                           unsigned long register_bytes,
                                           const unsigned char *table)
{
    (void)registers;
    (void)register_bytes;
    return v9x_intel_hsw_load_gamma(v9x_hw16_active_device()->device_id,
                                    table);
}

static unsigned short v9x_intel_gamma_device(const V9X_HW16_DEVICE *device)
{
    return v9x_intel_hsw_gamma_chip(device->device_id);
}

const V9X_HW16_OPS v9x_hw16 = {
    "intel-gma",
    v9x_intel_devices,
    (unsigned short)(sizeof(v9x_intel_devices) / sizeof(v9x_intel_devices[0])),
    v9x_intel_modes,
    (unsigned short)(sizeof(v9x_intel_modes) / sizeof(v9x_intel_modes[0])),
    V9X_HW16_VBE_LINEAR,
    /* Map only 16 MiB of GMADR; VBE's usable-memory answer clamps further.
     * The HD 4600 maps 64 MiB through its own map_bytes. */
    0x00ffu, 0xffffu,
    v9x_intel_publish_diagnostics,
    v9x_intel_publish_event_near,
    0,
    0,
    0,
    0,
    /* Strict PCI identity: only 8086:27AE, 8086:2592, 8086:A011, 8086:29C2,
     * 8086:2A02, 8086:2E22, 8086:2E12, 8086:2A42, 8086:0042, 8086:0412,
     * 8086:0162, the 27AE's aliases 8086:27A2 and 8086:2772, the 2592's
     * alias 8086:2582, the 2E22's alias 8086:2E32,
     * the 0042's alias 8086:0046,
     * the 0412's aliases 8086:041E, 8086:0416 and 8086:0A0E, the 0162's
     * aliases 8086:0166, 8086:0152 and 8086:0156,
     * 8086:0112 and its aliases 8086:0122 and 8086:0126 are
     * claimed. */
    0u,
    0,
    v9x_intel_reserve_video_memory,
    /* 1024x576x16 scans out at 2112 bytes, not 2048: see
     * docs\decisions\2026-09-25-padding-the-z-pitch-on-gen3.md. */
    1u,
    /* measure_video_memory, place_desktop. */
    0,
    0,
    /* Sandy Bridge to Haswell: pipe A's palette (hsw_gamma.c). */
    v9x_intel_load_gamma,
    v9x_intel_gamma_device,
    /* After every mode set: Haswell's scanout back to the desktop origin
     * (src\display16\intel_scanout16.c); it refuses every other row. */
    v9x_intel_after_mode_set,
    /* Panel controls: the mobile HD 4600's backend
     * (src\display16\intel_hsw_mmio16.c); it refuses every other row. */
    v9x_intel_panel_controls
};
