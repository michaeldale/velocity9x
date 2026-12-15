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
 *     locked to the row's where SVGA_CAP_PITCHLOCK allows, then ENABLE,
 *     then the command FIFO (Phase 2), with the host's tracing of frame
 *     buffer writes kept on where it offers it.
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
#include "velocity9x/svga3d_cmd.h"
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
extern unsigned long __far __pascal V9xVmFifoMap(unsigned long physical,
                                                 unsigned long bytes);
extern unsigned short __far __pascal V9xMiniVmPool(
    unsigned long bytes, unsigned long __far *linear,
    unsigned long __far *physical, unsigned long __far *size);
/* runtime.asm, every family: the engine selector, here over the FIFO,
 * and 32-bit accesses through it (one bus cycle each). The host test
 * (test_hw16_modes.c) shares plain stubs for the two accesses with
 * ati_gamma16.c, which declares them the same way. */
#if defined(__WATCOMC__) && defined(_M_I86)
#define V9X_VM_RUNTIME __far __pascal
#else
#define V9X_VM_RUNTIME
#endif
extern unsigned short __far __pascal V9xEngineSelector(
    unsigned long linear_base, unsigned short limit);
extern unsigned long V9X_VM_RUNTIME V9xEngineRead(unsigned short offset);
extern void V9X_VM_RUNTIME V9xEngineWrite(unsigned short offset,
                                          unsigned long value);

/* runtime.asm (V9X_HW_CURSOR): the DIB Engine's cursor entries, with the
 * screen PDEVICE as the extra last argument. ddi.c: that PDEVICE, null
 * between Disable and Enable; only compared and passed on here, so it is
 * declared without its type, which needs windows.h. */
extern void __far __pascal V9xDibSetCursorCall(void __far *shape,
                                               void __far *device);
extern void __far __pascal V9xDibMoveCursorCall(short x, short y,
                                                void __far *device);
extern void __far *v9x_driver_pdevice;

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

/* The SVGA II FIFO (v9x_vm_fifo_start). What the adapter reported, the
 * layout chosen, and how far the bring-up got. */
#define V9X_VM_FIFO_OFF       0u  /* not SVGA II, or not tried */
#define V9X_VM_FIFO_LAYOUT    1u  /* refused by v9x_vm_fifo_layout */
#define V9X_VM_FIFO_MAP       2u  /* DPMI 0800h refused */
#define V9X_VM_FIFO_SELECTOR  3u  /* no selector over the mapping */
#define V9X_VM_FIFO_SYNC      4u  /* the host did not drain the FIFO */
#define V9X_VM_FIFO_READY     5u
static unsigned short v9x_vm_fifo_state;
static unsigned long v9x_vm_fifo_physical;
static unsigned long v9x_vm_fifo_linear;
static unsigned long v9x_vm_fifo_bytes;
static unsigned long v9x_vm_fifo_regs;
static unsigned long v9x_vm_fifo_min;
static unsigned long v9x_vm_fifo_max;
static unsigned long v9x_vm_fifo_caps;
/* Where the next doubleword of the command being written goes. Read back
 * from NEXT_CMD before each command (v9x_vm_fifo_reserve), not kept from
 * the last one: this driver is not the FIFO's only writer once something
 * submits SVGA3D commands, and the copy left behind by another writer would
 * put the next pointer shape over its commands
 * (docs\decisions\2026-12-15-vm-guest-backed-3d-executes.md). */
static unsigned long v9x_vm_fifo_next;
/* SVGA_REG_TRACES as read back after the bring-up, or FFFFFFFFh where
 * the adapter has no SVGA_CAP_TRACES. */
static unsigned long v9x_vm_fifo_traces = 0xfffffffful;

/* Mode sets and DOS boxes so far, in the engine descriptor for SVGA3D: the
 * HAL makes the host's object tables anew whenever it changes. */
static unsigned short v9x_vm_mode_count;

/* SVGA3D through guest-backed objects (v9x_vm_3d_start): how far it got,
 * and the guest RAM the mini-VDD gave for them. The HAL's engine
 * (src\display32\engines\eng_svga.c) draws with both. */
#define V9X_VM_3D_OFF         0u  /* no FIFO, or not tried */
#define V9X_VM_3D_NO_OBJECTS  1u  /* no SVGA_CAP_GBOBJECTS */
#define V9X_VM_3D_NO_DEVICE   2u  /* 3D is off in the virtual machine */
#define V9X_VM_3D_NO_MEMORY   3u  /* too little RAM, or no such block */
#define V9X_VM_3D_READY       4u
static unsigned short v9x_vm_3d_state;
static unsigned long v9x_vm_3d_ram_pages;
static unsigned long v9x_vm_pool_linear;
static unsigned long v9x_vm_pool_physical;
static unsigned long v9x_vm_pool_size;

/*
 * hw16.h engine_pool: DirectDraw's texture heap, the end of the block that
 * the HAL is not given. VMware holds video memory to 16 MiB, whatever the
 * virtual machine asks for, and two 1024x768x32 buffers and their Z take
 * nine of them (docs\decisions\2026-12-16-vm-3dmark2001-half-frames.md).
 * The offset is from the frame buffer's mapping, and wraps: the block is
 * mapped on its own, on either side of it. Asked after
 * fill_engine_descriptor, which is told where that mapping is.
 */
static unsigned long v9x_vm_fb_linear;

static unsigned long v9x_vm_texture_heap(unsigned long *bytes)
{
    *bytes = 0ul;
    if (v9x_vm_interface != V9X_VM_IFACE_SVGA ||
        v9x_vm_3d_state != V9X_VM_3D_READY || v9x_vm_fb_linear == 0ul) {
        return 0ul;
    }
    *bytes = v9x_vm_heap_bytes(v9x_vm_pool_size);
    return v9x_vm_pool_linear + (v9x_vm_pool_size - *bytes) -
           v9x_vm_fb_linear;
}

/* hw16.h engine_reserve_offset: the block's physical address. */
static unsigned long v9x_vm_pool_address(void)
{
    return v9x_vm_pool_physical;
}

/*
 * hw16.h fill_engine_descriptor, for every vm device. Flips only where
 * DISPI is the interface, through its offset registers
 * (src\display32\engines\vm_scanout.c): SVGA II has no start address
 * outside screen objects. VMware with 3D is the SVGA3D engine, whose
 * fields are the HAL's own reading of them (eng_svga.c) and which shows a
 * flip by copying it; without 3D the answer is NONE, and flips are declined
 * (docs\issues\2026-12-15-declined-flips-show-every-other-frame.md). Asked
 * after the mode set that chose the interface.
 */
static void v9x_vm_fill_engine_descriptor(
    unsigned long framebuffer_linear_base,
    unsigned long *control_linear_base,
    unsigned long *mapped_aperture_bytes, unsigned long *engine_type,
    unsigned long *engine_caps, unsigned long *gtt_linear_base,
    unsigned long *ring_linear_base, unsigned long *ring_bytes)
{
    v9x_vm_fb_linear = framebuffer_linear_base;
    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;
    if (v9x_vm_interface == V9X_VM_IFACE_DISPI) {
        *engine_type = V9X_DD_ENGINE_TYPE_VM_DISPI;
        *engine_caps = V9X_DD_ENGINE_CAP_FLIP;
    } else if (v9x_vm_interface == V9X_VM_IFACE_SVGA &&
               v9x_vm_3d_state == V9X_VM_3D_READY &&
               v9x_vm_fifo_state == V9X_VM_FIFO_READY) {
        *engine_type = V9X_DD_ENGINE_TYPE_VM_SVGA3D;
        *engine_caps = V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_DDI8;
        *control_linear_base = v9x_vm_fifo_linear;
        *mapped_aperture_bytes = v9x_vm_fifo_max;
        *gtt_linear_base = ((unsigned long)v9x_vm_mode_count << 16) |
                           (unsigned long)v9x_vm_io_base;
        *ring_linear_base = v9x_vm_pool_linear;
        *ring_bytes = v9x_vm_pool_size - v9x_vm_heap_bytes(v9x_vm_pool_size);
    } else {
        *engine_type = V9X_DD_ENGINE_TYPE_NONE;
        *engine_caps = 0ul;
    }
}

const V9X_HW16_DEVICE v9x_vm_svga2_device = {
    0x15adu, 0x0405u,
    "VMware SVGA II",
    "15AD", "0405",
    "vm-unavailable-v1",
    "vm-registers",
    "none", "not-advertised",
    0, v9x_vm_fill_engine_descriptor,
    /* The SVGA II frame buffer is BAR1 on VMware and QEMU; read_aperture
     * asks the adapter (SVGA_REG_FB_START) rather than this. */
    1u,
    0u, 0ul, v9x_vm_pool_address,
    0u, 0, 0u,
    v9x_vm_texture_heap
};

/* VirtualBox's own 80EE:BEEF is not listed until it is measured (plan
 * Phase 4); it stays on the vbe family's class fallback. */

const V9X_HW16_DEVICE v9x_vm_bochs_device = {
    0x1234u, 0x1111u,
    "QEMU/Bochs standard VGA",
    "1234", "1111",
    "vm-unavailable-v1",
    "vm-registers",
    "none", "not-advertised",
    0, v9x_vm_fill_engine_descriptor,
    /* DISPI only, no SVGA II port: read_aperture takes BAR0, the 16 MiB
     * prefetchable frame buffer (FD000000h on QEMU 11, Phase 0). */
    0u,
    0u, 0ul, 0,
    0u, 0, 0u
};

static const V9X_HW16_DEVICE * const v9x_vm_devices[] = {
    &v9x_vm_svga2_device,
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

/*
 * Wait for the host to process everything in the FIFO: SYNC asks it to,
 * BUSY reads non-zero until it has (svga_reg.h, "FIFO Synchronization
 * Registers"). Bounded, so a host that never drains cannot hang the
 * driver; each read is a trap to the host, so the bound is generous.
 */
#define V9X_VM_SYNC_POLLS 200000ul

static unsigned short v9x_vm_fifo_sync(void)
{
    unsigned long polls = V9X_VM_SYNC_POLLS;

    v9x_vm_svga_write(V9X_SVGA_REG_SYNC, 1ul);
    while (v9x_vm_svga_read(V9X_SVGA_REG_BUSY) != 0ul) {
        if (--polls == 0ul) {
            return 0u;
        }
    }
    return 1u;
}

/*
 * Room for a whole command of `bytes` at NEXT_CMD, draining the host first
 * when there is not: a command is never left half written for the host to
 * read. 1 when it fits. Starts from NEXT_CMD as it stands, wherever the
 * last writer left it; an offset outside the ring is refused, as nothing
 * could be written there.
 */
static unsigned short v9x_vm_fifo_reserve(unsigned long bytes)
{
    v9x_vm_fifo_next = V9xEngineRead(
        (unsigned short)(V9X_SVGA_FIFO_NEXT_CMD * 4u));
    if (v9x_vm_fifo_next < v9x_vm_fifo_min ||
        v9x_vm_fifo_next >= v9x_vm_fifo_max) {
        return 0u;
    }
    if (v9x_vm_fifo_room(v9x_vm_fifo_next,
                         V9xEngineRead((unsigned short)(
                             V9X_SVGA_FIFO_STOP * 4u)),
                         v9x_vm_fifo_min, v9x_vm_fifo_max) >= bytes) {
        return 1u;
    }
    if (v9x_vm_fifo_sync() == 0u) {
        return 0u;
    }
    return (unsigned short)(
        v9x_vm_fifo_room(v9x_vm_fifo_next,
                         V9xEngineRead((unsigned short)(
                             V9X_SVGA_FIFO_STOP * 4u)),
                         v9x_vm_fifo_min, v9x_vm_fifo_max) >= bytes);
}

/*
 * One doubleword into the FIFO at NEXT_CMD, then NEXT_CMD past it, after
 * v9x_vm_fifo_reserve made room. The legacy protocol lets a command go in
 * a word at a time and across the wrap: the host reads only up to
 * NEXT_CMD.
 */
static void v9x_vm_fifo_put(unsigned long value)
{
    V9xEngineWrite((unsigned short)v9x_vm_fifo_next, value);
    v9x_vm_fifo_next = v9x_vm_fifo_advance(v9x_vm_fifo_next,
                                           v9x_vm_fifo_min,
                                           v9x_vm_fifo_max);
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_NEXT_CMD * 4u),
                   v9x_vm_fifo_next);
}

/* SVGAFifoCmdUpdate with its command word. */
#define V9X_VM_UPDATE_BYTES    20ul

/*
 * Bring the FIFO up after an SVGA II mode set (svga_reg.h, "FIFO"): map
 * it, write MIN, MAX, NEXT_CMD and STOP, then CONFIG_DONE. With the FIFO
 * on, the host stops tracing frame buffer writes unless SVGA_REG_TRACES
 * says otherwise, and GDI draws on the CPU, so TRACES is set where the
 * adapter offers it (Decision 2 in docs\plans\vm-family.md). Then one
 * full-screen SVGA_CMD_UPDATE and a sync, which shows the host reads the
 * FIFO: STOP has caught up with NEXT_CMD.
 *
 * A later mode set (a resolution change, a DOS box's return) finds the
 * FIFO configured and only drains it; the layout does not depend on the
 * mode. If the host has cleared CONFIG_DONE meanwhile, it is set up
 * again.
 */
static void v9x_vm_fifo_start(unsigned short width, unsigned short height)
{
    unsigned long linear;

    if (v9x_vm_fifo_state == V9X_VM_FIFO_READY &&
        v9x_vm_svga_read(V9X_SVGA_REG_CONFIG_DONE) != 0ul) {
        if (v9x_vm_fifo_sync() == 0u) {
            v9x_vm_fifo_state = V9X_VM_FIFO_SYNC;
        }
        return;
    }

    v9x_vm_fifo_physical = v9x_vm_svga_read(V9X_SVGA_REG_MEM_START);
    v9x_vm_fifo_bytes = v9x_vm_svga_read(V9X_SVGA_REG_MEM_SIZE);
    v9x_vm_fifo_regs = 0ul;
    if ((v9x_vm_svga_caps & V9X_SVGA_CAP_EXTENDED_FIFO) != 0ul) {
        v9x_vm_fifo_regs = v9x_vm_svga_read(V9X_SVGA_REG_MEM_REGS);
    }
    if (v9x_vm_fifo_layout(v9x_vm_svga_caps, v9x_vm_fifo_regs,
                           v9x_vm_fifo_bytes, &v9x_vm_fifo_min,
                           &v9x_vm_fifo_max) == 0u) {
        v9x_vm_fifo_state = V9X_VM_FIFO_LAYOUT;
        return;
    }
    linear = V9xVmFifoMap(v9x_vm_fifo_physical, v9x_vm_fifo_max);
    if (linear == 0ul) {
        v9x_vm_fifo_state = V9X_VM_FIFO_MAP;
        return;
    }
    if (V9xEngineSelector(linear,
                          (unsigned short)(v9x_vm_fifo_max - 1ul)) == 0u) {
        v9x_vm_fifo_state = V9X_VM_FIFO_SELECTOR;
        return;
    }
    v9x_vm_fifo_linear = linear;

    v9x_vm_svga_write(V9X_SVGA_REG_CONFIG_DONE, 0ul);
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_MIN * 4u),
                   v9x_vm_fifo_min);
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_MAX * 4u),
                   v9x_vm_fifo_max);
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_NEXT_CMD * 4u),
                   v9x_vm_fifo_min);
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_STOP * 4u),
                   v9x_vm_fifo_min);
    v9x_vm_fifo_next = v9x_vm_fifo_min;
    v9x_vm_svga_write(V9X_SVGA_REG_CONFIG_DONE, 1ul);

    if ((v9x_vm_svga_caps & V9X_SVGA_CAP_TRACES) != 0ul) {
        v9x_vm_svga_write(V9X_SVGA_REG_TRACES, 1ul);
        v9x_vm_fifo_traces = v9x_vm_svga_read(V9X_SVGA_REG_TRACES);
    }
    /* The FIFO capability word is the host's, written once the FIFO is
     * configured; it exists only past the four basic registers. */
    v9x_vm_fifo_caps = 0ul;
    if (v9x_vm_fifo_regs > V9X_SVGA_FIFO_CAPABILITIES) {
        v9x_vm_fifo_caps = V9xEngineRead(
            (unsigned short)(V9X_SVGA_FIFO_CAPABILITIES * 4u));
    }

    if (v9x_vm_fifo_reserve(V9X_VM_UPDATE_BYTES) != 0u) {
        v9x_vm_fifo_put(V9X_SVGA_CMD_UPDATE);
        v9x_vm_fifo_put(0ul);
        v9x_vm_fifo_put(0ul);
        v9x_vm_fifo_put((unsigned long)width);
        v9x_vm_fifo_put((unsigned long)height);
    }
    if (v9x_vm_fifo_next == v9x_vm_fifo_min ||
        v9x_vm_fifo_sync() == 0u ||
        V9xEngineRead((unsigned short)(V9X_SVGA_FIFO_STOP * 4u)) !=
            v9x_vm_fifo_next) {
        /* Hand the screen back to the host's own tracing, which is what
         * a FIFO that is not configured gets. */
        v9x_vm_svga_write(V9X_SVGA_REG_CONFIG_DONE, 0ul);
        v9x_vm_fifo_state = V9X_VM_FIFO_SYNC;
        return;
    }
    v9x_vm_fifo_state = V9X_VM_FIFO_READY;
}

/*
 * Whether this host draws through guest-backed objects, and the guest RAM
 * for them (docs\decisions\2026-12-15-vm-guest-backed-3d-executes.md). The
 * FIFO's own 3D version reads 0 on such a host and is not asked. Tried
 * once, at the first mode set, which is during Windows' start: contiguous
 * memory is easiest to get then. A host without 3D is asked for none.
 */
static void v9x_vm_3d_start(void)
{
    unsigned long bytes;
    unsigned long linear = 0ul;
    unsigned long physical = 0ul;
    unsigned long size = 0ul;

    if (v9x_vm_3d_state != V9X_VM_3D_OFF ||
        v9x_vm_fifo_state != V9X_VM_FIFO_READY) {
        return;
    }
    if ((v9x_vm_svga_caps & V9X_SVGA_CAP_GBOBJECTS) == 0ul) {
        v9x_vm_3d_state = V9X_VM_3D_NO_OBJECTS;
        return;
    }
    v9x_vm_svga_write(V9X_SVGA_REG_DEV_CAP, V9X_SVGA3D_DEVCAP_3D);
    if (v9x_vm_svga_read(V9X_SVGA_REG_DEV_CAP) == 0ul) {
        v9x_vm_3d_state = V9X_VM_3D_NO_DEVICE;
        return;
    }

    v9x_vm_3d_state = V9X_VM_3D_NO_MEMORY;
    if (V9xMiniVmPool(0ul, &linear, &physical, &size) == 0u) {
        return;
    }
    v9x_vm_3d_ram_pages = size;
    for (bytes = v9x_vm_pool_bytes(size); bytes != 0ul;
         bytes = v9x_vm_pool_smaller(bytes)) {
        if (V9xMiniVmPool(bytes, &linear, &physical, &size) != 0u) {
            v9x_vm_pool_linear = linear;
            v9x_vm_pool_physical = physical;
            v9x_vm_pool_size = size;
            v9x_vm_3d_state = V9X_VM_3D_READY;
            return;
        }
    }
}

/*
 * The pointer (docs\plans\vm-family.md, Phase 2): GDI's SetCursor (ordinal
 * 102) and MoveCursor (103), which dib_thunks.asm jumps to under
 * V9X_HW_CURSOR, as it does to cursor16.c in the intel-gma family.
 *
 * The shape goes to the host by SVGA_CMD_DEFINE_CURSOR as GDI gives it: a
 * 1-bit AND mask and an XOR mask at 1 bit or at the screen's depth, the
 * form a DIB Engine driver is handed (VmCursorShape=20202004, VMware 26),
 * so inverting pixels such as the text I-beam's are the host's to draw
 * as well. The position goes through cursor bypass 3: FIFO registers the
 * host reads whenever CURSOR_COUNT changes, so MoveCursor, which the
 * mouse driver may call at interrupt time, only writes memory. A shape
 * the check or the FIFO refuses goes to the DIB Engine as before, and
 * every position goes to the DIB Engine too, so whichever draws the next
 * shape starts in the right place.
 *
 * Off while the screen is not this driver's (Disable, a full-screen DOS
 * box: V9xCursorHide), defined and shown again once it is
 * (V9xCursorRestore).
 */
typedef struct {
    short hot_x;
    short hot_y;
    short width;
    short height;
    short width_bytes;
    unsigned char planes;
    unsigned char bits_pixel;
} V9X_VM_CURSOR_HEADER;

typedef char v9x_vm_cursor_header_is_12_bytes[
    sizeof(V9X_VM_CURSOR_HEADER) == 12u ? 1 : -1];

/* The current shape is the host's, not the DIB Engine's. */
static unsigned short v9x_vm_cursor_hardware;
/* The host is showing it now. */
static unsigned short v9x_vm_cursor_shown;
/* The last define the FIFO refused. */
static unsigned short v9x_vm_cursor_define_failed;
/* SetCursor calls with a shape, and the last such shape's header as GDI
 * gave it, for V9XHW.INI: what this driver is asked to show. */
static unsigned long v9x_vm_cursor_sets;
static V9X_VM_CURSOR_HEADER v9x_vm_cursor_last;
/* The last position GDI gave: the hot spot's. */
static short v9x_vm_cursor_x;
static short v9x_vm_cursor_y;
/* The shape, kept to define again after a mode set. */
static V9X_VM_CURSOR_HEADER v9x_vm_cursor_shape;
static unsigned char v9x_vm_cursor_and[V9X_VM_CURSOR_AND_BYTES];
static unsigned char v9x_vm_cursor_xor[V9X_VM_CURSOR_XOR_BYTES];
/* The depth of the mode set last: a colour shape's XOR mask is at it. */
static unsigned short v9x_vm_mode_bpp;

/* The adapter offers a cursor and bypass 3, and the FIFO is up. */
static unsigned short v9x_vm_cursor_ready(void)
{
    return (unsigned short)(
        v9x_vm_interface == V9X_VM_IFACE_SVGA &&
        v9x_vm_fifo_state == V9X_VM_FIFO_READY &&
        (v9x_vm_svga_caps & V9X_SVGA_CAP_CURSOR) != 0ul &&
        (v9x_vm_fifo_caps & V9X_SVGA_FIFO_CAP_CURSOR_BYPASS_3) != 0ul);
}

/* Bypass 3: position and visibility, then the count that tells the host
 * they changed (svga_reg.h, SVGA_FIFO_CURSOR_COUNT). Memory writes only. */
static void v9x_vm_cursor_bypass(unsigned long on)
{
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_CURSOR_X * 4u),
                   (unsigned long)(long)v9x_vm_cursor_x);
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_CURSOR_Y * 4u),
                   (unsigned long)(long)v9x_vm_cursor_y);
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_CURSOR_ON * 4u), on);
    V9xEngineWrite((unsigned short)(V9X_SVGA_FIFO_CURSOR_COUNT * 4u),
                   V9xEngineRead((unsigned short)(
                       V9X_SVGA_FIFO_CURSOR_COUNT * 4u)) + 1ul);
}

/* The kept shape to the host, whole or not at all. 1 when queued. */
static unsigned short v9x_vm_cursor_define(void)
{
    const V9X_VM_CURSOR_HEADER *shape = &v9x_vm_cursor_shape;
    v9x_u16 width = (v9x_u16)shape->width;
    v9x_u16 depth = (v9x_u16)shape->bits_pixel;
    unsigned short and_words = v9x_vm_cursor_row_words(width, 1u);
    unsigned short xor_words = v9x_vm_cursor_row_words(width, depth);
    v9x_u16 xor_row_bytes = v9x_vm_cursor_xor_row_bytes(
        width, (v9x_u16)shape->width_bytes, depth);
    unsigned short row;
    unsigned short word;

    if (v9x_vm_fifo_reserve(v9x_vm_cursor_define_bytes(
            width, (v9x_u16)shape->height, depth)) == 0u) {
        v9x_vm_cursor_define_failed = 1u;
        return 0u;
    }
    v9x_vm_fifo_put(V9X_SVGA_CMD_DEFINE_CURSOR);
    v9x_vm_fifo_put(0ul);
    v9x_vm_fifo_put((unsigned long)shape->hot_x);
    v9x_vm_fifo_put((unsigned long)shape->hot_y);
    v9x_vm_fifo_put((unsigned long)width);
    v9x_vm_fifo_put((unsigned long)shape->height);
    v9x_vm_fifo_put(1ul);
    v9x_vm_fifo_put((unsigned long)depth);
    for (row = 0u; row < (unsigned short)shape->height; ++row) {
        for (word = 0u; word < and_words; ++word) {
            v9x_vm_fifo_put(v9x_vm_cursor_mask_word(
                v9x_vm_cursor_and, (v9x_u16)shape->width_bytes, row,
                word));
        }
    }
    for (row = 0u; row < (unsigned short)shape->height; ++row) {
        for (word = 0u; word < xor_words; ++word) {
            v9x_vm_fifo_put(v9x_vm_cursor_mask_word(
                v9x_vm_cursor_xor, xor_row_bytes, row, word));
        }
    }
    v9x_vm_cursor_define_failed = 0u;
    return 1u;
}

/* Keep a shape the host can show. 0 when it cannot, which leaves the kept
 * shape as it was. */
static unsigned short v9x_vm_cursor_take(
    const V9X_VM_CURSOR_HEADER __far *header)
{
    const unsigned char __far *masks =
        (const unsigned char __far *)(header + 1);
    unsigned short and_bytes;
    unsigned short xor_bytes;
    unsigned short at;

    if (header->width <= 0 || header->height <= 0 ||
        header->width_bytes <= 0 ||
        v9x_vm_cursor_check((v9x_u16)header->width,
                            (v9x_u16)header->height,
                            (v9x_u16)header->width_bytes,
                            (v9x_u16)header->planes,
                            (v9x_u16)header->bits_pixel,
                            (v9x_u16)v9x_vm_mode_bpp) == 0u) {
        return 0u;
    }
    /* The AND mask, then the XOR mask at the shape's depth; the check
     * bounded both by their buffers. */
    and_bytes = (unsigned short)(header->width_bytes * header->height);
    xor_bytes = (unsigned short)(
        v9x_vm_cursor_xor_row_bytes((v9x_u16)header->width,
                                    (v9x_u16)header->width_bytes,
                                    (v9x_u16)header->bits_pixel) *
        (unsigned short)header->height);
    for (at = 0u; at < and_bytes; ++at) {
        v9x_vm_cursor_and[at] = masks[at];
    }
    for (at = 0u; at < xor_bytes; ++at) {
        v9x_vm_cursor_xor[at] = masks[and_bytes + at];
    }
    v9x_vm_cursor_shape = *header;
    return 1u;
}

/* "on", "software-shape", or why the host cursor cannot be used. */
const char __far * V9X_LEAF_FAR v9x_cursor_state_text(void)
{
    if (v9x_vm_interface != V9X_VM_IFACE_SVGA) {
        return "no-svga";
    }
    if (v9x_vm_fifo_state != V9X_VM_FIFO_READY) {
        return "no-fifo";
    }
    if (v9x_vm_cursor_ready() == 0u) {
        return "no-cursor-caps";
    }
    if (v9x_vm_cursor_define_failed != 0u) {
        return "define-refused";
    }
    return v9x_vm_cursor_hardware != 0u ? "on" : "software-shape";
}

/* sswitch16.c's and Disable's: the screen is someone else's from now. */
void __far __pascal V9xCursorHide(void)
{
    if (v9x_vm_cursor_shown != 0u) {
        v9x_vm_cursor_bypass(V9X_SVGA_CURSOR_ON_HIDE);
        v9x_vm_cursor_shown = 0u;
    }
}

/* After the mode is set again and the DIB Engine may draw. The shape is
 * defined again: what the host keeps across a mode set is not known. A
 * colour shape at the old mode's depth cannot be: it stays off until GDI
 * gives the next shape, as it does after a mode change. */
void __far __pascal V9xCursorRestore(void)
{
    if (v9x_vm_cursor_hardware == 0u || v9x_vm_cursor_ready() == 0u) {
        return;
    }
    if ((v9x_u16)v9x_vm_cursor_shape.bits_pixel != 1u &&
        (unsigned short)v9x_vm_cursor_shape.bits_pixel != v9x_vm_mode_bpp) {
        V9xCursorHide();
        return;
    }
    if (v9x_vm_cursor_define() == 0u) {
        return;
    }
    v9x_vm_cursor_bypass(V9X_SVGA_CURSOR_ON_SHOW);
    v9x_vm_cursor_shown = 1u;
}

void __loadds __far __pascal V9xCursorSet(void __far *shape)
{
    /* GDI may call while the display is disabled; the DIB Engine's cursor
     * routines dereference the PDEVICE, which is null then. */
    if (v9x_driver_pdevice == 0) {
        return;
    }
    if (shape != 0) {
        ++v9x_vm_cursor_sets;
        v9x_vm_cursor_last = *(const V9X_VM_CURSOR_HEADER __far *)shape;
    }
    if (shape != 0 && v9x_vm_cursor_ready() != 0u &&
        v9x_vm_cursor_take((const V9X_VM_CURSOR_HEADER __far *)shape) !=
            0u &&
        v9x_vm_cursor_define() != 0u) {
        if (v9x_vm_cursor_hardware == 0u) {
            /* Take the DIB Engine's cursor off the screen first. */
            V9xDibSetCursorCall(0, v9x_driver_pdevice);
            v9x_vm_cursor_hardware = 1u;
        }
        v9x_vm_cursor_bypass(V9X_SVGA_CURSOR_ON_SHOW);
        v9x_vm_cursor_shown = 1u;
        return;
    }
    if (v9x_vm_cursor_hardware != 0u) {
        V9xCursorHide();
        v9x_vm_cursor_hardware = 0u;
    }
    V9xDibSetCursorCall(shape, v9x_driver_pdevice);
}

void __loadds __far __pascal V9xCursorMove(short x, short y)
{
    if (v9x_driver_pdevice == 0) {
        return;
    }
    v9x_vm_cursor_x = x;
    v9x_vm_cursor_y = y;
    if (v9x_vm_cursor_shown != 0u) {
        v9x_vm_cursor_bypass(V9X_SVGA_CURSOR_ON_SHOW);
    }
    V9xDibMoveCursorCall(x, y, v9x_driver_pdevice);
}

static unsigned short V9X_LEAF_FAR v9x_vm_set_mode(
    const V9X_HW16_DEVICE *device, unsigned short width,
    unsigned short height, unsigned short bpp, unsigned short pitch)
{
    (void)device;
    ++v9x_vm_mode_count;
    v9x_vm_probe_adapter();

    if (v9x_vm_interface == V9X_VM_IFACE_DISPI) {
        v9x_vm_set_result = v9x_vm_set_dispi(width, height, bpp, pitch);
    } else if (v9x_vm_interface == V9X_VM_IFACE_SVGA) {
        v9x_vm_set_result = v9x_vm_set_svga(width, height, bpp, pitch);
        v9x_vm_mode_bpp = bpp;
        /* The mode stands without the FIFO; a FIFO that does not come up
         * is recorded, not fatal. */
        if (v9x_vm_set_result != 0u) {
            v9x_vm_fifo_start(width, height);
            v9x_vm_3d_start();
        }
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
    static const char *const fifo_states[] = {
        "off", "layout-refused", "map-refused", "no-selector",
        "sync-failed", "ready"
    };
    static const char *const states_3d[] = {
        "off", "no-objects", "no-device", "no-memory", "ready"
    };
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

    write("VmFifo", fifo_states[v9x_vm_fifo_state <= V9X_VM_FIFO_READY ?
                                v9x_vm_fifo_state : 0u]);
    v9x_vm_format_hex32(number, v9x_vm_fifo_physical);
    write("VmFifoPhysical", number);
    v9x_vm_format_u32(number, v9x_vm_fifo_bytes);
    write("VmFifoBytes", number);
    v9x_vm_format_u32(number, v9x_vm_fifo_regs);
    write("VmFifoRegs", number);
    v9x_vm_format_hex32(number, v9x_vm_fifo_min);
    write("VmFifoMin", number);
    v9x_vm_format_hex32(number, v9x_vm_fifo_max);
    write("VmFifoMax", number);
    v9x_vm_format_hex32(number, v9x_vm_fifo_caps);
    write("VmFifoCaps", number);
    v9x_vm_format_hex32(number, v9x_vm_fifo_traces);
    write("VmTraces", number);

    write("Vm3D", states_3d[v9x_vm_3d_state <= V9X_VM_3D_READY ?
                            v9x_vm_3d_state : 0u]);
    v9x_vm_format_u32(number, v9x_vm_3d_ram_pages);
    write("VmRamPages", number);
    v9x_vm_format_u32(number, v9x_vm_pool_size);
    write("VmPoolBytes", number);
    v9x_vm_format_u32(number, v9x_vm_heap_bytes(v9x_vm_pool_size));
    write("VmTextureHeap", number);
    v9x_vm_format_hex32(number, v9x_vm_pool_physical);
    write("VmPoolPhysical", number);
    v9x_vm_format_hex32(number, v9x_vm_pool_linear);
    write("VmPoolLinear", number);

    /* The cursor GDI last asked for: the count, then width, height, bits
     * a pixel and bytes a row, one byte each in hex, and the planes. */
    v9x_vm_format_u32(number, v9x_vm_cursor_sets);
    write("VmCursorSets", number);
    v9x_vm_format_hex32(number,
                        ((unsigned long)(unsigned char)
                             v9x_vm_cursor_last.width << 24) |
                        ((unsigned long)(unsigned char)
                             v9x_vm_cursor_last.height << 16) |
                        ((unsigned long)v9x_vm_cursor_last.bits_pixel << 8) |
                        (unsigned long)(unsigned char)
                            v9x_vm_cursor_last.width_bytes);
    write("VmCursorShape", number);
    v9x_vm_format_u32(number,
                      (unsigned long)v9x_vm_cursor_last.planes);
    write("VmCursorPlanes", number);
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
