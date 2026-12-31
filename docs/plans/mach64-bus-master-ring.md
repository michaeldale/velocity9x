# Mach64: send draws through the chip's bus master

Date: 2026-12-30. Status: proposed; nothing coded, nothing measured.
Step 0 can end it.

Chips: the Rage Pro class (`V9X_DD_ENGINE_TYPE_ATI_MACH64`). The Rage II
class (Rage IIC) is out: it has no setup engine and no record here says
its bus master works the same way.

Machines: the Rage XL PCI (`1002:4752`) in A8U4I5 first, then the Gateway
Solo 2150 (Rage Mobility-M AGP, `1002:4C4D`), which was offline at the
1.0 re-read.

## The idea

Today the CPU writes every register of every draw across the bus and
reads `GUI_STAT` for FIFO room. The Rage Pro class can fetch the same
register writes from system memory itself: the CPU fills a page with
packets, adds a descriptor to a circular table, and goes on.

This is the "larger alternative" of
[mach64-vertex-register-reuse.md](mach64-vertex-register-reuse.md).

## What the records say it can gain

Less than the gap to ATI's driver. Two bounds, from existing runs:

**Gateway, Quake 2, 640x480** (2026-09-29,
[log](../probe/ati-rage-mobility-m-vertex-reuse-2026-09-29/V9XGL-75S-REPORTS.LOG)).
Of a 10,001 ms interval: draw 2,693 ms, upload 641, present 326. If every
draw cost nothing, 8.1 fps would become about 11.1. If uploads and
presents cost nothing either, about 12.8. ATI's driver was read at 22 to
24. So most of that gap was outside anything DMA touches. The HAL and the
ICD have changed since; the split has not been measured again.

**Rage XL PCI, Quake 2, 640x480**
([record](../decisions/2026-10-08-rage-xl-draw-cost.md), run `cost0`).
Emission was 5.8 s of an 18.1 s snapshot interval holding an 8.3 s
`timerefresh`. That is between 32 % and 70 % of the time spent drawing;
the record cannot say where in that range. Most of it was waiting: 1.72
status reads for each register written, against 0.25 at 320x240.

DMA does not make the chip fill faster. It lets the CPU work during the
wait. A frame then takes the longer of the chip's time and the CPU's, in
place of something near their sum. If the chip alone needs the whole
frame, the gain is nothing.

**A warning.** Vertex register reuse was expected to save about 2,200 of
3,500 cycles a triangle and gave no measurable speedup
([record](../decisions/2026-09-29-mach64-vertex-register-reuse-physical.md)).
Fewer writes did not help there. That fits a CPU held by the chip, not by
the write count, but nobody has shown it.

## What is known about the hardware

**From source, not measured by us:** the MIT-licensed mach64 DRM driver
(`mach64_dma.c`, `mach64_drv.h`, github.com/trya/mach64-drm at `0f76ec0`).

| Fact | Value |
|---|---|
| Descriptor | 4 dwords: destination, system address, command, 0 |
| Destination for register packets | `7FF800h` + `BM_ADDR` (`648h`) = `7FFE48h` |
| Command | byte count, bit 30 hold the destination, bit 31 end of list |
| Bytes a descriptor | at most 4 KiB |
| Packet | header `(count - 1) << 16 \| index`, then `count` values for consecutive registers |
| Register index | block 0: `(offset - 400h) / 4`; block 1: `offset / 4 \| 100h` |
| Table | circular, 16 KiB the smallest (1,024 descriptors); base and size go to `BM_GUI_TABLE_CMD` (`64Ch`) |
| Position | `BM_GUI_TABLE` (`1B8h`, block 1); one descriptor ahead while the engine is active |
| Start | `SRC_CNTL` = `F00h` (enable, sync, system to register), then write `DST_HEIGHT_WIDTH` = 0 |
| Needs | `BUS_CNTL`: `BUS_MASTER_DIS` (bit 6) clear, `BUS_EXT_REG_EN` (bit 27) set |

There is no write pointer and no interrupt in this scheme. The chip stops
at the end mark. Appending means writing the new descriptor with the
mark, then clearing the mark before it. If that comes too late the chip
has already stopped, and somebody has to look and start it again.

**Measured here:**

- The Gateway's PCI command register reads `0087h`, bus mastering on,
  under ATI's driver and under ours; `BUS_CNTL` bit 6 is clear under both
  ([fingerprints](../probe/ati-rage-mobility-m-first-bind-2026-09-28/)).
  The Rage XL's were not recorded.
- Vertex registers survive a triangle, and all six slot orders draw the
  same pixels (record above). The packer can keep the reuse.
- `BUS_EXT_REG_EN` is clear after a bare VBE boot
  ([issue](../issues/2026-09-28-mach64-hal-first-draw-hard-hang.md)).

**In an emulator only:** `atim1`, an unrelated Windows 98 driver for this
chip (github.com/Ultrarr/ati-m1-new-win98), sends its 3D, fills, copies
and texture uploads this way under 86Box. Its author states that 86Box
runs each transfer at once, so the late-append case never happened there.
It has not run on a card. It shows the packet format works against
86Box's model of the chip, and no more. Its first version by DMA was no
faster than its register writes; the gain came from the CPU loop.

**Not known:** whether ATI's own driver uses this path; whether an AGP
part fetches from ordinary memory by bus address without a GART (`atim1`
assumes so, DRM gives an AGP card AGP memory); whether the chip tolerates
a packet split between two descriptors.

## The Rage 128's ring is the precedent

[Its ring](../decisions/2026-10-23-rage128-driver-runs-the-cce-ring.md)
passed every probe, Half-Life and 3DMark 2000. Two days later it was
[parked](../issues/2026-10-25-rage128-32mib-map-corrupts.md): 3DMark 2001
SE read its own data files back corrupt, and a second 3D program hung the
machine. The cause was never established. The suspect is GART pages the
VMM reused while the CPU still wrote commands to them.

What this plan takes from it:

1. **No GART.** The block is `_PageAllocate` with `PAGEFIXED` and
   `PAGECONTIG`, which the `vm` family and the GA102 already use. It is
   allocated once a boot and never freed.
2. **The chip never writes system memory.** Every transfer is system to
   register. There is no read-pointer write-back.
3. **3DMark 2001 SE, twice in a row, is a gate**, not a later run.
4. **Nothing is left running** when a context goes, at a mode set, or
   when a full-screen DOS box takes the screen. A mode set against a
   running engine hung A8U4I5 on the Rage 128.

## Design

**Mini-VDD: mechanism only.** One new service. In: bytes wanted. Out:
linear address, bus address and bytes of a fixed, zeroed, contiguous
block on a 16 KiB boundary, or a refusal. A later call returns the same
block. It is `V9XMINI_FN_VM_POOL` with an alignment, built into the ati
image. `0038h` was the next free number on 2026-12-30; check again.

**16-bit side: pass it on.** `v9x_mobility_fill_engine` publishes the
block as `ring_linear_base` and `ring_bytes`, and the bus address through
`engine_reserve_offset`, as `rage128_hw16.c` does. No ABI change.

**A pure module, `src/chipsets/ati/mach64_ring.c`,** with host tests:

- layout: a 16 KiB table, then 4 KiB packet pages; 128 KiB in all to
  start with (28 pages);
- the packer: offsets and values, as the builders already make them, to
  packets, joining consecutive registers. A packet never crosses a page;
- append, completion and free pages, by position in the table;
- the decision to start, restart, wait or give up, from register values
  passed in. The HAL reads the registers and interprets nothing.

A textured vertex is seven consecutive registers when `SPEC_ARGB` is
sent too, so 8 dwords. A triangle is 26 dwords, and 10 when two vertices
are reused. A batch of 64 triangles with two textures is under 10 KiB.

**The HAL.** `d3d_mach64.c` keeps its policy, map and builders. Only the
two `v9x_m64_emit_batch` calls at its end change, to one submit that is
the ring or today's writes. Rules:

- **One owner at a time.** The ring drains before any register write by
  the CPU to the drawing engine, and the drain ends with `SRC_CNTL` = 0.
  With the bus master enabled, a fill's own `DST_HEIGHT_WIDTH` would
  start the ring.
- **`fifo_cached` is zero** after any use of the ring.
- **The drain is `v9x_m64_wait`.** Lock, Blt, the flip and the context's
  end already pass through it. It gains: append done, table at its end,
  engine idle, then the read-cache invalidate it does now.
- **Restarts are looked for** at each submit and in each drain. A late
  append costs time until the next look, never a lost draw.
- **State is still recorded** in the engine's shadow for
  `v9x_m64_reset_replay`. The vertex registers need not be.
- **Recovery:** on a timeout, set `BUS_MASTER_DIS`, reset, replay, count
  it, and use register writes for the rest of the mode. A submit that was
  waiting when the reset came must start again from an empty table, not
  finish with the position it held before.

**The choice.** `[Velocity9x] Mach64Ring` in SYSTEM.INI: 0 off, 1 on,
default 0 until Step 7. Register writes stay as the path without a block,
after a failed self-test, and with the key at 0. The self-test is two
`PAT_REG0` writes through the ring, read back, once a mode.

## Steps

Each step has a gate. A failed gate is recorded and the work stops there.

### Step 0: is there anything to gain? No DMA code

On the Rage XL, Quake 2 `timerefresh` at 640x480 and Half-Life `mwd5`,
the procedures already on file. Snapshots must bracket the run alone, not
the seconds round it.

1. **The CPU's own rate.** A measurement HAL that does everything except
   the final emission. DMA cannot beat this rate.
2. **The wait.** Cycles spent in `v9x_m64_reserve` beyond its first read,
   apart from the writes. The chip needs at least that long a frame.
3. **The drains.** How many a frame and from where: upload, clear,
   present, Lock. On the Gateway Quake 2 uploaded 2 to 3 textures a
   frame, and each waits for the engine. A ring drained that often has
   little to overlap.
4. **ATI's driver on the same card.** Its rate in both programs, and a
   read-only look during 3D at `SRC_CNTL`, `BM_GUI_TABLE`, `BUS_CNTL` and
   the PCI command register. A `BM_GUI_TABLE` that moves settles whether
   ATI uses this path.

**Gate:** go on if the CPU's own rate is at least 1.25 times today's in
one of the two programs. The threshold is a judgement, open to Michael.
If it is not met, the time is in the CPU: work on BUILD (about 2,360
cycles a triangle) and the ICD instead, and close this plan.

### Step 1: the ring module, on the host

`mach64_ring.c` and `tests/host/test_mach64_ring.c`, tests first, against
a model of the chip that stops at the end mark. Cases:

- a packet for each builder's output unpacks to the same writes in the
  same order;
- register runs across the block 0 and 1 boundary and `ONE_OVER_AREA`
  between vertices 2 and 3 are split correctly;
- page end, table wrap, table full;
- the append that comes just too late: found and restarted, once;
- a reset while a submit waits for room;
- the position read while active, at the table's first entry.

**Gate:** `build-host.ps1`, and every case failing first.

### Step 2: the probe, on the Rage XL

`ATIRX.EXE /pro /dma`. ATIRX.VXD gains the locked block. The module from
Step 1 is compiled in. Each scene is logged and flushed before it runs,
waits are bounded, and one timeout ends the run.

| Scene | Question |
|---|---|
| Two `PAT_REG0` writes | Does the chip fetch from our memory at all? |
| Many descriptors, tagged writes | Order, page changes, table wrap |
| Append while running, 100,000 times with varied delays | The late append. The emulator never tested it |
| One triangle, then Phase 4's textured and Z scenes | Pixel for pixel against register writes |
| A register-write fill after a drain, and a ring draw after a fill | The change of owner, with Z state live (the Gateway's old hang) |
| Reset in the middle of a list | Recovery, then a correct draw |
| A long run of triangles, small and large | Triangles a second, against register writes |

The CPU checks the block's guard pages after every scene.

**Gate:** all exact, no hang in five runs over two boots.

### Step 3: the block, from the driver

The mini-VDD service, the 16-bit publication, a line in V9XHW.INI. The
HAL ignores it. Record the PCI command register; if bus mastering is off
on the Rage XL, the mini-VDD sets it when asked and reports the old value.

**Gate:** `run-checks.ps1`; a boot with the block present, and one with
the allocation forced to fail.

### Step 4: Direct3D and OpenGL draws through the ring

The submit in `d3d_mach64.c`, the drain, recovery, the key at 0. Fills,
copies and uploads still drain and write registers. New counters beside
the `r2_work` ones: submits, restarts, drains by cause, bytes, fallbacks.

**Gate, key at 1, Rage XL:**

- V9XDDP, V9XD32, V9XR3DP, V9XGLP: the same results as with the key at 0,
  known failures included;
- 3DMark 2001 SE twice in a row, no corrupt file, no hang;
- HL1 Direct3D then OpenGL, and 3DMark 2000 then 2001 SE, on one boot;
- 32 mode switches (`/modestress`) and a DOS box round trip with a 3D
  program behind it;
- Step 0's two programs, with the counters.

If nothing is faster, stop and record it. The key stays at 0.

### Step 5: fills and copies in the ring

Clears and Z fills are the drains every frame has. Fills go in as
packets. The 2D mode words go ahead of them, as now.

**Copies keep their idle wait.** X.Org records that these chips sometimes
start the next operation before a copy has reached memory. Whether a copy
followed by packets is safe needs its own scene, on the Gateway as well.
Until then a copy is drained behind.

**Gate:** Step 4's list.

### Step 6: texture uploads in the ring

Only if Step 4's counters show uploads causing most drains. The texels go
as `HOST_DATA` packets, behind the draws that need the old ones and ahead
of those that need the new, with the cache flush each textured state
already carries. This costs a copy into the block and needs more pages.
Whether the chip may stop in the middle of a host blit is a probe scene:
`atim1` keeps each blit inside one page because of it.

**Gate:** Step 4's list, and the texture-mutation scene.

### Step 7: the Gateway, then the default

The probe, then the driver, on the Rage Mobility-M. An AGP part, on a
machine with an
[unexplained intermittent lock](../issues/2026-09-30-gateway-intermittent-black-screen-probe-lock.md)
of its own, so each result needs a run with the key at 0 beside it.

The default is then per chip, by what ran: the Rage XL PCI may go on
alone. A part of the class that nobody has run stays at 0. This departs
from the usual rule that one part's result covers its siblings, because a
wrong transfer can damage more than the picture.

## Not planned

- AGP textures and any GART use.
- The Rage IIC.
- Interrupts for completion.
- `GUI_WB_FLUSH` tuning to drop the copy's wait (hardware audit, E1).
- GDI through the ring: GDI on this family is the CPU's.

## Risks

| Risk | Answer |
|---|---|
| No gain | Step 0 first, and a stop after Step 4 |
| Damage to memory or files | Fixed pages, no writes by the chip, guard pages, the 3DMark 2001 SE gate |
| Hard hang on the late append | Step 2's 100,000 appends before any driver code |
| No contiguous 128 KiB late in a session | Allocated at the first mode set; refused means register writes |
| Two paths to keep working | One builder for both; the probes run with each |

## Decisions for Michael

1. Step 0's threshold, 1.25 times.
2. Whether ATI's driver may be installed on A8U4I5 for Step 0's fourth
   measurement. The first three do not need it.
