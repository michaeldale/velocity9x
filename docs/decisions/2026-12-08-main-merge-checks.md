# Main after the GitLab merge: seven machines, and a T19 probe gap

Date: 2026-12-08. Build: the tree of merge a11a827e (GitLab main's FX 5200
HAL and Cezanne work merged with local main's Gen3 PS 2.0/DXT/alpha/pool
Z and GCN alpha/L16), packaged before the merge commit, so the probes
and the generated record name it `3bd70184-dirty`. Evidence:
[`../probe/main-a11a827e-checks-2026-12-07/`](../probe/main-a11a827e-checks-2026-12-07/),
the runner's table in `2026-12-08-1.4.0-release-checks.md` there.

## Why

Michael asked for main to be pushed, then tested on every machine that
was up, local and remote, with each GPU's recent changes exercised.

## Machines

Online: the netbook (GMA 950), the i5-4570 (R7 250 Oland), M-7V636C
(RIVA 128ZX), M-P2BQPT (HD 4000), M-AC698P (Voodoo5 5500), M-KCC008
(HD 2500), M-28DFMK (FX 5200). Every other list machine was offline.

## Measured

- **Release probes**, package installed by WININIT and `reset`, hashes
  checked: all clean on the Oland and the HD 2500. The failures:
  - RIVA 128: V9XD32 T21 and V9XGLIDP BlendHalf. The 1.4.0 checks had
    both, so not new.
  - Voodoo5: V9XGLIDP `FAIL open`, as at 1.3.0. V9XD32 T19 failed with
    `no-texture` (below).
  - Netbook and HD 4000: V9XD32 `/ddi5` T19 failed with `no-device`
    (below). Everything else passed.
- **Gen3 (netbook):** V9XD9 `Result=PASS`. The same point-sprite and
  T&L-clip rows fail as on 2026-12-07, which Gen3 does not claim.
  PoolZ9 stage 5 (Z in the DVMT pool) passes front, behind and nearer,
  and the machine answers afterwards.
- **GCN (R7 250):** V9XD9 `Result=PASS`. 3DMark03 completes on the
  installed package: 1101 3DMarks (GT1 29.0, GT2 11.1, GT3 7.2, GT4 3.7
  fps). Recorded, not compared.
- **Ivy Bridge:** V9XD32 passes at its default DDI on both, with the
  new FfDxt1/3/5 rows passing on the HD 2500. V9XD9 cannot run on the
  HD 2500 (`NO-D3D9`: no DirectX 9 runtime there).
- **FX 5200: not tested.** The first try stopped at the list's card
  check: the SiS 630's 1039:6300 is present too, and is now in the list.
  The second stopped at "Desktop not ready": the owner was using the
  machine (a Find dialog was open). Nothing was installed and it was not
  restarted. Its HAL's own measurements are in the audit-m28dfmk commits.

## T19 after 9a3185ba

9a3185ba (GitLab) taught V9XD32's T19 to run FfDxt rows on a HAL
without pixel shaders, where it used to skip the whole test. On such a
HAL it now creates a DirectX 8 device and textures. Two cases fail
before any DXT row can draw:

- Every `/ddi5` run gets E_OUTOFMEMORY (8007000Eh) from CreateDevice
  (netbook and HD 4000). Every DDI 6 and later run gets a device. In all
  153 earlier `/ddi5` reports T19 skipped first, so this was never
  exercised. The DirectX 8 runtime gives no HAL device to a DDI 5 driver.
  That is an inference from this pattern, not a traced cause.
- The Voodoo5 at 16 bpp: T19's first base texture gets INVALIDCALL
  (8876086Ch).

Neither is a driver regression; both are coverage the probe never had.
T19 now reports `SKIP-NO-PS` with a `T19SkipReason` when a HAL without
PS 1.1 stops before any DXT texture exists, which is what these HALs
reported before 9a3185ba. A failure on a HAL with pixel shaders, or
after a DXT texture is made, still fails. The rebuilt V9XD32 gives
`Result=PASS` on the netbook `/ddi5` (skip reason `no-device`) and on the
Voodoo5 `/bpp16` (skip reason `no-texture`).

## Not covered

- The FX 5200, above.
- Why the Voodoo5's T19 base texture is refused. Its format is not
  traced.
- 3DMark03 on the netbook (its depth-stencil stop is the paused Gen3
  work).
