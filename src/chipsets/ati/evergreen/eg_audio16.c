/*
 * HDMI audio on the DCE4 rows after each mode set, in LEAFCODE (leaf16.h).
 *
 * docs\plans\display-audio-hdmi-dp.md Phase 3. The VBIOS's 4F02h drives
 * the HDMI connector as DVI and leaves the audio DTO, packets and azalia
 * pin off, so an HD Audio driver (WDMHDA) plays into silence; the
 * sequence that fixes it was measured on the HD 5450
 * (docs\decisions\2026-12-02-hd5450-wdmhda-26d-silent.md). This applies
 * it after every mode set (V9X_HW16_OPS.after_mode_set, both enable16.c
 * paths), only when:
 *
 *   - the row is a DCE4 chip: Cedar 68F9, Juniper 68B8, Redwood 68D9
 *     (Caicos and Turks are DCE5 and Trinity DCE6.1, where the encoder
 *     mode is elsewhere and nothing is measured);
 *   - EDID block 1 is a CEA-861 extension naming an HDMI sink that takes
 *     audio (display_audio.c), so a DVI monitor is left in DVI signalling;
 *   - CRTC0 runs a timing whose pixel clock the table knows;
 *   - exactly one DIG front end scans CRTC0 with its clock on.
 *
 * Anything else leaves the hardware as the VBIOS set it and says why in
 * DisplayAudio= (cedar_hw16.c's diagnostics). The register list is
 * eg_audio.c's, host-tested against the measured one; this file only
 * reads what the list needs and applies it, one 32-bit read-modify-write
 * per operation through runtime.asm. Calls nothing in _TEXT.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/display_audio.h"
#include "velocity9x/eg_audio.h"

/* runtime.asm, ati family only. */
extern unsigned short __far __pascal V9xPciReadEgBars(
    unsigned long __far *bar0, unsigned long __far *bar2);
extern unsigned short __far __pascal V9xMiniEgMap(
    unsigned long bar2, unsigned long bar0, unsigned long __far *mmio,
    unsigned long __far *ring, unsigned long __far *ring_bytes);
extern unsigned short __far __pascal V9xEgAudioSelector(
    unsigned long linear_base);
extern unsigned long __far __pascal V9xEgAudioRmw(
    unsigned long offset, unsigned long keep, unsigned long set);
extern unsigned short __far __pascal V9xMiniVbeEdidChunk(
    unsigned short index);
/* enable16.c: the 16 bytes the last chunk call returned. */
extern unsigned long v9x_minivdd_edid0;
extern unsigned long v9x_minivdd_edid1;
extern unsigned long v9x_minivdd_edid2;
extern unsigned long v9x_minivdd_edid3;

#define V9X_EG_AUDIO_VENDOR       0x1002u
#define V9X_EG_AUDIO_CEDAR        0x68f9u
#define V9X_EG_AUDIO_JUNIPER      0x68b8u
#define V9X_EG_AUDIO_REDWOOD      0x68d9u

/* Block 1's chunks follow block 0's in the mini-VDD's EDID_CHUNK
 * (V9XMAPI.INC: V9X_VBE_EDID_CHUNKS, V9X_VBE_EDID_EXT_CHUNKS). */
#define V9X_EG_EDID_EXT_FIRST     8u
#define V9X_EG_EDID_CHUNKS        8u
#define V9X_EG_EDID_BYTES         128u

#define V9X_EG_KEEP_ALL           0xfffffffful
#define V9X_EG_DEAD_REGISTER      0xfffffffful

/* EDID is read once per driver load: the monitor it describes is the one
 * the mini-VDD found at boot, and its block does not change after. */
#define V9X_EG_SINK_UNREAD        0u
#define V9X_EG_SINK_READ          1u

static unsigned short v9x_eg_sink_state = V9X_EG_SINK_UNREAD;
static unsigned short v9x_eg_sink_valid;
/* Why block 1 gave no sink: unread (the mini-VDD has none: no extension
 * counted, or the BIOS refused 4F15h block 1), or read and not CEA-861,
 * with its first byte (a BIOS that ignores DX hands block 0 back, 00h). */
static const char *v9x_eg_sink_why = "edid-block1-unread";
static char v9x_eg_sink_text[32];

static char v9x_eg_hex_digit(unsigned short value);
static struct v9x_display_audio_sink v9x_eg_sink;
static unsigned long v9x_eg_mmio;
static struct v9x_eg_audio_op v9x_eg_ops[V9X_EG_AUDIO_OP_MAX];

/* DisplayAudio=: the last outcome, and for "on" the DIG and the totals. */
static const char *v9x_eg_audio_outcome = "not-run";
static char v9x_eg_audio_text[40];

static unsigned long v9x_eg_read(unsigned long offset)
{
    return V9xEgAudioRmw(offset, V9X_EG_KEEP_ALL, 0ul);
}

static void v9x_eg_read_sink(void)
{
    static v9x_u8 block[V9X_EG_EDID_BYTES];
    unsigned short chunk;
    unsigned long slice[4];
    const v9x_u8 *bytes = (const v9x_u8 *)slice;
    unsigned short byte;

    v9x_eg_sink_state = V9X_EG_SINK_READ;
    v9x_eg_sink_valid = 0u;
    for (chunk = 0u; chunk < V9X_EG_EDID_CHUNKS; ++chunk) {
        if (V9xMiniVbeEdidChunk(
                (unsigned short)(V9X_EG_EDID_EXT_FIRST + chunk)) == 0u) {
            return;
        }
        slice[0] = v9x_minivdd_edid0;
        slice[1] = v9x_minivdd_edid1;
        slice[2] = v9x_minivdd_edid2;
        slice[3] = v9x_minivdd_edid3;
        /* Little-endian, low byte of the first dword first, as the
         * mini-VDD packs it (V9XMAPI.INC EDID_CHUNK). */
        for (byte = 0u; byte < 16u; ++byte) {
            block[chunk * 16u + byte] = bytes[byte];
        }
    }
    if (v9x_display_audio_parse_cea(block, &v9x_eg_sink) == V9X_TRUE) {
        v9x_eg_sink_valid = 1u;
        return;
    }
    {
        static const char prefix[] = "edid-block1-not-cea b0=";
        unsigned short at;

        for (at = 0u; prefix[at] != '\0'; ++at) {
            v9x_eg_sink_text[at] = prefix[at];
        }
        v9x_eg_sink_text[at++] = v9x_eg_hex_digit((unsigned short)(block[0] >> 4));
        v9x_eg_sink_text[at++] = v9x_eg_hex_digit((unsigned short)(block[0] & 15u));
        v9x_eg_sink_text[at] = '\0';
        v9x_eg_sink_why = v9x_eg_sink_text;
    }
}

/* The register window, mapped once (EG_MAP maps once and hands the same
 * window back after), and its selector. */
static unsigned short v9x_eg_map(void)
{
    unsigned long bar0 = 0ul;
    unsigned long bar2 = 0ul;
    unsigned long ring = 0ul;
    unsigned long bytes = 0ul;

    if (v9x_eg_mmio == 0ul) {
        if (V9xPciReadEgBars(&bar0, &bar2) == 0u ||
            V9xMiniEgMap(bar2, bar0, &v9x_eg_mmio, &ring, &bytes) == 0u) {
            v9x_eg_mmio = 0ul;
            return 0u;
        }
    }
    return V9xEgAudioSelector(v9x_eg_mmio) != 0u ? 1u : 0u;
}

static char v9x_eg_hex_digit(unsigned short value)
{
    return (char)(value < 10u ? '0' + value : 'A' + (value - 10u));
}

/* "on dig3 672x2ED": the DIG and the CRTC totals - 1, as read. */
static void v9x_eg_audio_record_on(unsigned short dig, unsigned short h,
                                   unsigned short v)
{
    static const char prefix[] = "on dig";
    unsigned short at;
    unsigned short shift;

    for (at = 0u; prefix[at] != '\0'; ++at) {
        v9x_eg_audio_text[at] = prefix[at];
    }
    v9x_eg_audio_text[at++] = (char)('0' + dig);
    v9x_eg_audio_text[at++] = ' ';
    for (shift = 12u; shift <= 12u; shift = (unsigned short)(shift - 4u)) {
        v9x_eg_audio_text[at++] =
            v9x_eg_hex_digit((unsigned short)((h >> shift) & 15u));
    }
    v9x_eg_audio_text[at++] = 'x';
    for (shift = 12u; shift <= 12u; shift = (unsigned short)(shift - 4u)) {
        v9x_eg_audio_text[at++] =
            v9x_eg_hex_digit((unsigned short)((v >> shift) & 15u));
    }
    v9x_eg_audio_text[at] = '\0';
    v9x_eg_audio_outcome = v9x_eg_audio_text;
}

void V9X_LEAF_FAR v9x_eg_audio_after_mode_set(const V9X_HW16_DEVICE *device)
{
    const struct v9x_display_audio_timing *timing;
    unsigned long fe_cntl[V9X_EG_AUDIO_DIG_COUNT];
    unsigned long h_total;
    unsigned long v_total;
    unsigned short dig;
    unsigned short count;
    unsigned short index;

    if (device == 0 || device->vendor_id != V9X_EG_AUDIO_VENDOR ||
        (device->device_id != V9X_EG_AUDIO_CEDAR &&
         device->device_id != V9X_EG_AUDIO_JUNIPER &&
         device->device_id != V9X_EG_AUDIO_REDWOOD)) {
        return;
    }
    if (v9x_eg_sink_state == V9X_EG_SINK_UNREAD) {
        v9x_eg_read_sink();
    }
    if (v9x_eg_sink_valid == 0u) {
        v9x_eg_audio_outcome = v9x_eg_sink_why;
        return;
    }
    if (v9x_display_audio_wanted(&v9x_eg_sink) != V9X_TRUE) {
        v9x_eg_audio_outcome = "sink-not-hdmi-audio";
        return;
    }
    if (v9x_eg_map() == 0u) {
        v9x_eg_audio_outcome = "map-refused";
        return;
    }

    if ((v9x_eg_read(V9X_EG_CRTC0_CONTROL) & V9X_EG_CRTC_ENABLE) == 0ul) {
        v9x_eg_audio_outcome = "crtc0-off";
        return;
    }
    h_total = v9x_eg_read(V9X_EG_CRTC0_H_TOTAL);
    v_total = v9x_eg_read(V9X_EG_CRTC0_V_TOTAL);
    if (h_total == V9X_EG_DEAD_REGISTER || v_total == V9X_EG_DEAD_REGISTER) {
        v9x_eg_audio_outcome = "registers-dead";
        return;
    }
    /* CRTC_H_TOTAL and CRTC_V_TOTAL hold the total - 1 (dce_6_0_d.h's
     * layout, which read 671h and 2EDh for 1650x750 on the HD 5450). */
    timing = v9x_display_audio_timing(
        (v9x_u16)((h_total & 0x3ffful) + 1ul),
        (v9x_u16)((v_total & 0x3ffful) + 1ul));
    if (timing == 0) {
        v9x_eg_audio_outcome = "timing-unknown";
        return;
    }

    for (index = 0u; index < V9X_EG_AUDIO_DIG_COUNT; ++index) {
        fe_cntl[index] = v9x_eg_read(V9X_EG_DIG_FE_CNTL +
                                     v9x_eg_audio_dig_offset(index));
    }
    dig = v9x_eg_audio_pick_dig(fe_cntl, 0ul);
    if (dig == V9X_EG_AUDIO_NO_DIG) {
        v9x_eg_audio_outcome = "no-single-dig";
        return;
    }

    count = v9x_eg_audio_build(dig, fe_cntl[dig], &v9x_eg_sink, timing,
                               v9x_eg_ops);
    for (index = 0u; index < count; ++index) {
        (void)V9xEgAudioRmw(v9x_eg_ops[index].offset,
                            v9x_eg_ops[index].keep, v9x_eg_ops[index].set);
    }
    v9x_eg_audio_record_on(dig, (unsigned short)h_total,
                           (unsigned short)v_total);
}

/* For cedar_hw16.c's diagnostics (DisplayAudio=). */
const char * V9X_LEAF_FAR v9x_eg_audio_state(void)
{
    return v9x_eg_audio_outcome;
}
