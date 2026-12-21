# GCN hardware vertex processing: DirectX 8 declarations

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`), Windows 98
SE, DirectX 9.0c (whose DX8 runtime 3DMark 2001 SE uses), boots 30 and 31.
Follows step 2 of
[`ati-gcn-hardware-vertex-processing.md`](../plans/ati-gcn-hardware-vertex-processing.md).
Evidence:
[`docs/probe/gcn-hwvp-dx8-declarations-2026-12-21/`](../probe/gcn-hwvp-dx8-declarations-2026-12-21/).

## What a DX8 title sends (boot 30)

Phase 0's run A build (measurement branch `gcn-hwvp-phase0`, 3570baee)
claims VS 1.1 and hardware T&L. With it installed, 3DMark 2001 SE's
main window showed "D3D Hardware T&L", and the default benchmark ran to
its result window in 9 minutes. The driver draws none of the hardware
path under that build, so the score is meaningless and is not recorded.
The core's V9XPS.LOG captured every CREATEVERTEXSHADER in full:

- **40 vertex shaders, eleven distinct declarations, all on stream 0.**
- Types: FLOAT1, FLOAT2, FLOAT3, FLOAT4 and D3DCOLOR. The longest
  declaration loads v0-v15 (FLOAT3, but v2 and v3 FLOAT2).
- No SKIP, CONSTMEM, EXT or tessellator token, and no second stream.
- The tokens match d3d8types.h's encodings as recalled:
  - `20000000` is STREAM(0);
  - `40TT00RR` is STREAMDATA, type TT into register RR;
  - `FFFFFFFF` is END.

## What changed

- **`v9x_vp_decl_parse_dx8`** (`d3d_vp.c`) turns the tokens into the
  element list DX9 declarations use:
  - Each STREAMDATA becomes an element at its running byte position in
    the stream, with usage `V9X_VP_USAGE_REGISTER` and the input register
    as its index.
  - SKIP and SKIPBYTES advance the position.
  - CONSTMEM registers are counted, not kept (step 4 needs them), and EXT
    is skipped.
  - Tessellator tokens are refused as not claimed. A missing END, a bad
    register, type or stream is invalid.
- **`v9x_vp_record`** keeps CREATEVERTEXSHADER, DELETEVERTEXSHADER and
  SETVERTEXSHADER, in the slots DX9's declarations use.
- **Every DDI 8 context**, not only DDI 9, gets the state.

The host tests use three of the measured declarations as sent, and the
recalled tokens no title sent. They failed against a stub (40 checks),
then passed.

## Regression run (boot 31, main ee086b4f)

- The release probes all pass.
- 3DMark 2001 SE's default benchmark ran to its score, **1923**, recorded
  and not compared.
- Each DDI 8 context's `vp-summary` read 0 refused, 0 without a slot and
  no valid declaration. With VS 0 the runtime sends FVF codes, so no
  declaration reaches the parser on a released build. The host tests are
  what exercise it.

## Not covered

- SKIP, SKIPBYTES, CONSTMEM and EXT tokens, and a second stream, on a
  real title.
- The constants a declaration loads, which a DX8 shader may rely on:
  they are counted only.
