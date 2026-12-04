/*
 * The AtomBIOS interpreter (src\common\atombios.c) and the SI clock policy
 * (src\chipsets\ati\si\si_clocks.c).
 *
 * Synthetic tables exercise each operand form and opcode against a fake
 * register file. With V9X_OLAND_ROM naming W9QI0DAD's VBIOS dump (AMD's,
 * never in the tree) and V9X_OLAND_INI a V9XSIMM snapshot of that card, the
 * real SetEngineClock and SetMemoryClock run against the snapshot and must
 * give the results the probe replays measured on the card
 * (docs\decisions\2026-11-18-oland-clocks-left-by-the-bios.md); without
 * them those checks are skipped and say so.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "velocity9x/atombios.h"
#include "velocity9x/eg_clocks.h"
#include "velocity9x/eg_mc_seq.h"
#include "velocity9x/si_clocks.h"
#include "velocity9x/tn_clocks.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* --- a fake card ------------------------------------------------------- */

#define FAKE_REGS 0x10000ul   /* dwords: the first 256 KiB */

static v9x_u32 fake_reg[FAKE_REGS];
static unsigned char fake_known[FAKE_REGS];
static v9x_u32 fake_writes;
static v9x_u32 fake_delay_us;
/* A register that reads `ready_after` times before ready_bits appear. */
static v9x_u32 fake_poll_offset = 0xfffffffful;
static v9x_u32 fake_poll_reads;
static v9x_u32 fake_poll_after;
static v9x_u32 fake_poll_bits;
/* The two PLL handshakes the real tables poll: a change request answered
 * at once, as atom_sim.py modelled them. */
static int fake_pll_model;

static v9x_u32 fake_read(void *context, v9x_u32 offset)
{
    (void)context;
    if (offset / 4ul >= FAKE_REGS) {
        return 0ul;
    }
    if (offset == fake_poll_offset &&
        ++fake_poll_reads >= fake_poll_after) {
        fake_reg[offset / 4ul] |= fake_poll_bits;
    }
    return fake_reg[offset / 4ul];
}

static void fake_write(void *context, v9x_u32 offset, v9x_u32 value)
{
    (void)context;
    if (offset / 4ul >= FAKE_REGS) {
        return;
    }
    fake_reg[offset / 4ul] = value;
    fake_known[offset / 4ul] = 1u;
    ++fake_writes;
    if (fake_pll_model) {
        if (offset == 0x604ul) {
            fake_reg[0x614ul / 4ul] |= 0x2ul;
        }
        if (offset == 0x2bb0ul && (value & (1ul << 14)) != 0ul) {
            fake_reg[offset / 4ul] |= 1ul << 16;
        }
    }
}

static void fake_delay(void *context, v9x_u32 microseconds)
{
    (void)context;
    fake_delay_us += microseconds;
}

static const struct v9x_atom_io fake_io = {
    0, fake_read, fake_write, fake_delay
};

static void fake_reset(void)
{
    memset(fake_reg, 0, sizeof(fake_reg));
    memset(fake_known, 0, sizeof(fake_known));
    fake_writes = 0ul;
    fake_delay_us = 0ul;
    fake_poll_offset = 0xfffffffful;
    fake_poll_reads = 0ul;
    fake_pll_model = 0;
}

/* --- a synthetic ROM ------------------------------------------------------- */

#define ROM_BYTES     0x2000u
#define ROM_HEADER    0x100u
#define ROM_COMMANDS  0x200u
#define ROM_DATA      0x300u
#define ROM_TABLES    0x400u

static v9x_u8 rom[ROM_BYTES];
static v9x_u32 rom_next;

static void put16(v9x_u32 at, v9x_u32 value)
{
    rom[at] = (v9x_u8)value;
    rom[at + 1u] = (v9x_u8)(value >> 8);
}

static void put32(v9x_u32 at, v9x_u32 value)
{
    put16(at, value & 0xfffful);
    put16(at + 2u, value >> 16);
}

/* An empty image: the option ROM signature, the ATOM header and two
 * master lists of 64 entries each. */
static void rom_reset(void)
{
    memset(rom, 0, sizeof(rom));
    rom[0] = 0x55u;
    rom[1] = 0xaau;
    put16(V9X_ATOM_ROM_HEADER_POINTER, ROM_HEADER);
    put32(ROM_HEADER + 4u, V9X_ATOM_ROM_SIGNATURE);
    put16(ROM_HEADER + 0x1eu, ROM_COMMANDS);
    put16(ROM_HEADER + 0x20u, ROM_DATA);
    put16(ROM_COMMANDS, 4u + 64u * 2u);
    put16(ROM_DATA, 4u + 64u * 2u);
    rom_next = ROM_TABLES;
}

/* Adds command table `index` with the given code, workspace dwords and
 * parameter bytes; returns its base. */
static v9x_u32 rom_table(v9x_u32 index, const v9x_u8 *code, v9x_u32 bytes,
                         v9x_u32 ws, v9x_u32 ps)
{
    v9x_u32 base = rom_next;

    put16(base, 6u + bytes);
    rom[base + 4u] = (v9x_u8)ws;
    rom[base + 5u] = (v9x_u8)ps;
    memcpy(&rom[base + 6u], code, bytes);
    put16(ROM_COMMANDS + 4u + index * 2u, base);
    rom_next = (base + 6u + bytes + 15u) & ~15u;
    return base;
}

static struct v9x_atom atom;

static v9x_status run(v9x_u32 index, v9x_u32 *params, v9x_u32 dwords)
{
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, &fake_io) == V9X_STATUS_OK);
    return v9x_atom_execute(&atom, index, params, dwords);
}

/* --- interpreter tests ------------------------------------------------------- */

static void test_header(void)
{
    rom_reset();
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, &fake_io) == V9X_STATUS_OK);
    rom[0] = 0u;
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, &fake_io) ==
          V9X_STATUS_UNSUPPORTED);
    rom_reset();
    put32(ROM_HEADER + 4u, 0x41544f4dul);
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, &fake_io) ==
          V9X_STATUS_UNSUPPORTED);
    rom_reset();
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* MOVE of a dword immediate into register 0x150 (byte 540h), and of a
 * byte immediate into the third byte of register 0x151, which keeps the
 * rest: attribute IMM, source BYTE0, destination selector 2. */
static void test_move(void)
{
    static const v9x_u8 code[] = {
        1u, 0x05u, 0x50u, 0x01u, 0x78u, 0x56u, 0x34u, 0x12u,
        1u, 0x05u | (4u << 3) | (2u << 6), 0x51u, 0x01u, 0xabu,
        91u
    };
    v9x_u32 params[4] = { 0ul, 0ul, 0ul, 0ul };

    fake_reset();
    rom_reset();
    rom_table(1u, code, sizeof(code), 0u, 0u);
    fake_reg[0x151u] = 0x11223344ul;
    CHECK(run(1u, params, 4ul) == V9X_STATUS_OK);
    CHECK(fake_reg[0x150u] == 0x12345678ul);
    CHECK(fake_reg[0x151u] == 0x11ab3344ul);
}

/* Parameters and workspace: ps[1] = ps[0] + 3 through workspace 0, the
 * remainder and quotient of ps[0] / 5, and a nested table that writes its
 * own ps[0], which is the caller's ps[ps_bytes / 4]. */
static void test_params_and_calls(void)
{
    static const v9x_u8 outer[] = {
        /* MOVE_WS ws0 <- ps0 (attr: src PS, DWORD) */
        3u, 0x01u, 0x00u, 0x00u,
        /* ADD_WS ws0 += imm 3 (attr: src IMM, DWORD) */
        45u, 0x05u, 0x00u, 0x03u, 0x00u, 0x00u, 0x00u,
        /* MOVE_PS ps1 <- ws0 (attr: src WS) */
        2u, 0x02u, 0x01u, 0x00u,
        /* DIV_PS ps0 / imm 5 */
        38u, 0x05u, 0x00u, 0x05u, 0x00u, 0x00u, 0x00u,
        /* MOVE_PS ps2 <- WS remainder (41h) */
        2u, 0x02u, 0x02u, 0x41u,
        /* MOVE_PS ps3 <- WS quotient (40h) */
        2u, 0x02u, 0x03u, 0x40u,
        /* CALL_TABLE 2 */
        82u, 0x02u,
        91u
    };
    static const v9x_u8 inner[] = {
        /* MOVE_PS ps0 <- imm 99 */
        2u, 0x05u, 0x00u, 99u, 0x00u, 0x00u, 0x00u,
        91u
    };
    v9x_u32 params[8] = { 17ul, 0ul, 0ul, 0ul, 0ul, 0ul, 0ul, 0ul };

    fake_reset();
    rom_reset();
    rom_table(1u, outer, sizeof(outer), 2u, 16u);
    rom_table(2u, inner, sizeof(inner), 0u, 4u);
    CHECK(run(1u, params, 8ul) == V9X_STATUS_OK);
    CHECK(params[1] == 20ul);
    CHECK(params[2] == 2ul);
    CHECK(params[3] == 3ul);
    CHECK(params[4] == 99ul);
    CHECK(params[0] == 17ul);
}

/* A poll: TEST register 0x185 (614h) against bit 1, JUMP_EQUAL back while
 * it is clear; the fake sets it on the fifth read. Then the same table
 * with a bit that never comes, which the step limit ends. */
static void test_poll_and_limit(void)
{
    v9x_u8 code[16];
    v9x_u32 params[2] = { 0ul, 0ul };
    v9x_u32 base;

    /* TEST_REG reg 0185h & imm 2; JUMP_EQUAL to the TEST; EOT. The jump
     * target is relative to the table's base: the code starts at 6. */
    code[0] = 74u; code[1] = 0x05u; code[2] = 0x85u; code[3] = 0x01u;
    code[4] = 0x02u; code[5] = 0x00u; code[6] = 0x00u; code[7] = 0x00u;
    code[8] = 68u; code[9] = 6u; code[10] = 0u;
    code[11] = 91u;

    fake_reset();
    rom_reset();
    base = rom_table(1u, code, 12u, 0u, 0u);
    (void)base;
    fake_poll_offset = 0x614ul;
    fake_poll_after = 5ul;
    fake_poll_bits = 0x2ul;
    CHECK(run(1u, params, 2ul) == V9X_STATUS_OK);
    CHECK(fake_poll_reads == 5ul);

    fake_reset();
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, &fake_io) == V9X_STATUS_OK);
    atom.step_limit = 1000ul;
    CHECK(v9x_atom_execute(&atom, 1u, params, 2ul) == V9X_STATUS_TIMEOUT);
}

/* SWITCH on a parameter, MASK, SHL and CLEAR. */
static void test_switch_mask_shift(void)
{
    v9x_u32 params[4];

    {
        /* SWITCH on ps0's low byte: 7 -> 26, 9 -> 33 (EOT), anything else
         * falls through both MOVEs. Targets are offsets from the table's
         * base; its code starts at 6. */
        static const v9x_u8 sw[] = {
            66u, 0x01u | (4u << 3), 0x00u,   /* 6..8 */
            0x63u, 7u, 26u, 0u,               /* 9..12 */
            0x63u, 9u, 33u, 0u,               /* 13..16 */
            0x5au, 0x5au,                     /* 17..18 */
            2u, 0x05u, 0x01u, 1u, 0u, 0u, 0u, /* 19..25: ps1 <- 1 */
            2u, 0x05u, 0x01u, 2u, 0u, 0u, 0u, /* 26..32: ps1 <- 2 */
            91u,                              /* 33 */
        };
        fake_reset();
        rom_reset();
        rom_table(1u, sw, sizeof(sw), 0u, 0u);
        params[0] = 7ul; params[1] = 0ul;
        CHECK(run(1u, params, 4ul) == V9X_STATUS_OK);
        CHECK(params[1] == 2ul);
        params[0] = 9ul; params[1] = 0ul;
        CHECK(run(1u, params, 4ul) == V9X_STATUS_OK);
        CHECK(params[1] == 0ul);
        params[0] = 3ul; params[1] = 0ul;
        CHECK(run(1u, params, 4ul) == V9X_STATUS_OK);
        CHECK(params[1] == 2ul);
    }
    {
        static const v9x_u8 ops[] = {
            /* MASK_REG reg 0150h: (reg & FF00FFFF) | imm 00120000 */
            92u, 0x05u, 0x50u, 0x01u,
            0xffu, 0xffu, 0x00u, 0xffu, 0x00u, 0x00u, 0x12u, 0x00u,
            /* SHL_PS ps0 <<= imm 4 (attr src IMM, DWORD) */
            110u, 0x05u, 0x00u, 4u, 0u, 0u, 0u,
            /* CLEAR_PS ps1 (attr: DWORD) */
            85u, 0x00u, 0x01u,
            91u
        };
        fake_reset();
        rom_reset();
        rom_table(1u, ops, sizeof(ops), 0u, 0u);
        fake_reg[0x150u] = 0xaabbccddul;
        params[0] = 0x0123ul; params[1] = 77ul;
        CHECK(run(1u, params, 4ul) == V9X_STATUS_OK);
        CHECK(fake_reg[0x150u] == 0xaa12ccddul);
        CHECK(params[0] == 0x1230ul);
        CHECK(params[1] == 0ul);
    }
}

/* What the interpreter refuses: an indirect I/O port the VBIOS does not
 * define, REPEAT, a parameter past the caller's array, a missing table,
 * and DELAY's microseconds counted. */
static void test_refusals(void)
{
    static const v9x_u8 iio[] = {
        55u, 0x01u, 0x00u,                  /* SET_ATI_PORT 1 */
        1u, 0x05u, 0x50u, 0x01u, 1u, 0u, 0u, 0u,
        91u
    };
    static const v9x_u8 repeat[] = { 83u, 91u };
    static const v9x_u8 far_ps[] = {
        2u, 0x05u, 0x09u, 1u, 0u, 0u, 0u, 91u
    };
    static const v9x_u8 delays[] = { 81u, 15u, 80u, 2u, 91u };
    v9x_u32 params[4] = { 0ul, 0ul, 0ul, 0ul };

    fake_reset();
    rom_reset();
    rom_table(1u, iio, sizeof(iio), 0u, 0u);
    rom_table(2u, repeat, sizeof(repeat), 0u, 0u);
    rom_table(3u, far_ps, sizeof(far_ps), 0u, 0u);
    rom_table(4u, delays, sizeof(delays), 0u, 0u);
    CHECK(run(1u, params, 4ul) == V9X_STATUS_UNSUPPORTED);
    CHECK(fake_writes == 0ul);
    CHECK(run(2u, params, 4ul) == V9X_STATUS_UNSUPPORTED);
    CHECK(run(3u, params, 4ul) == V9X_STATUS_INVALID_ARGUMENT);
    CHECK(run(9u, params, 4ul) == V9X_STATUS_UNSUPPORTED);
    CHECK(run(4u, params, 4ul) == V9X_STATUS_OK);
    CHECK(fake_delay_us == 2015ul);
}

/* --- indirect I/O ---------------------------------------------------------- */

#define IIO_AT 0x1400u

/* An IndirectIOAccess table in Turks's shape: port 2 reads through an index
 * register (dword 10h) and a data register (dword 11h), port 82h writes
 * through them. A table writes 1234h to indirect register 55h, reads
 * indirect register 66h into PS[0], and goes back to memory-mapped I/O. */
static void test_iio(void)
{
    static const v9x_u8 programs[] = {
        1u, 0x02u,                      /* START 2 (read) */
        4u, 32u, 0u,                    /* CLEAR all */
        6u, 32u, 0u, 0u,                /* MOVE_INDEX 32 bits */
        3u, 0x10u, 0x00u,               /* WRITE index register */
        2u, 0x11u, 0x00u,               /* READ data register */
        9u, 0u, 0u,                     /* END */
        1u, 0x82u,                      /* START 82h (write) */
        4u, 32u, 0u,
        6u, 32u, 0u, 0u,
        3u, 0x10u, 0x00u,
        8u, 32u, 0u, 0u,                /* MOVE_DATA 32 bits */
        3u, 0x11u, 0x00u,               /* WRITE data register */
        9u, 0u, 0u
    };
    static const v9x_u8 code[] = {
        55u, 0x02u, 0x00u,                          /* SET_ATI_PORT 2 */
        1u, 0x05u, 0x55u, 0x00u, 0x34u, 0x12u, 0u, 0u, /* REG[55h] = 1234h */
        2u, 0x00u, 0x00u, 0x66u, 0x00u,             /* PS[0] = REG[66h] */
        55u, 0x00u, 0x00u,                          /* SET_ATI_PORT 0 */
        1u, 0x05u, 0x20u, 0x00u, 0x78u, 0x56u, 0u, 0u, /* REG[20h] = 5678h */
        91u
    };
    v9x_u32 params[4] = { 0ul, 0ul, 0ul, 0ul };

    fake_reset();
    rom_reset();
    put16(ROM_DATA + 4u + V9X_ATOM_DATA_INDIRECT_IO * 2u, IIO_AT);
    put16(IIO_AT, 4u + (v9x_u32)sizeof(programs));
    memcpy(&rom[IIO_AT + 4u], programs, sizeof(programs));
    rom_table(1u, code, sizeof(code), 0u, 4u);
    CHECK(run(1u, params, 4ul) == V9X_STATUS_OK);
    CHECK(atom.iio[2] == IIO_AT + 6u);
    CHECK(atom.iio[0x82] != 0ul && atom.iio[3] == 0ul);
    /* index 55h, data 1234h, index 66h, then the direct write. */
    CHECK(fake_writes == 4ul);
    CHECK(fake_reg[0x44u / 4u] == 0x1234ul);
    CHECK(fake_reg[0x40u / 4u] == 0x66ul);
    CHECK(params[0] == 0x1234ul);
    CHECK(fake_reg[0x80u / 4u] == 0x5678ul);
}

/* --- the clock policy on a synthetic VBIOS -------------------------------- */

#define FW_AT  0x1000u
#define PP_AT  0x1100u
#define VO_AT  0x1300u

static void clock_entry(v9x_u32 at, v9x_u32 sclk, v9x_u32 mclk, v9x_u32 vddc)
{
    put16(at, sclk & 0xfffful);
    rom[at + 2u] = (v9x_u8)(sclk >> 16);
    put16(at + 3u, mclk & 0xfffful);
    rom[at + 5u] = (v9x_u8)(mclk >> 16);
    put16(at + 6u, vddc);
}

/* W9QI0DAD's tables in miniature: boot 300/299 MHz at 900 mV; clock
 * entries 0 1050/1000 at 1200, 1 500/1125 at 800 (named by no state),
 * 2 300/300 at 800, 3 400/1000 at 900; states boot [0], performance
 * [2, 3, 0]. */
static void build_clock_rom(void)
{
    v9x_u32 clocks = PP_AT + 0x20u;
    v9x_u32 states = PP_AT + 0x60u;

    rom_reset();
    put16(ROM_DATA + 4u + V9X_ATOM_DATA_FIRMWARE_INFO * 2u, FW_AT);
    put16(FW_AT, 108u);
    rom[FW_AT + 2u] = 2u;
    rom[FW_AT + 3u] = 2u;
    put32(FW_AT + V9X_SI_FW_DEFAULT_SCLK, 30000ul);
    put32(FW_AT + V9X_SI_FW_DEFAULT_MCLK, 29900ul);
    put16(FW_AT + V9X_SI_FW_BOOT_VDDC, 900u);

    put16(ROM_DATA + 4u + V9X_ATOM_DATA_POWERPLAY_INFO * 2u, PP_AT);
    put16(PP_AT, 0xa0u);
    rom[PP_AT + 2u] = 6u;
    rom[PP_AT + 3u] = 1u;
    put16(PP_AT + V9X_SI_PP_STATE_ARRAY, states - PP_AT);
    put16(PP_AT + V9X_SI_PP_CLOCK_ARRAY, clocks - PP_AT);
    rom[clocks] = 4u;
    rom[clocks + 1u] = 16u;
    clock_entry(clocks + 2u, 105000ul, 100000ul, 1200u);
    clock_entry(clocks + 18u, 50000ul, 112500ul, 800u);
    clock_entry(clocks + 34u, 30000ul, 30000ul, 800u);
    clock_entry(clocks + 50u, 40000ul, 100000ul, 900u);
    rom[states] = 2u;
    rom[states + 1u] = 1u; rom[states + 2u] = 0u; rom[states + 3u] = 0u;
    rom[states + 4u] = 3u; rom[states + 5u] = 1u;
    rom[states + 6u] = 2u; rom[states + 7u] = 3u; rom[states + 8u] = 0u;
}

static void test_clock_policy(void)
{
    struct v9x_si_clock_plan plan;

    build_clock_rom();
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, &fake_io) == V9X_STATUS_OK);
    CHECK(v9x_si_clocks_plan(&atom, V9X_SI_CLOCKS_BIOS, &plan) ==
          V9X_STATUS_OK);
    CHECK(plan.sclk == 30000ul && plan.mclk == 29900ul);
    CHECK(plan.boot_vddc == 900ul);

    CHECK(v9x_si_clocks_plan(&atom, V9X_SI_CLOCKS_BOOT_VOLTAGE, &plan) ==
          V9X_STATUS_OK);
    CHECK(plan.levels == 4ul);
    CHECK(plan.levels_allowed == 2ul);
    CHECK(plan.sclk == 40000ul);
    CHECK(plan.mclk == 100000ul);

    CHECK(v9x_si_clocks_plan(&atom, 7ul, &plan) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* A boot VDDC below every level leaves the defaults. */
    put16(FW_AT + V9X_SI_FW_BOOT_VDDC, 700u);
    CHECK(v9x_si_clocks_plan(&atom, V9X_SI_CLOCKS_BOOT_VOLTAGE, &plan) ==
          V9X_STATUS_OK);
    CHECK(plan.sclk == 30000ul && plan.mclk == 29900ul);
    CHECK(plan.levels_allowed == 0ul);

    /* Another PowerPlay revision is not read. */
    put16(FW_AT + V9X_SI_FW_BOOT_VDDC, 900u);
    rom[PP_AT + 2u] = 7u;
    CHECK(v9x_si_clocks_plan(&atom, V9X_SI_CLOCKS_BOOT_VOLTAGE, &plan) ==
          V9X_STATUS_UNSUPPORTED);
    CHECK(plan.sclk == 30000ul);

    /* A state naming a clock entry past the array is not read. */
    rom[PP_AT + 2u] = 6u;
    rom[PP_AT + 0x60u + 6u] = 9u;
    CHECK(v9x_si_clocks_plan(&atom, V9X_SI_CLOCKS_BOOT_VOLTAGE, &plan) ==
          V9X_STATUS_UNSUPPORTED);
}

/* --- Trinity's engine-clock policy on a synthetic VBIOS ------------------- */

static void tn_clock_entry(v9x_u32 at, v9x_u32 sclk, v9x_u32 vddc_index)
{
    put16(at, sclk & 0xfffful);
    rom[at + 2u] = (v9x_u8)(sclk >> 16);
    rom[at + 3u] = (v9x_u8)vddc_index;
}

/* M-D7TFW4's tables in miniature (docs\decisions\2026-11-19-trinity-
 * engine-clock-200mhz.md): boot 200 MHz; Sumo clock entries 0 608 MHz at
 * VDDC index 2, 1 760 at 3, 2 304 at 0, 3 200 at 0; states [0, 1],
 * [2, 0, 1] and [3]. */
static void build_tn_clock_rom(void)
{
    v9x_u32 clocks = PP_AT + 0x20u;
    v9x_u32 states = PP_AT + 0x60u;

    rom_reset();
    put16(ROM_DATA + 4u + V9X_ATOM_DATA_FIRMWARE_INFO * 2u, FW_AT);
    put16(FW_AT, 108u);
    rom[FW_AT + 2u] = 2u;
    rom[FW_AT + 3u] = 2u;
    put32(FW_AT + V9X_TN_FW_DEFAULT_SCLK, 20000ul);

    put16(ROM_DATA + 4u + V9X_ATOM_DATA_POWERPLAY_INFO * 2u, PP_AT);
    put16(PP_AT, 0xa0u);
    rom[PP_AT + 2u] = 6u;
    rom[PP_AT + 3u] = 1u;
    put16(PP_AT + V9X_TN_PP_STATE_ARRAY, states - PP_AT);
    put16(PP_AT + V9X_TN_PP_CLOCK_ARRAY, clocks - PP_AT);
    rom[clocks] = 4u;
    rom[clocks + 1u] = 16u;
    tn_clock_entry(clocks + 2u, 60800ul, 2u);
    tn_clock_entry(clocks + 18u, 76000ul, 3u);
    tn_clock_entry(clocks + 34u, 30400ul, 0u);
    tn_clock_entry(clocks + 50u, 20000ul, 0u);
    rom[states] = 3u;
    rom[states + 1u] = 2u; rom[states + 2u] = 0u;
    rom[states + 3u] = 0u; rom[states + 4u] = 1u;
    rom[states + 5u] = 3u; rom[states + 6u] = 1u;
    rom[states + 7u] = 2u; rom[states + 8u] = 0u; rom[states + 9u] = 1u;
    rom[states + 10u] = 1u; rom[states + 11u] = 2u; rom[states + 12u] = 3u;
}

static void test_tn_clock_policy(void)
{
    struct v9x_tn_clock_plan plan;

    build_tn_clock_rom();
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, &fake_io) == V9X_STATUS_OK);
    CHECK(v9x_tn_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.default_sclk == 20000ul);
    CHECK(plan.boot_vddc_index == 0ul);
    CHECK(plan.levels == 6ul);
    CHECK(plan.levels_allowed == 2ul);
    CHECK(plan.sclk == 30400ul);

    /* No level at the default clock: its VDDC is not known, so nothing is
     * raised. */
    put32(FW_AT + V9X_TN_FW_DEFAULT_SCLK, 25000ul);
    CHECK(v9x_tn_clocks_plan(&atom, &plan) == V9X_STATUS_UNSUPPORTED);
    CHECK(plan.sclk == 25000ul);

    /* Another PowerPlay revision is not read. */
    put32(FW_AT + V9X_TN_FW_DEFAULT_SCLK, 20000ul);
    rom[PP_AT + 2u] = 7u;
    CHECK(v9x_tn_clocks_plan(&atom, &plan) == V9X_STATUS_UNSUPPORTED);
    CHECK(plan.sclk == 20000ul);

    /* A state naming an entry past the array is not read. */
    rom[PP_AT + 2u] = 6u;
    rom[PP_AT + 0x60u + 3u] = 9u;
    CHECK(v9x_tn_clocks_plan(&atom, &plan) == V9X_STATUS_UNSUPPORTED);

    CHECK(v9x_tn_clocks_plan(0, &plan) == V9X_STATUS_INVALID_ARGUMENT);
}

/* A real VBIOS image, read from a path the environment names. */
static v9x_u8 real_rom[0x20000];
static v9x_u32 real_rom_bytes;

/* --- the Evergreen / Northern Islands policy on a synthetic VBIOS --------- */

/* Issue 36's HD 7570 tables in miniature (docs\decisions\2026-12-04-turks-
 * clocks-from-the-vbios.md): boot 100/150 MHz at 900 mV; PowerPlay 5.1 with
 * fixed 4-byte states, 16-byte clock entries and 24-byte non-clock
 * entries; clock entries 0 650/800 at 1000 mV, 1 100/150 at 900, 2 400/800
 * at 1000; states boot [0, 0, 0], performance [1, 2, 0], UVD [0, 0, 0];
 * VDDC on GPIO at 850, 900, 950 and 1000 mV; a v1.2 SetVoltage. */
static void build_eg_clock_rom(void)
{
    static const v9x_u8 eot[] = { 91u };
    v9x_u32 states = PP_AT + 0x20u;
    v9x_u32 clocks = PP_AT + 0x30u;
    v9x_u32 nonclock = PP_AT + 0x70u;
    v9x_u32 object = VO_AT + 4u;
    v9x_u32 setvoltage;

    rom_reset();
    put16(ROM_DATA + 4u + V9X_ATOM_DATA_FIRMWARE_INFO * 2u, FW_AT);
    put16(FW_AT, 108u);
    rom[FW_AT + 2u] = 2u;
    rom[FW_AT + 3u] = 2u;
    put32(FW_AT + V9X_EG_FW_DEFAULT_SCLK, 10000ul);
    put32(FW_AT + V9X_EG_FW_DEFAULT_MCLK, 15000ul);
    put16(FW_AT + V9X_EG_FW_BOOT_VDDC, 900u);

    put16(ROM_DATA + 4u + V9X_ATOM_DATA_POWERPLAY_INFO * 2u, PP_AT);
    put16(PP_AT, 0xc0u);
    rom[PP_AT + 2u] = 5u;
    rom[PP_AT + 3u] = 1u;
    rom[PP_AT + V9X_EG_PP_NUM_STATES] = 3u;
    rom[PP_AT + V9X_EG_PP_STATE_SIZE] = 4u;
    rom[PP_AT + V9X_EG_PP_CLOCK_SIZE] = 16u;
    rom[PP_AT + V9X_EG_PP_NONCLOCK_SIZE] = 24u;
    put16(PP_AT + V9X_EG_PP_STATE_ARRAY, states - PP_AT);
    put16(PP_AT + V9X_EG_PP_CLOCK_ARRAY, clocks - PP_AT);
    put16(PP_AT + V9X_EG_PP_NONCLOCK_ARRAY, nonclock - PP_AT);
    put16(PP_AT + V9X_EG_PP_VOLTAGE_TIME, 1000u);
    rom[states + 0u] = 0u;
    rom[states + 4u] = 1u; rom[states + 5u] = 1u; rom[states + 6u] = 2u;
    rom[states + 8u] = 2u;
    clock_entry(clocks, 65000ul, 80000ul, 1000u);
    clock_entry(clocks + 16u, 10000ul, 15000ul, 900u);
    clock_entry(clocks + 32u, 40000ul, 80000ul, 1000u);
    put16(nonclock, 0x0008u);
    put16(nonclock + 24u, 0x0005u);
    put16(nonclock + 48u, 0x0400u);

    put16(ROM_DATA + 4u + V9X_ATOM_DATA_VOLTAGE_OBJECT * 2u, VO_AT);
    put16(VO_AT, 42u);
    rom[VO_AT + 2u] = 1u;
    rom[VO_AT + 3u] = 2u;
    rom[object] = (v9x_u8)V9X_EG_VO_TYPE_VDDC;
    rom[object + 1u] = 38u;
    rom[object + V9X_EG_VO_CONTROL_ID] = (v9x_u8)V9X_EG_VO_CONTROL_GPIO;
    rom[object + V9X_EG_VO_FORMULA] = 4u;
    put16(object + 22u, 0u); put16(object + 24u, 850u);
    put16(object + 26u, 1u); put16(object + 28u, 900u);
    put16(object + 30u, 2u); put16(object + 32u, 950u);
    put16(object + 34u, 3u); put16(object + 36u, 1000u);

    setvoltage = rom_table(V9X_ATOM_CMD_SET_VOLTAGE, eot, sizeof(eot), 0u, 4u);
    rom[setvoltage + 2u] = 1u;
    rom[setvoltage + 3u] = 2u;
}

static void test_eg_clock_policy(void)
{
    struct v9x_eg_clock_plan plan;

    build_eg_clock_rom();
    CHECK(v9x_atom_init(&atom, rom, ROM_BYTES, &fake_io) == V9X_STATUS_OK);
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.default_sclk == 10000ul && plan.default_mclk == 15000ul);
    CHECK(plan.boot_vddc == 900ul);
    CHECK(plan.levels == 9ul);
    CHECK(plan.levels_allowed == 1ul);
    CHECK(plan.perf_sclk == 65000ul && plan.perf_mclk == 80000ul);
    CHECK(plan.perf_vddc == 1000ul);
    CHECK(plan.vddc_settable == 1ul);
    CHECK(plan.sclk == 65000ul && plan.mclk == 80000ul);
    CHECK(plan.vddc == 1000ul);
    CHECK(plan.voltage_time_us == 1000ul);
    CHECK(v9x_eg_clocks_set_vddc_param(1000ul) == 0x03e80001ul);

    /* 1000 mV not in the voltage table: the boot-VDDC rule, which here
     * leaves the boot clocks. */
    put16(VO_AT + 4u + 36u, 1025u);
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.vddc_settable == 0ul);
    CHECK(plan.sclk == 10000ul && plan.mclk == 15000ul);
    CHECK(plan.vddc == 900ul);

    /* The same with an extra 300/150 level at 900 mV in the performance
     * state: the boot-VDDC rule raises the engine to it. */
    clock_entry(PP_AT + 0x30u + 32u, 30000ul, 15000ul, 900u);
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.sclk == 30000ul && plan.mclk == 15000ul);
    CHECK(plan.vddc == 900ul);
    clock_entry(PP_AT + 0x30u + 32u, 40000ul, 80000ul, 1000u);
    put16(VO_AT + 4u + 36u, 1000u);

    /* VDDC on an I2C regulator: not set; the boot-VDDC rule. */
    rom[VO_AT + 4u + V9X_EG_VO_CONTROL_ID] = 0x01u;
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.vddc_settable == 0ul && plan.sclk == 10000ul);
    rom[VO_AT + 4u + V9X_EG_VO_CONTROL_ID] = (v9x_u8)V9X_EG_VO_CONTROL_GPIO;

    /* A SetVoltage of another revision: not set. */
    rom[(v9x_u32)v9x_atom_u16(&atom, ROM_COMMANDS + 4u +
                              V9X_ATOM_CMD_SET_VOLTAGE * 2u) + 3u] = 1u;
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.vddc_settable == 0ul && plan.sclk == 10000ul);
    rom[(v9x_u32)v9x_atom_u16(&atom, ROM_COMMANDS + 4u +
                              V9X_ATOM_CMD_SET_VOLTAGE * 2u) + 3u] = 2u;

    /* A card booted at its performance clocks (the HD 5450's 700/800):
     * nothing to raise, no voltage change. */
    put32(FW_AT + V9X_EG_FW_DEFAULT_SCLK, 70000ul);
    put32(FW_AT + V9X_EG_FW_DEFAULT_MCLK, 80000ul);
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.sclk == 70000ul && plan.mclk == 80000ul);
    CHECK(plan.vddc == 900ul && plan.vddc_settable == 0ul);
    put32(FW_AT + V9X_EG_FW_DEFAULT_SCLK, 10000ul);
    put32(FW_AT + V9X_EG_FW_DEFAULT_MCLK, 15000ul);

    /* No performance state: the boot-VDDC rule. */
    put16(PP_AT + 0x70u + 24u, 0x0003u);
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.perf_sclk == 0ul && plan.sclk == 10000ul);
    put16(PP_AT + 0x70u + 24u, 0x0005u);

    /* Another PowerPlay revision, and a state naming a non-clock entry
     * past the image, are not read. */
    rom[PP_AT + 2u] = 7u;
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_UNSUPPORTED);
    CHECK(plan.sclk == 10000ul && plan.vddc == 900ul);
    rom[PP_AT + 2u] = 5u;
    rom[PP_AT + 0x20u + 4u] = 200u;
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_UNSUPPORTED);
    CHECK(plan.sclk == 10000ul);

    CHECK(v9x_eg_clocks_plan(0, &plan) == V9X_STATUS_INVALID_ARGUMENT);
}

/* Issue 36's own VBIOS (V9X_TURKS_ROM, AMD's, never in the tree): the
 * policy's targets, and SetVoltage 1000 mV driving both VDDC GPIO bits
 * (15 and 19): 670h the pins' enable, 678h their value, as the host trace
 * of 2026-12-04 showed for 850, 900, 950 and 1000 mV (codes 0 to 3). */
static void test_real_turks(void)
{
    const char *rom_path = getenv("V9X_TURKS_ROM");
    struct v9x_eg_clock_plan plan;
    v9x_u32 params[16];
    FILE *file;

    if (rom_path == 0) {
        printf("SKIP atombios: V9X_TURKS_ROM not set\n");
        return;
    }
    file = fopen(rom_path, "rb");
    if (file == 0) {
        CHECK(!"V9X_TURKS_ROM unreadable");
        return;
    }
    real_rom_bytes = (v9x_u32)fread(real_rom, 1u, sizeof(real_rom), file);
    fclose(file);
    fake_reset();
    CHECK(v9x_atom_init(&atom, real_rom, real_rom_bytes, &fake_io) ==
          V9X_STATUS_OK);
    CHECK(v9x_eg_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.default_sclk == 10000ul && plan.default_mclk == 15000ul);
    CHECK(plan.boot_vddc == 900ul);
    CHECK(plan.sclk == 65000ul && plan.mclk == 80000ul);
    CHECK(plan.vddc == 1000ul && plan.vddc_settable == 1ul);
    CHECK(plan.voltage_time_us == 1000ul);

    memset(params, 0, sizeof(params));
    params[0] = v9x_eg_clocks_set_vddc_param(plan.vddc);
    CHECK(v9x_atom_execute(&atom, V9X_ATOM_CMD_SET_VOLTAGE, params, 16ul) ==
          V9X_STATUS_OK);
    CHECK(fake_reg[0x670u / 4u] == 0x00088000ul);
    CHECK(fake_reg[0x678u / 4u] == 0x00088000ul);

    /* 900 mV, the boot voltage, is code 1: 670h enables both pins, 678h
     * drives bit 15 alone. */
    fake_reset();
    params[0] = v9x_eg_clocks_set_vddc_param(900ul);
    CHECK(v9x_atom_execute(&atom, V9X_ATOM_CMD_SET_VOLTAGE, params, 16ul) ==
          V9X_STATUS_OK);
    CHECK(fake_reg[0x670u / 4u] == 0x00088000ul);
    CHECK(fake_reg[0x678u / 4u] == 0x00008000ul);

    /* SetMemoryClock above 400 MHz ends at once, writing nothing, while
     * its gate register reads 0 (what the HD 7570 did), and runs when it
     * does not. */
    fake_reset();
    params[0] = plan.mclk;
    CHECK(v9x_atom_execute(&atom, V9X_ATOM_CMD_SET_MEMORY_CLOCK, params,
                           16ul) == V9X_STATUS_OK);
    CHECK(fake_writes == 0ul);
    fake_reset();
    fake_reg[V9X_EG_MC_SEQ_CLOCK_GATE / 4u] = 1ul;
    memset(params, 0, sizeof(params));
    params[0] = plan.mclk;
    atom.step_limit = 2000ul;
    (void)v9x_atom_execute(&atom, V9X_ATOM_CMD_SET_MEMORY_CLOCK, params,
                           16ul);
    CHECK(fake_writes > 0ul);
}

/* --- the Turks memory sequencer load ----------------------------------- */

#define SEQ_CNTL_LOG 8u

static v9x_u32 seq_cntl_log[SEQ_CNTL_LOG];
static v9x_u32 seq_cntl_count;
static v9x_u32 seq_pgm_count;
static v9x_u32 seq_pgm_mismatch;
static v9x_u32 seq_debug_count;
static v9x_u32 seq_debug_first[2];
static int seq_trains;

static void seq_write(void *context, v9x_u32 offset, v9x_u32 value)
{
    if (offset == V9X_EG_MC_SEQ_SUP_CNTL) {
        if (seq_cntl_count < SEQ_CNTL_LOG) {
            seq_cntl_log[seq_cntl_count] = value;
        }
        ++seq_cntl_count;
        if (value == V9X_EG_MC_SEQ_RUN && seq_trains) {
            fake_reg[V9X_EG_MC_IO_PAD_CNTL_D0 / 4u] |= V9X_EG_MC_TRAIN_DONE;
        }
    } else if (offset == V9X_EG_MC_SEQ_SUP_PGM) {
        if (seq_pgm_count >= V9X_EG_TURKS_MC_UCODE_DWORDS ||
            value != v9x_eg_turks_mc_microcode[seq_pgm_count]) {
            ++seq_pgm_mismatch;
        }
        ++seq_pgm_count;
    } else if (offset == V9X_EG_MC_SEQ_IO_DEBUG_INDEX ||
               offset == V9X_EG_MC_SEQ_IO_DEBUG_DATA) {
        if (seq_debug_count < 2u) {
            seq_debug_first[seq_debug_count] = value;
        }
        ++seq_debug_count;
    }
    fake_write(context, offset, value);
}

static const struct v9x_atom_io seq_io = {
    0, fake_read, seq_write, fake_delay
};

static void seq_reset(v9x_u32 misc0, v9x_u32 sup_cntl, int trains)
{
    fake_reset();
    fake_reg[V9X_EG_MC_SEQ_MISC0 / 4u] = misc0;
    fake_reg[V9X_EG_MC_SEQ_SUP_CNTL / 4u] = sup_cntl;
    memset(seq_cntl_log, 0, sizeof(seq_cntl_log));
    seq_cntl_count = 0ul;
    seq_pgm_count = 0ul;
    seq_pgm_mismatch = 0ul;
    seq_debug_count = 0ul;
    seq_trains = trains;
}

static void test_mc_seq(void)
{
    /* MC_SEQ_MISC0[31:28] = 5 is GDDR5; other types are left alone. */
    CHECK(v9x_eg_mc_seq_needs_load(0x50000000ul, 0ul));
    CHECK(!v9x_eg_mc_seq_needs_load(0x50000000ul, 1ul));
    CHECK(!v9x_eg_mc_seq_needs_load(0x20000000ul, 0ul));

    seq_reset(0x20000000ul, 0ul, 1);
    CHECK(v9x_eg_mc_seq_start(&seq_io) == V9X_EG_MC_SEQ_NOT_GDDR5);
    CHECK(fake_writes == 0ul);

    seq_reset(0x50000000ul, 1ul, 1);
    CHECK(v9x_eg_mc_seq_start(&seq_io) == V9X_EG_MC_SEQ_ALREADY_RUNNING);
    CHECK(fake_writes == 0ul);

    /* ni_mc_load_microcode's order: reset, writable, 29 index/data pairs,
     * every microcode dword in order, then reset, active, run. */
    seq_reset(0x5000002aul, 0ul, 1);
    CHECK(v9x_eg_mc_seq_start(&seq_io) == V9X_EG_MC_SEQ_LOADED);
    CHECK(seq_cntl_count == 5ul);
    CHECK(seq_cntl_log[0] == 0x8ul && seq_cntl_log[1] == 0x10ul);
    CHECK(seq_cntl_log[2] == 0x8ul && seq_cntl_log[3] == 0x4ul &&
          seq_cntl_log[4] == 0x1ul);
    CHECK(seq_debug_count == 2ul * V9X_EG_TURKS_IO_MC_REGS);
    CHECK(seq_debug_first[0] == 0x77ul && seq_debug_first[1] == 0xff010100ul);
    CHECK(seq_pgm_count == V9X_EG_TURKS_MC_UCODE_DWORDS);
    CHECK(seq_pgm_mismatch == 0ul);
    CHECK(fake_delay_us == 0ul);

    /* Training that never finishes is reported after Linux's 100 ms. */
    seq_reset(0x50000000ul, 0ul, 0);
    CHECK(v9x_eg_mc_seq_start(&seq_io) == V9X_EG_MC_SEQ_TRAIN_TIMEOUT);
    CHECK(fake_delay_us == V9X_EG_MC_TRAIN_TIMEOUT_US);
}

/* --- W9QI0DAD's own VBIOS, when it is at hand ------------------------------ */

static int load_real(void)
{
    const char *rom_path = getenv("V9X_OLAND_ROM");
    const char *ini_path = getenv("V9X_OLAND_INI");
    FILE *file;
    char line[128];
    unsigned long offset;
    unsigned long value;

    if (rom_path == 0 || ini_path == 0) {
        return 0;
    }
    file = fopen(rom_path, "rb");
    if (file == 0) {
        return 0;
    }
    real_rom_bytes = (v9x_u32)fread(real_rom, 1u, sizeof(real_rom), file);
    fclose(file);
    file = fopen(ini_path, "r");
    if (file == 0) {
        return 0;
    }
    fake_reset();
    while (fgets(line, (int)sizeof(line), file) != 0) {
        if (sscanf(line, "R%5lx=%8lx", &offset, &value) == 2 &&
            offset / 4ul < FAKE_REGS) {
            fake_reg[offset / 4ul] = (v9x_u32)value;
        }
    }
    fclose(file);
    return 1;
}

/* GetEngineClock against the snapshot; SetEngineClock 400 MHz's FB_DIV;
 * SetMemoryClock 1000 MHz's MPLL; and the policy's targets. The snapshot
 * V9XSIMM-3.INI was taken with the engine already at 500 MHz. */
static void test_real_vbios(void)
{
    struct v9x_si_clock_plan plan;
    v9x_u32 params[16];
    v9x_status status;

    if (!load_real()) {
        printf("SKIP atombios: V9X_OLAND_ROM / V9X_OLAND_INI not set\n");
        return;
    }
    fake_pll_model = 1;
    CHECK(v9x_atom_init(&atom, real_rom, real_rom_bytes, &fake_io) ==
          V9X_STATUS_OK);

    memset(params, 0, sizeof(params));
    CHECK(v9x_atom_execute(&atom, V9X_ATOM_CMD_GET_ENGINE_CLOCK, params,
                           16ul) == V9X_STATUS_OK);
    /* The VBIOS's own rounding: 29,999 at 300 MHz on the card. */
    CHECK(params[0] >= 49990ul && params[0] <= 50000ul);

    memset(params, 0, sizeof(params));
    params[0] = 40000ul;
    status = v9x_atom_execute(&atom, V9X_ATOM_CMD_SET_ENGINE_CLOCK, params,
                              16ul);
    CHECK(status == V9X_STATUS_OK);
    CHECK(fake_reg[0x608u / 4u] == 0x100ed090ul);
    CHECK(fake_reg[0x600u / 4u] == 0x80400000ul);
    CHECK(fake_reg[0x27b0u / 4u] == 0x17171717ul);

    memset(params, 0, sizeof(params));
    params[0] = 100000ul;
    status = v9x_atom_execute(&atom, V9X_ATOM_CMD_SET_MEMORY_CLOCK, params,
                              16ul);
    CHECK(status == V9X_STATUS_OK);
    CHECK(fake_reg[0x2bb8u / 4u] == 0x004a0961ul);
    CHECK(fake_reg[0x2bc0u / 4u] == 0ul);
    CHECK(fake_reg[0x5490u / 4u] == 3ul);
    CHECK(fake_reg[0x20acu / 4u] == 0ul);
    CHECK(fake_reg[0x28a0u / 4u] == 0x336739ceul);
    CHECK(fake_reg[0x2aacu / 4u] == 0x00001124ul);

    memset(params, 0, sizeof(params));
    CHECK(v9x_atom_execute(&atom, V9X_ATOM_CMD_GET_MEMORY_CLOCK, params,
                           16ul) == V9X_STATUS_OK);
    printf("atombios: real VBIOS GetMemoryClock after 1000 MHz: %lu\n",
           (unsigned long)params[0]);

    CHECK(v9x_si_clocks_plan(&atom, V9X_SI_CLOCKS_BOOT_VOLTAGE, &plan) ==
          V9X_STATUS_OK);
    CHECK(plan.default_sclk == 30000ul && plan.default_mclk == 29900ul);
    CHECK(plan.boot_vddc == 900ul);
    CHECK(plan.sclk == 40000ul);
    CHECK(plan.mclk == 100000ul);
}

/* M-D7TFW4's own VBIOS (V9X_TRINITY_ROM) against its V9XEGMM /smu
 * snapshot (V9X_TRINITY_INI, 600h = 46h, 604h ready): GetEngineClock reads
 * 200 MHz, the policy names 304 MHz, and SetEngineClock 304 MHz writes
 * divider ID 32h to 600h, as the probe's replay did on the card. */
static void test_real_trinity(void)
{
    const char *rom_path = getenv("V9X_TRINITY_ROM");
    const char *ini_path = getenv("V9X_TRINITY_INI");
    struct v9x_tn_clock_plan plan;
    v9x_u32 params[16];
    FILE *file;
    char line[128];
    unsigned long offset;
    unsigned long value;

    if (rom_path == 0 || ini_path == 0) {
        printf("SKIP atombios: V9X_TRINITY_ROM / V9X_TRINITY_INI not set\n");
        return;
    }
    file = fopen(rom_path, "rb");
    if (file == 0) {
        CHECK(!"V9X_TRINITY_ROM unreadable");
        return;
    }
    real_rom_bytes = (v9x_u32)fread(real_rom, 1u, sizeof(real_rom), file);
    fclose(file);
    file = fopen(ini_path, "r");
    if (file == 0) {
        CHECK(!"V9X_TRINITY_INI unreadable");
        return;
    }
    fake_reset();
    while (fgets(line, (int)sizeof(line), file) != 0) {
        if (sscanf(line, "R%5lx=%8lx", &offset, &value) == 2 &&
            offset / 4ul < FAKE_REGS) {
            fake_reg[offset / 4ul] = (v9x_u32)value;
        }
    }
    fclose(file);
    CHECK(fake_reg[0x600u / 4u] == 0x46ul);

    CHECK(v9x_atom_init(&atom, real_rom, real_rom_bytes, &fake_io) ==
          V9X_STATUS_OK);
    memset(params, 0, sizeof(params));
    CHECK(v9x_atom_execute(&atom, V9X_ATOM_CMD_GET_ENGINE_CLOCK, params,
                           16ul) == V9X_STATUS_OK);
    CHECK(params[0] == 20000ul);

    CHECK(v9x_tn_clocks_plan(&atom, &plan) == V9X_STATUS_OK);
    CHECK(plan.default_sclk == 20000ul);
    CHECK(plan.boot_vddc_index == 0ul);
    CHECK(plan.sclk == 30400ul);

    memset(params, 0, sizeof(params));
    params[0] = plan.sclk;
    CHECK(v9x_atom_execute(&atom, V9X_ATOM_CMD_SET_ENGINE_CLOCK, params,
                           16ul) == V9X_STATUS_OK);
    CHECK(fake_reg[0x600u / 4u] == 0x32ul);
}

unsigned int v9x_run_atombios_tests(void)
{
    failures = 0u;
    test_header();
    test_move();
    test_params_and_calls();
    test_poll_and_limit();
    test_switch_mask_shift();
    test_refusals();
    test_iio();
    test_clock_policy();
    test_real_vbios();
    test_tn_clock_policy();
    test_real_trinity();
    test_eg_clock_policy();
    test_real_turks();
    test_mc_seq();
    return failures;
}
