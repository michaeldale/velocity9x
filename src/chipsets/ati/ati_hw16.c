/*
 * The ATI Mach64 / Rage family table.
 *
 * Three chips, one binary, dispatched at run time by PCI id - the shape
 * s3_hw16.c proved at phase 8. Everything the two chips agree about lives
 * here; anything only one of them does belongs in that chip's own module, or
 * the per-object audit cannot tell them apart.
 *
 * At tier-0 they agree about everything, because neither supplies a hook. The
 * VBE 4F02h mode set programs the card, 4F01h reports where the framebuffer
 * landed, 4F00h reports its size, and the CPU draws. That is deliberately the
 * same starting point the generic vbe family occupies - the difference is that
 * this family names the hardware it claims, so it can grow native hooks
 * without disturbing the generic fallback.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/rs690_memory.h"

/* enable16.c, filled in by the tier-0 stage-3 default from VBE 4F00h. */
extern unsigned long v9x_vbe_vram_reported;

extern const V9X_HW16_DEVICE v9x_mach64_vt2_device;
extern const V9X_HW16_DEVICE v9x_rage_mobility_device;
extern const V9X_HW16_DEVICE v9x_rage_iic_device;
extern const V9X_HW16_DEVICE v9x_rage128_device;
extern const V9X_HW16_DEVICE v9x_evergreen_cedar_device;
extern const V9X_HW16_DEVICE v9x_evergreen_cedar_68fa_device;
extern const V9X_HW16_DEVICE v9x_evergreen_caicos_device;
extern const V9X_HW16_DEVICE v9x_evergreen_caicos_6779_device;
extern const V9X_HW16_DEVICE v9x_evergreen_juniper_device;
extern const V9X_HW16_DEVICE v9x_evergreen_redwood_device;
extern const V9X_HW16_DEVICE v9x_evergreen_turks_device;
extern const V9X_HW16_DEVICE v9x_evergreen_palm_device;
extern const V9X_HW16_DEVICE v9x_evergreen_trinity_device;
/* cedar_hw16.c: the Evergreen engine hook's outcome, and its heap, for
 * both of its rows. */
void v9x_cedar_publish_diagnostics(v9x_hw16_write_fn write);
/* cezanne_audio16.c (LEAFCODE): display audio after each mode set, the
 * Cezanne's DP itself and the DCE4 rows' HDMI through eg_audio16.c; and
 * the Cezanne hook's outcome. */
void V9X_LEAF_FAR v9x_ati_audio_after_mode_set(const V9X_HW16_DEVICE *device);
const char * V9X_LEAF_FAR v9x_dcn21_audio_state(void);
#ifdef V9X_HW16_PANEL_ROWS
/* rs880_panel16.c (LEAFCODE): the HD 4200's panel rows and scanout. */
unsigned short V9X_LEAF_FAR v9x_ati_panel_rows(
    const V9X_HW16_DEVICE *device, V9X_HW16_MODE *table,
    struct v9x_mode_masks *masks, unsigned char *publication,
    unsigned short count, unsigned short capacity);
unsigned short V9X_LEAF_FAR v9x_ati_panel_scanout(
    const V9X_HW16_DEVICE *device, unsigned short width,
    unsigned short height, unsigned short bpp, unsigned short pitch);
#endif
unsigned long v9x_cedar_measure_video_memory(unsigned long mapped_bytes,
                                             unsigned long reported_bytes);
extern const V9X_HW16_DEVICE v9x_vi_carrizo_device;
extern const V9X_HW16_DEVICE v9x_rs690_device;
/* rs690_memory16.c (LEAFCODE): the X1200's command ring off the top of its
 * heap; every other row keeps the whole. */
unsigned long V9X_LEAF_FAR v9x_rs690_reserve_video_memory(
    const V9X_HW16_DEVICE *device, unsigned long usable_bytes,
    unsigned long visible_bytes);
/* rs690_memory16.c (LEAFCODE): the registers its mapping was sized from. */
const char * V9X_LEAF_FAR v9x_rs690_memory_diagnostic(unsigned short index,
                                                      const char **key);
extern const V9X_HW16_DEVICE v9x_r600_rv630_device;
extern const V9X_HW16_DEVICE v9x_r600_rv610_device;
extern const V9X_HW16_DEVICE v9x_r600_rs880_device;
extern const V9X_HW16_DEVICE v9x_r700_rv730_device;
extern const V9X_HW16_DEVICE v9x_r700_m92_device;
extern const V9X_HW16_DEVICE v9x_rv280_9250_device;
extern const V9X_HW16_DEVICE v9x_rv280_9200se_device;
extern const V9X_HW16_DEVICE v9x_rv280_9200_5961_device;
extern const V9X_HW16_DEVICE v9x_rv280_9200_5962_device;
extern const V9X_HW16_DEVICE v9x_rv515_x1300_device;
extern const V9X_HW16_DEVICE v9x_rv515_m52_device;
extern const V9X_HW16_DEVICE v9x_soc15_cezanne_device;
extern const V9X_HW16_DEVICE v9x_rv380_x600_device;
/* cezanne_palette16.c. */
void V9X_LEAF_FAR v9x_cezanne_palette_leave(void);

/* cezanne_hw16.c: the register and window map's outcome. */
void v9x_cezanne_publish_diagnostics(v9x_hw16_write_fn write);
/* carrizo_hw16.c: the SDMA engine hook's outcome. */
void v9x_carrizo_publish_diagnostics(v9x_hw16_write_fn write);
extern const V9X_HW16_DEVICE v9x_cik_mullins_device;
extern const V9X_HW16_DEVICE v9x_cik_mullins_9850_device;
/* mullins_hw16.c: the same, for the Mullins rows. */
void v9x_mullins_publish_diagnostics(v9x_hw16_write_fn write);
extern const V9X_HW16_DEVICE v9x_si_oland_device;
extern const V9X_HW16_DEVICE v9x_si_oland_6611_device;
extern const V9X_HW16_DEVICE v9x_si_verde_w4100_device;
extern const V9X_HW16_DEVICE v9x_si_pitcairn_w7000_device;
extern const V9X_HW16_DEVICE v9x_si_tahiti_w9000_device;
/* oland_hw16.c: the same, for the Oland row. */
void v9x_oland_publish_diagnostics(v9x_hw16_write_fn write);
/* ati_timing16.c (LEAFCODE): the X1300's AtomBIOS timing patch plan, and the
 * Evergreen and GCN 1 cards' for a monitor past a single link. */
void V9X_LEAF_FAR v9x_rv515_plan_timing(void);
void V9X_LEAF_FAR v9x_ati_plan_wide(const V9X_HW16_DEVICE *device);
extern const V9X_HW16_DEVICE v9x_mach64_vt3_device;
extern const V9X_HW16_DEVICE v9x_mach64_vt4_device;
extern const V9X_HW16_DEVICE v9x_ati_4754_device;
extern const V9X_HW16_DEVICE v9x_ati_4755_device;
extern const V9X_HW16_DEVICE v9x_ati_4756_device;
extern const V9X_HW16_DEVICE v9x_ati_4759_device;
extern const V9X_HW16_DEVICE v9x_ati_475a_device;
extern const V9X_HW16_DEVICE v9x_ati_4c54_device;
extern const V9X_HW16_DEVICE v9x_ati_4c47_device;
extern const V9X_HW16_DEVICE v9x_ati_4742_device;
extern const V9X_HW16_DEVICE v9x_ati_4744_device;
extern const V9X_HW16_DEVICE v9x_ati_4747_device;
extern const V9X_HW16_DEVICE v9x_ati_4749_device;
extern const V9X_HW16_DEVICE v9x_ati_4750_device;
extern const V9X_HW16_DEVICE v9x_ati_4751_device;
extern const V9X_HW16_DEVICE v9x_ati_474c_device;
extern const V9X_HW16_DEVICE v9x_ati_474d_device;
extern const V9X_HW16_DEVICE v9x_ati_474e_device;
extern const V9X_HW16_DEVICE v9x_ati_474f_device;
extern const V9X_HW16_DEVICE v9x_ati_4752_device;
extern const V9X_HW16_DEVICE v9x_ati_4753_device;
extern const V9X_HW16_DEVICE v9x_ati_4c42_device;
extern const V9X_HW16_DEVICE v9x_ati_4c44_device;
extern const V9X_HW16_DEVICE v9x_ati_4c49_device;
extern const V9X_HW16_DEVICE v9x_ati_4c50_device;
extern const V9X_HW16_DEVICE v9x_ati_4c51_device;
extern const V9X_HW16_DEVICE v9x_ati_4c4e_device;
extern const V9X_HW16_DEVICE v9x_ati_4c52_device;
extern const V9X_HW16_DEVICE v9x_ati_4c53_device;

/* ati_gamma16.c, in LEAFCODE: which rows have a table writer, and the
 * writes themselves. */
extern unsigned short V9X_LEAF_FAR v9x_ati_load_gamma_leaf(
    volatile unsigned char *registers,
    unsigned long register_bytes,
    const unsigned char *table,
    const V9X_HW16_DEVICE *device);
extern unsigned short V9X_LEAF_FAR v9x_ati_gamma_device_leaf(
    const V9X_HW16_DEVICE *device);

/*
 * The gamma hooks. The ops table's hooks are near pointers, so they point
 * here and these call the bodies far.
 */
static unsigned short v9x_ati_load_gamma(volatile unsigned char *registers,
                                         unsigned long register_bytes,
                                         const unsigned char *table)
{
    return v9x_ati_load_gamma_leaf(registers, register_bytes, table,
                                   v9x_hw16_active_device());
}

static unsigned short v9x_ati_gamma_device(const V9X_HW16_DEVICE *device)
{
    return v9x_ati_gamma_device_leaf(device);
}

extern unsigned short V9X_LEAF_FAR v9x_ati_load_palette_leaf(
    const unsigned char *table, unsigned short start, unsigned short count,
    const V9X_HW16_DEVICE *device);

/* The 256-colour palette hook. Far itself, since palette16.c is in LEAFCODE
 * here, and in _TEXT, since v9x_hw16_active_device is near. */
static unsigned short V9X_LEAF_FAR v9x_ati_load_palette(
    const unsigned char *table, unsigned short start, unsigned short count)
{
    return v9x_ati_load_palette_leaf(table, start, count,
                                     v9x_hw16_active_device());
}

/* ati_wc16.c, in LEAFCODE: the PAT plan and cover, and the record. */
extern const char * V9X_LEAF_FAR v9x_ati_write_combine_leaf(
    unsigned long linear, unsigned long bytes, unsigned short mtrr_reason);

/*
 * V9X_HW16_DEVICE.write_combine_fallback for every row that opts in to
 * write-combining. Here, not in LEAFCODE, for the same reason as the
 * gamma hooks; and it writes the record itself because write is a near
 * pointer into _TEXT too. Not static: the row tables in the chip modules
 * name it, a family-internal symbol as v9x_cedar_measure_video_memory is.
 */
void v9x_ati_write_combine(unsigned long linear, unsigned long bytes,
                           unsigned short mtrr_reason,
                           void (*write)(const char *key, const char *value))
{
    write("PatWrite", v9x_ati_write_combine_leaf(linear, bytes, mtrr_reason));
}

/* The GCN 1 rows - the Oland, its 6611 alias and the FirePro W4100, W7000
 * and W9000 - share the Oland's hook (oland_hw16.c), so the descriptor
 * identifies them, as above: one comparison where a pointer per row would
 * cost _TEXT a few bytes each. */
static int v9x_ati_si_row(const V9X_HW16_DEVICE *device)
{
    return device != 0 &&
           device->fill_engine_descriptor ==
               v9x_si_oland_device.fill_engine_descriptor;
}

/*
 * The emulated part first, so a run with no -ChipId lands on the target that
 * can actually be booted unattended. V9xFindPciDevice scans this list and
 * records the matched index, so order here is a default, not a restriction.
 */
static const V9X_HW16_DEVICE * const v9x_ati_devices[] = {
    &v9x_mach64_vt2_device,
    &v9x_rage_mobility_device,
    &v9x_rage_iic_device,
    /* Not a Mach64: tier-0 with no hook (rage128_hw16.c). */
    &v9x_rage128_device,
    /* Evergreen: the DMA engine behind DirectDraw (cedar_hw16.c). */
    &v9x_evergreen_cedar_device,
    &v9x_evergreen_caicos_device,
    &v9x_evergreen_juniper_device,
    &v9x_evergreen_redwood_device,
    &v9x_evergreen_turks_device,
    &v9x_evergreen_palm_device,
    &v9x_evergreen_trinity_device,
    /* GCN 3: SDMA0 behind DirectDraw (carrizo_hw16.c). */
    &v9x_vi_carrizo_device,
    /* GCN 2: the same SDMA engine with Mullins' microcode (mullins_hw16.c). */
    &v9x_cik_mullins_device,
    /* GCN 1: SI's DMA engine through the same engine type (oland_hw16.c). */
    &v9x_si_oland_device,
    /* RS690: the Radeon 2D engine behind DirectDraw (rs690_hw16.c). */
    &v9x_rs690_device,
    /* R6xx: the DMA engine behind DirectDraw, Evergreen's hook
     * (cedar_hw16.c). */
    &v9x_r600_rv630_device,
    &v9x_r600_rv610_device,
    &v9x_r600_rs880_device,
    &v9x_r700_rv730_device,
    &v9x_r700_m92_device,
    /* RV280 (Radeon 9250): VBE modes and the screen shadow for now
     * (rv280_hw16.c). */
    &v9x_rv280_9250_device,
    /* RV515 (Radeon X1300): VBE modes and the screen shadow, no engine
     * yet (rv515_hw16.c). */
    &v9x_rv515_x1300_device,
    /* GFX9 + DCN 2.1 (Cezanne): VBE modes and the screen shadow, no
     * engine yet (cezanne_hw16.c). */
    &v9x_soc15_cezanne_device,
    /* RV380 (Radeon X600): VBE modes, the screen shadow and the RV280's
     * 2D engine (rv380_hw16.c). */
    &v9x_rv380_x600_device,
    /* The aliases, each declared in its chip's module: the VT2's, the
     * Rage IIC's (the Rage II class) and the Mobility-M's (the Rage Pro
     * class). A machine has one card, so order among them carries no
     * meaning. */
    &v9x_mach64_vt3_device,
    &v9x_mach64_vt4_device,
    &v9x_ati_4754_device,
    &v9x_ati_4755_device,
    &v9x_ati_4756_device,
    &v9x_ati_4759_device,
    &v9x_ati_475a_device,
    &v9x_ati_4c54_device,
    &v9x_ati_4c47_device,
    &v9x_ati_4742_device,
    &v9x_ati_4744_device,
    &v9x_ati_4747_device,
    &v9x_ati_4749_device,
    &v9x_ati_4750_device,
    &v9x_ati_4751_device,
    &v9x_ati_474c_device,
    &v9x_ati_474d_device,
    &v9x_ati_474e_device,
    &v9x_ati_474f_device,
    &v9x_ati_4752_device,
    &v9x_ati_4753_device,
    &v9x_ati_4c42_device,
    &v9x_ati_4c44_device,
    &v9x_ati_4c49_device,
    &v9x_ati_4c50_device,
    &v9x_ati_4c51_device,
    &v9x_ati_4c4e_device,
    &v9x_ati_4c52_device,
    &v9x_ati_4c53_device,
    &v9x_rv280_9200se_device,
    &v9x_rv280_9200_5961_device,
    &v9x_rv280_9200_5962_device,
    &v9x_rv515_m52_device,
    &v9x_si_oland_6611_device,
    &v9x_evergreen_cedar_68fa_device,
    &v9x_evergreen_caicos_6779_device,
    &v9x_si_verde_w4100_device,
    &v9x_si_pitcairn_w7000_device,
    &v9x_si_tahiti_w9000_device,
    &v9x_cik_mullins_9850_device
};

/*
 * VESA-standard mode numbers, the same seven rows the generic family carries.
 *
 * All seven were confirmed present with a linear framebuffer in the Rage's own
 * BIOS mode list, and all seven appear in the panel's per-mode timing table -
 * including 640x400, which the plan had flagged as doubtful.
 *
 * Ordering follows the established rule: 640x400 sits after the other 8-bpp
 * rows so this list runs in the same order as the MODES registry key GDI
 * enumerates, which is what lets Doom95 find it.
 *
 * A note for stage 4, not a change to make now: ddi.c applies modes[0] before
 * any DDI entry point runs, and the laptop's panel is a fixed 1024x768 with no
 * EDID, so 1024x768x16 first may light up more reliably there. It is left in
 * the conventional order for now because the emulated target has no panel and
 * because the stage-3 exit gate is an unaccelerated desktop at 640x480x8.
 * Revisit once the panel's real behaviour is known.
 */
static const V9X_HW16_MODE v9x_ati_modes[] = {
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
 * unlock sequence and so cannot be linked into this image. */
static void v9x_ati_format_u32(char *text, unsigned long value)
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

/*
 * Key order is the diagnostic contract; see the note in s3_regs16.c.
 *
 * No Mach64 register is read here yet, so the clock and acceleration keys say
 * what is true rather than guessing.
 *
 * VbeVramBytes is the raw 4F00h answer, not the floored figure the driver
 * uses. Measured on the Rage Mobility: 4 MiB from real DOS, but 512 KiB from a
 * DOS box under Windows, where the stock driver owns the card. Reporting the
 * raw number is what makes that distinction visible in a bug report.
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
static const char *v9x_ati_word(const char *value, const char *fallback)
{
    return value != 0 ? value : fallback;
}

static void v9x_ati_publish_diagnostics(const V9X_HW16_DEVICE *device,
                                        v9x_hw16_write_fn write)
{
    char number[11];

    write("SchemaVersion", "1");
    write("Adapter", device->adapter);
    write("VendorId", device->vendor_text);
    write("DeviceId", device->device_text);
    write("ClockDetector", device->clock_detector);
    write("ClockStatus", "unavailable");
    write("ModeSwitching", device->mode_switching);
    write("Acceleration", v9x_ati_word(device->acceleration, "none"));
    write("Direct3D", v9x_ati_word(device->direct3d, "not-advertised"));
    if (v9x_vbe_vram_reported != 0ul) {
        v9x_ati_format_u32(number, v9x_vbe_vram_reported);
        write("VbeVramBytes", number);
    } else {
        write("VbeVramBytes", "unavailable");
    }
    if (device == &v9x_evergreen_cedar_device ||
        device == &v9x_evergreen_cedar_68fa_device ||
        device == &v9x_evergreen_caicos_device ||
        device == &v9x_evergreen_caicos_6779_device ||
        device == &v9x_evergreen_juniper_device ||
        device == &v9x_evergreen_redwood_device ||
        device == &v9x_evergreen_turks_device ||
        device == &v9x_evergreen_palm_device ||
        device == &v9x_evergreen_trinity_device ||
        device == &v9x_r600_rv630_device ||
        device == &v9x_r600_rv610_device ||
        device == &v9x_r600_rs880_device ||
        device == &v9x_r700_rv730_device ||
        device == &v9x_r700_m92_device) {
        v9x_cedar_publish_diagnostics(write);
    }
    if (device == &v9x_vi_carrizo_device) {
        v9x_carrizo_publish_diagnostics(write);
    }
    if (device == &v9x_cik_mullins_device ||
        device == &v9x_cik_mullins_9850_device) {
        v9x_mullins_publish_diagnostics(write);
    }
    if (device == &v9x_soc15_cezanne_device) {
        write("DisplayAudio", v9x_dcn21_audio_state());
        v9x_cezanne_publish_diagnostics(write);
    }
    if (v9x_ati_si_row(device)) {
        v9x_oland_publish_diagnostics(write);
    }
    if (device == &v9x_rs690_device) {
        const char *key;
        const char *value;
        unsigned short index;

        for (index = 0u;
             (value = v9x_rs690_memory_diagnostic(index, &key)) != 0;
             ++index) {
            write(key, value);
        }
    }
    /* The desktop X1300's monitor at its own size: the AtomBIOS timing
     * patch, planned here and applied by the mini-VDD at the next boot
     * (ati_timing16.c). */
    if (device == &v9x_rv515_x1300_device) {
        v9x_rv515_plan_timing();
    }
    /* A 4K monitor's 1600x1200 and 1920x1080, which these cards' BIOSes pass
     * over: the same, by their own rule. The integrated ones (Palm, Trinity)
     * stand on AMD boards, where the plan stops at the host bridge. */
    if (device == &v9x_evergreen_cedar_device ||
        device == &v9x_evergreen_cedar_68fa_device ||
        device == &v9x_evergreen_caicos_device ||
        device == &v9x_evergreen_caicos_6779_device ||
        device == &v9x_evergreen_juniper_device ||
        device == &v9x_evergreen_redwood_device ||
        device == &v9x_evergreen_turks_device ||
        v9x_ati_si_row(device)) {
        v9x_ati_plan_wide(device);
    }
}

/* Only the Evergreen chips, the R6xx ones, the GCN 1 rows, Mullins, the
 * Carrizo, the X600 and the Cezanne answer, each with what its row maps (128 MiB;
 * the X600's 64 MiB BAR0 window, rv380_hw16.c; the Cezanne's carve-out up
 * to its TMR, cezanne_engine16.c), and the X1200 when its registers let it
 * map more than the family's 16 MiB (rs690_memory16.c): every other chip of the family keeps
 * the VBE's figure, which a zero leaves in place (enable16.c). */
/* V9X_VI_VB_SPAN_BYTES and V9X_VI_VB_SPAN_MAP_BYTES in vi_sdma.h: the
 * Carrizo's, Mullins' and the GCN 1 rows' resident buffer span, the top of a full heap mapping, which
 * the HAL places vertex and index buffers in (docs\plans\
 * ati-gcn-resident-vertex-buffers.md). */
#define V9X_ATI_VB_SPAN_BYTES     0x04000000ul
#define V9X_ATI_VB_SPAN_MAP_BYTES 0x0C000000ul

static unsigned long v9x_ati_reserve_video_memory(unsigned long usable_bytes,
                                                  unsigned long visible_bytes)
{
    return v9x_rs690_reserve_video_memory(v9x_hw16_active_device(),
                                          usable_bytes, visible_bytes);
}

static unsigned long v9x_ati_measure_video_memory(unsigned long mapped_bytes,
                                                  unsigned long reported_bytes)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();

    if (mapped_bytes == V9X_ATI_VB_SPAN_MAP_BYTES &&
        (device == &v9x_vi_carrizo_device ||
         device == &v9x_cik_mullins_device ||
         device == &v9x_cik_mullins_9850_device ||
         v9x_ati_si_row(device))) {
        return mapped_bytes - V9X_ATI_VB_SPAN_BYTES;
    }
    if (device == &v9x_evergreen_cedar_device ||
        device == &v9x_evergreen_cedar_68fa_device ||
        device == &v9x_evergreen_caicos_device ||
        device == &v9x_evergreen_caicos_6779_device ||
        device == &v9x_evergreen_juniper_device ||
        device == &v9x_evergreen_redwood_device ||
        device == &v9x_evergreen_turks_device ||
        device == &v9x_evergreen_palm_device ||
        device == &v9x_evergreen_trinity_device ||
        device == &v9x_r600_rv630_device ||
        device == &v9x_r600_rv610_device ||
        device == &v9x_r600_rs880_device ||
        device == &v9x_r700_rv730_device ||
        device == &v9x_r700_m92_device ||
        device == &v9x_rv380_x600_device ||
        device == &v9x_soc15_cezanne_device ||
        device == &v9x_vi_carrizo_device ||
        device == &v9x_cik_mullins_device ||
        device == &v9x_cik_mullins_9850_device ||
        v9x_ati_si_row(device)) {
        return v9x_cedar_measure_video_memory(mapped_bytes, reported_bytes);
    }
    if (device == &v9x_rs690_device && mapped_bytes > V9X_RS690_MAP_FLOOR) {
        return mapped_bytes;
    }
    return 0ul;
}

const V9X_HW16_OPS v9x_hw16 = {
    "ati",
    v9x_ati_devices,
    (unsigned short)(sizeof(v9x_ati_devices) / sizeof(v9x_ati_devices[0])),
    v9x_ati_modes,
    (unsigned short)(sizeof(v9x_ati_modes) / sizeof(v9x_ati_modes[0])),
    /* The generic linear-framebuffer bit only; the no-clear bit is an S3 BIOS
     * quirk and means nothing here.
     *
     * Measured from real DOS on the Rage Mobility: the Mach64 BIOS honours
     * this bit. All seven modes below come back supported with a linear
     * framebuffer. The ViRGE/DX ignores it, which is the documented tier-0
     * limit and is what made this worth checking rather than assuming. */
    V9X_HW16_VBE_LINEAR,
    /* 16 MiB. The Mobility's BAR0 is a 16 MiB aperture, and this is also the
     * ceiling this family will believe from 4F00h, since the DirectDraw heap
     * has to stay inside the mapping. */
    0x00ffu, 0xffffu,
    v9x_ati_publish_diagnostics,
    0,
    /* NULL: the mode set is sufficient at tier-0. */
    0,
    /* NULL: ask the BIOS through 4F01h, and that is enough here. Measured from
     * real DOS, this card's 4F01h returns PhysBasePtr F5000000 for every mode,
     * which is exactly its BAR0 - so the native read_aperture hook once
     * contemplated as a fallback is not required. */
    0,
    /* NULL: no Mach64 memory-size register is read at tier-0. The size comes
     * from 4F00h, clamped to the 16 MiB mapping above. */
    0,
    /* NULL: CreateDIBPDevice builds the screen PDEVICE. */
    0,
    /*
     * Strict, even though this family is tier-0 and touches no ATI register.
     * The permissive setting belongs to the generic vbe package, which is the
     * one answer to "my card is not listed"; a vendor package staying strict
     * is what keeps its name meaningful and stops ATI identity strings being
     * published for a card that is not one. A Rage Pro owner - the id this
     * family deliberately does not claim - installs the vbe package.
     */
    0u,
    /* identify_without_pci, unalias_pitch: none. reserve_video_memory for
     * the X1200's command ring. measure_video_memory for the Evergreen
     * heap. place_desktop: none. */
    0, v9x_ati_reserve_video_memory, 0u, v9x_ati_measure_video_memory, 0,
    /*
     * Gamma through the DAC table. ATI's own driver for this family
     * (MACXW4.DRV 4.11.2474) exports DDIGAMMARAMP and acts only above
     * 8 bpp; on the Rage XL at 16 bpp the table read back as the identity
     * ramp (docs\probe\a8u4i5-rage-xl-pal8-2026-10-14\run2-palread).
     */
    v9x_ati_load_gamma,
    /* The Mach64-class rows' DAC, the AVIVO rows' LUT and the DCE 4 to 11
     * rows' (ati_gamma16.c). */
    v9x_ati_gamma_device
#ifdef V9X_HW16_AFTER_MODE_SET
    /* HDMI audio on the DCE4 rows (HD 5450, 5570, 5770) and DP audio on
     * the Cezanne, redone after each mode set because the VBIOS turns it
     * off; the functions pick their rows themselves
     * (docs\plans\display-audio-hdmi-dp.md). */
    , v9x_ati_audio_after_mode_set
#endif
#ifdef V9X_HW16_PANEL_ROWS
    /* The Mobility HD 4200's 1366x768 panel (rs880_panel16.c). */
    , v9x_ati_panel_rows
    , v9x_ati_panel_scanout
#endif
#ifdef V9X_HW16_SET_MODE
    , 0     /* set_mode: the host test's define, never this family's */
#endif
#if defined(V9X_HW16_SET_MODE) || defined(V9X_HW16_LOAD_PALETTE)
    /* The AVIVO rows' LUT, as the gamma ramp's (ati_gamma16.c). */
    , v9x_ati_load_palette
#endif
#if defined(V9X_HW16_SET_MODE) || defined(V9X_HW16_LEAVE_MODE)
    /* The Cezanne out of 256 colours; every other row: nothing to do. */
    , v9x_cezanne_palette_leave
#endif
};
