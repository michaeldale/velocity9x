/*
 * The NVIDIA family table.
 *
 * Two chips. The VBE 4F02h mode set programs either card, 4F01h reports
 * where the framebuffer landed, 4F00h reports its size
 * (docs\plans\nvidia-riva128.md, Phase 1). The RIVA 128 has an NV3 engine
 * behind its device hooks; the GeForce 210 (GT218) is tier-0, the CPU
 * draws, and every NV3 path below is skipped for it
 * (docs\plans\nvidia-gt218.md, Phase 1). The family names the hardware it
 * claims so that it can grow native hooks - the 2D engine first - without
 * disturbing the generic vbe fallback.
 *
 * The one register this table writes is the DAC's 5:6:5 select, so that
 * 16 bpp desktops scan out as the 5:5:5 the engine draws
 * (docs\plans\nvidia-riva128-d3d.md, step 3).
 */
#include "velocity9x/hw16.h"
#include "velocity9x/vbe_modes.h"
#include "velocity9x/gt218_reserve.h"
#include "velocity9x/gf108_fb.h"

/* enable16.c, filled in by the tier-0 stage-3 default from VBE 4F00h. */
extern unsigned long v9x_vbe_vram_reported;

/* ddi.c and modes16.c: the mode just set, and the 16 bpp layout decided
 * for it. */
extern unsigned short v9x_selected_mode_geometry(
    unsigned short *width, unsigned short *height,
    unsigned short *bpp, unsigned short *pitch);
extern unsigned short v9x_modes16_highcolor(void);

extern const V9X_HW16_DEVICE v9x_riva128_device;
extern const V9X_HW16_DEVICE v9x_gt218_device;
extern const V9X_HW16_DEVICE v9x_gt218_g210_device;
extern const V9X_HW16_DEVICE v9x_gt218_0a62_device;
extern const V9X_HW16_DEVICE v9x_gt218_0a63_device;
extern const V9X_HW16_DEVICE v9x_gt218_0a66_device;
extern const V9X_HW16_DEVICE v9x_gt218_0a67_device;
extern const V9X_HW16_DEVICE v9x_gt218_0a7b_device;
extern const V9X_HW16_DEVICE v9x_gt218_10c3_device;
extern const V9X_HW16_DEVICE v9x_gt218_10c5_device;
extern const V9X_HW16_DEVICE v9x_g96_device;
extern const V9X_HW16_DEVICE v9x_g92_device;
extern const V9X_HW16_DEVICE v9x_g92_0601_device;
extern const V9X_HW16_DEVICE v9x_g92_0614_device;
extern const V9X_HW16_DEVICE v9x_g92_0414_device;
extern const V9X_HW16_DEVICE v9x_g92_0615_device;
extern const V9X_HW16_DEVICE v9x_gf108_device;
extern const V9X_HW16_DEVICE v9x_nv34_device;
extern const V9X_HW16_DEVICE v9x_ga102_device;
/* gf108_hw16.c: BAR0, to read registers through; 0 when refused. */
extern unsigned long v9x_gf108_control_window(void);
/* gf108_hw16.c and ga102_hw16.c: the heap cut short of the copy engine's
 * channel. */
extern unsigned long v9x_gf108_reserve_video_memory(
    unsigned long usable_bytes, unsigned long visible_bytes);
extern unsigned long v9x_ga102_reserve_video_memory(
    unsigned long usable_bytes, unsigned long visible_bytes);
/* gt218_hw16.c: the GT218's heap, the whole of its BAR1 mapping. */
extern unsigned long v9x_gt218_measure_video_memory(
    unsigned long mapped_bytes, unsigned long reported_bytes);
/* gt218_hw16.c: the heap cut short of the NV50 engine's reserve. */
extern unsigned long v9x_gt218_reserve_video_memory(
    unsigned long usable_bytes, unsigned long visible_bytes);

/* runtime.asm, nvidia family only: BAR0 through the engine selector. */
extern unsigned short __far __pascal V9xNv3Selector(unsigned long linear);
extern unsigned long __far __pascal V9xNv3Read(unsigned long offset);
extern void __far __pascal V9xNv3Write(unsigned long offset,
                                       unsigned long value);

/*
 * PRAMDAC general control, and its 5:6:5 select. 86Box's vid_nv3.h names
 * bit 12 NV3_PRAMDAC_GENERAL_CONTROL_565_MODE; this BIOS's 16 bpp modes
 * leave the register at 00101100h, and rivafb writes 00100100h on NV3,
 * whose 16 bpp is always 5:5:5
 * (docs\decisions\2026-11-02-riva128-register-probe.md).
 */
#define V9X_NVIDIA_PRAMDAC_GENERAL 0x00680600ul
#define V9X_NVIDIA_GENERAL_565     0x00001000ul

/* The register before and after the last switch, for V9XHW.INI; 0 until
 * the hook has reached the card. */
static unsigned long v9x_nvidia_general_before = 0ul;
static unsigned long v9x_nvidia_general_after = 0ul;

/* The Tesla rows are one run of this list, from V9X_NVIDIA_TESLA_FIRST for
 * V9X_NVIDIA_TESLA_COUNT: v9x_nvidia_is_tesla reads them from here. */
static const V9X_HW16_DEVICE * const v9x_nvidia_devices[] = {
    &v9x_riva128_device,
    &v9x_gt218_device,
    &v9x_gt218_g210_device,
    &v9x_gt218_0a62_device,
    &v9x_gt218_0a63_device,
    &v9x_gt218_0a66_device,
    &v9x_gt218_0a67_device,
    &v9x_gt218_0a7b_device,
    &v9x_gt218_10c3_device,
    &v9x_gt218_10c5_device,
    &v9x_g96_device,
    &v9x_g92_device,
    &v9x_g92_0601_device,
    &v9x_g92_0614_device,
    &v9x_g92_0414_device,
    &v9x_g92_0615_device,
    &v9x_gf108_device,
    &v9x_nv34_device,
    &v9x_ga102_device
};
#define V9X_NVIDIA_TESLA_FIRST 1u
#define V9X_NVIDIA_TESLA_COUNT 15u

/*
 * The VESA-standard rows. Every mode number is in the STB Velocity 128 ZXV
 * BIOS's 46-entry list, each with attributes 0F9Fh (linear framebuffer
 * supported), and the vbe package set every one of them linear on that card
 * (docs\decisions\2026-11-02-m-7v636c-riva128-first-look.md). The 16 bpp
 * rows are 5:6:5 on this BIOS.
 *
 * The 32 bpp modes (112h/115h/118h) and the BIOS's own numbers above 12Fh
 * are left to the boot-time BIOS merge rather than claimed here.
 *
 * 640x400 sits after the other 8-bpp rows so this list runs in the order of
 * the MODES registry key GDI enumerates, as in every other family.
 */
static const V9X_HW16_MODE v9x_nvidia_modes[] = {
    {  640u, 480u,  8u,  640u, 0x0101u, 254, 127 },
    {  800u, 600u,  8u,  800u, 0x0103u, 318, 159 },
    { 1024u, 768u,  8u, 1024u, 0x0105u, 407, 203 },
    {  640u, 400u,  8u,  640u, 0x0100u, 254, 127 },
    {  640u, 480u, 16u, 1280u, 0x0111u, 254, 127 },
    {  800u, 600u, 16u, 1600u, 0x0114u, 318, 159 },
    { 1024u, 768u, 16u, 2048u, 0x0117u, 407, 203 }
};

/* Decimal, into a caller-owned buffer of at least 11 bytes. Local for the
 * reason ati_hw16.c gives: the shared helper lives in an object that carries
 * another vendor's register sequence. */
static void v9x_nvidia_format_u32(char *text, unsigned long value)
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

/* The chip's own word, or the family default when it carries none; see the
 * note in ati_hw16.c on why these are never literals. */
static const char *v9x_nvidia_word(const char *value, const char *fallback)
{
    return value != 0 ? value : fallback;
}

static int v9x_nvidia_is_tesla(void);

/* Opens the engine selector on the BAR0 window the row's engine hook has
 * the mini-VDD map; 0 when the row has none or it is refused. */
static int v9x_nvidia_open_registers(const V9X_HW16_DEVICE *device)
{
    unsigned long control = 0ul;
    unsigned long aperture = 0ul;
    unsigned long type = 0ul;
    unsigned long caps = 0ul;
    unsigned long gtt = 0ul;
    unsigned long ring = 0ul;
    unsigned long ring_bytes = 0ul;

    if (device == 0 || device->fill_engine_descriptor == 0) {
        return 0;
    }
    device->fill_engine_descriptor(0ul, &control, &aperture, &type, &caps,
                                   &gtt, &ring, &ring_bytes);
    return control != 0ul && V9xNv3Selector(control) != 0u;
}

/*
 * The Tesla rows' video memory, from PFB 10020Ch through the BAR0 window
 * the engine hook has the mini-VDD map (gt218_hw16.c), the window
 * v9x_nvidia_scan_out_555 below opens the same way. Their VBE reports a
 * 14 MiB window through 4F00h, which is all the settings page showed for
 * a 512 MiB 9500 GT (GitHub 39). 0 when the window is refused or the
 * register reads no size.
 */
static unsigned long v9x_nvidia_tesla_vram(const V9X_HW16_DEVICE *device)
{
    if (!v9x_nvidia_is_tesla() || !v9x_nvidia_open_registers(device)) {
        return 0ul;
    }
    return v9x_gt218_vram_bytes(V9xNv3Read(V9X_GT218_PFB_MEM_SIZE));
}

/*
 * The GT 630's, from its two partitions: 1,024 MiB on M-WR8B90, where 4F00h
 * reports 14. 0 when BAR0 is refused.
 */
static unsigned long v9x_nvidia_gf108_vram(void)
{
    unsigned long control = v9x_gf108_control_window();
    unsigned long part0;

    if (control == 0ul || V9xNv3Selector(control) == 0u) {
        return 0ul;
    }
    part0 = V9xNv3Read(V9X_GF108_PART0_MIB);
    return v9x_gf108_vram_bytes(part0, V9xNv3Read(V9X_GF108_PART1_MIB));
}

/*
 * Key order is the diagnostic contract; see the note in s3_regs16.c. No
 * clock register is read here, so the clock key says what is true: the
 * G96's clocks are the HAL's to record (V9XN5CLK.INI, eng_nv50.c). The
 * Tesla rows' and the GT 630's memory size is read, and follows
 * VbeVramBytes.
 */
static void v9x_nvidia_publish_diagnostics(const V9X_HW16_DEVICE *device,
                                           v9x_hw16_write_fn write)
{
    char number[11];
    unsigned long memory_bytes;

    write("SchemaVersion", "1");
    write("Adapter", device->adapter);
    write("VendorId", device->vendor_text);
    write("DeviceId", device->device_text);
    write("ClockDetector", device->clock_detector);
    write("ClockStatus", "unavailable");
    write("ModeSwitching", device->mode_switching);
    write("Acceleration", v9x_nvidia_word(device->acceleration, "none"));
    write("Direct3D", v9x_nvidia_word(device->direct3d, "not-advertised"));
    if (v9x_vbe_vram_reported != 0ul) {
        v9x_nvidia_format_u32(number, v9x_vbe_vram_reported);
        write("VbeVramBytes", number);
    } else {
        write("VbeVramBytes", "unavailable");
    }
    memory_bytes = device == &v9x_gf108_device
                       ? v9x_nvidia_gf108_vram()
                       : v9x_nvidia_tesla_vram(device);
    if (memory_bytes != 0ul) {
        v9x_nvidia_format_u32(number, memory_bytes);
        write("VideoMemoryBytes", number);
        write("VideoMemoryStatus", "valid");
    } else {
        write("VideoMemoryStatus", "unavailable");
    }
    v9x_nvidia_format_u32(number, v9x_nvidia_general_before);
    write("PramdacGeneralBefore555", number);
    v9x_nvidia_format_u32(number, v9x_nvidia_general_after);
    write("PramdacGeneralAfter555", number);
}

/*
 * The DirectDraw heap ends below RAMIN, the top 32 KiB of video memory
 * (docs\decisions\2026-11-02-riva128-register-probe.md), which the 2D
 * engine's bring-up writes after every mode set. Kept off the heap at
 * every depth, engine claimed or not, so a surface never sits where the
 * engine's tables go. RAMIN at the top of video memory is an NV3 fact. The
 * GT218 keeps its channel's structures where the driver puts them, the top
 * 2 MiB of its mapping, and cuts its own heap (gt218_hw16.c).
 */
#define V9X_NVIDIA_RAMIN_BYTES 0x00008000ul

/* The Tesla rows, which share gt218_hw16.c's heap and reserve. */
static int v9x_nvidia_is_tesla(void)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
    unsigned short index;

    for (index = 0u; index < V9X_NVIDIA_TESLA_COUNT; ++index) {
        if (device == v9x_nvidia_devices[V9X_NVIDIA_TESLA_FIRST + index]) {
            return 1;
        }
    }
    return 0;
}

static unsigned long v9x_nvidia_reserve_video_memory(
    unsigned long usable_bytes, unsigned long visible_bytes)
{
    unsigned long reserve;

    if (v9x_nvidia_is_tesla()) {
        return v9x_gt218_reserve_video_memory(usable_bytes, visible_bytes);
    }
    if (v9x_hw16_active_device() == &v9x_gf108_device) {
        return v9x_gf108_reserve_video_memory(usable_bytes,
                                              visible_bytes);
    }
    if (v9x_hw16_active_device() == &v9x_ga102_device) {
        return v9x_ga102_reserve_video_memory(usable_bytes,
                                              visible_bytes);
    }
    /* The FX 5200: the heap ends at its push buffer's reserve, the top
     * 64 KiB of its mapping (nv34_hw16.c), named by the row's own hook. */
    if (v9x_hw16_active_device() == &v9x_nv34_device) {
        reserve = v9x_nv34_device.engine_reserve_offset();
        if (reserve > visible_bytes && reserve < usable_bytes) {
            return reserve;
        }
        return usable_bytes;
    }
    if (v9x_hw16_active_device() != &v9x_riva128_device) {
        return usable_bytes;
    }
    if (usable_bytes < visible_bytes + V9X_NVIDIA_RAMIN_BYTES) {
        return usable_bytes;
    }
    return usable_bytes - V9X_NVIDIA_RAMIN_BYTES;
}

/*
 * The 16 bpp scan-out to 5:5:5, because the engine draws nothing else
 * (docs\decisions\2026-11-02-riva128-2d-engine-writes.md) and the BIOS
 * lists no 15 bpp mode to switch to instead. BAR0 through the device's own
 * engine window: no window, as off the measured memory size, and the card
 * keeps the BIOS's 5:6:5.
 */
static void v9x_nvidia_scan_out_555(void)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
    unsigned long general;

    /* The register below is a RIVA's; the GT 630 and the RTX 3080 have none
     * there. The first has only ever scanned out 5:6:5, and the other's
     * 16 bpp modes are converted ones, 5:6:5 always. */
    if (device == &v9x_gf108_device || device == &v9x_ga102_device ||
        !v9x_nvidia_open_registers(device)) {
        return;
    }

    general = V9xNv3Read(V9X_NVIDIA_PRAMDAC_GENERAL);
    v9x_nvidia_general_before = general;
    V9xNv3Write(V9X_NVIDIA_PRAMDAC_GENERAL, general & ~V9X_NVIDIA_GENERAL_565);
    v9x_nvidia_general_after = V9xNv3Read(V9X_NVIDIA_PRAMDAC_GENERAL);
}

/*
 * The desktop starts at the start of memory; this hook is here for the
 * other half of its job, programming how the desktop scans out. It runs
 * after every mode set and pitch step, on Enable and on the return from a
 * full-screen DOS box, which is where the DAC's layout has to be set again.
 * A 16 bpp row is 5:5:5 exactly when the layout is, since every row here
 * is its own 5:5:5 sibling (modes16.c).
 */
static unsigned long v9x_nvidia_place_desktop(unsigned short pitch_bytes)
{
    unsigned short width;
    unsigned short height;
    unsigned short bpp;
    unsigned short pitch;

    (void)pitch_bytes;
    if (v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) != 0u &&
        bpp == 16u && v9x_modes16_highcolor() == V9X_HIGHCOLOR_555) {
        v9x_nvidia_scan_out_555();
    }
    return 0ul;
}

/*
 * The heap size: the GT218's whole BAR1 mapping, since its VBE reports a
 * 14 MiB window of 512 MiB, and the GT 630's for the same reason; 0 keeps
 * the 4F00h figure for the RIVA 128, where it is right.
 */
static unsigned long v9x_nvidia_measure_video_memory(
    unsigned long mapped_bytes, unsigned long reported_bytes)
{
    if (v9x_hw16_active_device() == &v9x_gf108_device) {
        return v9x_gf108_heap_bytes(mapped_bytes);
    }
    if (!v9x_nvidia_is_tesla()) {
        return 0ul;
    }
    return v9x_gt218_measure_video_memory(mapped_bytes, reported_bytes);
}

/* nvidia_gamma16.c, in LEAFCODE: which rows have a DAC the pixels go
 * through, and the writes. The ops table's hooks are near pointers, so they
 * point here and these call the bodies far. */
extern unsigned short V9X_LEAF_FAR v9x_nvidia_load_gamma_leaf(
    const unsigned char *table);
extern unsigned short V9X_LEAF_FAR v9x_nvidia_gamma_device_leaf(
    const V9X_HW16_DEVICE *device);

static unsigned short v9x_nvidia_load_gamma(volatile unsigned char *registers,
                                            unsigned long register_bytes,
                                            const unsigned char *table)
{
    /* The VGA ports, not the register window. */
    (void)registers;
    (void)register_bytes;
    return v9x_nvidia_load_gamma_leaf(table);
}

static unsigned short v9x_nvidia_gamma_device(const V9X_HW16_DEVICE *device)
{
    return v9x_nvidia_gamma_device_leaf(device);
}

const V9X_HW16_OPS v9x_hw16 = {
    "nvidia",
    v9x_nvidia_devices,
    (unsigned short)(sizeof(v9x_nvidia_devices) /
                     sizeof(v9x_nvidia_devices[0])),
    v9x_nvidia_modes,
    (unsigned short)(sizeof(v9x_nvidia_modes) / sizeof(v9x_nvidia_modes[0])),
    /* The generic linear-framebuffer bit only; the measured BIOS honours it
     * for every mode the vbe package set. */
    V9X_HW16_VBE_LINEAR,
    /* 8 MiB, the RIVA 128ZX's maximum and what the measured card reports
     * through 4F00h, so also the ceiling this family believes. The RIVA
     * 128's RAMIN lives at the top of video memory (Linux fbdev.c,
     * rivafb_probe), which matters once the engine is used, not at tier-0. */
    0x007fu, 0xffffu,
    v9x_nvidia_publish_diagnostics,
    0,
    /* NULL: the mode set is sufficient at tier-0. */
    0,
    /* NULL: ask the BIOS through 4F01h. */
    0,
    /* NULL: PFB_BOOT_0 (BAR0 + 100000h) gives the size, but BAR0 is not
     * mapped at tier-0. The size comes from 4F00h, clamped to the mapping
     * above. */
    0,
    /* NULL: CreateDIBPDevice builds the screen PDEVICE. */
    0,
    /* Strict, for the reason ati_hw16.c gives: a vendor package stays bound
     * to the hardware it names; "my card is not listed" is the vbe
     * package's job. */
    0u,
    /* NULL: identify through PCI only. */
    0,
    v9x_nvidia_reserve_video_memory,
    /* unalias_pitch: the BIOS's stride. */
    0u,
    /* 4F00h's size on the RIVA 128; the BAR1 mapping on the GT218. */
    v9x_nvidia_measure_video_memory,
    v9x_nvidia_place_desktop,
    v9x_nvidia_load_gamma,
    v9x_nvidia_gamma_device
};
