# ps_3_0 pulled constants on Haswell, and the first PS 3.0 card run (H5e2)

Date: 2026-12-10. The 4570 (HD 4600), boots 452-456. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5e second half, and the measurement run the plan holds until H5a-H5e
are on the host. Evidence:
[`docs/probe/haswell-ps30-h5e-2026-12-10/`](../probe/haswell-ps30-h5e-2026-12-10/).

## What changed

**The kernel** (`hsw_ps20.c`): a 3.0 program can now read constants
past the push block's 32 slots (H5e1 packs the first 32 it reads). Each
such constant:
- is loaded with an `ld` (message type 7; u the constant, lod 0 and v 0
  as integers in g102-g104) from binding table entry 17, as a NoMask
  send into the answer registers (g108-g111);
- is then copied into the source slot, as an interpolated input is.

The kernel remembers which constant the answer registers hold until a
send, a flow instruction or a loop's top. `ld`'s parameter order (u, lod,
v) is recalled from Mesa's Gen7 TXF lowering; the card run below used it
and passed.

**The HAL** (`d3d_hsw.c`): a kernel whose info says `pulled` makes the
draw do three things:
- write all 224 constants (the shader's def over the application's,
  `v9x_intel_hsw_ps20_pulled`) into the last 4 KB of the slot's vertex
  area;
- describe them as a 256 x 1 R32G32B32A32_FLOAT 2D surface at
  `V9X_HSW_SHADE_PS20_PULL_SURFACE`, bound at entry 17. Otherwise entry
  17 names the render target and is not read.
- take 42 triangles a submission, not 49.

Every batch already invalidates the texture cache, so a slot's next
constants are not read stale.

**Tests** (`test_intel_hsw_ps20.c`):
- The model's sampler answers `ld` from the pulled block and checks its
  entry and parameters.
- A hand shader uses pulled constants:
  - as texld coordinates;
  - in both branches of a dynamic if;
  - under an if no pixel takes;
  - just before and inside a rep whose turns end on a send.
- These now match the interpreter: fxc's Sm3Constants and Sm3Long
  (234 slots, all of c0-c223).

Planted bugs, all caught:

| Bug | FAIL lines |
|---|---|
| Load not forgotten at a send | 32 |
| Not forgotten at flow | 32, once the never-taken if was added |
| Not forgotten at a loop's top | 32, once the turn ended on a send |
| ld one constant along | 35 |
| ld level 1 | 4 |
| Pulled block without defs | 32 |
| ld to the wrong entry | 4 |
| Pulled value read straight from the answer registers | 28 |

## Kernel size

V9XD9's generated 512-slot Sm3Long program lowers correctly: it matches
the interpreter in a 64K-dword buffer. It is **46,484 dwords**. The HAL's
kernel area holds 16,352 (sixteen 4 KB slots), so the build refuses it
there, and the draw is not made.

That is about 23 instructions per ps_3_0 slot, from four causes:
- inputs interpolated at every read;
- results computed into the result registers, then committed;
- `mad` lowered as mul and add (Align1 has no three-source form);
- a pulled constant's load and copy.

fxc's 234-slot Sm3Long takes 7,720 dwords and fits.

## The card: PS 3.0 under a measurement HAL

The tree claims PS 2.0. For one run, a HAL built from this tree with its
limits edited (not committed) claimed the PS 3.0 list, as the Oland's
measurement did.

| Run | Edit | Result |
|---|---|---|
| 1 | `dx9_features` = the PS 3.0 list | GetDeviceCaps `D3DERR_NOTAVAILABLE` |
| 2 | + 4096 textures, `stencil_bits` 8 | refused; debug runtime: "PrimitiveMiscCaps should have MASKZ \| COLORWRITEENABLE \| BLENDOP \| FOGINFVF" |
| 3 | + MASKZ | that edit did not apply (line numbers moved); same complaint |
| 4 | + MASKZ, applied | accepted; debug runtime silent |

Haswell's misc caps lack MASKZ, though the draw carries a depth-write
state. H5f claims it once its own row shows z-writes off.

Run 4, boot 455 (`V9XD9-run4-ps30-claimed.TXT`), PixelShaderVersion
0xFFFF0300:

| Row | Result | What it shows |
|---|---|---|
| Sm3Outputs | PASS | inputs by semantic (H5a) |
| Sm3Flow | PASS | IF/ELSE/ENDIF/WHILE/BREAK, their JIP/UIP as recalled (H5b) |
| Sm3VposVface | PASS | vPos from g1.4-g1.7, vFace from g0.0 bit 15 (H5c) |
| Sm3Constants | PASS | pulled constants by `ld` (H5e2), c40 alone too |
| Sm3Limits | PASS | 24 nested dynamic ifs (both ways), 4 loops of 13 |
| Sm3LodDeriv | **FAIL**, red (the first check, derivatives) | see below |
| Sm3Temps | **FAIL**, D0A0A0 for D3A4A0 | see below |
| Sm3Long | **FAIL** | fxc's 234 slots green; the 512-slot program not drawn (size) |
| Ps20, Ps14, Ps13, Depth, Contexts, Vs20Outputs, Mip9, PoolZ9, Point9 | PASS | |
| Blend9, Bias9, Sampler9, Size9, Stencil9, Volume9 | FAIL | claimed for the measurement, not drawn: H5f |

Evidence for each H5 slice's recalled encodings:
- **Confirmed on the card:** the flow instructions' encodings and the
  channel-enable rules (Sm3Flow, Sm3Limits); the vPos and vFace payload
  offsets (Sm3VposVface); the `ld` layout and pulled-constant binding
  (Sm3Constants).
- **Not confirmed:** dsx/dsy, sample_l and sample_d.

**Sm3LodDeriv.** Red is its first check. The effect returns red when any
of these is off:
- ddx(vPos.x) = 1, ddy(vPos.y) = 1, ddx(vPos.y) = 0;
- ddx(obj.x) = 2/64, ddy(obj.y) = −2/64.

Which one fails is not known. The suspects are the Align16 dsy, the
`<2;2,0>` dsx, and the subspan layout they assume. The host model shares
whichever assumption is wrong. texldl and texldd come after it in the
effect and were not reached.

**Sm3Temps.** r11-r31 chained, read back through r31 and r12. The card
gives red and green three and four steps low; blue is exact. The host
model matches the interpreter on the same program. None of these explains
it, as worked out:
- a different TEXCOORD0 z or w;
- the final add dropped, or its swizzle lost;
- r12 read as any later temporary.

Unexplained. A probe that writes intermediate temporaries out is the
next step.

**Clean HAL back** (boot 456, SHA-256 3C501A1F…, PS 2.0 claimed, this
tree): V9XD9 `Result=PASS` (Ps20, Ps14, Ps13, Depth, Contexts,
Vs20Outputs); V9XD32 `Result=PASS`, T19 too. The pull binding and the
smaller triangle limit change nothing for 2.0 draws. LoadDebugRuntime is
0.

`build-host.ps1` and `run-checks.ps1` pass.

## Not covered

- Why Sm3LodDeriv and Sm3Temps fail (above).
- A kernel past 16,352 dwords: refused. The 512-slot Sm3Long needs either
  denser code (inputs kept, results written in place, an Align16 `mad`)
  or a larger kernel area.
- Spilling (thirteen or more live temporaries): refused, as in H5e1.
