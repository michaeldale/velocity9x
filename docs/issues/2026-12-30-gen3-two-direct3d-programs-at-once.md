# GMA 950: two Direct3D programs drawing at once spoil each other's pictures

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 545, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench
14bc4d9.

Status: open, cause unknown.

## Measured

dispbench draws 70 fixed-function cases, ten to a frame with 100 ms between
frames, in a window on the 1024x576x32 desktop, and reads every picture back from
its own back buffer. One program alone, then two started together:

| | Programs | With other answers |
|---|---|---|
| Alone in a window: DirectX 7, 8 and 9, twice each | 6 | 0 |
| In pairs, first try: every pair of 7, 8 and 9 and each with itself | 12 | 9 |
| In pairs, second try: 7 with 7, 8 with 8, 9 with 9 | 6 | 6 |

Most programs had 1 to 7 cases of 70 wrong, not the same ones twice. The worst, one
of two DirectX 7 programs, had 19.

What the wrong pictures show:

- a textured quad drawn without its texture, as the vertex colour, or black;
- from some frame on, every textured quad so, in the worst;
- the plain untextured quad beneath not drawn, the background showing;
- in others the picture is wrong once and right when drawn again.

Nothing faulted or hung, and each program run alone afterwards was right.

A Windows 11 PC's own driver runs the same pairs without a difference. ATI's or
Intel's own Windows 98 driver was not tried.

## What is known already

[2026-10-06](2026-10-06-hal-statics-shared-across-processes.md): the HAL's static
data is shared by every DirectDraw process, by design. It was closed on 2026-11-26
after the pending DrawPrimitives2 run was given an owner
([2026-11-23](2026-11-23-ddhelp-destroysurface-runs-another-process-draw.md)),
measured with two programs on the Oland and the HD 4600. Its list of statics that
hold per-process pointers was never written. No Gen3 had been run so.

A lost texture and a lost untextured quad would both fit state of one process's
draw being taken for another's; that is a guess.

## Not known

- Whether it is Gen3's engine code or shared code: no other card has run dispbench's
  pairs.
- Whether a program that does not read its picture back would show it. The
  read-back `Lock` comes at the end of each frame, so the two programs wait for the
  engine often.

## Next

1. The same pairs on the HD 4600 or the Oland, where two programs have been right.
2. On the netbook, a per-process trace of the texture a draw binds, in the DirectX
   7 pair, which fails worst.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Life concurrent
```

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x/20261230-112351/LIFE`, `C089`
to `C100`. The programs alone and the second try were run by hand and not kept.
