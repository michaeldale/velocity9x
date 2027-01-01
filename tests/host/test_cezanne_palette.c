/*
 * The Cezanne's 256-colour palette on its registers (cezanne_palette16.c),
 * against a model of them: a word an offset, the two degamma RAMs and the
 * scaler's weights behind their index registers. The state it starts in is
 * the one DCNPAL read on M-VEYK4N (2026-12-31, look), in a 16 bpp mode.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/dcn21_palette.h"
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"

unsigned short V9X_LEAF_FAR v9x_cezanne_palette_load(
    const unsigned char *table, unsigned short width, unsigned short height,
    unsigned short pitch);
void V9X_LEAF_FAR v9x_cezanne_palette_mode_set(void);
void V9X_LEAF_FAR v9x_cezanne_palette_leave(void);
void V9X_LEAF_FAR v9x_cezanne_small16(unsigned short width,
                                      unsigned short height);

static unsigned int czpal_failures = 0u;

#define CZCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++czpal_failures; \
    } \
} while (0)

#define CZ_BYTES 0x20000ul

static unsigned long cz_registers[CZ_BYTES / 4ul];
static unsigned long cz_lut[2][256][6];
static unsigned int cz_lut_at;
static unsigned long cz_weights[2][33];
static unsigned int cz_weight_at;
static unsigned int cz_writes;
static unsigned int cz_unlocked;    /* plane writes outside the lock */
static unsigned int cz_shown;       /* LUT writes into the RAM in use */
static unsigned int cz_no_map;

unsigned long V9xDcnAudioMap(void)
{
    return cz_no_map != 0u ? 0ul : 0xe8842000ul;
}

unsigned short V9xEgAudioSelector(unsigned long linear_base)
{
    return linear_base == 0xe8842000ul ? 1u : 0u;
}

void V9xDcnWrite(unsigned long offset, unsigned long value)
{
    unsigned int ram;

    ++cz_writes;
    if ((offset & 3ul) != 0ul || offset >= CZ_BYTES) {
        CZCHECK(0);
        return;
    }
    if (offset == 0x107e0ul) {
        cz_lut_at = (unsigned int)value * 6u;
    } else if (offset == 0x107e4ul) {
        ram = (cz_registers[0x107e8ul / 4ul] & 0x10ul) != 0ul ? 1u : 0u;
        CZCHECK((cz_registers[0x107e8ul / 4ul] & 7ul) == 7ul);
        if ((cz_registers[0x107dcul / 4ul] & 7ul) == 3ul + ram) {
            ++cz_shown;
        }
        if (cz_lut_at < 256u * 6u) {
            cz_lut[ram][cz_lut_at / 6u][cz_lut_at % 6u] = value;
        } else {
            CZCHECK(0);
        }
        ++cz_lut_at;
        return;
    } else if (offset == 0x106a8ul) {
        cz_weight_at = (value & 0x10000ul) != 0ul ? 33u : 0u;
    } else if (offset == 0x106acul) {
        if (cz_weight_at < 66u) {
            cz_weights[cz_weight_at / 33u][cz_weight_at % 33u] = value;
        }
        ++cz_weight_at;
        return;
    } else if (offset == 0x1412cul) {
        value = (value & 1ul) != 0ul ? 0x101ul : 0ul;
    } else if ((offset == 0x0ea94ul || offset == 0x1063cul ||
                offset == 0x10640ul || offset == 0x10768ul ||
                offset == 0x0eaa8ul || offset == 0x0eb1cul ||
                offset == 0x1076cul) &&
               (cz_registers[0x1412cul / 4ul] & 0x100ul) == 0ul) {
        ++cz_unlocked;
    }
    cz_registers[offset / 4ul] = value;
}

unsigned long V9xEgAudioRmw(unsigned long offset, unsigned long keep,
                            unsigned long set)
{
    CZCHECK(offset < CZ_BYTES && (offset & 3ul) == 0ul);
    /* A read of a RAM's data port would step its index. */
    CZCHECK(offset != 0x107e4ul && offset != 0x106acul);
    CZCHECK(keep == 0xfffffffful && set == 0ul);
    return cz_registers[offset / 4ul];
}

/* What the video BIOS leaves in a 16 bpp mode. */
static void cz_mode_set(void)
{
    cz_registers[0x0ea94ul / 4ul] = 3ul;
    cz_registers[0x0eaccul / 4ul] = 0x100f0002ul;
    cz_registers[0x0eaa8ul / 4ul] = 0x01e00280ul;
    cz_registers[0x0eb1cul / 4ul] = 640ul;
    cz_registers[0x0eb2cul / 4ul] = 0xf4ul;
    cz_registers[0x106b0ul / 4ul] = 1ul;
    cz_registers[0x106f4ul / 4ul] = 1ul;
    cz_registers[0x106b4ul / 4ul] = 0x11ul;
    cz_registers[0x14004ul / 4ul] = 0x80010301ul;
}

static void cz_reset(void)
{
    memset(cz_registers, 0, sizeof(cz_registers));
    memset(cz_lut, 0, sizeof(cz_lut));
    memset(cz_weights, 0, sizeof(cz_weights));
    cz_mode_set();
    cz_registers[0x1063cul / 4ul] = 8ul;
    cz_registers[0x106bcul / 4ul] = 0x01110111ul;
    cz_registers[0x10768ul / 4ul] = 1ul;
    cz_registers[0x107e8ul / 4ul] = 7ul;
    cz_registers[0x10984ul / 4ul] = 0x1f000ul;
    cz_writes = 0u;
    cz_unlocked = 0u;
    cz_shown = 0u;
    cz_no_map = 0u;
}

/* The colour path as the BIOS had it; the plane's own format apart. */
static int cz_as_before(void)
{
    return cz_registers[0x1063cul / 4ul] == 8ul &&
           cz_registers[0x10640ul / 4ul] == 0ul &&
           cz_registers[0x106bcul / 4ul] == 0x01110111ul &&
           cz_registers[0x10768ul / 4ul] == 1ul &&
           cz_registers[0x1076cul / 4ul] == 0ul &&
           (cz_registers[0x107dcul / 4ul] & 7ul) == 0ul &&
           cz_registers[0x1412cul / 4ul] == 0ul;
}

static void cz_colours(unsigned char *table, unsigned int seed)
{
    unsigned int index;

    for (index = 0u; index < 256u; ++index) {
        table[index * 4u] = (unsigned char)(index * 7u + seed);
        table[index * 4u + 1u] = (unsigned char)(255u - index);
        table[index * 4u + 2u] = (unsigned char)(index ^ seed);
        table[index * 4u + 3u] = 0xeeu;
    }
}

/* The RAM in use holds TABLE, red, green, blue, with no deltas. */
static void cz_check_table(const unsigned char *table)
{
    unsigned long mode = cz_registers[0x107dcul / 4ul] & 7ul;
    unsigned int ram = mode == 4ul ? 1u : 0u;
    unsigned int index;
    unsigned int wrong = 0u;

    CZCHECK(mode == 3ul || mode == 4ul);
    for (index = 0u; index < 256u; ++index) {
        const unsigned long *entry = cz_lut[ram][index];

        if (entry[0] != v9x_dcn21_palette_level(table[index * 4u + 2u]) ||
            entry[1] != v9x_dcn21_palette_level(table[index * 4u + 1u]) ||
            entry[2] != v9x_dcn21_palette_level(table[index * 4u]) ||
            entry[3] != 0ul || entry[4] != 0ul || entry[5] != 0ul) {
            ++wrong;
        }
    }
    CZCHECK(wrong == 0u);
}

static void test_palette_turns_the_plane(void)
{
    static unsigned char table[1024];
    unsigned int index;

    cz_reset();
    cz_colours(table, 3u);
    CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 1u);
    CZCHECK(cz_registers[0x0ea94ul / 4ul] == 0x78ul);
    CZCHECK(cz_registers[0x1063cul / 4ul] == 0x78ul);
    CZCHECK(cz_registers[0x10640ul / 4ul] == 1ul);
    CZCHECK(cz_registers[0x10768ul / 4ul] == 0ul);
    CZCHECK(cz_registers[0x1076cul / 4ul] == 1ul);
    CZCHECK(cz_registers[0x106bcul / 4ul] == 0ul);
    CZCHECK(cz_registers[0x106b0ul / 4ul] == 0x101ul);
    CZCHECK(cz_registers[0x1412cul / 4ul] == 0ul);
    CZCHECK(cz_unlocked == 0u && cz_shown == 0u);
    for (index = 0u; index < 33u; ++index) {
        CZCHECK(cz_weights[0][index] == 0x80009000ul &&
                cz_weights[1][index] == 0x80009000ul);
    }
    cz_check_table(table);
    /* The two RAMs' corners and regions are the same, 50h bytes apart. */
    for (index = 0u; index < V9X_DCN21_PALETTE_SETUP_COUNT; ++index) {
        unsigned long at = v9x_dcn21_palette_setup[index].offset;

        CZCHECK(cz_registers[at / 4ul] ==
                v9x_dcn21_palette_setup[index].value);
        if (at >= 0x107ecul) {
            CZCHECK(cz_registers[(at + 0x50ul) / 4ul] ==
                    v9x_dcn21_palette_setup[index].value);
        }
    }
}

/* A fade: each palette goes into the RAM that is not shown. */
static void test_next_palettes_take_turns(void)
{
    static unsigned char table[1024];
    unsigned long mode;
    unsigned int turn;

    cz_reset();
    cz_colours(table, 0u);
    CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 1u);
    for (turn = 1u; turn < 4u; ++turn) {
        mode = cz_registers[0x107dcul / 4ul];
        cz_colours(table, turn * 29u);
        CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 1u);
        CZCHECK(cz_registers[0x107dcul / 4ul] != mode);
        cz_check_table(table);
    }
    CZCHECK(cz_shown == 0u);
}

/* The next mode set finds the plane its own and the rest as before. */
static void test_mode_set_puts_the_path_back(void)
{
    static unsigned char table[1024];

    cz_reset();
    v9x_cezanne_palette_mode_set();
    CZCHECK(cz_writes == 0u);

    cz_colours(table, 1u);
    CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 1u);
    cz_mode_set();
    cz_registers[0x0ea94ul / 4ul] = 8ul;    /* to 32 bpp */
    v9x_cezanne_palette_mode_set();
    CZCHECK(cz_as_before());
    CZCHECK(cz_registers[0x0ea94ul / 4ul] == 8ul);

    /* To another 256-colour mode: carrier, then its first palette. */
    cz_mode_set();
    CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 1u);
    CZCHECK(cz_registers[0x0ea94ul / 4ul] == 0x78ul);
    cz_check_table(table);
}

/* A DOS box or the end of Windows: the plane goes back as well. */
static void test_leaving_puts_all_back(void)
{
    static unsigned char table[1024];

    cz_reset();
    v9x_cezanne_palette_leave();
    CZCHECK(cz_writes == 0u);

    cz_colours(table, 1u);
    CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 1u);
    v9x_cezanne_palette_leave();
    CZCHECK(cz_as_before());
    CZCHECK(cz_registers[0x0ea94ul / 4ul] == 3ul);
    cz_writes = 0u;
    v9x_cezanne_palette_leave();
    CZCHECK(cz_writes == 0u);
}

/* 320x200 over the 640x480 carrier: the plane's own line and the part of it
 * the scaler stretches. A mode set brings its own, leaving puts them back. */
static void test_small_picture(void)
{
    static unsigned char table[1024];

    cz_reset();
    cz_colours(table, 1u);
    CZCHECK(v9x_cezanne_palette_load(table, 320u, 200u, 512u) == 1u);
    CZCHECK(cz_registers[0x0eaa8ul / 4ul] == 0x00c80140ul);
    CZCHECK(cz_registers[0x0eb1cul / 4ul] == 512ul);
    CZCHECK(cz_registers[0x0ea94ul / 4ul] == 0x78ul);
    CZCHECK(cz_unlocked == 0u);
    cz_check_table(table);
    v9x_cezanne_palette_leave();
    CZCHECK(cz_as_before());
    CZCHECK(cz_registers[0x0eaa8ul / 4ul] == 0x01e00280ul);
    CZCHECK(cz_registers[0x0eb1cul / 4ul] == 640ul);

    CZCHECK(v9x_cezanne_palette_load(table, 320u, 200u, 512u) == 1u);
    cz_mode_set();
    cz_registers[0x0eaa8ul / 4ul] = 0x03000400ul;
    cz_registers[0x0eb1cul / 4ul] = 1024ul;
    v9x_cezanne_palette_mode_set();
    CZCHECK(cz_as_before());
    CZCHECK(cz_registers[0x0eaa8ul / 4ul] == 0x03000400ul);
    CZCHECK(cz_registers[0x0eb1cul / 4ul] == 1024ul);

    /* A row of the carrier's own size writes neither. */
    CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 1u);
    CZCHECK(cz_registers[0x0eaa8ul / 4ul] == 0x03000400ul);
}

/* 400x300 at 16 bpp: only the part shown changes, and on leaving comes back. */
static void test_small_16bpp_picture(void)
{
    v9x_cezanne_palette_mode_set();
    cz_reset();
    cz_registers[0x0eaa8ul / 4ul] = 0x01e00280ul;
    cz_registers[0x0eb1cul / 4ul] = 640ul;
    v9x_cezanne_small16(400u, 300u);
    CZCHECK(cz_registers[0x0eaa8ul / 4ul] == 0x012c0190ul);
    CZCHECK(cz_registers[0x0eb1cul / 4ul] == 640ul);
    CZCHECK(cz_registers[0x0ea94ul / 4ul] == 3ul);
    CZCHECK(cz_as_before() && cz_unlocked == 0u);
    v9x_cezanne_palette_leave();
    CZCHECK(cz_registers[0x0eaa8ul / 4ul] == 0x01e00280ul);
    cz_writes = 0u;
    v9x_cezanne_palette_leave();
    CZCHECK(cz_writes == 0u);

    /* The next mode's own part stays. */
    v9x_cezanne_small16(400u, 300u);
    cz_mode_set();
    cz_registers[0x0eaa8ul / 4ul] = 0x03000400ul;
    v9x_cezanne_palette_mode_set();
    v9x_cezanne_palette_leave();
    CZCHECK(cz_registers[0x0eaa8ul / 4ul] == 0x03000400ul);

    cz_reset();
    cz_registers[0x0ea94ul / 4ul] = 8ul;
    v9x_cezanne_small16(400u, 300u);
    CZCHECK(cz_writes == 0u);
}

/* Anything not as measured is left alone. */
static void test_refusals_write_nothing(void)
{
    static const unsigned long odd[8][2] = {
        { 0x14004ul, 0ul },             /* no timing generator */
        { 0x0eaccul, 0x100f0003ul },    /* plane blanked */
        { 0x0ea94ul, 8ul },             /* not a 16 bpp plane */
        { 0x107dcul, 1ul },             /* somebody's degamma */
        { 0x1076cul, 1ul },             /* somebody's matrix */
        { 0x1088cul, 1ul },             /* a later table in use */
        { 0x10984ul, 0ul },             /* another multiplier */
        { 0x106b4ul, 0x33ul }           /* not the two-tap scaler */
    };
    static unsigned char table[1024];
    unsigned int index;

    cz_colours(table, 1u);
    for (index = 0u; index < 8u; ++index) {
        cz_reset();
        cz_registers[odd[index][0] / 4ul] = odd[index][1];
        CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 0u);
        CZCHECK(cz_writes == 0u);
    }
    cz_reset();
    cz_no_map = 1u;
    CZCHECK(v9x_cezanne_palette_load(table, 0u, 0u, 0u) == 0u);
    CZCHECK(cz_writes == 0u);
}

unsigned int v9x_run_cezanne_palette_tests(void)
{
    czpal_failures = 0u;
    test_refusals_write_nothing();
    test_palette_turns_the_plane();
    v9x_cezanne_palette_leave();
    test_next_palettes_take_turns();
    v9x_cezanne_palette_leave();
    test_mode_set_puts_the_path_back();
    v9x_cezanne_palette_leave();
    test_leaving_puts_all_back();
    test_small_picture();
    test_small_16bpp_picture();
    v9x_cezanne_palette_leave();
    if (czpal_failures == 0u) {
        printf("cezanne_palette: ok\n");
    }
    return czpal_failures;
}
