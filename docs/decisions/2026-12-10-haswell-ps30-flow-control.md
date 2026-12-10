# ps_3_0 flow control and predication on Haswell, on the host (H5b)

Date: 2026-12-10. Host only; nothing ran on the HD 4600. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H5b. The Oland's equivalent, whose shaders this takes:
[`2026-12-06-ps30-flow-control.md`](2026-12-06-ps30-flow-control.md).
Two commits: the EU's flow instructions and their model (6e29f4a8), then
the lowering.

## What changed

**The EU side** (6e29f4a8):
- The encoder takes IF, ELSE, ENDIF, WHILE, BREAK and CONT. Each is a
  two-source instruction whose src1 immediate carries JIP (DW3 15:0) and
  UIP (31:16), signed, in 8-byte units.
- The opcodes, the fields and what each jump targets are recalled from
  Mesa's Gen7 code (`intel_hsw_eu.h` says so); none of them was read in
  the PRM.
- The model gains channel enables and a frame stack:
  - a jump is taken only when no channel stays on;
  - a loop's start is found from its WHILE, since Gen7 has no DO;
  - broken channels stay off through ELSE and ENDIF.

**The lowering** (`hsw_ps20.c`, `v9x_hsw_ps20_body`):
- **Decided at build time:** `if b#`, `callnz b#`, and a rep or loop's
  count (clamped to 0-255; a count of 0 drops the body). The kernel is
  described by the application's i# and b#, now in
  `struct v9x_hsw_ps20_desc`, with the shader's defi and defb over them.
  A change in them needs another kernel.
- **Dynamic conditions:** ifc, `if p0` and `callnz p0` set f0.1 (the
  compare of src0.x and src1.x, or p0's component) and IF on it. ELSE
  and ENDIF patch the jumps once their places are known.
- **Loops:** each loop's count sits in one dword of g121, one per nesting
  level, up to four. The count moves by scalar NoMask adds, as it is
  uniform. A predicated WHILE on "count above 0" closes the loop.
- **Breaks:** break, breakc and breakp emit BREAK, predicated for the
  conditional ones. Its JIP is the end of the innermost IF or loop
  holding it; its UIP is the loop's WHILE.
- **setp and predication:** setp writes 1.0 or 0.0 into p0 (g117-g120).
  A predicated instruction, texld included, writes each channel where
  p0's swizzled component (or its NOT) allows.
- **Calls** are inlined, up to four deep. The main program ends at its
  first label or ret.
- **texkill's minimum starts at 0** when the program kills, so a
  texkill some channels skip leaves theirs keeping the pixel.

Still refused: aL read or relative addressing (H5d), predicated texkill,
a ret inside a block.

## What was measured

`test_intel_hsw_ps20.c`, eight pixels in the EU model against the
shared interpreter:
- **The model's own flow control, on hand-built kernels:**
  - if/else by lane;
  - a loop with a predicated break and an IF inside it;
  - an IF no lane takes and one every lane takes;
  - a JIP that skips the else branch, which shows.

  Writing these exposed one model fault (sixteen channels enabled where
  SIMD8 has eight) and two test faults.
- **The Oland's 5b shaders, taken unchanged through a macro bridge, all
  match:**
  - if/else nested and divergent;
  - rep with breakc, a break in an if, and an inner rep;
  - setp, predicated writes (NOT too), `if p0`, call, and callnz on p0
    and on b0;
  - application i# and b# with defb;
  - fxc's ps_3_0 for V9XD9's Sm3Flow row, with b0 true and false;
  - fxc's Sm3Outputs.
- **Planted bugs:**
  - Caught: WHILE one short, a BREAK's JIP past its block, the count
    down by 2, GT compared as GE, setp inverted, the predicate's NOT
    ignored, and `if b#` inverted.
  - Not caught, and equivalent:
    - an IF with no ELSE jumping one short lands on its last
      instruction with no channel on, which does nothing, as on the
      hardware;
    - ENDIF's own JIP, which the model does not use. It stays a
      recalled value for the card.
- `build-host.ps1` and `run-checks.ps1` pass.

**No regression on the card.** The walker now emits every 2.0 and 1.x
kernel, and texkill's minimum starts at 0, so this HAL was swapped onto
the 4570 over the H4 one (boot 451, SHA-256 955D770F…; evidence
[`docs/probe/haswell-ps30-h5b-2026-12-10/`](../probe/haswell-ps30-h5b-2026-12-10/)):

- V9XD9 `Result=PASS` at PS 2.0, Ps20, Ps14, Ps13, Depth, Contexts and
  Vs20Outputs included;
- V9XD32 `Result=PASS`, T19 too.

No ps_3_0 ran: PS 3.0 is not claimed.

## Not covered

- **The card.** The jump encodings and Gen7's channel-enable rules meet
  the hardware in the measurement run after H5e.
- **Derivatives and implicit LOD under divergent flow.** D3D leaves them
  undefined; the model computes no level of detail.
- **Kernel size.** Inlined calls and the counters add instructions; a
  kernel past the cache's sixteen slots is refused.
