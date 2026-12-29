# Pixel shader 3.0 on the HD 5450

Date: 2026-12-29. Step 5 of
[`ati-terascale-dx9.md`](../plans/ati-terascale-dx9.md).

## Decision

The HD 5000 to HD 7000 engine (not GCN) claims PixelShaderVersion 3.0 and draws
all that Direct3D requires with it. Trinity is unchanged but for one thing
below. Vertices stay on the CPU, so VertexShaderVersion stays 0.

- **Shader:** if, else, loop, rep, break, call and predication; vPos and vFace;
  explicit levels and gradients; dsx and dsy; `v#[aL]`; c0 to c223, i0 to i15,
  b0 to b15; r0 to r31.
- **States:** the five blend operations, the blend factor and the channel
  mask; depth, slope and level biases; borders, mirror-once, an address for
  each axis and anisotropy to 16; textures to 4096; a D24S8 depth buffer with
  one- and two-sided stencil; volumes to 256.
- **D24S8:** the chip keeps stencil in a plane of its own. It goes in the same
  block after the depth. Every clear of such a buffer is drawn by the 3D
  engine, where a plain depth buffer's whole clear stays with the DMA engine.
- **Programs of every DirectX version get the states**, among them D24S8,
  4096-texel textures and DirectX 7's Z bias, which was ignored before.
- **Trinity** shares the code that programs a sampler, so a level bias now
  reaches it. It has not run there.

## Measured

W9QI0DAD, HD 5450 (`1002:68F9`), Windows 98:

| Check | Boot 190 (2.0) | Boot 191 | Boot 192 |
|---|---|---|---|
| V9XD9 | PASS, 3.0's rows not claimed | FAIL: Blend9PsWrite, Sm3Flow, Sm3LodDeriv, Sm3LimitsLoop4 | PASS as a whole |
| V9XD32, default and `/bpp16` | PASS | PASS, T24 (D24S8) now runs | the same |
| dispbench DB3D8 Draw, `/quick` | 280 passed, 0 failed, 3 refused | not run | the same report, line for line |

The rows that ran for the first time and pass: Blend9, Bias9, Sampler9, Size9,
Stencil9, Volume9 and every Sm3 row. Still not claimed: float textures and
targets, and L16.

Merged with main, which had changed the shared Direct3D core, the card gave the
same verdicts again: boot 193, HAL
`41fea301e3c5fd8957957daf40ab27ed12ffa1b5f448d254b9c525a07961ebf3`.

**A loop needs a loop constant.** On boot 191 every loop ran no turns, while
ifs nested 24 deep were right. Small shaders narrowed it: `rep` of 1 and of 3,
with the count in the shader, added nothing; booleans and the code after a loop
were right ([report](../probe/terascale-ps30-hd5450-2026-12-29/V9XD9X-loops-boot191.TXT)).
Mesa's comment is that LOOP_START_DX10 ignores the LOOP_CONFIG registers, and
AMD's manual names no constant for it. Mesa still writes the constants at
start-up.
Writing SQ_LOOP_CONST_0 (4095 turns) made every loop right. That the chip read
a count of zero there is the likely reason, not a measured one.

**The channel mask is in the shader's order.** CB_TARGET_MASK is applied before
the target's channel swap, so red and blue change places under a translated
shader.

**vFace** above zero is the clockwise triangle, and **polygon offset** takes
GCN's units: Bias9 passes with them at 16 and 24 bits.

HAL SHA-256 of boot 192
`4b14c52e4d56c944e1cc0a4ca325933971d3c5d9008920472568ef38f7baa55c`, built from
an uncommitted tree with the source of this record's commit. Reports:
[V9XD9](../probe/terascale-ps30-hd5450-2026-12-29/V9XD9-boot192.TXT),
[V9XD9 of boot 191](../probe/terascale-ps30-hd5450-2026-12-29/V9XD9-boot191.TXT),
[V9XD32](../probe/terascale-ps30-hd5450-2026-12-29/V9XD32-boot192.TXT).

## On the host

The model runs a quad of four pixels with the branch stack, and holds each
program to the interpreter: 164 named programs, none refused, and 1,306 of
1,500 random 3.0 ones; the rest reached values that are not compared. The
longest took 22 KB of code and 28 registers. The random ones found two faults
in the translator, both fixed.

40 faults were put into the new code one at a time and 36 were caught. After
more tests, and two faults for what the card found, 41 of 42 are. The last,
a loop that does not size the stack, changes nothing: the test at the head of
every loop sizes it.

The model could not have found either fault the card did: it did not know of
the loop constant, and it does not draw to a target.

## Open

- No DirectX 9 game or 3DMark03 has run. That is step 6.
- No other card of the group has run it.
- V9XD9 reads a 16-bit back buffer and compares within 8 of 255.
- A plain `texld` of a projected or cube texture inside a branch the four
  pixels take differently may pick a wrong level: the pixels that stay out do
  not work out their coordinates.
- `texldd` on a cube or a volume is refused.
- A 3.0 draw sends 4 KB of constants with every batch. The cost was not
  measured.
