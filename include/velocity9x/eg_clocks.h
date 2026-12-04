/*
 * Discrete Evergreen and Northern Islands (Cedar, Redwood, Juniper, Caicos,
 * Turks): the engine and memory clocks, and the VDDC they need, chosen from
 * the card's own VBIOS (docs\decisions\2026-12-04-turks-clocks-from-the-
 * vbios.md).
 *
 * Pure: it reads an AtomBIOS image through velocity9x\atombios.h's
 * accessors and decides; eg_clock_apply.c runs the VBIOS's SetVoltage,
 * SetEngineClock and SetMemoryClock to apply it. Clocks are in the VBIOS's
 * 10 kHz units, voltages in mV.
 *
 * The target is the PowerPlay performance state's top level, as Linux's
 * radeon_pm "high" profile picks it: issue 36's HD 7570 boots at 100 MHz
 * engine, 150 MHz memory and 900 mV, and its performance state's levels
 * are 100/150 at 900 mV, 400/800 and 650/800 at 1000 mV. A target VDDC
 * above the boot VDDC is set only when the card's VDDC is GPIO-switched and
 * VoltageObjectInfo lists that exact voltage, the case SetVoltage's own
 * lookup handles (Turks lists 850, 900, 950 and 1000 mV on two GPIO bits).
 * Otherwise the target falls back to the Oland's rule (si_clocks.h): the
 * highest clocks of any level at or below the boot VDDC. Nothing is ever
 * set below the boot clocks or the boot VDDC.
 */
#ifndef VELOCITY9X_EG_CLOCKS_H
#define VELOCITY9X_EG_CLOCKS_H

#include "velocity9x/atombios.h"

/* FirmwareInfo v2.x: default engine and memory clocks at 8 and 12, the
 * boot VDDC at 46 (atombios.h ATOM_FIRMWARE_INFO_V2_2). */
#define V9X_EG_FW_DEFAULT_SCLK  8ul
#define V9X_EG_FW_DEFAULT_MCLK  12ul
#define V9X_EG_FW_BOOT_VDDC     46ul
#define V9X_EG_FW_MIN_BYTES     48ul

/* PowerPlay (pptable.h ATOM_PPLIB_POWERPLAYTABLE): the state count, state
 * entry, clock-info and non-clock sizes at 5 to 8, the state, clock-info
 * and non-clock array offsets at 9, 11 and 13, the voltage response time
 * (us) at 17. Revisions up to 5 use fixed-size ATOM_PPLIB_STATE entries
 * (a non-clock index, then a clock-info index a level); 6 uses
 * ATOM_PPLIB_STATE_V2 and sized arrays, as si_clocks.h reads it. */
#define V9X_EG_PP_NUM_STATES      5ul
#define V9X_EG_PP_STATE_SIZE      6ul
#define V9X_EG_PP_CLOCK_SIZE      7ul
#define V9X_EG_PP_NONCLOCK_SIZE   8ul
#define V9X_EG_PP_STATE_ARRAY     9ul
#define V9X_EG_PP_CLOCK_ARRAY     11ul
#define V9X_EG_PP_NONCLOCK_ARRAY  13ul
#define V9X_EG_PP_VOLTAGE_TIME    17ul
#define V9X_EG_PP_HEADER_BYTES    19ul
#define V9X_EG_PP_REV_FIXED_MAX   5ul
#define V9X_EG_PP_REV_V2          6ul

/* ATOM_PPLIB_EVERGREEN_CLOCK_INFO: the engine clock's low word and high
 * byte at 0, the memory clock's at 3, VDDC at 6. */
#define V9X_EG_PP_CLOCK_MIN       8ul

/* ATOM_PPLIB_NONCLOCK_INFO: usClassification at 0. The UI class in its low
 * three bits, 5 the performance state; the flags below mark states for
 * video decode, thermal limits and overdrive templates, not the 3D one. */
#define V9X_EG_PP_NONCLOCK_MIN    2ul
#define V9X_EG_PP_CLASS_UI_MASK   0x0007ul
#define V9X_EG_PP_CLASS_UI_PERF   0x0005ul
#define V9X_EG_PP_CLASS_EXCLUDE   0xe610ul

/* A VDDC of 0, or FF01h and up (a leakage id), is not a voltage. */
#define V9X_EG_VDDC_LEAKAGE_MIN   0xff01ul

/* VoltageObjectInfo v1.2 (ATOM_VOLTAGE_OBJECT_INFO): after the 4-byte
 * header, objects of a type byte and a size byte; VDDC is type 1. Its
 * ATOM_VOLTAGE_CONTROL starts at 2 with the control id (80h, GPIO), and
 * ATOM_VOLTAGE_FORMULA_V2 at 18: an entry count, three reserved bytes,
 * then entries of a code word and a voltage word. */
#define V9X_EG_VO_HEADER          4ul
#define V9X_EG_VO_REV             2ul
#define V9X_EG_VO_TYPE_VDDC       1ul
#define V9X_EG_VO_CONTROL_ID      2ul
#define V9X_EG_VO_CONTROL_GPIO    0x80ul
#define V9X_EG_VO_FORMULA         18ul
#define V9X_EG_VO_ENTRIES         22ul
#define V9X_EG_VO_ENTRY_BYTES     4ul
#define V9X_EG_VO_VALUE           2ul

/* SetVoltage v1.2 (SET_VOLTAGE_PARAMETERS_V2): the type byte (1, VDDC),
 * the mode byte (0, set) and the level in mV, packed in one dword. */
#define V9X_EG_SET_VOLTAGE_CREV   2ul
#define V9X_EG_SET_VOLTAGE_VDDC   1ul
#define V9X_EG_SET_VOLTAGE_SHIFT  16ul

struct v9x_eg_clock_plan {
    v9x_u32 default_sclk;
    v9x_u32 default_mclk;
    v9x_u32 boot_vddc;
    /* The performance state's top level; 0 when there is none. */
    v9x_u32 perf_sclk;
    v9x_u32 perf_mclk;
    v9x_u32 perf_vddc;
    /* Whether SetVoltage can take perf_vddc (GPIO VDDC listing it, and a
     * v1.2 SetVoltage). */
    v9x_u32 vddc_settable;
    /* Levels read, and those at or below the boot VDDC. */
    v9x_u32 levels;
    v9x_u32 levels_allowed;
    /* The targets: vddc above boot_vddc means SetVoltage first. */
    v9x_u32 sclk;
    v9x_u32 mclk;
    v9x_u32 vddc;
    /* PowerPlay's voltage response time, us. */
    v9x_u32 voltage_time_us;
};

/*
 * The targets. OK with sclk, mclk and vddc at least the boot values;
 * UNSUPPORTED (and the defaults where they were read) when a table is
 * missing, of another revision, or out of the image.
 */
v9x_status v9x_eg_clocks_plan(const struct v9x_atom *atom,
                              struct v9x_eg_clock_plan *plan);

/* SetVoltage's parameter dword for a VDDC in mV. */
v9x_u32 v9x_eg_clocks_set_vddc_param(v9x_u32 vddc);

#endif
