/*
 * The tier-0 hardware table.
 *
 * This file is mostly holes, and that is the design. Every hook the interface
 * allows a family to supply is NULL here, which is what selects the
 * chip-agnostic default in each case: the VBE 4F02h mode set programs the card,
 * VBE 4F01h reports where its framebuffer landed, VBE 4F00h reports how much
 * memory it has, and the DIB Engine draws into it with the CPU. Nothing here
 * knows what chip it is talking to, so nothing here has to be ported to reach a
 * new one.
 *
 * What that costs is acceleration: engine_type stays NONE, so the 32-bit HAL
 * resolves no engine vtable and every blit falls to blt_cpu.c. A card that
 * deserves better gets a native family later; this is the floor, not the
 * ceiling.
 *
 * Known limit: the ViRGE/DX BIOS ignores the generic linear-framebuffer bit,
 * so this package is not expected to drive an S3 ViRGE. It refuses cleanly at
 * stage 3 rather than rendering wrongly. See hw16.h.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/pat.h"

/* enable16.c, filled in by the tier-0 stage-3 default from VBE 4F00h. */
extern unsigned long v9x_vbe_vram_reported;

/* runtime.asm, the mini-VDD's PAT verbs. PASCAL, so the first argument is
 * the farthest on the stack. */
extern unsigned short __far __pascal V9xMiniPatInfo(
    unsigned long __far *low, unsigned long __far *high,
    unsigned short __far *flags);
extern unsigned short __far __pascal V9xMiniPatCover(
    unsigned long linear, unsigned long bytes, unsigned long old_high,
    unsigned long new_high, unsigned long __far *pages,
    unsigned long __far *back, unsigned short __far *why);

static void v9x_vbe_write_combine(unsigned long linear, unsigned long bytes,
                                  unsigned short mtrr_reason,
                                  void (*write)(const char *key,
                                                const char *value));

/* ddi.c: the index V9xFindPciDevice matched, or 0xFFFF when nothing did.
 * This family runs either way, so the diagnostics have to say which. */
extern unsigned short v9x_pci_match;

/* ddi.c: vendor (low word) and device (high word) of the machine's first
 * display-class PCI device, read from config space when the family scan
 * missed, or 0 when unread/unreadable. The data lives on the display16 side
 * because reading it takes INT 1Ah, which this module must stay free of to
 * remain host-testable. */
extern unsigned long v9x_pci_display_ids;

/*
 * vbe16.c / enable16.c: the scan line length the card reported, the geometry
 * the driver is drawing with, and what the stride was before tier-0 touched it.
 *
 * These are published because a stride disagreement is invisible from inside
 * the guest: GDI writes and reads through the same number, so a framebuffer
 * grab looks perfect while the monitor shows shredded output. Only the host
 * looking at the emulator window can see the difference, and these are the
 * numbers that let it be diagnosed rather than eyeballed.
 */
extern unsigned short v9x_vbe_scan_bytes;
extern unsigned short v9x_vbe_scan_pixels;
extern unsigned short v9x_vbe_scan_lines;
extern unsigned short v9x_vbe_pitch_before;
extern unsigned short v9x_active_pitch;
extern unsigned short v9x_active_width;

/*
 * Not static: the per-object audit resolves this symbol by name to prove the
 * family's own table is in the image, the same way each S3 chip module exports
 * its device.
 *
 * Both per-chip hooks are NULL. There is no aperture to enable - the mode set
 * already did it - and no engine to describe.
 */
const V9X_HW16_DEVICE v9x_vbe_device = {
    /* No PCI id: the manifest's chip is ClassOnly since QEMU's 1234:1111
     * moved to the vm family (2026-12-15). 0000:0000 matches no function,
     * so the PCI scan always misses and the family runs as it always has
     * on an unnamed card (pci_match_optional below), publishing the
     * card's real ids as PciVendorId/PciDeviceId. */
    0x0000u, 0x0000u,
    /* Chip-agnostic wording on purpose: naming an emulator here stated it
     * as fact on whatever card the family runs on. Keep in sync with
     * Chips[0].Adapter in packaging\families\vbe\family.psd1. */
    "Generic VESA VBE linear framebuffer",
    "0000", "0000",
    "vbe-generic-unavailable-v1",
    "vbe-lfb",
    0,
    0,
    0,
    0,
    0u,
    0u,
    0ul,
    0,
    /*
     * Write-combined over the video memory the BIOS reports, not the 16 MiB
     * mapping: this entry stands in for any card the family is installed on,
     * and its BAR is not known, while the memory 4F00h/4F01h hand out
     * through the linear frame buffer has to be inside it. No engine reads
     * or writes this memory behind the CPU, so nothing needs draining
     * beyond the shared Unlock and Flip drains. NOWC.TXT turns it off.
     */
    V9X_HW16_WC_VRAM,
    /* When the BIOS's MTRRs refuse that, the same window through the page
     * attribute table (GitHub issue 25). */
    v9x_vbe_write_combine,
    /* No engine for GDI, and reads at 5-35 MB/s: the shadow's first home
     * (docs\plans\vbe-shadow-framebuffer.md). The CPU draws the 3D as well,
     * so with the RAM for it the first mode is a copied one too. */
    V9X_HW16_SCREEN_SHADOW_COPY_FIRST
};

static const V9X_HW16_DEVICE * const v9x_vbe_devices[] = {
    &v9x_vbe_device
};

/*
 * The VESA-standard mode numbers and their packed pitches.
 *
 * These are the same rows the S3 family publishes, and deliberately so: they
 * are VBE's own numbering rather than any vendor's, which is the whole reason
 * a generic package can carry a mode list at all. The ordering rule carries
 * over too - 640x400 sits after the other 8-bpp rows so this list runs in the
 * same order as the MODES registry key GDI enumerates, which is what lets
 * Doom95 find it.
 *
 * A BIOS that disagrees about any of these pitches is refused at stage 3
 * rather than adapted to; see v9x_vbe_default_aperture in enable16.c.
 */
static const V9X_HW16_MODE v9x_vbe_modes[] = {
    {  640u, 480u,  8u,  640u, 0x0101u, 254, 127 },
    {  800u, 600u,  8u,  800u, 0x0103u, 318, 159 },
    { 1024u, 768u,  8u, 1024u, 0x0105u, 407, 203 },
    {  640u, 400u,  8u,  640u, 0x0100u, 254, 127 },
    {  640u, 480u, 16u, 1280u, 0x0111u, 254, 127 },
    {  800u, 600u, 16u, 1600u, 0x0114u, 318, 159 },
    { 1024u, 768u, 16u, 2048u, 0x0117u, 407, 203 }
};

/* Decimal, into a caller-owned buffer of at least 11 bytes. Local rather than
 * shared: the equivalent helper lives in s3_regs16.c, which carries the S3
 * unlock sequence and so cannot be linked into a generic image. */
static void v9x_vbe_format_u32(char *text, unsigned long value)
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

/* Four uppercase hex digits, the same spelling the family tables use for
 * vendor_text/device_text, into a caller-owned buffer of at least 5 bytes. */
static void v9x_vbe_format_hex16(char *text, unsigned short value)
{
    static const char digits[] = "0123456789ABCDEF";
    text[0] = digits[(value >> 12) & 0x0fu];
    text[1] = digits[(value >> 8) & 0x0fu];
    text[2] = digits[(value >> 4) & 0x0fu];
    text[3] = digits[value & 0x0fu];
    text[4] = '\0';
}

/* Eight uppercase hex digits into a caller-owned buffer of at least 8. */
static void v9x_vbe_format_hex32(char *text, unsigned long value)
{
    v9x_vbe_format_hex16(text, (unsigned short)(value >> 16));
    v9x_vbe_format_hex16(text + 4, (unsigned short)(value & 0xffffu));
}

/* key = head, eight hex digits, mid, eight hex digits. */
static void v9x_vbe_pat_record(void (*write)(const char *key,
                                             const char *value),
                               const char *head, unsigned long first,
                               const char *mid, unsigned long second)
{
    char text[48];
    unsigned short at = 0u;

    while (*head != '\0') {
        text[at++] = *head++;
    }
    v9x_vbe_format_hex32(text + at, first);
    at += 8u;
    while (*mid != '\0') {
        text[at++] = *mid++;
    }
    v9x_vbe_format_hex32(text + at, second);
    at += 8u;
    text[at] = '\0';
    write("PatWrite", text);
}

/*
 * V9X_HW16_DEVICE.write_combine_fallback: write-combine the linear frame
 * buffer through PAT entry 4 when the MTRR plan refused for a reason the
 * BIOS's ranges caused (include\velocity9x\pat.h). The HD 4600's route
 * (hsw_hw16.c), with no engine reserve to cover.
 *
 * Only the video memory the BIOS reported is typed, not the whole mapping
 * enable16.c hands in: as for the MTRR window (V9X_HW16_WC_VRAM), this
 * family does not know the card's BAR, and the mapping past a small card's
 * memory may not be the card's. Rounded down to whole pages; an unknown
 * size leaves zero bytes, which the plan refuses as a bad range.
 */
static void v9x_vbe_write_combine(unsigned long linear, unsigned long bytes,
                                  unsigned short mtrr_reason,
                                  void (*write)(const char *key,
                                                const char *value))
{
    struct v9x_pat_plan plan;
    unsigned long low = 0ul;
    unsigned long high = 0ul;
    unsigned long pages = 0ul;
    unsigned long back = 0ul;
    unsigned long vram = v9x_vbe_vram_reported & ~(V9X_PAT_PAGE_BYTES - 1ul);
    unsigned short flags = 0u;
    unsigned short why = 0u;

    if (vram < bytes) {
        bytes = vram;
    }
    (void)V9xMiniPatInfo(&low, &high, &flags);
    if (v9x_pat_plan_wc(mtrr_reason, flags, high, linear, bytes,
                        &plan) == V9X_FALSE) {
        v9x_vbe_pat_record(write, "plan=", (unsigned long)plan.reason,
                           " hi=", high);
        return;
    }
    if (V9xMiniPatCover(linear, bytes, plan.old_high, plan.new_high,
                        &pages, &back, &why) == 0u) {
        v9x_vbe_pat_record(write, "why=", (unsigned long)why, " hi=", back);
        return;
    }
    v9x_vbe_pat_record(write, "ok pages=", pages, " hi=", back);
}

/*
 * Key order is the diagnostic contract; see the note in s3_regs16.c.
 *
 * No register is read here. On an unknown card there is no register this code
 * would know how to read, which is the point of the tier - so the clock and
 * acceleration keys report what is true rather than guessing.
 *
 * VbeVramBytes is the one fact tier-0 learns at run time, and the one worth
 * having in a bug report from a card nobody has tested.
 */
/*
 * The chip's own word, or the family default when it carries none.
 *
 * Both keys were literals here. That is how the intel-gma publisher went on
 * writing "not-advertised" after its chip had gained an engine and a word for
 * it: the value reaching V9XHW.INI came from a second copy nobody updated.
 * These devices all carry null today, so this changes no output - it removes
 * the place the next one would be got wrong.
 */
static const char *v9x_vbe_word(const char *value, const char *fallback)
{
    return value != 0 ? value : fallback;
}

static void v9x_vbe_publish_diagnostics(const V9X_HW16_DEVICE *device,
                                        v9x_hw16_write_fn write)
{
    char number[11];
    /*
     * This family accepts a card its device list does not name, so the entry
     * the caller hands back is the fallback first entry rather than a card
     * that answered. Publishing its ids then would state as fact that this is
     * a QEMU std-vga when it demonstrably is not - and a bug report from an
     * untested card is exactly where that lie would cost the most.
     */
    unsigned short matched = (unsigned short)(v9x_pci_match != 0xffffu);

    write("SchemaVersion", "1");
    /* "no chip-specific support", not "unrecognised": being un-named is the
     * tier working as designed, and the old wording read like a fault in the
     * one report a networkless machine sends back. Same reasoning for
     * "unclaimed" below - the driver read PCI fine and found no family entry,
     * which is not the same failure as being unable to match. */
    write("Adapter", matched ? device->adapter
                             : "Generic VESA adapter (no chip-specific support)");
    write("VendorId", matched ? device->vendor_text : "unclaimed");
    write("DeviceId", matched ? device->device_text : "unclaimed");
    if (matched == 0u && v9x_pci_display_ids != 0ul) {
        /* What the silicon actually is, from the display-class config-space
         * read ddi.c performed. Separate keys so a reader of VendorId= can
         * never mistake an unclaimed card for a claimed one. */
        v9x_vbe_format_hex16(number,
                             (unsigned short)(v9x_pci_display_ids & 0xffffu));
        write("PciVendorId", number);
        v9x_vbe_format_hex16(number,
                             (unsigned short)(v9x_pci_display_ids >> 16));
        write("PciDeviceId", number);
    }
    write("ClockDetector", device->clock_detector);
    write("ClockStatus", "unavailable");
    write("ModeSwitching", device->mode_switching);
    write("Acceleration", v9x_vbe_word(device->acceleration, "none"));
    write("Direct3D", v9x_vbe_word(device->direct3d, "not-advertised"));
    if (v9x_vbe_vram_reported != 0ul) {
        v9x_vbe_format_u32(number, v9x_vbe_vram_reported);
        write("VbeVramBytes", number);
    } else {
        write("VbeVramBytes", "unavailable");
    }

    /* The stride story, in the order it is worth reading: what the driver draws
     * with, what the card says it scans with, and what it said before any
     * correction. A mismatch between the first two is a shredded picture. */
    v9x_vbe_format_u32(number, (unsigned long)v9x_active_pitch);
    write("DrawPitch", number);
    v9x_vbe_format_u32(number, (unsigned long)v9x_vbe_scan_bytes);
    write("VbeScanBytes", number);
    v9x_vbe_format_u32(number, (unsigned long)v9x_vbe_scan_pixels);
    write("VbeScanPixels", number);
    v9x_vbe_format_u32(number, (unsigned long)v9x_vbe_pitch_before);
    write("VbeScanBefore", number);
}

const V9X_HW16_OPS v9x_hw16 = {
    "vbe",
    v9x_vbe_devices,
    (unsigned short)(sizeof(v9x_vbe_devices) / sizeof(v9x_vbe_devices[0])),
    v9x_vbe_modes,
    (unsigned short)(sizeof(v9x_vbe_modes) / sizeof(v9x_vbe_modes[0])),
    /* The generic linear-framebuffer bit, and only that. The no-clear bit is an
     * S3 BIOS quirk, and an unknown BIOS should start from a clean framebuffer
     * rather than inheriting the previous mode's contents. */
    V9X_HW16_VBE_LINEAR,
    /* 16 MiB: the QEMU std-vga BAR. Also the ceiling this family will believe
     * from 4F00h, since the DirectDraw heap has to stay inside the mapping. */
    0x00ffu, 0xffffu,
    v9x_vbe_publish_diagnostics,
    0,
    /* NULL: the mode set is sufficient. */
    0,
    /* NULL: ask the BIOS through 4F01h. This one hole is the family. */
    0,
    /* NULL, and necessarily so: this family knows nothing about the card it is
     * driving. 4F00h is the only source of a memory size here. */
    0,
    /* NULL: CreateDIBPDevice builds the screen PDEVICE. */
    0,
    /* A PCI miss is not fatal here, and since 2026-12-15 it is every boot:
     * the family names no id (its one entry is 0000:0000). It touches no
     * chip register, so any card reached through PCI\CC_0300 or Have Disk
     * gets the same BIOS-only path and either works or refuses at stage 3
     * on its own merits. */
    1u
};
