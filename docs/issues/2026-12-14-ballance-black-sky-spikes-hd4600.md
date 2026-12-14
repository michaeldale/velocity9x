# Ballance on the HD 4600: black background, and frames of triangles fanned to the top-left corner

Date: 2026-12-14. Status: **open. Reproduced on the 4570; cause not found.**
[GitHub issue 53](https://github.com/michaeldale/velocity9x/issues/53).

## Reported

The reporter, jonathanhzs, has an HD 4600 desktop (`8086:0412`, B85,
i5-4590) on Velocity9x 1.7.0 (5c7ea260), with the Direct3D hardware path
and a 1024x768x32 desktop.

They ran Ballance Player 1.0.0.1 (Cyparade 2002, a Chinese release). Their
screenshots show the menu and level geometry textured correctly, but
nothing behind it: the sky or backdrop is black. The game could not be
closed normally and had to be ended in Task Manager.

The V9XDIAG they emailed shows:

- `Process1=PLAYER.EXE`, drawing through the DX8 runtime (`gdi2-dxversion
  0802`) on a DDI 7 context (`dx7-op` lines).
- `Dp2Calls=8733`, `Dp2Unparsed=8338` with `Dp2UnparsedOpLast=39`
  (STATESET), and `Dp2RefusedFvf=1134` with `Dp2FvfLast=0`.
- An earlier session: `Dp2Calls=220535`, `Dp2Unparsed=219617`,
  `Dp2RefusedFvf=20`.
- `Dp2RefusedFvf` has never been non-zero in any other record in `docs/`.
- V9XD7.LOG had hit its line cap, filled mostly by `stateset`/`unparsed`
  pairs. The game begins 74 or more state blocks, and every one is
  handed back to the runtime, which is our current design for STATESET.

## Reproduced on the 4570 (boot 499)

- **Machine:** 10.0.1.254, HAL from main 82c2d9d2: 1.7.0 plus the DDI 8
  rebind and the Gen7 decal stage.
- **Game:** the Ballance one-level demo
  (`ballance_1leveldemo.exe`, GamePressure, 21,671,772 bytes, SHA-256
  `b01c89d4…e2858`, Defender clean). Installed to
  `C:\Program Files\Ballance 1LevelDemo`. Its render engine is
  `CKDX8Rasterizer.dll`.
- **Run:** desktop switched to 1024x768x32 with V9XMSW. The game set
  640x480x32 full screen. About 70 s, then killed with `kill
  -RestoreDisplay`; the desktop was put back to 1024x768x16.

Agent screenshots alternated between two kinds of frame:

- `frame-dark.png`: a black screen with one red object at the left and a
  grey rectangle in the centre. No background, as in the report.
- `frame-spikes-a.png` and `frame-spikes-b.png`: large flat-coloured
  triangles that all fan out from the top-left corner (0,0) across the
  screen. The geometry is badly wrong.

The agent's screenshot reads the GDI view of the primary surface. Which
flip page each shot caught is unknown, so whether the spiked frames are
shown on the monitor or are only one page of the chain is **not
established**. Nobody watched the monitor.

**Counters** (`V9XSNA-before.INI` and `V9XSNA-after.INI`; the counters run
from boot, and the "before" snapshot was taken just before Ballance
started):

| | before | after about 70 s |
| --- | --- | --- |
| Dp2Calls | 1,064 | 37,889 |
| Dp2Triangles | | 7,968,560 |
| Dp2Unparsed (op 39) | 0 | 36,459 |
| Dp2RefusedFvf | 0 | **0** |
| Dp2Clear2Calls | | 3,753 |
| FlipIntervalCount | | 3,577 |

The demo does not reproduce the reporter's FVF refusals, at least in its
intro and menu. The STATESET hand-back is the same: about 96% of drawing
calls stop at op 39 and resume in the runtime.

V9XD7.LOG was already at its cap (17,637 lines from earlier probes on
this boot), so only Ballance's first lines are in it:

- `dx7-op 27/1C/29/2A` on a DDI 7 context;
- two `setrt-moved`;
- two `tex-alpha-only` with stage values `3/20000`.

## Hypotheses, none tested

1. **The spikes are vertices read wrongly.** Many triangles share a
   corner at (0,0), as if one vertex had x = y = 0 (rhw 0, or a wrong
   stride or offset into the vertex pool). Candidate: DDI 7 records
   resumed after a STATESET hand-back, where the runtime re-sends the
   remainder of the command buffer, and our vertex base or offset for the
   resumed records is wrong. The 96% hand-back rate makes this the first
   suspect.
2. **The black background** is the same fault, or a state lost in a
   hand-back: a render state or texture stage set inside a state block
   we never see applied. The reporter's FVF-0 refusals drop whole calls,
   states included, which would do it too.
3. **The spiked frames are a render-to-texture or second target** drawn
   through `setrt-moved`, never shown. The record cannot tell this apart
   from 1.

## Next

- Watch the monitor, or capture it, to learn which frames are shown.
- Raise or reset the V9XD7.LOG cap before the run. Log the record
  offsets at each STATESET hand-back and resume, and the first vertices
  of a draw after a resume.
- Run once with the 1.7.0 HAL for a like-for-like comparison with the
  reporter.
- Check how the runtime resumes after `D3DERR_COMMAND_UNPARSED` on
  STATESET at DDI 7: whether `dwVertexOffset` or the vertex buffer
  changes between the two calls.
