# Cezanne Direct3D first light: V9XD32 passes but for mipmaps

Date: 2026-12-19. Phase 5 of
[`../plans/ati-cezanne-gfx9-3d.md`](../plans/ati-cezanne-gfx9-3d.md) on
M-VEYK4N (Ryzen 9 5900HX, Cezanne `1002:1638`, ReBIOS, Win98 SE).
Captures: [`../probe/cezanne-gfx9-d3d-phase5-2026-12-19/`](../probe/cezanne-gfx9-d3d-phase5-2026-12-19/).

## What ran

- Boot 209: the full ati package of `a4f15760` (CAP_D3D stamped, the VI
  device over `vi_cp.c`'s SOC15 mode) by WININIT rename, six files
  hash-matched, staged copies gone. `SYSTEM.INI [Velocity9x] Direct3D`
  changed from 2 (software, the owner's) to 0 (hardware); V9XHW.INI then
  read `Direct3DMode=hardware`, `EngineCaps=00000017`.
- Boot 210: only V9XHAL.DLL replaced, with the texture layout fix below.
- Each boot: V9XDDP first (PSP load, CP ring test, the five self-check
  draws, all as before), then V9XD32 (`V9XD32.EXE`, 32 bpp; boot 210
  also `/bpp16`).

## Results

Boot 209, against Carrizo's 0.55.0 release-check report key by key:
flat, Gouraud, depth, precision, sloped depth, indexed cull, guard band,
blend, T4 and T13 identical. Every texture read wrong the same way:
T6's blue and white texels read as red and green, T22's pixels 2 and 3
as 0 and 1, T16's texture 3 of 4, and T20's decal, key, alpha and
modulate-alpha checks their second-row colours. Each texture's second
row sampled as its first.

Cause: GFX9's linear (SW_LINEAR) surfaces align every row to 256 bytes.
Mesa addrlib's `Gfx9Lib::ComputeSurfaceLinearPadding` pads the width to
`256 / elementBytes` and stacks a chain's levels under one another at
that pitch. `d3d_vi.c` placed textures by VI's rules (64-byte rows, the
sampler's measured widening), which the eng_soc15 self-check never met:
its texture was 64 texels of 32 bits, exactly 256 bytes a row.

Fix (boot 210): `v9x_d3d_vi_gfx9_linear_chain` (`d3d_vi_map.c`, host
test written first and watched failing) gives addrlib's layout, and
`d3d_vi.c` uses it for every GFX9 non-BC texture, single level or chain.

Boot 210, 32 and 16 bpp alike: every test Carrizo passes passes,
`RunIdleTimeouts=0`, `RunFifoTimeouts=0`, `RunDdi=6`; T14 (child process)
and T15 (sentinel) pass. `Failures=1`, `Result=FAIL`, the one failure
T21 (mipmaps: every level reads level 0's red), which the GFX9 post-pass
causes on purpose (level 0 only; vi_3d.c refuses GFX9 mip chains). T24
is skipped (no D24S8: GFX9 stencil is refused), T19 skipped (no pixel
shader advertised), T12 skipped (one stage), as on Carrizo.

The CP's write pointer, which had never passed the 2048-dword ring's end
on the card, reached 26DA4h by the end of boot 210's runs, the written-
back read pointer following it modulo the ring (5A4h), and eight scratch
checks across V9XD32's mode sets answered CP-RUNNING. Counting on past
the end as Linux's GFX9 64-bit pointers do works.

## Mistakes in the run, recorded

- `v9xctl cat` returns at most 16 KiB and LF line ends. Boot 209's V9XD32
  report was read through it and looked as if V9XD32 had stopped after
  T17; the file was 20,393 bytes and complete. The boot 209 capture kept
  here is that truncated read (`V9XD32-boot209-first-16373-bytes.TXT`);
  boot 210's were fetched with `get`. The first SYSTEM.INI edit went back
  LF-only; it was rewritten with CRLF and hash-checked before the
  restart. The original SYSTEM.INI's raw bytes were not kept (the backup
  `C:\V9XDIAG\SYSB208.INI` is the CRLF reconstruction).
- `V9XTRACE.INI`'s access violation (C0000005 at BFF8AC13) is from HAL
  build `5eab8882-dirty` (2026-12-12), not these runs.

## Not covered

Mipmaps on GFX9 (the T# for a linear chain, `epitchIsHeight`), stencil,
DXT, cube and volume textures, anisotropy; a game or 3DMark; DDI 7.
SYSTEM.INI was left at `Direct3D=0` on the owner's machine.
