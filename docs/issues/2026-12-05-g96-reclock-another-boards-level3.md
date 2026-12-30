# GeForce 9500 GT: the reclock set another board's level 3, and a DDR2 board stays at its POST clocks

Date: 2026-12-05. Status: **fixed in source (branch g96-clocks-vram-page),
host-tested; not run on any card.**
Found reading [GitHub issue 39](https://github.com/michaeldale/velocity9x/issues/39)'s
attachments (JuandresPUCE, Velocity9x 1.2.0).

## Seen

The reporter's 9500 GT: 10DE:0640, subsystem 0000:0000, revision A1,
VBIOS 62.94.1F.00.00, 512 MB DDR2, 128-bit. HWiNFO 8.40 read its clocks
under Windows 98 with Velocity9x 1.2.0, and GPU-Z 0.0.9 and HWiNFO
under Windows 2000 with NVIDIA 258.96, on the same machine:

| | Core | Shader | Memory |
|---|---|---|---|
| Windows 98, Velocity9x 1.2.0 (HWiNFO) | 400 | 800 | 370 |
| Windows 2000, NVIDIA 258.96 (GPU-Z, HWiNFO) | 550 | 1375 | 400 |

GPU-Z gives the same 550/400/1375 as the card's default clocks. The
board measured on 2026-11-28 (Avon1's, M-Z2T02D: VBIOS 62.94.2C.00.91,
GDDR3) has level 3 at 550/1400/500
([2026-11-28-g96-clocks-measured.md](../decisions/2026-11-28-g96-clocks-measured.md)).

## Why

`nv50_clk.c` built its script from constants: core 550, shader 1400,
Avon1's level 3. It checked that the registers held Avon1's POST state
(both PLLs on the PCIe reference, 400/800, VID 0), but not what the
card's own VBIOS asks for. The reporter's board's POST core and shader
read 400/800 by HWiNFO, the same as Avon1's. If its reference select and
VID line matched too, 1.2.0 would have run the reporter's shader at
1400, 25 MHz above its VBIOS, and HWiNFO would have read 550/1400. It
read 400/800, so one of those checks probably refused (or HWiNFO read
before the HAL's bring-up). Which check refused is not known:
`V9XN5CLK.INI` from that machine would show it.

The memory clock is never touched. On Avon1's board POST already left
memory at level 3. On this one POST leaves 370 MHz, against 400 under
NVIDIA's driver.

## Fixed (in source)

- The HAL reads the card's own perf table before reclocking. It reads
  the ROM chip through BAR0 + 300000h, as `V9XN5MM /prom` did, and only
  when PBUS 1850h bit 0 is clear: that bit read 0 on Avon1's board, and
  nothing is written to open the window. The parser is nouveau's
  (`bios\bit.c` bit_entry, `bios\perf.c` nvbios_perf_table,
  nvbios_perf_entry and nvbios_perfEp for 30h/35h). Entries are spaced
  by their length plus their sub-entries (29 + 8 x 11 on Avon1's table).
- The script is built only when that level 3 (pstate 0Fh) says 550 and
  1400. Any other board, the reporter's included, keeps its clocks.
- `V9XN5CLK.INI` now records the level read (`PerfLevel3`, `PerfVersion`,
  `PerfCoreKHz`, `PerfShaderKHz`, `PerfMemoryKHz`), `RomAccess` (1850h),
  the memory clock (`MemoryKHz`), and the words behind it. Core, shader
  and memory are decoded by nouveau's nv50_clk_read rules (crystal from
  the straps, reference PLLs, two-stage PLLs), not only on the PCIe
  reference.

Host tests (`test_nv50_clk.c`): the decode against Avon1's registers
(400/800/499.5 MHz, then 550/1400 after the script), and the parser
against an image laid out as Avon1's VBIOS with the four entries' bytes
recorded in `docs/probe/g96-clocks-m-z2t02d-2026-11-28/perf-table.txt`.
The image itself is NVIDIA's and was never committed, so the parser has
not run on a real image.

## Not done

- Not run on any card: no Tesla card is in a test machine (M-Z2T02D's
  9500 GT was removed 2026-12-02). On Avon1's board the result must still
  be `Result=raised`, `PerfLevel3=found` with 550000/1400000; anything else
  means the parser or the PROM read is wrong there.
- Raising a board to its own level 3 when that differs from Avon1's
  (550/1375 here): the PLL coefficients would have to come from the
  VBIOS's PLL limits table, and a second board's run would be needed first.
- The memory clock (370 to 400 MHz on DDR2): not attempted without a probe
  on that board.

## Done when

`V9XN5CLK.INI` from Avon1's board reads `raised` with `PerfLevel3=found`, and
the reporter's reads `kept` with its own level 3 (expected 550/1375).

2026-12-15: the reporter's half holds on 1.8.0: `kept`, `found`,
550/1375/400, memory running at 399.6
([record](2026-12-17-github-39-9500gt-ut99-pistol-32bpp-windows.md)). Avon1's
board has not been run.

## 2026-12-30: the reporter's board to its own level 3, written, not run

The reporter's PC has remote help on now (M-AM8SGR, release 1.13.1). Its
`V9XN5CLK.INI`, read without running anything there, says what the one of
2026-12-17 said: `Result=kept`, 400/800/399.6, level 3 at 550/1375/400
([file](../probe/github-39-9500gt-clocks-2026-12-30/)).

**Another board's level 3 was not the only thing in the way.** `Gpio0to7` is
44474400h there, 74244440h on Avon1's. The driver took GPIO 5 for the voltage
line, which is what Avon1's DCB says. Its nibble is 2 on that board (driven,
reading low, 1.00 V) and 4 on this one (an input, reading high). By Avon1's table
that is 0.95 V, level 0's voltage. But line 4 is 7 here (driven, high) and 4
there, so this board may set its voltage on another line. Its VBIOS has not been
read; nothing here says which.

Written on branch g96-own-clock:

- The level, the voltage it asks for, the voltage table and the GPIO line behind
  each VID bit are read from the card's own VBIOS, by nouveau's rules
  (`bios/volt.c`, `bios/gpio.c`, `bios/dcb.c`, `volt/gpio.c`, `gpio/nv50.c`).
- The clocks are raised only when the voltage selected now is no lower than the
  level's. It is never moved: no board was measured doing it. Where the tables do
  not say, only Avon1's own level and line pass, as before.
- The PLLs get the nearest clock from below. 1375 is not reachable with the
  shader PLL's input limits (100 x 13.75, 50 x 27.5), so that board's shader would
  get 1350. The limits are Avon1's VBIOS's, taken as the chip's.
- `V9XN5CLK.INI` gains `Voltage=ok`, `low` or `unknown`, both voltages, the table
  versions, the VID and its line.

Host tests: 17 checks failed before the code; Avon1's 19 script words are
unchanged. The voltage table's and the DCB's layout in the test image are
nouveau's, their place and header length the test's own.

**Not run on any card.** On this board it may well keep the clocks with
`Voltage=low`. Then the card needs its voltage raised first, which is a step of
its own, and the record will name the line.

## 2026-12-30, later: run on that board, kept; it has one voltage

`55c3385f5` on M-AM8SGR, agent start 11. `Result=kept`, still 400/800, and the
new keys say why: `Voltage=unknown`, `PerfMicrovolts=0`, `VoltVersion=20h`,
`GpioVersion=40h`, `VidMask=0`. Level 3 names no voltage, and no VID bit of the
voltage table has a line. Both guesses above were wrong: the board is not at a
lower voltage chosen by a line, it has no line to choose one with. NVIDIA's
driver runs it at 550/1375 as it is (GPU-Z and HWiNFO under Windows 2000).

The rule took "nothing to select" for "not known". Now a board whose tables were
read and give no VID line counts as having one voltage, and may be raised to a
level that names none. `VoltFixed` and `VidWanted` are recorded too. Four host
checks failed before. On branch g96-gamma, not run on the card yet.

## 2026-12-30, last: raised on that board, 550/1350

`d9eb2c715` on M-AM8SGR, agent start 12, about 06:21 UTC: `Result=raised`, core
550,000 and shader 1,350,000 kHz by the registers read back, `Voltage=ok`,
`VoltFixed=1`. `VidWanted=3`: the voltage table names two VID bits and the DCB has
a line for neither, which nouveau treats the same way.

The release probes ran at the new clocks: V9XD32's verdicts are the same, line for
line, as at 400/800 an hour before, T5 its one failure there too; V9XGLP, V9XGLIDP,
V9XR3DP, V9XWPRS and V9XFBCMP pass. That is a few minutes of 3D. **No game and no
long load has run at these clocks**, and no score was taken. The reporter was asked
to play.
