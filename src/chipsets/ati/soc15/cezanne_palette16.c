/*
 * The palette of a carried 256-colour row on the Cezanne, in LEAFCODE
 * (leaf16.h). velocity9x\dcn21_palette.h says how DCN 2.1 shows one and what
 * was measured; ati_gamma16.c asks here for the row's palette.
 *
 * GDI's first palette after the 16 bpp carrier's mode set turns the plane
 * to bytes and the degamma table to a palette. Its later ones go into the
 * other of the two degamma RAMs, as Linux does (dpp2_set_degamma_pwl), so
 * a fade never writes the one being shown.
 *
 * What is changed here the video BIOS is not known to change back: its
 * 16 bpp mode leaves the converter at the 32 bpp format (M-VEYK4N, look,
 * 2026-12-31), so it seems not to write it at all. So the path is put back
 * after the next mode set, and before a DOS box or the end of Windows takes
 * the display, whose text screen would otherwise go through the palette.
 *
 * Calls only runtime.asm's FAR entries; tests\host\test_cezanne_palette.c.
 */
#include "velocity9x/dcn21_palette.h"
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"

/* runtime.asm, ati family only: the display-audio hook's 128 KiB window
 * over BAR5, a read of it (keep all, set none) and one 32-bit write with no
 * read, since a read of a RAM's data port steps its index. */
#if defined(__WATCOMC__) && defined(_M_I86)
#define V9X_CEZANNE_RUNTIME __far __pascal
#else
#define V9X_CEZANNE_RUNTIME
#endif
extern unsigned long V9X_CEZANNE_RUNTIME V9xDcnAudioMap(void);
extern unsigned short V9X_CEZANNE_RUNTIME V9xEgAudioSelector(
    unsigned long linear_base);
extern unsigned long V9X_CEZANNE_RUNTIME V9xEgAudioRmw(
    unsigned long offset, unsigned long keep, unsigned long set);
extern void V9X_CEZANNE_RUNTIME V9xDcnWrite(unsigned long offset,
                                            unsigned long value);

/* Reads of the lock until it is taken as refused: it answered at once. */
#define V9X_CEZANNE_LOCK_READS  2000u

/* The state the path is taken over in: AND, then what must be left. */
struct v9x_cezanne_expect {
    unsigned long offset;
    unsigned long mask;
    unsigned long value;
};

static const struct v9x_cezanne_expect v9x_cezanne_expected[] = {
    { V9X_DCN21_OTG0_CONTROL, V9X_DCN21_OTG_MASTER_EN,
      V9X_DCN21_OTG_MASTER_EN },
    { V9X_DCN21_HUBP0_DCHUBP_CNTL,
      V9X_DCN21_HUBP_BLANK_EN | V9X_DCN21_HUBP_DISABLE, 0ul },
    { V9X_DCN21_HUBP0_SURFACE_CONFIG, V9X_DCN21_FORMAT_MASK,
      V9X_DCN21_FORMAT_RGB565 },
    { V9X_DCN21_DSCL0_TAP_CONTROL, 0x77ul, 0x11ul },
    { V9X_DCN21_DSCL0_AUTOCAL, 3ul, V9X_DCN21_AUTOCAL_SCALE },
    { V9X_DCN21_CM0_DGAM_CONTROL, 7ul, 0ul },
    { V9X_DCN21_CM0_ICSC_CONTROL, 3ul, 0ul },
    { V9X_DCN21_CM0_GAMUT_REMAP, 3ul, 0ul },
    { V9X_DCN21_CM0_SHAPER_CONTROL, 3ul, 0ul },
    { V9X_DCN21_CM0_3DLUT_MODE, 3ul, 0ul },
    { V9X_DCN21_CM0_BLNDGAM_CONTROL, 3ul, 0ul },
    { V9X_DCN21_CM0_HDR_MULTIPLIER, 0x7fffful, V9X_DCN21_HDR_ONE }
};
#define V9X_CEZANNE_EXPECTED \
    (sizeof(v9x_cezanne_expected) / sizeof(v9x_cezanne_expected[0]))

/* What the path is put back to, in the order it is written. The plane's
 * format, line and part are last: only leaving writes them, a mode set
 * brought its own. */
static const unsigned long v9x_cezanne_saved_at[] = {
    V9X_DCN21_CNVC0_PIXEL_FORMAT, V9X_DCN21_CNVC0_FORMAT_CONTROL,
    V9X_DCN21_DSCL0_2TAP_CONTROL, V9X_DCN21_CM0_ICSC_CONTROL,
    V9X_DCN21_CM0_DGAM_CONTROL, V9X_DCN21_CM0_CONTROL,
    V9X_DCN21_HUBP0_SURFACE_CONFIG, V9X_DCN21_HUBPREQ0_PITCH,
    V9X_DCN21_HUBP0_VIEWPORT
};
#define V9X_CEZANNE_OF_THE_MODE 3u
#define V9X_CEZANNE_SAVED \
    (sizeof(v9x_cezanne_saved_at) / sizeof(v9x_cezanne_saved_at[0]))
static unsigned long v9x_cezanne_saved[V9X_CEZANNE_SAVED];

/* The plane is bytes and its palette is in use. */
static unsigned short v9x_cezanne_on = 0u;
/* The mode's own part of the plane while a small 16 bpp row is shown. */
static unsigned long v9x_cezanne_part = 0ul;

static unsigned long v9x_cezanne_read(unsigned long offset)
{
    return V9xEgAudioRmw(offset, 0xfffffffful, 0ul);
}

static unsigned short v9x_cezanne_window(void)
{
    unsigned long linear = V9xDcnAudioMap();

    return linear != 0ul && V9xEgAudioSelector(linear) != 0u ? 1u : 0u;
}

/* What is written under OTG0's update lock is shown together. */
static void v9x_cezanne_lock(void)
{
    unsigned short reads = V9X_CEZANNE_LOCK_READS;

    V9xDcnWrite(V9X_DCN21_OTG0_UPDATE_LOCK, V9X_DCN21_UPDATE_LOCK);
    while (reads != 0u &&
           (v9x_cezanne_read(V9X_DCN21_OTG0_UPDATE_LOCK) &
            V9X_DCN21_UPDATE_LOCKED) == 0ul) {
        --reads;
    }
}

/* The page's address again, high half first, as a flip to itself: the
 * plane takes its new format with it. */
static void v9x_cezanne_unlock(void)
{
    V9xDcnWrite(V9X_DCN21_HUBPREQ0_PRIMARY_HIGH,
                v9x_cezanne_read(V9X_DCN21_HUBPREQ0_PRIMARY_HIGH));
    V9xDcnWrite(V9X_DCN21_HUBPREQ0_PRIMARY_ADDRESS,
                v9x_cezanne_read(V9X_DCN21_HUBPREQ0_PRIMARY_ADDRESS));
    V9xDcnWrite(V9X_DCN21_OTG0_UPDATE_LOCK, 0ul);
}

/* The whole of TABLE, GDI's blue, green, red and reserved bytes, into one
 * degamma RAM. */
static void v9x_cezanne_fill(const unsigned char *table, unsigned long ram_b)
{
    unsigned short index;
    unsigned short channel;

    V9xDcnWrite(V9X_DCN21_CM0_DGAM_WRITE_EN,
                V9X_DCN21_DGAM_WRITE_RGB_RAM_A | ram_b);
    V9xDcnWrite(V9X_DCN21_CM0_DGAM_INDEX, 0ul);
    for (index = 0u; index < 256u; ++index) {
        for (channel = 3u; channel != 0u; --channel) {
            V9xDcnWrite(V9X_DCN21_CM0_DGAM_DATA,
                        v9x_dcn21_palette_level(table[channel - 1u]));
        }
        for (channel = 3u; channel != 0u; --channel) {
            V9xDcnWrite(V9X_DCN21_CM0_DGAM_DATA, 0ul);
        }
        table += 4;
    }
}

/* The scaler's other store of weights: each pixel repeated, not mixed. */
static void v9x_cezanne_weights(void)
{
    unsigned short phase;

    V9xDcnWrite(V9X_DCN21_DSCL0_COEF_SELECT, V9X_DCN21_COEF_VERTICAL);
    for (phase = 0u; phase < V9X_DCN21_COEF_PHASES; ++phase) {
        V9xDcnWrite(V9X_DCN21_DSCL0_COEF_DATA, V9X_DCN21_COEF_REPEAT);
    }
    V9xDcnWrite(V9X_DCN21_DSCL0_COEF_SELECT, V9X_DCN21_COEF_HORIZONTAL);
    for (phase = 0u; phase < V9X_DCN21_COEF_PHASES; ++phase) {
        V9xDcnWrite(V9X_DCN21_DSCL0_COEF_DATA, V9X_DCN21_COEF_REPEAT);
    }
}

/* From the 16 bpp plane the carrier's mode set left to bytes. */
static unsigned short v9x_cezanne_take(const unsigned char *table,
                                       unsigned short width,
                                       unsigned short height,
                                       unsigned short pitch)
{
    unsigned long scaler;
    unsigned short index;

    for (index = 0u; index < V9X_CEZANNE_EXPECTED; ++index) {
        if ((v9x_cezanne_read(v9x_cezanne_expected[index].offset) &
             v9x_cezanne_expected[index].mask) !=
            v9x_cezanne_expected[index].value) {
            return 0u;
        }
    }
    for (index = 0u; index < V9X_CEZANNE_SAVED; ++index) {
        v9x_cezanne_saved[index] =
            v9x_cezanne_read(v9x_cezanne_saved_at[index]);
    }

    for (index = 0u; index < V9X_DCN21_PALETTE_SETUP_COUNT; ++index) {
        V9xDcnWrite(v9x_dcn21_palette_setup[index].offset,
                    v9x_dcn21_palette_setup[index].value);
        if (index >= V9X_DCN21_PALETTE_SETUP_RAM) {
            V9xDcnWrite(v9x_dcn21_palette_setup[index].offset +
                            V9X_DCN21_DGAM_RAM_B,
                        v9x_dcn21_palette_setup[index].value);
        }
    }
    v9x_cezanne_fill(table, 0ul);
    v9x_cezanne_weights();
    scaler = v9x_cezanne_read(V9X_DCN21_DSCL0_SCL_MODE);
    if ((scaler & V9X_DCN21_SCL_COEF_RAM_CURRENT) != 0ul) {
        scaler &= ~V9X_DCN21_SCL_COEF_RAM_SELECT;
    } else {
        scaler |= V9X_DCN21_SCL_COEF_RAM_SELECT;
    }

    v9x_cezanne_lock();
    V9xDcnWrite(V9X_DCN21_DSCL0_SCL_MODE, scaler);
    V9xDcnWrite(V9X_DCN21_DSCL0_2TAP_CONTROL, 0ul);
    V9xDcnWrite(V9X_DCN21_CM0_CONTROL,
                v9x_cezanne_saved[5] & ~V9X_DCN21_CM_BYPASS);
    V9xDcnWrite(V9X_DCN21_CM0_ICSC_CONTROL, V9X_DCN21_ICSC_MODE_A);
    V9xDcnWrite(V9X_DCN21_CM0_DGAM_CONTROL, V9X_DCN21_DGAM_MODE_RAM_A);
    V9xDcnWrite(V9X_DCN21_CNVC0_PIXEL_FORMAT, V9X_DCN21_FORMAT_MONO_8);
    V9xDcnWrite(V9X_DCN21_CNVC0_FORMAT_CONTROL,
                v9x_cezanne_saved[1] | V9X_DCN21_FORMAT_EXPAND_ZERO);
    V9xDcnWrite(V9X_DCN21_HUBP0_SURFACE_CONFIG,
                (v9x_cezanne_saved[6] & ~V9X_DCN21_FORMAT_MASK) |
                    V9X_DCN21_FORMAT_MONO_8);
    if (height != 0u) {
        V9xDcnWrite(V9X_DCN21_HUBPREQ0_PITCH, (unsigned long)pitch);
        V9xDcnWrite(V9X_DCN21_HUBP0_VIEWPORT,
                    ((unsigned long)height << 16) | width);
    }
    v9x_cezanne_unlock();
    v9x_cezanne_on = 1u;
    return 1u;
}

/* COUNT of the saved registers back. */
static void v9x_cezanne_put_back(unsigned short count)
{
    unsigned short index;

    if (v9x_cezanne_on == 0u) {
        return;
    }
    v9x_cezanne_on = 0u;
    if (v9x_cezanne_window() == 0u) {
        return;
    }
    v9x_cezanne_lock();
    for (index = 0u; index < count; ++index) {
        V9xDcnWrite(v9x_cezanne_saved_at[index], v9x_cezanne_saved[index]);
    }
    v9x_cezanne_unlock();
}

/*
 * GDI's palette, all 256 entries of it: the RAM not shown holds an older
 * one. HEIGHT is 0 for a row of its carrier's size; for a smaller one the
 * scaler stretches WIDTH by HEIGHT pixels of lines PITCH bytes long. 0, with nothing written, when the registers cannot be reached or
 * are not in the state the way was measured in; the caller's default route
 * then loads the VGA's table, which this plane does not use.
 */
unsigned short V9X_LEAF_FAR v9x_cezanne_palette_load(
    const unsigned char *table, unsigned short width, unsigned short height,
    unsigned short pitch)
{
    unsigned long ram_b;

    if (v9x_cezanne_window() == 0u) {
        return 0u;
    }
    if (v9x_cezanne_on == 0u) {
        return v9x_cezanne_take(table, width, height, pitch);
    }
    ram_b = (v9x_cezanne_read(V9X_DCN21_CM0_DGAM_CONTROL) & 7ul) ==
                    V9X_DCN21_DGAM_MODE_RAM_A
                ? V9X_DCN21_DGAM_WRITE_RAM_B
                : 0ul;
    v9x_cezanne_fill(table, ram_b);
    V9xDcnWrite(V9X_DCN21_CM0_DGAM_CONTROL,
                ram_b != 0ul ? V9X_DCN21_DGAM_MODE_RAM_B
                             : V9X_DCN21_DGAM_MODE_RAM_A);
    return 1u;
}

/*
 * After a mode set, for a 16 bpp row smaller than the 640x480 it is shown
 * in: the scaler is given the row's part of the plane, as for a small
 * 256-colour row, and the path is otherwise the mode's own. Nothing when it
 * is not in the state that was measured.
 */
void V9X_LEAF_FAR v9x_cezanne_small16(unsigned short width,
                                      unsigned short height)
{
    unsigned short index;

    if (v9x_cezanne_window() == 0u) {
        return;
    }
    for (index = 0u; index < V9X_CEZANNE_EXPECTED; ++index) {
        if ((v9x_cezanne_read(v9x_cezanne_expected[index].offset) &
             v9x_cezanne_expected[index].mask) !=
            v9x_cezanne_expected[index].value) {
            return;
        }
    }
    v9x_cezanne_part = v9x_cezanne_read(V9X_DCN21_HUBP0_VIEWPORT);
    v9x_cezanne_lock();
    V9xDcnWrite(V9X_DCN21_HUBP0_VIEWPORT,
                ((unsigned long)height << 16) | width);
    v9x_cezanne_unlock();
}

/* After every mode set by the BIOS (cezanne_audio16.c). */
void V9X_LEAF_FAR v9x_cezanne_palette_mode_set(void)
{
    v9x_cezanne_part = 0ul;
    v9x_cezanne_put_back(V9X_CEZANNE_SAVED - V9X_CEZANNE_OF_THE_MODE);
}

/* The ati family's leave_mode hook (hw16.h). */
void V9X_LEAF_FAR v9x_cezanne_palette_leave(void)
{
    if (v9x_cezanne_part != 0ul && v9x_cezanne_window() != 0u) {
        v9x_cezanne_lock();
        V9xDcnWrite(V9X_DCN21_HUBP0_VIEWPORT, v9x_cezanne_part);
        v9x_cezanne_unlock();
    }
    v9x_cezanne_part = 0ul;
    v9x_cezanne_put_back(V9X_CEZANNE_SAVED);
}
