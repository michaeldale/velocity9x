# ps_3_0 vPos and vFace on Haswell, on the host (H5c)

Date: 2026-12-10. Host only; nothing ran on the HD 4600. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5c. The Oland's equivalent, whose shaders this takes:
[`2026-12-06-ps30-flow-control.md`](2026-12-06-ps30-flow-control.md)
(slice 5c is recorded with it).

## What changed

`hsw_ps20.c` (`v9x_hsw_ps20_position_face`) makes vPos and vFace at the
kernel's start when the program reads them, from the thread payload as
Mesa's Gen7 backend does. The payload layout is recalled, not read in the
PRM:

- **vPos.** A SIMD8 thread is two 2x2 subspans. Their upper-left X and Y
  are words g1.4/g1.5 (first) and g1.6/g1.7 (second). The kernel emits
  `add(8) g122<1>:D g1.4<2;4,0>:UW 0x10101010:V` for X. Y is the same
  from g1.5 with `0x11001100:V`. A `mov` to float follows each.
  - The V immediates add 0 1 0 1 and 0 0 1 1 across each subspan, so the
    results are whole pixel numbers. That is D3D9's vPos, whose pixel
    centres are whole (the Oland measured this in slice 5c), so no
    half-pixel offset is added.
  - z and w read 0, as the interpreter's do.
- **vFace.** g0.0 bit 15 is set for a back-facing primitive. `and` with
  0x8000, `cmp.nz` into f0.1, and a select give −1.0 or +1.0 in g124.
  D3D9 promises only the sign.
- The misc file (vPos 0, vFace 1) is accepted as a 3.0 source, with
  negate and absolute modifiers and no relative addressing.
- Neither needs pipeline state: the payload carries both on every
  thread (recalled; the card run checks it).

The EU model (`hsw_eu_sim.c`) gains what these instructions use:
- typed regions, so word and byte sources are zero- or sign-extended
  from their byte offset;
- the packed V immediate (`V9X_HSW_EU_TYPE_IMM_V`, 110b), eight signed
  nibbles;
- integer `add` and `and`;
- conversion of integer sources to float.

Every earlier host test still passes on the changed model.

## What was measured

`test_intel_hsw_ps20.c`. The model's payload carries the two subspans at
(10, 20) and (37, 3), and g0.0's bit for the face. The interpreter gets
the same pixels and the face's sign. Each shader runs twice, once for a
front primitive and once for a back one. All match:
- the Oland's 5c shaders:
  - vPos whole, scaled, its fraction and through cmp;
  - vFace through cmp and if/else;
  - vPos, vFace and an input together;
- fxc's ps_3_0 for V9XD9's Sm3VposVface row (c0 the target's size).

Planted bugs, all caught:

| Bug | FAIL lines |
|---|---|
| X and Y offset vectors swapped | 32 |
| Y read from X's word | 48 |
| second subspan read as the first (vstride 0) | 56 |
| face sign inverted | 80 |
| vPos z/w read 1 | 32 |
| half a pixel added to Y | 50 |

A first try at the z/w mutation read g124, which is 0 when vFace is
unused, and so survived as an equivalent. It was replaced by the 1.0
read above.

`build-host.ps1` and `run-checks.ps1` pass.

## Not covered

- **The card.** The payload offsets (g1.4-g1.7, g0.0 bit 15) are
  recalled. V9XD9's Sm3VposVface row checks them in the measurement run
  after H5e.
- **No card run for this slice.** It changes nothing for 2.0 or 1.x:
  the new code runs only when a 3.0 program reads the misc file.
