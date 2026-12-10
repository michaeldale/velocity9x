# DirectX 9.0c: DDI 9, shader model 2.0 and 3.0

Status: proposed 2026-12-06. Planning only. Nothing here has been built or
run. Each claim is marked as in
[`../specifications/ddi8-on-win9x.md`](../specifications/ddi8-on-win9x.md):

- **header**: read in a named header, line cited;
- **documented**: checked in linked public documentation; not measured here;
- **measured**: in a decision or probe named beside it;
- **tree**: today's code, file and line cited at `3abfa1f6`;
- **recalled**: from memory of public documentation or other drivers, not
  checked here. Every recalled claim is a premise to be settled at the
  step named, not a fact.

## Sources

| Short | What |
|---|---|
| DDK8 | `C:\everything\vmhal9x\d3dhal_ddk.h`, `ddrawi_ddk.h`: the DX9-era DDK copy DDI 8 was built from. It has the DDI 9 DP2 ops, GetDriverInfo2 types and format ops; it has no `D3DCAPS9` and no DDI 9 payload structs |
| MW | MinGW-w64 headers (path in `ddi8-on-win9x.md`): `ddk\d3dhal.h`, `d3d9caps.h`, `d3d9types.h` |
| VM | vmhal9x: DDI 8 only, "DDI 9" listed as to do (`README.md`). No help past DDI 8 |
| Wine | `dlls/wined3d/shader_sm1.c`, `dlls/d3d9/tests/visual.c`: what an implementation does, read and cited, not copied |
| Microsoft Learn | [Output Depth Register](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-registers-output-depth), [ps_2_0](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-2-0), [Shader Model 3](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-sm3): depth-output semantics, 16 PS 2.0 samplers, and the minimum 512 instruction slots for SM3; checked 2026-12-06 |

No DirectX 9 DDK documentation is on this machine. The Windows 98 DDK has
nothing on any of this.

## What the tree has

- **DDI levels per process** (tree, `d3d_core.c:243-249`): DDI 5, 6, 7, 8.
  `v9x_d3d_dp2_for_process` (`d3d_core.c:5035`) gives DDI 8 to a process
  that has loaded `D3D8.DLL` or `D3D9.DLL`, on an engine stamped
  `V9X_DD_ENGINE_CAP_D3D_DDI8` (`engine_abi.h:389`) that runs T&L or has
  `draw_shader`. `[Velocity9x.Direct3DDdi]` `=7` holds a program back.
- **Stamped today** (tree): Haswell, Sandy Bridge, Ivy Bridge
  (`hsw_hw16.c`), Gen3 (`gma950_hw16.c`), GT218 (`gt218_hw16.c`), the
  Oland (`oland_engine16.c`).
- **GetDriverInfo2** (tree, `d3d_core.c:9379`): `DXVERSION`,
  `GETD3DCAPS8`, `GETFORMATCOUNT`, `GETFORMAT`; every other type declined
  with `DDERR_CURRENTLYNOTAVAIL`. `D3DCAPS8` claims `PixelShaderVersion`
  1.1 and four stages where the engine has `draw_shader`, and
  `VertexShaderVersion` 0 always (`d3d_core.c:9248-9261`).
- **PS 1.1 core**, shared by every back end (tree): the parser
  (`d3d_ps11.c`, `include\velocity9x\ps11.h`), the shader table, constants
  and a 28-float wide vertex (`d3d_ps.c`, `d3d_ps.h:28-29`), and a
  host-only reference interpreter (`d3d_ps11_ref.c`) that V9XD32 also
  links to compute T19's expected pixels (`scripts\build-d3d32-probe.ps1`).
- **Per-ISA translators from the PS 1.1 IR**, each with a host model of
  the hardware: Gen7/7.5 EU (`hsw_ps11.c`, `tests\host\hsw_eu_sim.c`),
  i915 fragment program (`i9xx_ps11.c`, `i9xx_fs_sim.c`), GCN
  (`vi_ps11.c`, GCN 3 words rewritten for CI and SI, `gcn_sim.c`), NV50
  (`nv50_ps11.c`, `nv50_sh_sim.c`).
- **A programmable vertex stage** on one chip: Haswell's `hsw_vs.c`,
  generated per fixed-function state. The T&L device it drives is built and
  not offered: it measured slower than the runtime's transform on the
  i5-4570, 3DMark 2000 1558 against 2322 (measured,
  [`../decisions/2026-10-27-haswell-tnl-step6-d3d-device.md`](../decisions/2026-10-27-haswell-tnl-step6-d3d-device.md)).
  The GCN and GT218 plans left T&L out for that reason.
- **R500 fragment-program encoder** (`r500_fp.c`): MAD only, one colour
  program measured on the X1300 (tree header comment).

## 1. What the 9x DirectX 9 runtime needs from a driver

### Measured

- **The DX9 runtime already asks.** On the i5-4570 with DirectX 9.0c
  (4.09.00.0904), a DX9 program's runtime sends `DXVERSION` with `902`,
  then `GETD3DCAPS9` (type `10h`); declined, it asks the DX8 sequence and
  builds its device from `D3DCAPS8` (measured, boot 111,
  [`../decisions/2026-10-29-haswell-ddi8-step2.md`](../decisions/2026-10-29-haswell-ddi8-step2.md)).
  So every DX9 program today runs on DDI 8 caps, with PS 1.1 at most.
  It also means the `DDHALINFO_GETDRIVERINFO2` flag that `dd16.c` sets
  for DDI 8 is enough to be asked for `D3DCAPS9`; no further 16-bit
  change is expected (inferred from the same boot).
- What the runtime asks after a `GETD3DCAPS9` that is answered: not
  measured. Step 1 logs it.

### From the headers

- **GetDriverInfo2 types** (header, DDK8 `d3dhal_ddk.h:1417-1427`, MW
  `ddk\d3dhal.h:650-660`): `GETD3DCAPS9` 10h, `GETEXTENDEDMODECOUNT` 11h,
  `GETEXTENDEDMODE` 12h, `GETADAPTERGROUP` 13h,
  `GETMULTISAMPLEQUALITYLEVELS` 16h, `GETD3DQUERYCOUNT` 21h,
  `GETD3DQUERY` 22h, `GETDDIVERSION` 23h. 18h-20h are deferred-AGP types,
  18h and 19h marked "NT only".
- **`GETDDIVERSION`** answers `DD_GETDDIVERSIONDATA { gdi2, dwDXVersion,
  dwDDIVersion }` with `DX9_DDI_VERSION` = 4 (header, MW
  `ddk\d3dhal.h:603`, `:785-789`). **Recalled:** a DX9 runtime treats a
  driver that does not answer it as DX8-level. Step 1.
- **Queries** (header, MW `ddk\d3dhal.h:772-783`): a count, then one
  `D3DQUERYTYPE` per index. `D3DQUERYTYPE_EVENT` 8, `OCCLUSION` 9 (MW
  `d3d9types.h:308-309`).
- **`D3DCAPS9`** (header, MW `d3d9caps.h:317-404`): `D3DCAPS8`'s fields,
  then `DevCaps2`, `MaxNpatchTessellationLevel`, `Reserved5`,
  `MasterAdapterOrdinal`, `AdapterOrdinalInGroup`,
  `NumberOfAdaptersInGroup`, `DeclTypes`, `NumSimultaneousRTs`,
  `StretchRectFilterCaps`, `VS20Caps` and `PS20Caps` (`:299-312`: caps,
  dynamic and static flow-control depth, temps, and for PS instruction
  slots), `VertexTextureFilterCaps`, `MaxVShaderInstructionsExecuted`,
  `MaxPShaderInstructionsExecuted`, `MaxVertexShader30InstructionSlots`,
  `MaxPixelShader30InstructionSlots`. The struct's size is computed and
  checked against the runtime's `dwExpectedSize` in step 1, as DDI 8's 212
  bytes were.
- **DP2 ops new at DDI 9** (header, DDK8 `d3dhal_ddk.h:954-977`):
  `CREATEVERTEXSHADERDECL` 71 to `SETVERTEXSHADERFUNC` 76 (the DX8 vertex
  shader split into declaration and function), `SETVERTEXSHADERCONSTI` 77,
  `SETSCISSORRECT` 79, `SETSTREAMSOURCE2` 80, `BLT` 81, `COLORFILL` 82,
  `SETVERTEXSHADERCONSTB` 83, `CREATEQUERY` 84, `SETRENDERTARGET2` 85,
  `SETDEPTHSTENCIL` 86, `RESPONSECONTINUE` 87, `RESPONSEQUERY` 88,
  `GENERATEMIPSUBLEVELS` 89, `DELETEQUERY` 90, `ISSUEQUERY` 91,
  `SETPIXELSHADERCONSTI` 93, `SETPIXELSHADERCONSTB` 94,
  `SETSTREAMSOURCEFREQ` 95, `SURFACEBLT` 96. Payload layouts are in
  neither DDK8 nor MW; the Windows 10 SDK's `um\d3dhal.h` on this machine
  has them (step 0,
  [`../specifications/ddi9-on-win9x.md`](../specifications/ddi9-on-win9x.md)
  section 5).
- **Format operations new for DX9** (header, DDK8 `ddrawi_ddk.h:397-438`):
  `PIXELSIZE`, `CONVERT_TO_ARGB`, `OFFSCREENPLAIN`, `SRGBREAD`, `BUMPMAP`,
  `DMAP`, `NOFILTER`, `MEMBEROFGROUP_ARGB`, `SRGBWRITE`, `NOALPHABLEND`,
  `AUTOGENMIPMAP`, `VERTEXTEXTURE`, `NOTEXCOORDWRAPNORMIP`. The comment on
  `VERTEXTEXTURE` (800000h) says the format "cannot be used by vertex
  texture sampler", the opposite of its name; which reading the runtime
  takes is a step 5 question. Float formats `R16F` 111 to
  `A32B32G32R32F` 116 (MW `d3d9types.h:856-859` and neighbours).
- **Shader tokens** (header, MW `d3d9types.h`): versions
  `D3DPS_VERSION(major, minor)` = `FFFF0000h | major << 8 | minor`,
  vertex `FFFE...` (`:646-647`): PS 2.0 `FFFF0200h`, 2.x `FFFF0201h`,
  3.0 `FFFF0300h`. From 2.0 every instruction token carries its length in
  bits 27:24 (`D3DSI_INSTLENGTH`, `:371-372`), which 1.x lacks. New
  register types: `CONSTINT` 7, `COLOROUT` 8, `DEPTHOUT` 9, `SAMPLER` 10,
  `CONSTBOOL` 14, `LOOP` 15, `MISCTYPE` 17 (vPos, vFace), `PREDICATE` 19
  (`:542-554`). New opcodes include `CALL` 25, `LOOP` 27, `DCL` 31, `IF`
  40, `BREAKC` 45, `DSX` 91, `TEXLDL` 95 (`:401-457`). Texture type in
  `DCL` bits 30:27 (2D, cube, volume; `:487-495`). Destination modifiers
  add partial precision and centroid (`:513-516`).

### Recalled, to be settled

1. **The 9x runtime serves DDI 9 at all.** Vendors shipped Windows 98/ME
   drivers exposing PS 2.0 and PS 3.0 under DirectX 9.0c (recalled: ATI's
   and NVIDIA's last 9x drivers). Not checked here. Step 1 settles it on
   our driver; reading a period 9x DX9 driver's GetDriverInfo2 handler, as
   [`intel-xp-miniport-disassembly.md`](intel-xp-miniport-disassembly.md)
   did for another question, is the fallback if step 1 stalls.
2. **Claiming PS 2.0 means accepting every PS 1.x.** The runtime validates
   a `ps_1_4` against the claimed version and hands it to the driver
   (recalled). So PS 1.2, 1.3 and 1.4 (phases, `texld`/`texcrd`, `bem`,
   `cmp`, `dp4`, `texreg2rgb`, `texdp3`, `texm3x3`, `texdepth`), which
   `ddi8-on-win9x.md` section 6 lists as refused, become required.
3. **Software vertex processing runs `vs_2_0` and `vs_3_0` on the CPU**
   in the DX9 runtime, and sends the driver transformed vertices
   (recalled). If so, PS 2.0 and 3.0 can ship with
   `VertexShaderVersion` 0, as DDI 8 did. How the runtime maps `vs_3_0`
   outputs onto a `ps_3_0`'s semantic inputs when it transforms is not
   known: an FVF with eight coordinate sets, or a declaration. Step 4.
4. **Applications read PS 3.0 with VS 0 as not SM3.** Many titles test
   both versions from `GetDeviceCaps`, which reports the HAL's caps, not
   the software processor's (recalled). If so, SM3 titles need a hardware
   vertex stage, which on Haswell measured slower than the CPU. Step 4
   measures what the chosen tests do.
5. **What the 9x DX9 runtime lacks.** From the header, the NT-only types
   (18h, 19h). Recalled, unchecked: no Direct3D 9Ex (Vista, WDDM); later
   D3DX9 DLLs (`d3dx9_NN.dll` from 2006-2007 on) and some titles'
   installers refuse Windows 98 regardless of the driver. These limit the
   test set (section 4), not the driver.

## 2. Which silicon can do what

Shader model per chip is **recalled** (vendors' published DirectX levels),
not measured, unless a decision is named. "Work" is what this tree would
need beyond today's PS 1.1 translator.

| Family (tree) | Chips | SM, recalled | What exists | Work for SM2/SM3 |
|---|---|---|---|---|
| GCN (`d3d_vi.c`) | Oland, Mullins, Carrizo | SM3 and up | PS 1.1 translator, DDI 8 on the Oland, `gcn_sim.c` (one lane) | PS 2.0/3.0 lowering to GCN 3 words; exec-mask branches and loops; quad model in `gcn_sim.c` for derivatives; more CI/SI rewrite rows; VS later |
| Intel Gen6/7/7.5 (`d3d_hsw.c`) | HD 2000-4600 | SM3 and up | PS 1.1 kernels, `hsw_vs.c`, `hsw_eu_sim.c`, DDI 8 on all three | SIMD8 PS with structured flow control (if/else/while); Gen6's MRF variant (`v9x_intel_ivb_ps11_build` precedent); kernel region past 768-byte slots |
| Intel Gen3 (`d3d_i9xx.c`) | GMA 900, 950, 3100, 3150 | PS 2.0, no hardware VS | PS 1.1 to fragment program, `i9xx_fs_sim.c`, DDI 8 | ps_2_0 maps near one-to-one: the fragment program's limits (64 ALU, 32 texture, 4 indirections, 16 temps, 32 constants) are ps_2_0's (recalled for ps_2_0; the i915 side from [`gen3-ps11-pixel-shaders.md`](gen3-ps11-pixel-shaders.md)). SM2 only |
| Intel Gen4/G4x (`d3d_g4.c`) | X3100, 4500 | X3100 SM3 by Intel's drivers, G4x SM4 | `g4_eu.c`; alpha+Z hang and 128K flips parked | after Gen6/7; the parked hangs first |
| ATI R5xx (`rv515_3d.c`) | X1300 | SM3 (PS 3.0 with flow control, no vertex texture fetch) | `r500_fp.c`, MAD only | full R500 US encoder (ALU ops, flow control); R300 VAP vertex programs for VS |
| ATI RS690 (`d3d_rs690.c`) | X1200 | SM 2.0b, R400-class fragment unit | no PS 1.1 | an R300-style fragment encoder; `r500_fp.c` does not carry |
| ATI R6xx/Evergreen/Cayman (`d3d_r6.c`, `d3d_eg.c`) | HD 2400-6950, HD 7470, HD 7660D | SM4/SM5 | `eg_shader.c`, `cm_shader.c`, `r6_shader.c` for fixed function; no PS 1.1 | a VLIW clause compiler (ALU/TEX/CF clauses, bundle packing): the largest compiler cost here |
| NVIDIA NV50 (`d3d_nv50.c`) | G96, GT218 | SM4 | PS 1.1 translator, `nv50_sh_sim.c`, DDI 8 | PS 2.0/3.0 lowering; no card on hand (below) |
| ATI RV280 | 9200/9250 | PS 1.4 | | out of scope (DX8.1 silicon) |

Every row above Gen3 is SM3-capable silicon by recall; none has run a
shader beyond PS 1.1 here.

## 3. Order

### Which family first: GCN on the Oland

- The Oland is in the i5-4570 (W9QI5A83) on the LAN, Michael's machine,
  DDI 8 stamped since 2026-11-17
  ([`../decisions/2026-11-17-oland-draw-shader-ddi8.md`](../decisions/2026-11-17-oland-draw-shader-ddi8.md)).
  No remote owner to schedule.
- GCN is a scalar, per-lane ISA with an exec mask: SM3's `if`, `loop`,
  `rep`, `break` and predication lower to compares, `s_and_saveexec` and
  branches, without the vec4 packing Gen's align16 or Evergreen's VLIW
  slots need (recalled ISA model; the encoder's coverage is in
  [`ati-gcn-ps11.md`](ati-gcn-ps11.md)).
- One translator serves three chips through the CI/SI rewrite
  (`v9x_cik_shader_from_vi`, `v9x_si_shader_from_vi`): Mullins and
  Carrizo follow without a new back end.
- The alternative is Intel Gen7.5 on the same i5-4570's HD 4600, which
  has the only vertex-stage code (`hsw_vs.c`). It is hidden while the
  Oland card is fitted. It goes second, with Ivy Bridge and Sandy Bridge,
  as step 6 below. If Michael prefers Intel first, steps 0-2 do not
  change.

### The layering

```
 DP2 (DDI 9 records)                        GetDriverInfo2
   decl/func, consts I/B, RT2, scissor,       caps 9, DDI version,
   queries, stream source 2                    formats, queries
          |  V9X_D3D_ENGINE_OPS (draw_shader grows; append-only)
          v
 Shader core, pure C, host-tested (src\display32\d3d\):
   token parser for vs/ps 1.x-3.0 -> validator against the claimed caps
   -> one IR with control flow -> reference interpreter (host + V9XD9)
          v
 Per-ISA lowering (src\chipsets\...): GCN first, then Gen EU, Gen3
```

The parser, validator, IR and interpreter know no chip and include no
Windows or DDK headers, as the portable core must not
([`../specifications/win9x-driver-boundaries.md`](../specifications/win9x-driver-boundaries.md);
`d3d_ps.h` keeps its own state numbers for the same reason). When DDI 9
lands, that spec's Direct3D paragraph gains a line for it. Each back end
reads the IR and reports what it refuses, and the caps claim only what
the engine's lowering accepts (the DDI 8 rule). The IR is new: the PS 1.1
IR has no flow control, no integer or boolean constants and no
addressing, so it is lowered into the new IR rather than extended in
place. The PS 1.1 back ends keep working from the 1.x subset until they
are moved over.

### Steps

Each step names its gate. A step that touches code ends with
`run-checks.ps1` green; a hardware claim ends in a decision record.

0. **Desk: `docs/specifications/ddi9-on-win9x.md`.** As `ddi8-on-win9x.md`
   was for DDI 8: every DDI 9 payload from MW `ddk\d3dhal.h`, `D3DCAPS9`
   field by field and which DDI 8 field each comes from, the token format
   for 1.2-3.0 and each instruction's semantics (Microsoft Learn's asm
   reference; Wine's `shader_sm1.c` tables as the cross-check). Each line
   marked by source. No code.
   Done 2026-12-06:
   [`../specifications/ddi9-on-win9x.md`](../specifications/ddi9-on-win9x.md).
   Its section 7 lists twelve questions for steps 1, 2, 4 and 5; the
   largest is where a driver writes a query response (question 7), which
   no local header shows.

1. **DDI 9 handshake, shaders unchanged (Oland).** Answer `GETDDIVERSION`,
   `GETD3DCAPS9` (PS 1.1, VS 0, one render target, as DDI 8 claims),
   `GETD3DQUERYCOUNT`/`GETD3DQUERY` (`EVENT` only), and one adapter group;
   decline extended modes and multisample levels if the runtime accepts
   that. Walk the DDI 9 records a software-vertex-processing program
   sends; log every GetDriverInfo2 type and per-op counts, as DDI 8's
   step 2 did.
   - Who gets it: an object whose runtime sent `DXVERSION` `902`, on an
     engine stamped with a new `V9X_DD_ENGINE_CAP_D3D_DDI9` (an ABI
     change to `engine_abi.h`; agreed before it goes in). DX8 programs
     keep DDI 8. No INI key (`no-gated-defaults-dev-driver`).
     As built (2026-12-06): an appended `ddi9` field in the 32-bit
     `V9X_D3D_ENGINE_OPS` that only the Oland's ops set, not a cap bit,
     because every `engine_caps` bit is taken and the ati 16-bit image
     had 3 bytes of `_TEXT` left; no shared-ABI change. Queries are
     answered with a count of 0, not `EVENT` (the spec's section 2 says
     why). `=8` in `[Velocity9x.Direct3DDdi]` holds a DX9 program at
     DDI 8.
   - Host test: `test_d3d_caps9.c`, the `D3DCAPS9` builder against
     `D3DCAPS8`'s.
   - Gate: V9XD32 T17's D3D9 caps read back as written; T1-T19 pass
     unchanged; 3DMark 2001 SE still completes (a DX8 program, so it
     checks DDI 8 was not disturbed); one DX9 program (step 7's own test)
     draws.
   - Settles premise 1 and whether `EVENT` is enough for the runtime's
     own Present throttling.
   - **Run 2026-12-06, boots 342-346**
     ([`../decisions/2026-12-06-ddi9-step1-handshake.md`](../decisions/2026-12-06-ddi9-step1-handshake.md)).
     The runtime asks `GETD3DCAPS9` (304 bytes) and `GETDDIVERSION`;
     answered 4, it offers no HAL at all, with no query or with `EVENT`
     claimed. Declined, it falls back to DDI 8, and V9XD9 and V9XD32
     pass. The tree ships with `V9X_D3D_DDI9_VERSION_CLAIMED 0`. Premise
     1 is half settled: the runtime asks, but what a DDI 9 driver must
     also provide is unknown.
   - **Then (boots 347-353)**, found with the DirectX 9 debug runtime
     (`../decisions/2026-12-06-ddi9-step1-requirements.md`). A DDI 9
     driver must claim stream offsets, dynamic textures and the scissor
     test, and return an empty `[dwCommandOffset, dwErrorOffset)` span
     when it writes no response. With them, version 4 is claimed by
     default: V9XD9 draws and scissors right at DDI 9, V9XD32 passes, and
     premise 1 holds. 3DMark 2001 SE (a DX8 program, so DDI 8) then
     completed all 21 tests on the same set, boot 353: 5558, recorded not
     compared, vsync setting as left on the machine. Step 1's gate is met;
     no DirectX 9 title beyond V9XD9 has run.

2. **The shader core, on the host only.**
   - Parser for vs/ps 1.0-3.0 tokens, length-checked from 2.0 by bits
     27:24, refusing what the claimed version does not allow.
   - The IR: registers by file, write masks, swizzles, modifiers,
     structured flow control (`if/else/endif`, `loop/rep/endloop`,
     `break(c)`, `call/ret`), predicate, integer and boolean constants,
     `aL` and `a0` addressing, colour and depth outputs. Validate
     `oDepth` writes against the shader version's rules (documented,
     Microsoft Learn's Output Depth Register).
   - The reference interpreter: fp32, a 2x2 quad so `dsx`/`dsy` and the
     implicit LOD of `texld` have a meaning, a sampler callback as
     `v9x_ps11_ref` has. Return shader depth and whether it was written,
     so the test harness can distinguish it from interpolated depth.
   - Golden tests: hand-assembled token streams (no shader compiler on
     the host or in Windows 98), each with its source as a comment and its
     expected output worked by hand from the spec note, then the PS 1.1
     corpus of `test_d3d_ps11.c` run through the new path with identical
     results. Per the project rule, a failing test first where a rule is
     added.
   - Progress (2026-12-06):
     - 2a, the parser (`include\velocity9x\shader9.h`, `d3d_shader9.c`),
       is done.
     - 2b, the interpreter (`d3d_shader9_ref.c`, with runtime-free maths
       in `d3d_sm_math.c`), runs 2.0/2.x/3.0 pixel shaders over a quad.
       Its golden tests are worked from the Microsoft Learn pages
       recorded in the spec's section 6.
     - 2c: 1.0 and 1.1 pixel shaders run through the new core by the PS
       1.1 rules. All 20 programs of the PS 1.1 translators' corpus
       (`test_vi_ps11.c`) give exactly `v9x_ps11_run`'s pixels and kills
       (`test_d3d_shader9_ps11.c`); a deliberately broken texcoord clamp
       was caught by two of them.
     - Not yet: 1.2-1.4, vertex shaders, and the validator against
       claimed caps.

3. **PS 2.0 on GCN, host.** Lower the IR to GCN 3 words beside
   `vi_ps11.c`: 12 temps, 32 constants, 16 samplers, 8 coordinate sets,
   `texld/texldp/texldb`, `rcp/rsq/exp/log/pow/nrm/sincos` (GCN has
   transcendental VOP1 ops; their precision against PS 2.0's is a
   question for the spec note). Extend `gcn_sim.c` to a quad for
   derivatives and to exec-mask branches before step 4 needs them. Gate:
   every golden test agrees with the interpreter in `gcn_sim.c` within a
   stated tolerance; CI/SI rewrites checked against LLVM's tables as the
   PS 1.1 work did.

   - Lower `oDepth` to a GCN depth export and carry depth-write metadata
     to the draw path. Host tests check the exported value as well as
     colour; step 4 proves its effect on depth testing.
   - Define kernel storage against the advertised instruction limits,
     including expansion during lowering, alignment and shader epilogues.
     SM3 requires at least 512 instruction slots (documented, Microsoft
     Learn's Shader Model 3), not 512 native instructions. Use a justified
     upper bound or allocation from the compiled size, with explicit
     capacity checks and cache allocation/eviction rules. Gate: valid
     shaders at the claimed limits, including expensive lowering patterns,
     compile and fit; capacity failures cannot overwrite another kernel.
   - Progress (2026-12-06):
     - 3a, ps_2_0 without flow control, is done on the host:
       `vi_ps20.c` (`include\velocity9x\vi_ps20.h`). Every 2.0
       instruction and register file, `texld/texldp/texldb` on 2D and
       cube samplers, `texkill`, and `oDepth` as an MRTZ export
       (`info.depth`). The documented special cases are lowered
       explicitly: log 0, pow of 0, nrm of a zero vector, rsq of |x|,
       and sincos in revolutions.
     - `test_vi_ps20.c` holds 18 programs to the interpreter in
       `gcn_sim.c`, over two quads' pixels. oC0 must agree within 2^-12
       (2^-10 for transcendentals) and the export within FP16's
       precision. Kills, depth, and each lookup's sampler, coordinates
       and bias must match. Each program goes through the GCN 2 and
       GCN 1 rewrites, and its size is held to `info.words`.
     - Six deliberate breaks of the lowering were each caught once the
       sixteen-sampler program also read a window that was already
       loaded: the log clamp, legacy multiply, nrm clamp, sincos scale,
       destination aliasing, and descriptor windows.
     - New opcodes (`v_exp/log/rsq/sin/cos_f32`, `v_mul_legacy_f32`,
       `image_sample_b`) are checked against LLVM's
       `VOP1/VOP2/MIMGInstructions.td` for GCN 1-3.
     - Constants (same day): the SGPRs preload 22 constants. Beyond
       that, constants are loaded into reused 4-SGPR windows before
       each instruction that reads them, the least recently needed
       replaced, never one the same instruction reads. At least five
       windows are always left, an m4x4's rows plus a constant src0.
       All 32 constants with all 16 samplers and fog build and match
       the interpreter (21 programs now, the largest 1,098 words), so
       nothing ps_2_0 allows is refused for SGPR room. Replacing the
       wrong window, or loading the wrong constant into it, was caught.
       The model does not time loads, so a missing s_waitcnt after a
       window load would not show.
     - Limits found:
       - Sixteen samplers fit only by reloading descriptor windows.
       - rcp of -0 gives -infinity where the interpreter gives
         +infinity.
       - Hardware transcendental precision is unmeasured; the model
         computes them in double.
     - 3b, the model, is done: `gcn_sim.c` runs a pixel or a quad.
       - Each VALU, VINTRP, MIMG and EXP instruction runs per lane under
         EXEC. A compare writes one bit per lane, 0 for a lane EXEC
         lacks. `v_cndmask` and `v_addc` read their own lane's bit.
       - The scalar side has what structured flow control needs:
         `s_and_saveexec_b64`, `s_and/or/xor/andn2_b64`,
         `s_add/sub_u32`, `s_cmp_*_u32` into SCC, and `s_branch` with
         the SCC, VCC and EXEC conditional branches.
       - `test_gcn_sim.c` runs if/else, a uniform loop, a divergent
         loop and a vccz skip by hand. The GCN 1/2 numbers are from
         LLVM's `SOPInstructions.td` and pinned in
         `test_cik_shader.c`; the logical SOP2 ops sit two higher there.
       - `test_vi_ps20.c` now runs each quad as one program, with a
         helper lane in the second. Each 2D lookup's implicit
         derivatives, read from all four lanes' addresses as the
         hardware reads them, must equal the interpreter's (320
         lookups). Removing `s_wqm_b64` from the lowering was caught,
         by the derivatives and by the helper's missing lookups.
       - The model tests were written after the model code. The
         refactor itself was held by the existing tests, which passed
         unchanged.
       - Not modelled: cross-lane reads (`ds_swizzle_b32`, which
         explicit `dsx`/`dsy` will need on GCN 1, where DPP does not
         exist) and load latency. Cube derivatives are taken after the
         face projection, which the interpreter does not model, so
         they are not compared.
     - Not yet: kernel storage, oC1-oC3, and anything on a card.

4. **PS 2.0 on the Oland, then PS 3.0.**
   - The wide vertex grows from 28 floats to eight four-float coordinate
     sets; the clipper and every PS 1.1 back end take the new layout.
   - Before claiming PS 2.0, carry all 16 sampler bindings and 32 float
     constants from DP2 through per-context storage, state updates, the
     draw ABI and GPU descriptor/constant uploads. Today's context holds
     four bindings and eight constants (`d3d_internal.h:325-330`), and
     `d3d_core.c:5551-5559` ignores shader stages above 3 (tree). Sampler
     bindings must be independent of the eight coordinate sets. Gate:
     V9XD9 samples `s15` using `c31`, changes both between draws, and
     alternates contexts to detect dropped updates or leaked state.
   - Wire shader-written depth into the GCN depth-buffer state, including
     the depth-export enable and depth-test ordering required by the ISA.
     `oDepth` replaces interpolated depth for testing (documented,
     Microsoft Learn's Output Depth Register). Gate: overlapping geometry
     whose shader depth reverses visibility, depth writes on and off, and
     alternating shaders with and without depth output. Expected visibility
     is worked by hand; colour-only interpreter agreement is insufficient.
   - Once those paths pass, claim PS 2.0 in `D3DCAPS9`; `D3DCAPS8` stays
     1.1. PS 1.2-1.4 go through the new core before that claim (premise 2).
   - Gate for PS 2.0: V9XD9 rows (step 7) pass; 3DMark03's Pixel Shader
     2.0 test and Game 4 run if a working 3DMark03 package exists (section
     4).
   - Slices (2026-12-06):
     - 4a, host: the core's pure PS 2.0 pieces (`d3d_ps9.c`).
       - A shader table for ps_2_0 programs, parsed by `v9x_sm_parse`.
       - 32 constants and 16 sampler stages.
       - A wide vertex with v0, v1, t0-t7 and the fog factor.
       - The wide clipper taking a float count, so PS 1.1's 28-float
         vertex and back ends stay as they are. This departs from the
         first bullet, which grew the shared vertex: every PS 1.1 engine
         would change with no card run for most of them.
     - 4b, core wiring: on a DDI 9 context, ps_2_0 creates go to the
       new table and SETPIXELSHADERCONST reaches c31. Texture stage
       states reach sampler 15, apart from the coordinate sets. A new
       engine hook (`draw_shader9`, appended) gets a draw record; with
       no hook, draws are counted and dropped.
     - 4c, Oland: `d3d_vi.c` implements the hook with `vi_ps20.c`
       (through the GCN 1 rewrite), uploads the descriptor and constant
       tables, and caches kernels by serial.
     - 4d, card: the V9XD9 rows of the bullets above (s15 with c31
       changing between draws, alternating contexts, shader depth).
     - 4e: PS 1.2-1.4 through the new core, then the caps claim.
     - Progress (2026-12-06): 4a is done on the host.
       - `d3d_ps9.c` has the ps_2_0 shader table, the 32 constants and
         the 45-float wide vertex. Each table entry holds 160 parsed
         instructions (about 15 KiB); how many entries the HAL keeps is
         4b's choice.
       - `v9x_r3d_clip_wide_floats` clips any vertex width up to 48
         floats. The 28-float entry points call it, and the existing
         clip tests pass unchanged. A new test holds the 45-float cut
         to the 28-float one.
       - Recalled, not checked: that a t register of a pre-transformed
         vertex reads its stage's TEXCOORDINDEX set, as the PS 1.1
         path assumes. 4d's card run should settle it.
       - Nothing in the HAL uses `d3d_ps9.c` yet.
     - Progress (2026-12-06): 4b is wired, built, and not run.
       - On a DDI 9 context, a CREATEPIXELSHADER whose version token is
         2.0 or later goes to a 16-slot 2.0 table; 1.x keeps its own.
         SETPIXELSHADERCONST also fills c0-c31, and texture stage states
         reach samplers 0-15.
       - That state sits in a side array indexed by the context's slot.
         In the context, its 1.5 KiB pushed two functions that hold a
         context on the stack past the 2 KiB frame limit.
       - A draw under a 2.0 shader gathers 45-float vertices. It cuts
         to a viewport smaller than the target, and table fog goes into
         the vertex. The draw goes to the new `draw_shader9` engine hook,
         appended to the ops, with r3d.h's `V9X_R3D_SHADER9` record.
       - No engine sets `draw_shader9` yet, so such draws are counted
         (`ps9-summary` in V9XPS.LOG) and not drawn. Points and lines
         under a 2.0 shader are counted undrawn.
       - The caps still claim PS 1.1, so the runtime should send no 2.0
         shader until 4e. The HAL builds, and its parser and `d3d_ps9.c`
         are host-tested; the core wiring itself has no host test and
         has not run on a card.
     - Progress (2026-12-06): 4c is built and not run.
       - The Oland's `draw_shader9` builds and caches `vi_ps20` kernels
         by serial and draw state, rewritten for SI. It fills one table
         (each declared sampler's T#/S#, c0-c31, fog colour, alpha
         reference) and draws through `v9x_vi_3d_tl_draw` with
         `si_shader.h`'s new wide9 VS. That VS reads 12 quads from a
         192-byte vertex into 11 parameters. `vi_3d.c` is unchanged.
       - To fit the PS 1.1 draw interface, `vi_ps20` now takes one
         table pointer (two user SGPRs). It computes the constant
         table's address with `s_add_u32`/`s_addc_u32`; the model and
         the GCN 1/2 rewrite gained `s_addc_u32`. SI's number (4) is
         from LLVM's verbatim line; GFX8's only from a summary.
       - It also gained the alpha test and unbound samplers, which read
         (0, 0, 0, 1). The core's vertex grew to 48 floats (three of
         padding).
       - Host: 24 programs match the interpreter. Breaking the alpha
         test's reference and the unbound handling was caught.
       - Refused, counted: shaders writing oDepth (no Z-export state
         yet), and samplers whose dcl type differs from their texture.
       - To run on the card the caps must claim PS 2.0. The plan puts
         that claim at 4e, after PS 1.2-1.4; 4d needs it sooner, at
         least on the Oland. Not decided.
     - Progress (2026-12-06): 4d started on the card, with PS 2.0
       claimed on the Oland now, before PS 1.2-1.4 (Michael's call).
       Record: `docs/decisions/2026-12-06-ps20-on-the-oland.md`.
       - The claim alone disabled the HAL. The debug runtime requires
         the driver-only `D3DPMISCCAPS_FOGINFVF`, now claimed with PS
         2.0. `D3DFVF_FOG` vertices are refused and logged, because
         where the fog value sits is not documented.
       - V9XD9 PASS on boot 355: c31 changed between draws and s15 with
         its texture swapped draw exact through `draw_shader9` (8
         triangles, 0 dropped). V9XD32 PASS; 3DMark 2001 SE completed
         all 21 tests (5544).
       - Shader depth works on the card: the draw sets Z_EXPORT_ENABLE
         and SPI_SHADER_Z_FORMAT 32_R for an oDepth program. V9XD9's
         depth rows (shader depth reversing visibility, writes off,
         alternating with a no-depth shader) pass. A control HAL with
         the export state off reads vertex depth in the same rows, so
         the rows tell the two apart. One earlier control run is
         unexplained (in the record).
       - Two devices at once pass: c31 and s15 changes on one never
         reach the other across seven alternating draws (V9XD9
         Contexts rows).
       - Still owed for 4d: the `D3DFVF_FOG` layout, and games and
         3DMark03 under PS 2.0.
     - Progress (2026-12-06): 4e's PS 1.4 goes through the new core.
       - The interpreter runs 1.4 by the rules in ddi9-on-win9x.md
         section 6. vi_ps20.c lowers it: source modifiers go into
         scratch VGPRs, results are shifted then saturated or held to
         max1x, and texld, texcrd, texdepth, bem, phase and cnd are
         covered. A co-issued pair must write different channels.
       - A DDI 9 `ps_1_4` create goes to the 2.0 table. The record
         carries each stage's bump matrix; the Oland takes a stage's
         cube type from its texture. The caps answer
         PixelShader1xMaxValue 8, while 1.1 on vi_ps11 still holds to
         [-1, 1] (a known mismatch).
       - Host: 30 programs match the interpreter, six of them 1.4.
         Breaking the hold, the shifts, bias, bem, phase, the _dz
         divisor-0 case or pair ordering was caught.
       - On the card, V9XD9's `Ps14` row passes (stage chosen by the
         destination register, _x2, application constant). Everything
         else in 1.4 has been run only against the interpreter on the
         host. Record: the 1.4 section of
         `docs/decisions/2026-12-06-ps20-on-the-oland.md`.
       - Still owed for 4e: PS 1.2 and 1.3 through the new core, and a
         1.4 game or benchmark on the card.
     - Progress (2026-12-06): PS 1.2 and 1.3 go through the new core.
       - The interpreter now has the rest of 1.1-1.3: texreg2ar, gb and
         rgb, texm3x2pad, tex and depth, texm3x3, and texdp3(tex). It
         holds every 1.x constant to [-1, 1] (registers page).
         Semantics are in ddi9-on-win9x.md section 6.
       - vi_ps20.c lowers 1.1-1.3 with texture registers t0-t3, using
         1.4's modifier and shift/hold machinery. It adds two pad VGPRs
         (122 in all), a luminance block in the table, and projected
         stages in the descriptor. The shader9 record carries luminance
         and projected.
       - DDI 9 1.2 and 1.3 creates go to the 2.0 table; 1.1 stays on
         the 1.1 table and vi_ps11, so the PixelShader1xMaxValue
         mismatch remains for 1.1 alone.
       - Host: 40 programs match the interpreter, ten of them 1.1-1.3.
         Fifteen mutations, one per new path, are each caught.
       - Card: V9XD9's `Ps13` row (tex, texreg2ar, shift, constant)
         passes, with the other rows. The rest of 1.1-1.3 has been
         checked only against the interpreter on the host.
       - Still owed for 4e: 1.x games or benchmarks on the card, and
         moving 1.1 to the new core (which would end the range
         mismatch, but move 3DMark 2001 SE's measured shaders).
   - PS 3.0: flow control, `vPos`, `vFace`, `texldl`, `texldd`, 224
     constants. Extend the full constant path, including integer and
     boolean DP2 updates, and test `c223`, context isolation and depth
     output through flow control. Exercise maximum-size kernels and cache
     replacement on hardware before claiming PS 3.0. Measure premises 3
     and 4: what a `vs_3_0`/`ps_3_0` pair under software vertex processing
     sends the driver, and whether the
     chosen tests take an SM3 path with VS 0. The answer decides step 5.
     - Measured (2026-12-06,
       [`2026-12-06-sm3-swvp-measurement.md`](../decisions/2026-12-06-sm3-swvp-measurement.md)),
       premise 3: the runtime runs vs_3_0 and sends a declaration.
       POSITIONT FLOAT4 comes first, then each output as a FLOAT4 under
       its semantic (TEXCOORD0-7, COLOR0-1 as FLOAT4), stream 0, 176
       bytes. No FVF describes that, so the core drops it today. The
       ps_3_0 arrives with its comments removed. So no hardware vertex
       stage is needed for this path; the core needs a
       declaration-driven vertex path that matches semantics.
     - Claiming PS 3.0 needs Microsoft's whole PS 3.0 caps list. The
       debug runtime named 4K textures, 8K repeat, 16x anisotropy and
       MASKZ/COLORWRITEENABLE/BLENDOP/FOGINFVF one run at a time. The
       list also has volume textures, two-sided stencil, depth bias,
       the blend factor, border and mirror-once addressing, and point
       size. Each needs drawing on the Oland before the claim; this is
       work outside the shader core.
     - Still open: premise 4 (no title run), and whether the
       declaration follows output-register or semantic order.
     - Done (2026-12-06): the declaration vertex path.
       `v9x_dp2_decl_layout` lays out a declaration no FVF describes:
       FLOAT colours, left-out sets, fog. Every layout reader takes
       colours through `v9x_dp2_fvf_color`.
       - On the card: the runtime refuses such a declaration for a
         fixed-function draw, and a vs_2_0 takes the FVF route (V9XD9
         `Vs20Outputs` exact).
       - Under a measurement HAL claiming PS 3.0, the vs_3_0 draw now
         reaches `draw_shader9`, refused there only for want of a
         ps_3_0 lowering. Its pixels wait for that lowering.
     - Slices of the ps_3_0 lowering (2026-12-06), each host first
       (interpreter, vi_ps20 against it in gcn_sim), then the card under
       a measurement claim until the caps can claim 3.0 for real:
       - 5a: straight-line, inputs by semantic, 2.0's registers and
         instructions.
       - 5b: flow control and predication: if/else, loop/rep with aL,
         break(c/p), call/label/ret, setp, integer and boolean constants
         through DP2.
       - 5c: vPos and vFace (SPI_PS_INPUT_ENA position and face inputs,
         the D3D9 pixel-centre and winding conventions).
       - 5d: texldl, texldd, dsx/dsy, v#[aL].
       - 5e: c0-c223 (SGPR windows past GCN 1's SMRD reach), r0-r31.
       - 5f: the PS 3.0 caps list (the measured minimums: 16x
         anisotropy, volume textures, two-sided stencil, depth bias,
         blend factor, border addressing, point size), then the claim.
     - Progress (2026-12-06): 5a done.
       [`2026-12-06-ps30-straight-line.md`](../decisions/2026-12-06-ps30-straight-line.md).
       - On the card, under a measurement claim, V9XD9 `Sm3Outputs`
         draws green: its ten inputs (TEXCOORD0-7, COLOR0-1, FLOAT4
         colours via the declaration path) arrive by semantic.
     - Progress (2026-12-06): 5b done.
       [`2026-12-06-ps30-flow-control.md`](../decisions/2026-12-06-ps30-flow-control.md).
       - Flow control, predication and calls on the exec mask; i# and b#
         through DP2 93/94 into the constant table.
       - On the card, under a measurement claim, V9XD9 `Sm3Flow` (fxc's
         rep/break/if/else/if b0) draws green at all sixteen points.
       - Left for 5d: aL read (`v#[aL]`); a predicated texld.
     - Progress (2026-12-06): 5c done.
       [`2026-12-06-ps30-vpos-vface.md`](../decisions/2026-12-06-ps30-vpos-vface.md).
       - vPos from POS_X/Y_FLOAT less 0.5; vFace from FRONT_FACE (all
         bits) with PA_SU_SC_MODE_CNTL FACE set, clockwise front.
       - On the card, under a measurement claim, V9XD9 `Sm3VposVface`:
         vPos exact at eight points, vFace's sign by winding. Both
         hypotheses (the half-pixel offset, the FACE bit's meaning)
         survived.
       - Open: whether vFace follows D3DRS_CULLMODE.
     - Progress (2026-12-06): 5d lowered, partly proved on the card.
       [`2026-12-06-ps30-lod-deriv-rel.md`](../decisions/2026-12-06-ps30-lod-deriv-rel.md).
       - dsx/dsy (ds_swizzle quad mode) and v#[aL] (aL per loop,
         v_movrels) pass in V9XD9 `Sm3LodDeriv` under a measurement
         claim.
       - texldl and texldd pass on the host only: the row's managed
         mip texture reaches video memory as one level
         ([issue](../issues/2026-12-06-ddi9-managed-texture-one-level-in-vidmem.md)),
         so texldl reads level 0. That is owed before the claim (5f).
       - Refused: texldd on a cube.
     - Progress (2026-12-06): 5e done.
       [`2026-12-06-ps30-high-registers.md`](../decisions/2026-12-06-ps30-high-registers.md).
       - c32-c223 in a HIGH table block, windowed with computed
         addresses (past GCN 1's SMRD reach); r12-r31 above the fixed
         VGPRs, allocated only as far as used; the core keeps 224
         constants.
       - V9XD9 `Sm3Constants` and `Sm3Temps` pass on the card under a
         measurement claim.
       - Owed before the claim (5f): the core holds a program of 160
         parsed instructions; ps_3_0's 512 slots need more (the
         measurement caps already claim 512).
     - Progress (2026-12-07): 512-slot storage done.
       [`2026-12-07-ps30-512-slot-storage.md`](../decisions/2026-12-07-ps30-512-slot-storage.md).
       - One 2560-entry instruction pool for the table (the same 240
         KiB), 32 slots, 800 entries a program; the GCN engine keeps one
         16384-word long kernel.
       - V9XD9 `Sm3Long` passes on the card under a measurement claim:
         234 slots from the pool, 512 slots (6886 words) from the long
         buffer.
       - Still owed before the claim: texldl/texldd on the card (the
         managed-texture issue), and the rest of the caps list.
     - Progress (2026-12-07): texldl and texldd proved on the card.
       [`2026-12-07-ddi9-lightweight-mipmaps.md`](../decisions/2026-12-07-ddi9-lightweight-mipmaps.md).
       - The one-level texture was DirectX 9's lightweight mip-map:
         d3d9.dll creates a whole chain at DDI 9 as its top alone
         (DDSCAPS3_LIGHTWEIGHTMIPMAP), with no level count on Windows
         98. The GCN engine places the chain; TEXBLT fills the levels
         through a new engine op.
       - V9XD9 `Sm3LodDeriv` passes under a measurement claim, and with
         it every SM3 row.
       - Still owed before the claim: the rest of the caps list.
     - 5f, cut into slices (2026-12-07). Microsoft's "Reporting
       Capabilities for Shader 3 Support" (PS 3.0 part) against what the
       clean HAL publishes (V9XD9's caps dump) leaves the gaps below.
       Each slice: core state through `d3d_state.c`, the GCN map and
       registers, host tests, a V9XD9 row, the card at PS 2.0 (the
       states are DirectX 9's whatever the shader version), and its caps
       claimed at DDI 9 for an engine that draws it.
       - 5f1: blending. D3DRS_BLENDOP (all five), BLENDFACTOR and the
         BLENDFACTOR/INVBLENDFACTOR factors, DESTALPHA/INVDESTALPHA,
         BOTHSRCALPHA/BOTHINVSRCALPHA, COLORWRITEENABLE.
       - 5f2: depth bias and slope-scale depth bias, mip LOD bias;
         COLORPERSPECTIVE (the GCN interpolates perspective-correct).
       - 5f3: sampling. 16x anisotropy, border colour, MIRRORONCE,
         INDEPENDENTUV.
       - 5f3b: 4K textures, 8K repeat, TEXREPEATNOTSCALEDBYSIZE,
         PROJECTED, conditional non-power-of-2.
       - 5f4: stencil, all eight ops and two-sided, on a D24S8 format.
       - 5f5: volume textures with mips and their filter and address
         caps.
       - 5f6: point size (D3DFVFCAPS_PSIZE), CLIPPLANESCALEDPOINTS,
         CLIPTLVERTS.
       - 5f7: the claim, with the measurement block's PS 2.0 caps
         fields, and every V9XD9 row at PS 3.0 on the clean HAL.
     - Progress (2026-12-07): 5f1 done.
       [`2026-12-07-ps30-caps-5f1-blending.md`](../decisions/2026-12-07-ps30-caps-5f1-blending.md).
       - The blend states through the core to CB_BLEND0_CONTROL,
         CB_BLEND_RED..ALPHA and CB_TARGET_MASK; claimed at DDI 9 by the
         engine's `blend9` limit.
       - V9XD9 `Blend9` exact in eight cases, shader and fixed function,
         on the clean HAL at PS 2.0.
     - Progress (2026-12-07): 5f2 done.
       [`2026-12-07-ps30-caps-5f2-bias.md`](../decisions/2026-12-07-ps30-caps-5f2-bias.md).
       - Depth bias and slope scale through the PA's polygon offset, the
         constant in the format's own steps (radeonsi's GL multipliers
         measured four and two times too deep); mip LOD bias in the S#.
       - The engine limit is now `dx9_features`, one bit a 5f slice.
       - V9XD9 `Bias9` passes on D16 and D24X8, LOD bias under a shader
         and in fixed function.
     - Progress (2026-12-07): 5f3 done, cut in two.
       [`2026-12-07-ps30-caps-5f3-sampler.md`](../decisions/2026-12-07-ps30-caps-5f3-sampler.md).
       - Anisotropy, border colour (presets and a per-draw table),
         MIRRORONCE and U/V apart; V9XD9 `Sampler9` passes, shader and
         fixed function.
     - Progress (2026-12-07): 5f3b done.
       [`2026-12-07-ps30-caps-5f3b-sizes.md`](../decisions/2026-12-07-ps30-caps-5f3b-sizes.md).
       - Textures to 4096 a side, chains of 13 levels; MaxTextureRepeat
         8192, TEXREPEATNOTSCALEDBYSIZE and PROJECTED at DDI 9.
       - V9XD9 `Size9` passes, shader and fixed function.
     - Progress (2026-12-07): 5f4 done.
       [`2026-12-07-ps30-caps-5f4-stencil.md`](../decisions/2026-12-07-ps30-caps-5f4-stencil.md).
       - D24S8 on the Oland as Z24 plus the DB's own stencil plane; all
         eight ops, two-sided, masked CP clears; StencilCaps 1FFh.
       - V9XD9 `Stencil9` and V9XD32 T24 pass.
     - Progress (2026-12-07): 5f5 done.
       [`2026-12-07-ps30-caps-5f5-volumes.md`](../decisions/2026-12-07-ps30-caps-5f5-volumes.md).
       - Volumes for pixel shaders: dcl_volume lowered, the 3D layout and
         T#, placement with lSlicePitch, VOLUMEBLT; caps at DDI 9.
       - V9XD9 `Volume9` passes (slices and level 1). Fixed-function
         volumes and ADDRESSW not done.
     - Progress (2026-12-07): 5f6 done, less one cap.
       [`2026-12-07-ps30-caps-5f6-points.md`](../decisions/2026-12-07-ps30-caps-5f6-points.md).
       - Sized points and sprites drawn as squares on all three paths
         (PS 2.0-3.0 points were undrawn); TL triangles cut to
         0 <= z <= 1 while CLIPPING is on; PSIZE, MaxPointSize 64 and
         CLIPTLVERTS claimed at DDI 9.
       - CLIPPLANESCALEDPOINTS not claimed: under software vertex
         processing the runtime drops a point by its centre before the
         driver sees it (measured). 5f7 claims without it.
       - V9XD9 `Point9` passes. Lines under a 2.0 shader still undrawn.
     - Progress (2026-12-07): 5f7 done: PS 3.0 claimed.
       [`2026-12-07-ps30-claim.md`](../decisions/2026-12-07-ps30-claim.md).
       - PixelShaderVersion 3.0 and the 3.0 shader caps on an engine
         with every 5f bit and `V9X_D3D_DX9_PS30` (the Oland); VS 0.
       - Clean HAL: every V9XD9 row passes at PS 3.0, the SM3 rows
         without a measurement claim; V9XD32 passes; the debug runtime
         takes the claim with no error.
       - V9XD9 `Sm3Limits` (2026-12-07): 24 nested dynamic ifs and
         four nested loops (28561 iterations) draw right on the card.
       - Lines under a 2.0-3.0 shader drawn (2026-12-07,
         [`2026-12-07-ps30-lines-under-shaders.md`](../decisions/2026-12-07-ps30-lines-under-shaders.md));
         V9XD9 `Line9` passes.
       - Open: premise 4 (an SM3 title with VS 0). Far Cry 1.3 chosen;
         Michael is getting the game (2026-12-07).

5. **Hardware vertex shaders, only if step 4 shows they are needed.**
   VS 2.0/3.0 on GCN's VS stage: declarations (71-73), multiple streams,
   `SETSTREAMSOURCEFREQ` only if instancing is claimed, vertex texture
   fetch only if a format is offered with the `VERTEXTEXTURE` op (and the
   op's meaning settled). Gate: V9XD9 vertex rows, then a speed comparison
   against software processing on the same program, recorded, as the
   Haswell T&L device was. If it is slower, it is offered only where a
   test refuses SM3 without it, and the record says so.

6. **Gen7.5, Gen7, Gen6.** The same IR lowered to SIMD8 EU kernels in
   `hsw_ps11.c`'s successor; kernel allocation satisfies step 3's limits
   using each EU backend's expansion and alignment requirements; Gen6's
   MRFs and Ivy Bridge's header kill as the PS 1.1 work found.
   Gate per chip: V9XD9 and V9XD32 T19 on the
   HD 4600 (card out of the i5-4570, Michael's call), HD 4000, HD 2500,
   HD 3000, including high sampler/constant indices, shader depth output,
   maximum-size kernels and cache replacement.
   - Starting point (2026-12-10): the Oland is out and the HD 4600 is the
     i5-4570's display again. Main a0d9f43f passes every release probe
     there; V9XD9 passes at DDI 8 fallback (PS 1.1, every 9.0 row
     skipped, sized points undrawn and unclaimed).
     [`../probe/hd4600-main-a0d9f43f-2026-12-10/`](../probe/hd4600-main-a0d9f43f-2026-12-10/README.md).
   - Its own plan since 2026-12-10:
     [`haswell-ps20-ps30-pixel-shaders.md`](haswell-ps20-ps30-pixel-shaders.md).
     H1 (DDI 9 at PS 1.1, lightweight chains) done the same day; H2-H4
     too: the HD 4600 claims PS 2.0, V9XD9 passing.

7. **The test program: V9XD9.** A new `tools\diag\` program, not more
   rows in V9XD32, because it creates a DX9 device by COM from C and has
   its own corpus; it links the shader core's interpreter for its expected
   pixels, as V9XD32 links `d3d_ps11_ref.c`. Built and first run at step
   1; rows added with each step:
   - caps: `D3DCAPS9` read back, GetDriverInfo2 sequence from V9XD7.LOG;
   - one row per golden shader: draw to an off-screen target, read back,
     compare with the interpreter;
   - runtime state: high sampler/constant indices, updates between draws
     and isolation between contexts, as step 4 specifies;
   - depth output: visibility and subsequent depth tests against
     hand-derived expectations, including switching back to interpolated
     depth;
   - kernel capacity: valid shaders at the advertised limits and cache
     replacement, re-drawing an earlier shader to check its integrity;
   - fixed-function rows at DDI 9, so a DDI 9 regression in ordinary
     drawing shows here first;
   - queries: `EVENT` signals; `OCCLUSION` counts a known quad, when
     claimed.

8. **Gen3: PS 2.0, SM2 only.** The netbook (GMA 950, LAN), then the
   GMA 900, G31 and GMA 3150 owners. No vertex shaders. Gate as step 4's
   PS 2.0 gate. Its own plan since 2026-12-07:
   [`gen3-ps20-pixel-shaders.md`](gen3-ps20-pixel-shaders.md).

Later, each its own plan: R5xx (X1300), Evergreen/Cayman (the VLIW
compiler), NV50 when a card is fitted, Gen4 after its parked hangs,
RS690's SM 2.0b. OpenGL (ARB fragment/vertex programs in the ICD) could
take the same IR; not in this plan.

## 4. Tests, benchmarks and machines

### Programs

| Program | Uses | Runs on Windows 98? |
|---|---|---|
| V9XD9 (step 7) | every feature as it is claimed | ours; yes by construction |
| 3DMark03 | PS 1.4/2.0 game tests (Game 4 Mother Nature), PS 2.0 and VS 2.0 feature tests; software vertex shaders allowed (recalled) | the 3.6.0 package's `SI3.dll` is refused by the Windows 98 loader (measured, [`../decisions/2026-11-20-gcn-z24-depth.md`](../decisions/2026-11-20-gcn-z24-depth.md)); an older package is untried |
| 3DMark05 | SM2.0 minimum, SM2.x/3.0 paths (recalled) | not known; Windows 2000/XP listed (recalled) |
| 3DMark06 | SM2.0 tests, SM3.0/HDR tests needing FP16 render targets, blending and filtering (recalled) | not known; XP listed (recalled) |
| DirectX 9.0c SDK samples (HLSL, HDR, parallax occlusion) | single features, SM2 and SM3 | depends on the D3DX they link: static D3DX in older SDKs avoids the DLL question (recalled) |
| [`tools/diag/sm3-effects`](../../tools/diag/sm3-effects/README.md), as V9XD9 rows | SM3 by hand: flow control, predication, subroutines, vPos/vFace, texldl/texldd, c0-c223, vs_3_0 outputs, v0[aL]; each self-checking | the Summer 2004 EffectEdit does not run on 98 (Unicode build, needs MFC42U.DLL; measured 2026-12-06); the effects pass in it on an RTX 4060 under Windows 11; on 98 their HLSL shaders run as fxc tokens in V9XD9 (`Sm3Outputs` first) |
| Games | an SM2 title and an SM3 title that install on Windows 98 | none identified; finding one is part of step 4 |

Scores are recorded, not compared (`no-3dmark-performance-chasing`).
Measured with vsync on (`measure-perf-with-vsync-on`). The UL legacy keys
are in the personal notes, not here.

### Machines (state from the machine notes on 2026-12-06)

| Machine | Chip | SM silicon, recalled | Use |
|---|---|---|---|
| i5-4570 W9QI5A83 (LAN) | Oland R7 250 (GCN 1); HD 4600 hidden | SM3+ | steps 1-5 first; step 6 if the card comes out |
| M-JJN1ZZ, M-XP7053 (remote) | Mullins, Carrizo | SM3+ | GCN follow-up |
| M-P2BQPT, M-KCC008, M-NZHWBR (remote) | HD 4000, HD 2500, HD 3000 | SM3+ | step 6 |
| Netbook (LAN), M-8Z30ST, M-XE3N3X, TOMMO33 | GMA 950, 900, 3100, 3150 | PS 2.0 | step 8 |
| M-5CAPM3 (remote) | X1300 | SM3 | R5xx plan |
| W9QI0DAD (LAN), M-548VVR, M-D7TFW4, M-BXMFA8 (offline) | HD 5450, HD 6950, HD 7660D, HD 5770 | SM5 | Evergreen/Cayman plan |
| M-6B21TJ, TOMMOHP | GM45, GM965 | SM3/SM4 | Gen4, after the parked hangs |
| none | NV50 | SM4 | the GT218 and 9500 GT have left their machines; GitHub 44's G210 stops at boot (`0c920b43`) |

A test with software vertex processing loads the CPU, so a slow machine's
score says little about the shader path; the i5-4570 is the reference
for that reason.

## 5. Risks and unknowns

- **Premise 1 may be false**: the 9x DX9 runtime may not offer PS 2.0 or
  3.0 from a 9x driver, or may need an answer not in the headers. Step 1
  is a small cost against that.
- **Premise 4**: if SM3 titles need hardware VS, step 5 is required, and
  on Haswell the vertex stage measured slower than the CPU. GCN's has not
  been measured.
- **Test programs**: no SM2 or SM3 benchmark or game is known to run on
  Windows 98 here. V9XD9 can prove the driver; it cannot show a title
  works.
- **No shader compiler in the loop.** Tests are hand-assembled tokens;
  what real compilers emit (fxc's patterns, `ps_2_a`/`2_b` extensions) is
  seen only through captures from real programs.
- **Precision.** PS 2.0 allows fp24 and the tests compare against an fp32
  interpreter; Gen3's fragment program precision is not measured
  ([`gen3-ps11-pixel-shaders.md`](gen3-ps11-pixel-shaders.md), "Not
  known").
- **Kernel size and caching.** SM3 shaders reach hundreds of
  instructions; every back end's shader arena and cache was sized for
  PS 1.1. Captured kernels do not bound valid shaders; steps 3, 4 and 6
  gate storage against advertised limits and native-code expansion.
  HAL statics are global across processes
  (`v9xhal-statics-are-global`).
- **Handle table.** DDI 9 adds vertex declarations, functions and queries
  to the per-process handle space, which already filled once at 3DMark
  2001 SE (`ddi8-on-win9x.md` section 5).
- **Float render targets and blending** (3DMark06's HDR) are engine work
  in every back end, separate from shaders, and not scoped here.
- **The `VERTEXTEXTURE` comment** contradicts its name (section 1).
- **Multisampling** is declined throughout; a title that requires it is
  out of reach.

## Related

- [`ddi6-drawprimitives2.md`](ddi6-drawprimitives2.md),
  [`hardware-tnl.md`](hardware-tnl.md),
  [`haswell-ddi8-pixel-shaders.md`](haswell-ddi8-pixel-shaders.md),
  [`gen3-ps11-pixel-shaders.md`](gen3-ps11-pixel-shaders.md),
  [`ati-gcn-ps11.md`](ati-gcn-ps11.md)
- [`../specifications/ddi8-on-win9x.md`](../specifications/ddi8-on-win9x.md),
  [`../specifications/win9x-driver-boundaries.md`](../specifications/win9x-driver-boundaries.md)
- [`../decisions/2026-10-26-haswell-ddi7-step5-first-light.md`](../decisions/2026-10-26-haswell-ddi7-step5-first-light.md),
  [`../decisions/2026-10-29-haswell-ddi8-step2.md`](../decisions/2026-10-29-haswell-ddi8-step2.md),
  [`../decisions/2026-12-05-ivb-ddi8-ps11.md`](../decisions/2026-12-05-ivb-ddi8-ps11.md)
