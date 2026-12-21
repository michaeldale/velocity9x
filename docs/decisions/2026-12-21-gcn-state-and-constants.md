# GCN per-draw cost, second cut: register writes and constants made once

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`, GX-420GI),
Windows 98 SE, DirectX 9.0c, boots 38-40. Follows
[the first cut](2026-12-21-gcn-per-draw-cost.md), which left a draw at
16.0 us (1-instruction pixel shader) and 22.3 us (64 instructions). There
the rest was spread over building the PM4 stream (about 20 %) and
converting (about 15 %) and comparing (7 %) the constant table. Evidence:
[`docs/probe/gcn-state-and-constants-2026-12-21/`](../probe/gcn-state-and-constants-2026-12-21/).
Same method: V9XD9 `/gputime`, two runs a build, and `/gputime:2`
under V9XPROF resolved with `hal_syms.py`.

## Register writes

Every draw's stream set the whole render state: about 70 context
registers and the shader registers. A run of draws changes few of them.
GCN's context and SH registers keep their values between draws and
batches; radeonsi writes only those that change.

**First try, dropping them from the built stream (0fecfad6): slower.**
- `v9x_vi_pm4_filter` parsed each built stream in `submit_open` against a
  shadow of the registers, dropped the SET packets that changed nothing,
  and padded again.
- The ring copy fell from about 6 % to 1.2 %, and `cp_remember`'s copy
  went. Parsing and comparing cost 13 %.
- Net: 17.7 us and 24.5 us a draw, against 16.0 and 22.3. Removed.

**Second, not building them (47d3844f).**
- A stream from `d3d_vi.c` carries the shadow (`stream->shadow`, from
  `v9x_vi_cp_shadow_attach`). `v9x_vi_pm4_set` leaves out a packet whose
  values the shadow already knows, and the shadow learns every one it
  builds. A packet with any new value is built whole.
- `pm4_set` now writes its packet directly, not a call per dword.
- The shadow is forgotten:
  - at every CP start (`v9x_vi_cp_parts_reset`);
  - when a stream not built against it reaches `submit_open`;
  - when a stream built against it never reached the ring (the next
    attach finds it still attached).
- Every other ring writer either runs before the CP starts (the start
  streams, `eng_soc15.c`'s once-a-session checks) or writes no
  registers (a group's closing fence).
- Result: 15.2 us and 21.4 us.

## Constants made once (9384e47f)

Each draw zeroed the table and converted c0-c31 (c0-c223 for 3.0), the
16 ints and 16 bools from the context's state.
- `d3d_core.c` now gives that state a version from a global counter at
  each of its three writers: context creation, SETPIXELSHADERCONST and
  SETPIXELSHADERCONSTI/B. The batch passes the version in
  `V9X_R3D_SHADER9.constants_version`, a new field.
- `ps9_prepare` keeps the table's constant part when the version (never
  0), the program and its serial match what it was last made from.
- The samplers' part is cleared and rebuilt every draw, as before. So
  are the draw's own terms written into the constant part: fog colour,
  alpha reference, bump and luminance.
- A miss clears the made-from version before the table is rebuilt, so a
  draw refused partway cannot leave a zeroed table that a later draw
  would match.

V9XD9 `/gputime` sets its constants once, so every draw after the first
keeps them. An application that sets constants between draws converts
as before.

## Measured

Per draw is the submit time over 2,000 draws; two runs each.

| Build | Small fill | Small ALU (64 instructions) |
|---|---:|---:|
| 24c89f9f (first cut) | 16.0 us | 22.3-22.4 us |
| 0fecfad6 (stream filter) | 17.7 us | 24.5-24.6 us |
| 47d3844f (built against the shadow) | 15.2 us | 21.4 us |
| 9384e47f (and constants kept) | **12.9 us** | **17.3-17.6 us** |

Against the 20.2 us and 30.4-32.2 us before either cut (becf602b), a
draw now costs the CPU about 40 % less.

- Every pixel was right in every run.
- V9XD9 passed 158 rows on each build.
- The release probes passed on each install. V9XSNA reports "not run",
  as it did on the earlier builds.

## 3DMark03 (boot 39, 9384e47f)

V9XD9 passed first. 3DMark03 then ran at its defaults on a 1920x1080x32
desktop, from the menu to its score window in 12 min. There was no
dialog, fault or restart (`3dmark03-score.png`).
- **Score: 399.** Recorded, not compared. Its constants change between
  draws, so this is the check that a kept table is never stale. No
  frame was checked by eye.
- This boot's `dx9-fetch` counts were not logged. The V9XD9 runs before
  it used up the lines' 64-line allowance. The log's highest lines are
  the previous boot's.

## Host tests

`test_pm4_shadow` (`tests/host/test_vi_3d.c`) checks:
- a zeroed shadow knows nothing and a forgotten one is relearned;
- a known write is not built, and one new value builds the whole packet;
- the context and SH spaces are kept apart;
- a register written twice in a stream is tracked in order;
- registers past the shadow and streams without one are always built;
- a second identical `tl_draw` builds under a quarter of the first and
  still ends with its draw, and a new vertex address brings its user
  data back.

Two mutants each failed it: one that never skips a write (13 checks) and
one that ignores the values (9).

## Not covered

- Only the t630. The Cezanne (GFX9) and the Oland (GFX6) take the
  register shadow too and did not run it.
- A GPU reset that restored the registers without the CP restarting
  through `vi_cp` would leave the shadow wrong. No such path is known.
