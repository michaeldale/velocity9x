# ps_3_0 r12-r31 and c32-c223 on Haswell, within the registers (H5e1)

Date: 2026-12-10. Host only; nothing ran on the HD 4600. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5e, first half.

## The problem

ps_3_0 has 32 temporaries and 224 constants, against 2.0's 12 and 32.
- **Temporaries.** On Gen7.5 at SIMD8 a vec4 temporary is four GRFs.
  r0-r31 would be 128 GRFs, the whole register file, and r0-r11 already
  take g42-g89.
- **Constants.** The push block (g4-g19) holds 32 vec4s.

The Oland's lowering had registers to spare. Here neither file fits as
it stands.

H5e is cut in two:
- **H5e1 (this record):** what fits without any new hardware mechanism.
- **H5e2:** constants pulled from memory. It is needed for V9XD9's
  Sm3Constants (every fifth of c0-c220, and c223) and Sm3Long (all of
  c0-c223), which read more than 32 constants.

## What changed

`hsw_ps20.c`, 3.0 only. Below 3.0 both maps are the identity, so 2.0 and
1.x kernels are unchanged.

**Constants** (`v9x_hsw_ps20_const_map`):
- The constants a program reads, including a matrix's rows, take push
  slots 0 on, in ascending order.
- The build reads a constant from its slot.
- `v9x_intel_hsw_ps20_constants` fills the block by the same map, from
  the application's 224 or the shader's def.
- A program reading more than 32 is refused until H5e2.

**Temporaries** (`v9x_hsw_ps20_allocate`): r0-r31 share the twelve
four-register blocks of g42-g89 by live range, by linear scan. A range:
- starts at the first reference only when that is a write of all four
  components, unpredicated, outside every if and loop, in the main
  program;
- otherwise starts at 0, and the register is cleared at the kernel's
  start. The interpreter's registers start at 0, and a write that may not
  run leaves what was there.
- covers the whole program when a subroutine names it, since a call may
  come before the main program's first write.

Since no range starts inside a loop, one live into a loop already
overlaps everything live in its body. A first version stretched such
ranges to the loop's end. That could never change anything, so it was
removed.

More than twelve temporaries live at once is refused.

## What was measured

`test_intel_hsw_ps20.c` against the shared interpreter. The model's
GRFs now start as a pattern, not 0, as the card's hold whatever the last
thread left. Every earlier kernel still passes under that.

These match:
- H5a's r12 and c32 shaders, until now refusals;
- the Oland's 5e set:
  - high constants by def, an m4x4's rows c200-c203, inside a rep;
  - thirty distinct high constants;
  - r11-r31 each from the last;
- twelve temporaries live at once (thirteen is refused);
- the allocator's own cases:
  - a temporary first written inside a loop;
  - one first written in a divergent if;
  - one first written in part;
  - one read by a subroutine called before its first write;
- V9XD9's hand shaders:
  - Sm3Temps (r11-r31);
  - Sm3Constants' smallest case (`mov oC0, c40`);
  - Sm3Limits: 24 nested ifs, both ways, and four nested loops of 13
    (28,561 turns).

Planted bugs:

| Bug | Result |
|---|---|
| A write in an if or loop starts a range | caught (36) |
| A partial write starts a range | caught (16), once the partial test was added |
| Zero-start temporaries not cleared | caught (20), once the model's registers started as garbage |
| A block reused while its range is live | caught (129) |
| A matrix's rows not mapped | caught (refused) |
| Defs not placed in their slots | caught (1064) |
| The build reading the next slot | caught (873) |
| A subroutine's temporaries not whole-program | caught (32), once the call test was added |
| Thirteen blocks | caught (not refused) |

A "slots one along" bug in the shared map is equivalent: the build and
the block move together. It was replaced by the read-side bug above.

`build-host.ps1` and `run-checks.ps1` pass.

## Not covered

- **Spilling.** Thirteen or more live temporaries are refused. An fxc
  shader that uses r12-r31 usually has that many live, so this limit
  will bite. Spilling to scratch memory is a further hardware mechanism
  (scratch space in 3DSTATE_PS, data-port scratch messages). It is not
  planned yet.
- **More than 32 constants read.** Refused until H5e2.
- **The card.** Nothing here is new to the hardware; the push block and
  registers are H4's.
