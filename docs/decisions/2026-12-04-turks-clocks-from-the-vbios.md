# Turks (issue 36's HD 7570): its BIOS leaves it at 100/150 MHz and 900 mV; the driver now sets the PowerPlay performance level, 650/800 at 1000 mV

Date: 2026-12-04. Status: **measured on the reporter's HD 7570: 650 MHz
engine and 800 MHz memory at 1000 mV with the second test build
(8d741ce3); see the last section.** No Turks or Caicos card is in reach
here (the HD 7470 left M-D7TFW4).

## Why

[GitHub issue 36](https://github.com/michaeldale/velocity9x/issues/36),
HD 7570 (Turks `1002:675D`, GDDR5, VBIOS `113-C3340200-105`): 3DMark 99
4153 and 3DMark 2000 2313, against 8174 in 3DMark 2000 on the same owner's
HD 5450. `V9XCLK.TXT` from `eg_clock_read.c` (read-only, 2026-12-03):
`Sclk10kHz=9999`, `Mclk10kHz=15000`, `DefaultSclk10kHz=10000`,
`DefaultMclk10kHz=15000`. The card runs at its VBIOS's boot clocks,
100 MHz engine and 150 MHz memory. The HD 5450 boots at its full 700/800
([record](2026-12-03-hd5450-clocks-at-vbios-default.md)), which is why
no Evergreen clock had looked low before.

## The reporter's VBIOS

`V9XTRACE -vbios` from the reporter (64 KiB, AMD's, kept out of the
tree), decoded on the host:

- FirmwareInfo 2.2: default engine 100.00 MHz, memory 150.00 MHz, boot
  VDDC 900 mV.
- PowerPlay 5.1, fixed-size states (4 bytes: a non-clock index and three
  clock indices), 16-byte Evergreen clock entries, 24-byte non-clock
  entries, voltage response time 1000 us:

| Clock entry | Engine | Memory | VDDC |
|---|---:|---:|---:|
| 0 | 650 MHz | 800 MHz | 1000 mV |
| 1 | 100 MHz | 150 MHz | 900 mV |
| 2 | 400 MHz | 800 MHz | 1000 mV |

| State | Classification | Levels |
|---|---|---|
| 0 | 0008h, boot | 0, 0, 0 |
| 1 | 0005h, UI performance | 1, 2, 0 |
| 2 | 0400h, UVD | 0, 0, 0 |

- VoltageObjectInfo 1.2: one VDDC object, control id 80h (GPIO), GPIO
  pin LUT index 19Eh, bit shifts 15 and 19; voltage table 850, 900, 950
  and 1000 mV as codes 0 to 3.
- SetVoltage 1.2 (`SET_VOLTAGE_PARAMETERS_V2`).

Every level above the boot one needs 1000 mV. The Oland's rule (the most
the card allows at its boot VDDC, [record](2026-11-18-oland-clocks-left-by-the-bios.md))
would raise nothing here.

## What the tables do, traced on the host

The interpreter (`src/common/atombios.c`) ran the reporter's tables
against a fake register file that starts at zero, with every read and
write logged (scratchpad harness, not in the tree):

- **SetVoltage** reads and writes two registers only: 670h, set to
  `00088000` (both GPIO bits) for every voltage, and 678h, the code on
  those bits: 850 mV 0, 900 mV bit 15, 950 mV bit 19, 1000 mV both. So
  670h is the pins' output enable and 678h their value; the code matches
  VoltageObjectInfo's table.
- **SetEngineClock** (650 MHz) runs the SPLL sequence Linux's
  `evergreen` code uses (CG_SPLL_FUNC_CNTL 600h-608h, handshakes on 60Ch).
  Against zeroed registers its dividers are meaningless; it was run to see
  that the interpreter accepts every opcode, which it does up to the
  handshake the fake does not answer.
- **SetMemoryClock** (800 MHz) calls **DynamicMemorySettings**, which
  switches to `SET_ATI_PORT 2` and programs the memory sequencer through
  the VBIOS's **indirect I/O** programs (index register A91h, data A92h,
  dword addresses). The interpreter refused indirect I/O, so before this
  change SetMemoryClock would have stopped part way, with the memory
  controller half programmed.

The IndirectIOAccess table defines ports 2, 3 and 4 as read programs and
130, 131 and 132 as their write programs: a port's write program is
`port | 80h`. With indirect I/O added, DynamicMemorySettings runs on and
writes the sequencer's timing registers (28A0h-28B0h, as the Oland's
SetMemoryClock writes them directly) until a lock poll the fake does not
answer.

## Changes

- **`src/common/atombios.c`**: indirect I/O, as Linux's `atom.c` runs it.
  `v9x_atom_init` indexes the IndirectIOAccess programs
  (`atom_index_iio`); a register operand under a non-zero ATI port runs
  that port's read program, or its write program at `port | 80h`
  (`atom_iio_execute`: NOP, READ, WRITE, CLEAR, SET, MOVE_INDEX,
  MOVE_ATTR, MOVE_DATA, END). READ and WRITE address the register file at
  dword address x 4, which is where Linux's I/O-BAR or MM_INDEX path
  lands. A port with no program, PCI and SYSIO ports, and unknown IIO
  operations still stop the table.
- **`src/chipsets/ati/evergreen/eg_clocks.c`** (pure, host-tested): the
  target is the first UI-performance state's top level (not UVD, thermal,
  HD/SD or overdrive-template states), as radeon_pm's "high" profile
  picks it. When its VDDC is above the boot VDDC, it is used only if the
  card's VDDC object is GPIO-controlled, lists that exact voltage, and
  SetVoltage is v1.2; otherwise the Oland's boot-VDDC rule. Nothing is
  set below the boot clocks or VDDC. PowerPlay revisions 1 to 5 (fixed
  states) and 6 (`STATE_V2`) are read.
- **`src/display32/engines/eg_clock_apply.c`** (was `eg_clock_read.c`): at
  Evergreen engine validation of a non-Trinity row, before the DMA engine
  is reset: GetEngineClock and GetMemoryClock; if either is below its
  target and the CP is not running, SetVoltage (when the target VDDC is
  above boot), PowerPlay's voltage time waited (capped at 10 ms), then
  SetEngineClock, then SetMemoryClock, as radeon_pm orders a raise. A
  table that stops part way leaves the engine unclaimed. The outcome goes
  to `C:\V9XDIAG\V9XCLK.TXT` (`[EvergreenClocks]`).
- **`eg_cp.c`**: `v9x_eg_cp_running()`, HAL-internal, as
  `v9x_vi_cp_running()` is for the Oland.

## Host tests

`tests/host/test_atombios.c`:
- `test_iio`: a synthetic IndirectIOAccess table in Turks's shape (port
  2, write port 82h); an indirect write, an indirect read into a
  parameter, then a direct write after `SET_ATI_PORT 0`.
- `test_eg_clock_policy`: Turks's tables in miniature, and the fallbacks:
  1000 mV not in the voltage table, an extra boot-VDDC level, an I2C
  regulator, another SetVoltage revision, a card booted at its
  performance clocks (the HD 5450's case), no performance state, another
  PowerPlay revision, a non-clock index past the image.
- `test_real_turks`, with `V9X_TURKS_ROM` naming the reporter's image:
  the plan is 650/800 MHz at 1000 mV from 100/150 at 900, voltage time
  1000 us; SetVoltage 1000 mV writes `00088000` to 670h and 678h, 900 mV
  `00008000` to 678h.

## Not known

- Whether SetEngineClock and SetMemoryClock complete on the card: their
  handshakes and lock polls were not modelled, and a memory reclock under
  a live scanout was measured only on the Oland's DDR3, not on GDDR5.
- Whether the HD 5450's, or any other Evergreen card's, VBIOS has a
  performance level above its boot clocks; if it has, this now raises
  it. Only the Cedar's boot clocks have been read on hardware.
- What happens to the Oland and Trinity tables now that indirect I/O
  runs: neither used it in the runs measured (they would have failed).

## On the card: engine raised, memory not (issue 36, 2026-12-03)

The reporter ran test build 514e3fbf on the HD 7570 (1002:675D):
"No issues encountered", 3DMark 99 **12476** (was 4153), 3DMark 2000
**4384** (was 2313).
[V9XCLK.TXT](../probe/2026-12-04-turks-clocks-issue36/V9XCLK.TXT),
from a later engine start (Result=cp-running, so it skipped), keeps the
first start's record:

- `LastSet=set-not-read-back`; SetVoltage, SetEngineClock and
  SetMemoryClock all returned 0 (no fault, no bad offset).
- Engine: 64996 (10 kHz units) read back, so 650 MHz took, and held
  until the later start (`BeforeSclk10kHz=64996`).
- Memory: 15000 before and after: **150 MHz, unchanged**.

So the voltage and engine path works on the card, and accounts for the
whole gain. SetMemoryClock ran to its end without changing the memory
clock, or GetMemoryClock reads something SetMemoryClock does not
update. Which is not known. The memory path is the one that runs
DynamicMemorySettings through the new indirect I/O, which was traced
only on the host.

### Why the memory clock did not move: the table's own gate

Read offline from the reporter's VBIOS (no card): SetMemoryClock
(command table 11, ROM C450h) clamps and classifies the target, and for
a memory clock above 400 MHz it runs

    COMPARE_REG  A89h (byte 2A24h), 0
    JUMP_EQ      1ECh            ; 1ECh is END_OF_TABLE

So with A89h = 0 the table ends after eight steps, one register read
and no writes, returning success. Replaying it with that register at 0
does exactly that; with it at 1 the table runs DynamicMemorySettings
and 166 writes. The card's record (all statuses 0, memory unchanged,
no fault) is what the first case looks like.

No command table in this VBIOS writes A89h: it is read only by table 11
and table 64. Linux's headers do not name it; it sits in the memory
sequencer's block (MC_SEQ_MISC1 2A04h, MC_SEQ_MISC3 2A2Ch). Linux
(`ni.c` `ni_mc_load_microcode`) loads AMD's MC sequencer firmware
(`TURKS_mc.bin`, BTC_MC_UCODE_SIZE words through MC_SEQ_SUP_PGM 28CCh,
after the `turks_io_mc_regs` pairs through MC_SEQ_IO_DEBUG 2A44h/2A48h)
whenever the memory is GDDR5 (MC_SEQ_MISC0) and the sequencer is not
running (MC_SEQ_SUP_CNTL 28C8h bit 0), then waits for
MC_IO_PAD_CNTL_D0 29D0h bit 8. The likeliest reading: the VBIOS's POST
leaves the sequencer firmware unloaded, Windows 98 never loads it, and
A89h is a status that firmware sets. **Not measured**: MC_SEQ_SUP_CNTL,
MC_SEQ_MISC0 and A89h have not been read on the card.

So: the 650 MHz engine and 1000 mV path is measured good. Memory above
400 MHz on this card needs, at least, the sequencer running, which
means shipping and loading AMD's MC firmware as Linux does.

### Second test build: start the sequencer as Linux does

`eg_mc_seq.c` runs `ni_mc_load_microcode` step for step through the
interpreter's register callbacks: if MC_SEQ_MISC0[31:28] is 5 (GDDR5)
and MC_SEQ_SUP_CNTL bit 0 (RUN) is clear, write 8 and 10h to
SUP_CNTL, the 29 `turks_io_mc_regs` pairs through MC_SEQ_IO_DEBUG, the
6024 dwords of `TURKS_mc.bin` (linux-firmware, SHA-256
f88017d1...0156a3d, generated into `eg_mc_microcode.c` by
`scripts\gen-evergreen-mc-microcode.ps1`, licence in NOTICES.TXT) to
MC_SEQ_SUP_PGM, then 8, 4 and 1, and poll MC_IO_PAD_CNTL_D0 bit 8 for
100 ms. `eg_clock_apply.c` runs it on the Turks (1002:675D) before
SetVoltage, only when the memory clock is to be raised; a training
timeout leaves the memory clock alone. V9XCLK.TXT gains `McSeq` (the
outcome) and MC_SEQ_MISC0, SUP_CNTL, A89h and PAD_CNTL around it.

Host tests (`test_mc_seq`, and `test_real_turks` with the reporter's
ROM): the write order matches Linux's; SetMemoryClock at 800 MHz writes
nothing with A89h at 0 and runs with it non-zero.

Not known until the card runs it: whether the sequencer is in fact
stopped after POST, whether loading it sets A89h, and what retraining
under a live scanout does on this card (Linux does the same at start-up,
after `evergreen_mc_program`).

## Second test build on the card: memory at 800 MHz (2026-12-04)

The reporter ran `8d741ce3` (issue 36, 01:48 UTC): "No issues" in
effect, 3DMark 99 **17620** (12476 with the first build, 4153 before)
and 3DMark 2000 **10010** (4384, 2313); his HD 5450 in the same system
on 1.4.0 gave 15782 and 7840. His
[V9XCLK.TXT](../probe/2026-12-04-turks-clocks-issue36/V9XCLK-mc-build.TXT)
is from a later engine start (`Result=already-set`, `McSeq=not-run`),
so the first start's sequencer registers were overwritten; it keeps
`LastSet=set`, `LastSetSclk10kHz=64996`, `LastSetMclk10kHz=80000`,
`LastSetVddcMv=1000`. The memory clock reaching 80000 is only possible
past SetMemoryClock's A89h gate, so loading the sequencer microcode
opened it, as read from the VBIOS. Not recorded: the load's own register
values (the record keeps only the latest validation's). Scores recorded,
not compared beyond the reporter's own runs.
