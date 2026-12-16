# The 915GV's BIOS leaves a second pipe running, so every flip was declined

Date: 2026-12-16. Machine: the Fujitsu Siemens ESPRIMO C5900 of
[GitHub issue 56](https://github.com/michaeldale/velocity9x/issues/56), Intel
915GV (`8086:2582` rev 04), Windows 98 SE, 1280x1024x32 on a VGA monitor. Its
owner ran the `f4cd11b7` test build and sent two sets of files.

This is the first run of the
[2582 alias](2026-12-15-915gv-gma900-2582-alias.md). The driver comes up
(`enable-ok`), the texture pool maps (`Result=kept`), and 3DMark 99, 3DMark
2000, Might and Magic 8 and Quake 2 (OpenGL) all run. Direct3D flickers
heavily; OpenGL and software rendering do not (owner's report).

## Measured

From [the owner's files](../probe/issue-56-915gv-2026-12-15-test-run/), two
boots:

| | Boot 14:21 | Boot 14:25 |
| --- | ---: | ---: |
| FlipHandled | 0 | 0 |
| FlipDeclined | 57,894 | 58,466 |
| ScanoutUnresolved | 122,768 | 131,523 |
| DrawsIntoPresented | 48,719 | 102,151 |

On the second boot that is 102,151 of 223,309 draws (46 %) made into the page
on the screen.

The display registers, the same at boot (`INTELMM.TXT`) and in all four
snapshots taken on the desktop:

| | Pipe / plane A | Pipe / plane B |
| --- | --- | --- |
| PIPECONF | `80000000`, on | `80000000`, **on** |
| PIPESRC | `04FF03FF`, 1280x1024 | `027F01DF`, 640x480 |
| DSPCNTR | `98000000`, on, pipe A | `01000000`, **off** |
| DSPSTRIDE | `1400` | 0 |

Vertical sync was at its default ("Game decides"), from the owner's
screenshot. That rules out the first suspect in our reply on the issue.

## Cause

`v9x_i9xx_scanout_pipe` wanted exactly one running pipe before it looked for
the plane on it. With two it counted `ScanoutUnresolved` and declined the
flip. Every flip asks it, so every flip was declined.

A declined flip is not copied by DirectDraw: the two surfaces change places and
the screen keeps showing the first one
([issue](../issues/2026-12-15-declined-flips-show-every-other-frame.md)). The
screen then gets every other frame, while it is being drawn. The 46 % above is
that. It also explains why OpenGL is steady, if its frames go to the screen by
a copy; that path was not checked here.

The boot fingerprint (`v9x_i9xx_analyze_fingerprint`) had the same rule and
decoded nothing (`LivePipe=FFFF`, `Result=REVIEW`).

## Fix

The live pair is now the one enabled plane whose own pipe-select bits name a
running pipe. A running pipe with no plane on it is ignored. Two such planes,
or none, still declines. Every state the old rule accepted is accepted with
the same answer.

The rule stands in the flip code and in the fingerprint, for every Gen3 to
Gen5 part. `V9XTRACE` sampled the counters and clock of pipe B, the idle one,
and now picks the shown pipe the same way. No register is read on a pipe that
is off, which [hangs a 945](2026-10-15-a-disabled-pipes-counters-hang-the-945.md).

## Checked

- `test_second_pipe_without_a_plane` holds the owner's register values. It
  failed on the old rule and passes on the new.
- `run-checks.ps1` passes.
- The GMA 950 netbook (945GSE, pipe B and plane B alone), boot 428, build
  `6642a501-dirty`: all seven release probe runs exit 0 with no verdict
  changed from 1.8.0. After V9XDDP, `FlipHandled=33`, `FlipDeclined=0`,
  `FlipRingIssued=33`, `ScanoutUnresolved=0`, and V9XTRACE still names pipe
  B. This shows the one-pipe case is unharmed, not that the two-pipe case
  works.

## Not known

- The fix has not run on a 915GV. That the flicker goes is the expectation.
- The registers were read on the desktop, not inside a game. The game's
  640x480 mode declined every flip too, which fits pipe B staying on there,
  but the counter does not say which of its two tests refused.
- What pipe B is for on this board. It may be what the BIOS left for a second
  output. The driver does not turn it off.

Test build `01297845` posted on the issue 2026-12-16 06:35 UTC
([comment](https://github.com/michaeldale/velocity9x/issues/56#issuecomment-7761658753)).
