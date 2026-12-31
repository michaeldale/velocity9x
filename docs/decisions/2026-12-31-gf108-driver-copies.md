# The GT 630's copy engine in the driver

Date: 2026-12-31
Machine: M-WR8B90 (remote help), GeForce GT 630 `10DE:0F00`, i7-3770,
Windows 98 SE, boots 43 and 44.
[Plan](../plans/nvidia-gf108-gt630.md), Phase 3b.
[The probe's record](2026-12-31-gf108-copy-engine.md) has the hardware facts
this rests on. Later the same day the graphics engine took over the copies,
and the fills ([record](2026-12-31-gf108-driver-2d.md)).

**DirectDraw's copies inside video memory run on the card, every compared byte
right at 8, 16 and 32 bpp. A 512x512 copy at 8 bpp takes 0.25 ms where the CPU
took 579.** Nobody has watched the monitor, no game has run, and the package
was put in by file renames, not through its INF.

## On the card

Builds `gf108-3b1` (boot 43) and `gf108-3b2` (boot 44), from a dirty tree; the
source of `gf108-3b2` is what was committed with this record, but for one
status line in the family manifest. All eight driver files were replaced and
their hashes checked. Evidence:
[gf108-driver-copies-2026-12-31](../probe/gf108-driver-copies-2026-12-31/).

| Test | Result |
|---|---|
| `V9XBLTX`, 640x480x8, both builds | PASS, no wrong byte |
| `V9XBLTX`, 800x600x16 and 1024x768x32, `3b1` | PASS, no wrong byte |
| `V9XDDP`, boot 44 | COMPLETE; flips handled 27, declined 0 |
| `V9XMSW /cycle:4`, and three single mode changes | PASS |
| `V9XGDI /auto`, `3b1` | PASS |
| `V9XD32`, 16 bpp (`3b1`) and 32 bpp (`3b2`) | T16 fails, its DXT step, 3 of 3 failures |

The trace after all of boot 44's runs: 63,600 blits, 32,623 of them by the
engine, **one start**, no timeout, no fault file. The other half are the
fills, which the CPU keeps. Boot 44 followed a `reset` with the engine left
running.

T16's DXT step fails wherever no DXT texture is offered; the RIVA 128ZX and
the Voodoo5 fail it the same way
([1.13.0 checks](2026-12-28-1.13.0-release-checks.md)). It came to the test
after this card's passes of 2026-12-28. Software Direct3D draws here.

## Time a call

`V9XDDTM`, microseconds. The old driver is build `54872e348` or a near one of
2026-12-28, at 8 bpp only.

| Operation | Old, 8 bpp | `3b1`, 8 bpp | `3b2`, 8 bpp | `3b2`, 32 bpp |
|---|---:|---:|---:|---:|
| Copy in video memory, 64x64 | 6,476 | 62 | 23 | 18 |
| 256x256 | 133,165 | 63 | 63 | 249 |
| 512x512 | 578,555 | 249 | 249 | 1,039 |
| Fill (CPU), 64x64 | 28 | 83 | 22 | 23 |
| 512x512 | 162 | 319 | 129 | 385 |
| Lock and write, 64x64 | 36 | 64 | 26 | 17 |
| 512x512 | 215 | 447 | 169 | 401 |

**The first build made everything the CPU draws slower**, by some 30 to 55 us
a call. It looked at the engine's state across the bus up to three times for
each fill and lock, about 18 us a look, with nothing queued. The second asks
nothing while nothing is queued. That it is a little faster than the old
driver there is not explained; the two runs are on different boots.

## Design

- **Memory.** The last 2 MiB of the 64 the driver maps: a MiB for the channel,
  its page table and method words, and a MiB of scratch. DirectDraw's heap is
  62 MiB, 2 less than before.
- **Copies only.** The CPU fills faster (probe record).
- **Start.** At the first DirectDraw use: the chip and its state checked, the
  microcode loaded, the host unit reset, the channel started, one line copied
  and read back. Any failure leaves the CPU drawing.
- **Checks.** The whole state after every Enable, which mode changes and DOS
  boxes end in. Before a copy, two registers that a reset of either unit
  changes.
- **Overlap.** Through the scratch in bands, the RTX 3080's code.
- **Failure.** Both units are switched off, `C:\V9XDIAG\V9XGF108.TXT` is
  written, and there is no engine until the DLL is loaded again. Page flips go
  on: they need no engine. This differs from the other cards, where the whole
  engine record goes, and takes one new shared function,
  `v9x_gf108_offered`.

## Checked before the card

`tools/diag/gf108_engine_test.c` runs the engine module itself against the
probe's model of the card on a second thread: 3,000 random copies at three
depths, a third of them on one surface, bands both ways, the heap's edge, its
memory cleared, either unit reset, copies lost in the queue, the DLL loaded
over a running channel, a card that stops answering, and another chip, which
got no register write. It found one real gap, a copy engine reset that the
driver would not have noticed.

## Licence

The microcode is nouveau's, MIT, carried unchanged. Michael agreed on
2026-12-31 to ship it. Its notice is in `NOTICES.TXT`, which is in every
package.

## Owed

- A person's look at the monitor with copies and flips running, and a game.
- A full-screen DOS box, and hours of use.
- An install through the INF.
