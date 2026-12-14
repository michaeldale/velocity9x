/*
 * The vm family's 16-bit hardware table (docs\plans\vm-family.md, Phase 1).
 *
 * Virtual adapters set any mode their registers take, which is more than
 * their BIOS lists: VMware's VBE BIOS and QEMU's offer a fixed handful,
 * none of them a laptop panel's 1366x768. So this family sets the mode
 * itself (hw16.h set_mode), through one of two interfaces measured in
 * docs\decisions\2026-12-14-vm-phase0-survey.md:
 *
 *   - Bochs DISPI, where the adapter decodes it (QEMU -vga std and
 *     -vga vmware): resolution, depth and a virtual width that fixes the
 *     pitch, then ENABLE with the linear frame buffer.
 *   - SVGA II otherwise (VMware): width, height and depth, with the pitch
 *     locked to the row's where SVGA_CAP_PITCHLOCK allows, then ENABLE.
 *     No FIFO yet; with none configured the host traces writes to the
 *     frame buffer itself.
 *
 * The choice is v9x_vm_choose_interface (vm_policy.c, host-tested). The
 * device is probed once, at the first mode set: the I/O BAR, the SVGA II
 * version it negotiates, and the DISPI ID.
 *
 * Drawing is the CPU's (engine NONE), as in the VBE tier. No write
 * combining and no screen shadow: a virtual frame buffer is ordinary host
 * memory, so neither buys anything here.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/vm.h"

/* runtime.asm, V9X_VM_FAMILY. PASCAL. */
extern unsigned short __far __pascal V9xPciReadVmIoBar(
    unsigned short __far *port);
extern unsigned long __far __pascal V9xVmSvgaRead(unsigned short port,
                                                   unsigned long index);
extern void __far __pascal V9xVmSvgaWrite(unsigned short port,
                                          unsigned long index,
                                          unsigned long value);
extern unsigned short __far __pascal V9xPciReadBar(
    unsigned long __far *base, unsigned short bar_index);

/* enable16.c: the size read_video_memory reported, published below. */
extern unsigned long v9x_vbe_vram_reported;

/* ddi.c: the device the PCI scan matched. */
extern const V9X_HW16_DEVICE *v9x_hw16_active_device(void);

static unsigned short v9x_vm_word_in(unsigned short port);
#pragma aux v9x_vm_word_in = "in ax,dx" parm [dx] value [ax] \
    modify exact [ax]
static void v9x_vm_word_out(unsigned short port, unsigned short value);
#pragma aux v9x_vm_word_out = "out dx,ax" parm [dx] [ax] modify exact []

/* What the first mode set found; kept for every later one and for the
 * diagnostics. */
static unsigned short v9x_vm_probed;
static unsigned short v9x_vm_io_base;
static unsigned short v9x_vm_svga_version = V9X_VM_SVGA_NONE;
static unsigned long v9x_vm_svga_caps;
static unsigned short v9x_vm_dispi_id = 0xffffu;
static unsigned short v9x_vm_interface = V9X_VM_IFACE_NONE;
/* The last mode set's readback: what the adapter says it scans. */
static unsigned short v9x_vm_set_width;
static unsigned short v9x_vm_set_pitch;
static unsigned short v9x_vm_set_result;

const V9X_HW16_DEVICE v9x_vm_svga2_device = {
    0x15adu, 0x0405u,
    "VMware SVGA II",
    "15AD", "0405",
    "vm-unavailable-v1",
    "vm-registers",
    "none", "not-advertised",
    0, 0,
    /* The SVGA II frame buffer is BAR1 on VMware and QEMU; read_aperture
     * asks the adapter (SVGA_REG_FB_START) rather than this. */
    1u,
    0u, 0ul, 0,
    0u, 0, 0u
};

const V9X_HW16_DEVICE v9x_vm_vbox_device = {
    0x80eeu, 0xbeefu,
    "VirtualBox Graphics Adapter",
    "80EE", "BEEF",
    "vm-unavailable-v1",
    "vm-registers",
    "none", "not-advertised",
    0, 0,
    /* Not measured yet (plan Phase 4): BAR0, as VirtualBox's VGA core
     * places its frame buffer, is the guess read_aperture falls back to
     * when the adapter has no SVGA II port to ask. */
    0u,
    0u, 0ul, 0,
    0u, 0, 0u
};

const V9X_HW16_DEVICE v9x_vm_bochs_device = {
    0x1234u, 0x1111u,
    "QEMU/Bochs standard VGA",
    "1234", "1111",
    "vm-unavailable-v1",
    "vm-registers",
    "none", "not-advertised",
    0, 0,
    /* DISPI only, no SVGA II port: read_aperture takes BAR0, the 16 MiB
     * prefetchable frame buffer (FD000000h on QEMU 11, Phase 0). */
    0u,
    0u, 0ul, 0,
    0u, 0, 0u
};

static const V9X_HW16_DEVICE * const v9x_vm_devices[] = {
    &v9x_vm_svga2_device,
    &v9x_vm_vbox_device,
    &v9x_vm_bochs_device
};

/*
 * Packed pitches, padded to a whole 8 pixels (the host test's rule).
 * Only 1366x768 pads, to 1368: QEMU's DISPI takes an XRES only in
 * multiples of 8 (V9XVMS /xres probe, 2026-12-15: 1360 and 1368 taken,
 * 1364, 1366 and 1367 not), so DISPI scans it out 1368 wide with two
 * columns GDI never draws, while SVGA II locks the same pitch and scans
 * 1366. The padding also makes its 8 bpp scan line whole doublewords,
 * which the DIB engine's must be, so 8 bpp is offered too.
 *
 * The mode numbers are this family's own, from 0300h: nothing programs
 * them (set_mode takes the geometry), and they stay clear of the VESA
 * numbers whose 5:5:5 pairs modes16.c would look up.
 *
 * Order is the GDI enumeration order (hw16.h): 8 bpp, with 640x400 after
 * the other 8 bpp rows as in every family, then 16, then 32.
 */
static const V9X_HW16_MODE v9x_vm_modes[] = {
    {  640u,  480u,  8u,  640u, 0x0300u, 254, 127 },
    {  800u,  600u,  8u,  800u, 0x0301u, 318, 159 },
    { 1024u,  768u,  8u, 1024u, 0x0302u, 407, 203 },
    { 1152u,  864u,  8u, 1152u, 0x0303u, 458, 229 },
    { 1280u,  720u,  8u, 1280u, 0x0304u, 508, 254 },
    { 1280u,  800u,  8u, 1280u, 0x0305u, 508, 254 },
    { 1280u, 1024u,  8u, 1280u, 0x0306u, 508, 254 },
    { 1366u,  768u,  8u, 1368u, 0x030eu, 543, 271 },
    { 1440u,  900u,  8u, 1440u, 0x0307u, 572, 286 },
    { 1600u,  900u,  8u, 1600u, 0x0308u, 635, 317 },
    { 1600u, 1200u,  8u, 1600u, 0x0309u, 635, 317 },
    { 1680u, 1050u,  8u, 1680u, 0x030au, 667, 333 },
    { 1920u, 1080u,  8u, 1920u, 0x030bu, 762, 381 },
    { 1920u, 1200u,  8u, 1920u, 0x030cu, 762, 381 },
    {  640u,  400u,  8u,  640u, 0x030du, 254, 127 },
    {  640u,  480u, 16u, 1280u, 0x0310u, 254, 127 },
    {  800u,  600u, 16u, 1600u, 0x0311u, 318, 159 },
    { 1024u,  768u, 16u, 2048u, 0x0312u, 407, 203 },
    { 1152u,  864u, 16u, 2304u, 0x0313u, 458, 229 },
    { 1280u,  720u, 16u, 2560u, 0x0314u, 508, 254 },
    { 1280u,  800u, 16u, 2560u, 0x0315u, 508, 254 },
    { 1280u, 1024u, 16u, 2560u, 0x0316u, 508, 254 },
    { 1366u,  768u, 16u, 2736u, 0x0317u, 543, 271 },
    { 1440u,  900u, 16u, 2880u, 0x0318u, 572, 286 },
    { 1600u,  900u, 16u, 3200u, 0x0319u, 635, 317 },
    { 1600u, 1200u, 16u, 3200u, 0x031au, 635, 317 },
    { 1680u, 1050u, 16u, 3360u, 0x031bu, 667, 333 },
    { 1920u, 1080u, 16u, 3840u, 0x031cu, 762, 381 },
    { 1920u, 1200u, 16u, 3840u, 0x031du, 762, 381 },
    {  640u,  480u, 32u, 2560u, 0x0320u, 254, 127 },
    {  800u,  600u, 32u, 3200u, 0x0321u, 318, 159 },
    { 1024u,  768u, 32u, 4096u, 0x0322u, 407, 203 },
    { 1152u,  864u, 32u, 4608u, 0x0323u, 458, 229 },
    { 1280u,  720u, 32u, 5120u, 0x0324u, 508, 254 },
    { 1280u,  800u, 32u, 5120u, 0x0325u, 508, 254 },
    { 1280u, 1024u, 32u, 5120u, 0x0326u, 508, 254 },
    { 1366u,  768u, 32u, 5472u, 0x0327u, 543, 271 },
    { 1440u,  900u, 32u, 5760u, 0x0328u, 572, 286 },
    { 1600u,  900u, 32u, 6400u, 0x0329u, 635, 317 },
    { 1600u, 1200u, 32u, 6400u, 0x032au, 635, 317 },
    { 1680u, 1050u, 32u, 6720u, 0x032bu, 667, 333 },
    { 1920u, 1080u, 32u, 7680u, 0x032cu, 762, 381 },
    { 1920u, 1200u, 32u, 7680u, 0x032du, 762, 381 }
};

static unsigned short v9x_vm_dispi_read(unsigned short index)
{
    v9x_vm_word_out(V9X_DISPI_INDEX_PORT, index);
    return v9x_vm_word_in(V9X_DISPI_DATA_PORT);
}

static void v9x_vm_dispi_write(unsigned short index, unsigned short value)
{
    v9x_vm_word_out(V9X_DISPI_INDEX_PORT, index);
    v9x_vm_word_out(V9X_DISPI_DATA_PORT, value);
}

static unsigned long v9x_vm_svga_read(unsigned long index)
{
    return V9xVmSvgaRead(v9x_vm_io_base, index);
}

static void v9x_vm_svga_write(unsigned long index, unsigned long value)
{
    V9xVmSvgaWrite(v9x_vm_io_base, index, value);
}

/* SVGA II version negotiation, from SVGA_ID_2 down: the device echoes an
 * id it accepts. Writing the id is the protocol's handshake, not a state
 * change a running display depends on. */
static unsigned short v9x_vm_svga_negotiate(void)
{
    unsigned short version = 3u;

    while (version != 0u) {
        --version;
        v9x_vm_svga_write(V9X_SVGA_REG_ID, V9X_SVGA_ID(version));
        if (v9x_vm_svga_read(V9X_SVGA_REG_ID) == V9X_SVGA_ID(version)) {
            return version;
        }
    }
    return V9X_VM_SVGA_NONE;
}

static void v9x_vm_probe_adapter(void)
{
    if (v9x_vm_probed != 0u) {
        return;
    }
    v9x_vm_probed = 1u;

    if (V9xPciReadVmIoBar(&v9x_vm_io_base) != 0u) {
        v9x_vm_svga_version = v9x_vm_svga_negotiate();
        if (v9x_vm_svga_version != V9X_VM_SVGA_NONE &&
            v9x_vm_svga_version >= 1u) {
            v9x_vm_svga_caps = v9x_vm_svga_read(V9X_SVGA_REG_CAPABILITIES);
        }
    } else {
        v9x_vm_io_base = 0u;
    }

    /* Only a matched virtual adapter reaches this: on real hardware
     * 01CEh/01CFh are ATI extended registers. A port nothing decodes reads
     * FFFFh, which v9x_vm_dispi_present refuses. */
    v9x_vm_dispi_id = v9x_vm_dispi_read(V9X_DISPI_REG_ID);
    v9x_vm_interface = v9x_vm_choose_interface(v9x_vm_dispi_id,
                                               v9x_vm_svga_version);
}

static unsigned short v9x_vm_set_dispi(unsigned short width,
                                       unsigned short height,
                                       unsigned short bpp,
                                       unsigned short pitch)
{
    /* QEMU takes XRES only in multiples of 8 (the table's comment), so a
     * width that is not one is scanned out at the next, the row's padded
     * pitch; the extra columns are past what GDI draws. */
    unsigned short scan_width = v9x_vm_dispi_scan_width(width);

    /* Disabled while the geometry changes, as QEMU's own VBE BIOS does;
     * the enable then sets the mode in one step. */
    v9x_vm_dispi_write(V9X_DISPI_REG_ENABLE, 0u);
    v9x_vm_dispi_write(V9X_DISPI_REG_XRES, scan_width);
    v9x_vm_dispi_write(V9X_DISPI_REG_YRES, height);
    v9x_vm_dispi_write(V9X_DISPI_REG_BPP, bpp);
    v9x_vm_dispi_write(V9X_DISPI_REG_ENABLE,
                       V9X_DISPI_ENABLED | V9X_DISPI_LFB_ENABLED);
    /* After the enable, which resets the virtual geometry to the mode's. */
    v9x_vm_dispi_write(V9X_DISPI_REG_VIRT_WIDTH,
                       (unsigned short)(pitch / (bpp / 8u)));
    v9x_vm_dispi_write(V9X_DISPI_REG_X_OFFSET, 0u);
    v9x_vm_dispi_write(V9X_DISPI_REG_Y_OFFSET, 0u);

    v9x_vm_set_width = v9x_vm_dispi_read(V9X_DISPI_REG_XRES);
    v9x_vm_set_pitch = (unsigned short)(
        v9x_vm_dispi_read(V9X_DISPI_REG_VIRT_WIDTH) * (bpp / 8u));
    return (unsigned short)(v9x_vm_set_width == scan_width &&
                            v9x_vm_set_pitch == pitch);
}

static unsigned short v9x_vm_set_svga(unsigned short width,
                                      unsigned short height,
                                      unsigned short bpp,
                                      unsigned short pitch)
{
    /* PITCHLOCK fixes the scan line; without it the host picks its own,
     * which VMware 26 rounds (1310 x 4 = 5240 bytes scanned at 5248,
     * Phase 0) and which then has to equal the row's or the mode is
     * refused below. */
    if ((v9x_vm_svga_caps & V9X_SVGA_CAP_PITCHLOCK) != 0ul) {
        v9x_vm_svga_write(V9X_SVGA_REG_PITCHLOCK, (unsigned long)pitch);
    }
    v9x_vm_svga_write(V9X_SVGA_REG_WIDTH, (unsigned long)width);
    v9x_vm_svga_write(V9X_SVGA_REG_HEIGHT, (unsigned long)height);
    v9x_vm_svga_write(V9X_SVGA_REG_BITS_PER_PIXEL, (unsigned long)bpp);
    v9x_vm_svga_write(V9X_SVGA_REG_ENABLE, V9X_SVGA_ENABLE_ON);

    v9x_vm_set_width =
        (unsigned short)v9x_vm_svga_read(V9X_SVGA_REG_WIDTH);
    v9x_vm_set_pitch =
        (unsigned short)v9x_vm_svga_read(V9X_SVGA_REG_BYTES_PER_LINE);
    return (unsigned short)(v9x_vm_set_width == width &&
                            v9x_vm_set_pitch == pitch);
}

static unsigned short V9X_LEAF_FAR v9x_vm_set_mode(
    const V9X_HW16_DEVICE *device, unsigned short width,
    unsigned short height, unsigned short bpp, unsigned short pitch)
{
    (void)device;
    v9x_vm_probe_adapter();

    if (v9x_vm_interface == V9X_VM_IFACE_DISPI) {
        v9x_vm_set_result = v9x_vm_set_dispi(width, height, bpp, pitch);
    } else if (v9x_vm_interface == V9X_VM_IFACE_SVGA) {
        v9x_vm_set_result = v9x_vm_set_svga(width, height, bpp, pitch);
    } else {
        v9x_vm_set_result = 0u;
    }
    return v9x_vm_set_result;
}

/*
 * hw16.h leave_mode: a full-screen DOS box is taking the display. With
 * SVGA II or DISPI still enabled the adapter keeps scanning the desktop
 * and the VGA text the VDD restores is never shown (measured on VMware 26:
 * full screen, host still showing Windows). Disabling hands the scanout to
 * the VGA; the DOS box's return sets the mode again through set_mode.
 */
static void V9X_LEAF_FAR v9x_vm_leave_mode(void)
{
    if (v9x_vm_interface == V9X_VM_IFACE_SVGA) {
        v9x_vm_svga_write(V9X_SVGA_REG_ENABLE, 0ul);
    } else if (v9x_vm_interface == V9X_VM_IFACE_DISPI) {
        v9x_vm_dispi_write(V9X_DISPI_REG_ENABLE, 0u);
    }
}

/*
 * hw16.h load_palette. SVGA II's 8 bpp mode scans through its own palette
 * registers (SVGA_PALETTE_BASE, red, green, blue per entry, eight bits),
 * not the VGA DAC: the DAC's 6-bit values showed VMware's 8 bpp desktop at
 * a quarter of its brightness. DISPI scans through the DAC, so it declines.
 */
#define V9X_SVGA_PALETTE_BASE 1024ul

static unsigned short V9X_LEAF_FAR v9x_vm_load_palette(
    const unsigned char *table, unsigned short start, unsigned short count)
{
    const unsigned char *entry;
    unsigned long reg;

    if (v9x_vm_interface != V9X_VM_IFACE_SVGA) {
        return 0u;
    }
    entry = table + (unsigned long)start * 4ul;
    reg = V9X_SVGA_PALETTE_BASE + (unsigned long)start * 3ul;
    while (count-- != 0u) {
        v9x_vm_svga_write(reg, (unsigned long)entry[2]);
        v9x_vm_svga_write(reg + 1ul, (unsigned long)entry[1]);
        v9x_vm_svga_write(reg + 2ul, (unsigned long)entry[0]);
        reg += 3ul;
        entry += 4;
    }
    return 1u;
}

/*
 * The frame buffer. SVGA II says where it is (FB_START, plus FB_OFFSET for
 * where the visible screen begins); that holds on QEMU's -vga vmware under
 * DISPI too, which scans the same memory. An adapter with no SVGA II port
 * falls back to the device's frame buffer BAR.
 */
static unsigned long v9x_vm_read_aperture(void)
{
    const V9X_HW16_DEVICE *device;
    unsigned long base = 0ul;

    v9x_vm_probe_adapter();
    if (v9x_vm_svga_version != V9X_VM_SVGA_NONE &&
        v9x_vm_svga_version >= 1u) {
        base = v9x_vm_svga_read(V9X_SVGA_REG_FB_START);
        if (v9x_vm_interface == V9X_VM_IFACE_SVGA) {
            base += v9x_vm_svga_read(V9X_SVGA_REG_FB_OFFSET);
        }
    } else {
        device = v9x_hw16_active_device();
        if (device == 0 ||
            V9xPciReadBar(&base, device->framebuffer_bar) == 0u) {
            base = 0ul;
        }
    }
    return base;
}

static unsigned long v9x_vm_read_video_memory(void)
{
    v9x_vm_probe_adapter();
    if (v9x_vm_svga_version != V9X_VM_SVGA_NONE &&
        v9x_vm_svga_version >= 1u) {
        return v9x_vm_svga_read(V9X_SVGA_REG_VRAM_SIZE);
    }
    return v9x_vm_dispi_vram_bytes(
        v9x_vm_dispi_id, v9x_vm_dispi_read(V9X_DISPI_REG_VIDEO_MEMORY_64K));
}

/* Decimal and hex, into caller buffers of at least 11 and 9 bytes. */
static void v9x_vm_format_u32(char *text, unsigned long value)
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

static void v9x_vm_format_hex32(char *text, unsigned long value)
{
    static const char hex[] = "0123456789ABCDEF";
    unsigned short index;

    for (index = 0u; index < 8u; ++index) {
        text[index] = hex[(unsigned short)(value >> (28u - index * 4u)) &
                          0x0fu];
    }
    text[8] = '\0';
}

static void v9x_vm_publish_diagnostics(const V9X_HW16_DEVICE *device,
                                       v9x_hw16_write_fn write)
{
    static const char *const interfaces[] = { "none", "dispi", "svga2" };
    char number[11];

    write("SchemaVersion", "1");
    write("Adapter", device->adapter);
    write("VendorId", device->vendor_text);
    write("DeviceId", device->device_text);
    write("ClockDetector", device->clock_detector);
    write("ClockStatus", "unavailable");
    write("ModeSwitching", device->mode_switching);
    write("Acceleration", device->acceleration);
    write("Direct3D", device->direct3d);

    write("VmInterface", interfaces[v9x_vm_interface <= 2u ?
                                    v9x_vm_interface : 0u]);
    v9x_vm_format_hex32(number, (unsigned long)v9x_vm_io_base);
    write("VmIoBase", number + 4);
    v9x_vm_format_hex32(number, (unsigned long)v9x_vm_svga_version);
    write("VmSvgaVersion", number);
    v9x_vm_format_hex32(number, v9x_vm_svga_caps);
    write("VmSvgaCaps", number);
    v9x_vm_format_hex32(number, (unsigned long)v9x_vm_dispi_id);
    write("VmDispiId", number + 4);
    v9x_vm_format_u32(number, (unsigned long)v9x_vm_set_width);
    write("VmSetWidth", number);
    v9x_vm_format_u32(number, (unsigned long)v9x_vm_set_pitch);
    write("VmSetPitch", number);
    write("VmSetResult", v9x_vm_set_result != 0u ? "ok" : "refused");
    v9x_vm_format_u32(number, v9x_vbe_vram_reported);
    write("VmVramBytes", number);
}

const V9X_HW16_OPS v9x_hw16 = {
    "vm",
    v9x_vm_devices,
    (unsigned short)(sizeof(v9x_vm_devices) / sizeof(v9x_vm_devices[0])),
    v9x_vm_modes,
    (unsigned short)(sizeof(v9x_vm_modes) / sizeof(v9x_vm_modes[0])),
    /* Unused: no mode goes through 4F02h. */
    V9X_HW16_VBE_LINEAR,
    /* 16 MiB, the VRAM both measured hosts give by default and the
     * largest mode's 9 MiB with room for a DirectDraw heap. */
    0x00ffu, 0xffffu,
    v9x_vm_publish_diagnostics,
    0,
    /* NULL: set_mode checks its own readback. */
    0,
    v9x_vm_read_aperture,
    v9x_vm_read_video_memory,
    0,
    /* An adapter the list does not name is not this family's. */
    0u,
    0,
    0,
    0u,
    0,
    0,
    0,
    0,
    v9x_vm_set_mode,
    v9x_vm_load_palette,
    v9x_vm_leave_mode
};
