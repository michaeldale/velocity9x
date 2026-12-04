/*
 * Northern Islands (Turks): starting the memory controller's sequencer
 * microcode, as Linux's ni.c ni_mc_load_microcode does, so the VBIOS's
 * SetMemoryClock will raise a GDDR5 memory clock
 * (docs\decisions\2026-12-04-turks-clocks-from-the-vbios.md).
 *
 * Issue 36's HD 7570 ran SetVoltage and SetEngineClock to 650 MHz, but
 * its SetMemoryClock ended at once: for a target above 400 MHz the table
 * compares register A89h (byte 2A24h, in the sequencer's block) with 0 and
 * ends if it is zero, and no table in the VBIOS writes it. Linux loads
 * radeon/TURKS_mc.bin whenever the memory is GDDR5 and the sequencer is
 * not running; nothing on Windows 98 does.
 *
 * The sequence runs through velocity9x\atombios.h's register callbacks,
 * so a host test drives it against a register file; eg_clock_apply.c
 * runs it against BAR2.
 */
#ifndef VELOCITY9X_EG_MC_SEQ_H
#define VELOCITY9X_EG_MC_SEQ_H

#include "velocity9x/atombios.h"

/* Registers (byte offsets, Linux nid.h). */
#define V9X_EG_MC_SEQ_SUP_CNTL        0x000028c8ul
#define V9X_EG_MC_SEQ_SUP_PGM         0x000028ccul
#define V9X_EG_MC_IO_PAD_CNTL_D0      0x000029d0ul
#define V9X_EG_MC_SEQ_MISC0           0x00002a00ul
#define V9X_EG_MC_SEQ_IO_DEBUG_INDEX  0x00002a44ul
#define V9X_EG_MC_SEQ_IO_DEBUG_DATA   0x00002a48ul

/* The register SetMemoryClock tests before raising a clock above 400 MHz
 * (A89h in the VBIOS's dword units). Unnamed in Linux; read only, for the
 * record. */
#define V9X_EG_MC_SEQ_CLOCK_GATE      0x00002a24ul

/* MC_SEQ_SUP_CNTL: bit 0 is RUN. ni_mc_load_microcode's writes: 8 resets
 * the engine, 10h makes the program memory writable, then 8, 4 and 1 put
 * it back into the active state. */
#define V9X_EG_MC_SEQ_RUN             0x00000001ul
#define V9X_EG_MC_SEQ_CNTL_RESET      0x00000008ul
#define V9X_EG_MC_SEQ_CNTL_WRITABLE   0x00000010ul
#define V9X_EG_MC_SEQ_CNTL_ACTIVE     0x00000004ul

/* MC_SEQ_MISC0[31:28] is 5 for GDDR5. */
#define V9X_EG_MC_SEQ_MISC0_TYPE_SHIFT 28
#define V9X_EG_MC_SEQ_MISC0_TYPE_MASK 0x0000000ful
#define V9X_EG_MC_SEQ_MISC0_GDDR5     5ul

/* MC_IO_PAD_CNTL_D0 bit 8 (MEM_FALL_OUT_CMD): training finished. Linux
 * polls it for rdev->usec_timeout, 100 ms, one microsecond apart. */
#define V9X_EG_MC_TRAIN_DONE          0x00000100ul
#define V9X_EG_MC_TRAIN_TIMEOUT_US    100000ul

/* BTC_MC_UCODE_SIZE and BTC_IO_MC_REGS_SIZE in ni.c. */
#define V9X_EG_TURKS_MC_UCODE_DWORDS  6024ul
#define V9X_EG_TURKS_IO_MC_REGS       29ul

/* Outcomes of v9x_eg_mc_seq_start. */
#define V9X_EG_MC_SEQ_NOT_GDDR5       0
#define V9X_EG_MC_SEQ_ALREADY_RUNNING 1
#define V9X_EG_MC_SEQ_LOADED          2
#define V9X_EG_MC_SEQ_TRAIN_TIMEOUT   3

extern const v9x_u32 v9x_eg_turks_mc_microcode[V9X_EG_TURKS_MC_UCODE_DWORDS];

/* Whether ni_mc_load_microcode would load: GDDR5, sequencer not running. */
int v9x_eg_mc_seq_needs_load(v9x_u32 misc0, v9x_u32 sup_cntl);

/* ni_mc_load_microcode for Turks: if v9x_eg_mc_seq_needs_load, reset the
 * engine, write ni.c's turks_io_mc_regs pairs through MC_SEQ_IO_DEBUG,
 * the microcode through MC_SEQ_SUP_PGM, start it, and wait for training.
 * Returns one of the V9X_EG_MC_SEQ_ outcomes. */
int v9x_eg_mc_seq_start(const struct v9x_atom_io *io);

#endif
