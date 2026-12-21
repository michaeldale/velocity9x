# GCN hardware vertex processing, Phase 0: what the 9x DX9 runtime sends

Date: 2026-12-21. Machine: HP t630 (W9QI1ED7, R7E Carrizo `1002:9874`),
Windows 98 SE, DirectX 9.0c retail runtime, boots 22 to 28. Phase 0 of
[`ati-gcn-hardware-vertex-processing.md`](../plans/ati-gcn-hardware-vertex-processing.md).
The measurement HALs are on local branch `gcn-hwvp-phase0` (3570baee to
874bc97a), not merged and not pushed. Evidence:
[`docs/probe/gcn-hwvp-phase0-2026-12-21/`](../probe/gcn-hwvp-phase0-2026-12-21/).

## Method

The measurement HALs changed three things on the GCN engines only:

- **Caps.** GETD3DCAPS8 and 9 claim `D3DDEVCAPS_HWTRANSFORMANDLIGHT`,
  `VertexShaderVersion` 1.1, 96 constants, 16 streams, 8 lights,
  `VertexProcessingCaps` 3Ah and every `DeclTypes` bit.
- **Logging.** Every DX8 and DX9 DP2 record is counted by opcode, and the
  first 24 of each are logged with their leading payload words, to
  `C:\V9XDIAG\V9XHWVP.LOG`. The execute-buffer callbacks are logged too.
- **Nothing new draws.** Untransformed and shader draws stay refused, as
  at VS 0.

V9XD9 gained `/hwvp`. It creates a D3DCREATE_HARDWARE_VERTEXPROCESSING
device (MIXED if that is refused) and makes one call of each kind:

1. an untransformed FVF (XYZ | DIFFUSE) draw from user memory;
2. a dynamic vertex buffer locked DISCARD, then NOOVERWRITE, then drawn;
3. an index buffer and an indexed draw;
4. a hand-assembled vs_1_1 (`mov oPos, v0; mov oD0, c0`) with one
   constant;
5. two streams under one declaration with a second vs_1_1.

Each HRESULT is recorded. Each run installed by `run-release-checks.ps1`
(WININIT, `reset`, build id checked in the package's HAL), then ran
`V9XD9H.EXE /hwvp`.

| Run | Build | Change |
|---|---|---|
| A | 3570baee | caps and logging |
| B | 5c03c2ec | A, plus driver-only `HWVERTEXBUFFER` and `HWINDEXBUFFER` (DevCaps 06000000h) |
| C | 8777d3c8 | B, plus `DDSCAPS_EXECUTEBUFFER` in the DirectDraw caps |
| D | 9e4bcb5a | C, plus the execute-buffer callbacks handed to DirectDraw (`lpDDExeBufCallbacks` was 0) |
| E | 874bc97a | D, plus logging of buffer surfaces in CanCreateSurface, CreateSurface and Lock; then the DX9 debug runtime |

## Results

### The device is created, and every call succeeds (runs A, B)

`HwvpHardwareCreateHr=0`, `HwvpBehaviour=0x40`. Every later call returned
`S_OK`: SetFVF, DrawPrimitiveUP, CreateVertexBuffer, both Locks,
SetStreamSource, DrawPrimitive, CreateIndexBuffer, SetIndices,
DrawIndexedPrimitive, CreateVertexDeclaration, CreateVertexShader,
SetVertexShaderConstantF, the two-stream draw and Present. The plan's
first risk, that the 9x runtime would refuse a hardware vertex device, is
gone. The release probes passed under both builds.

### What reaches the driver (run A's log)

Opcodes in decimal, from `d3dhal.h`:

- **Fixed function arrives untransformed.** For the FVF draw, the
  runtime makes a declaration itself (CREATEVERTEXSHADERDECL 71, handle 3:
  FLOAT3 POSITION at 0, D3DCOLOR COLOR at 0Ch) and sets it (73). It sets
  vertex shader function 0 (SETVERTEXSHADERFUNC 76), and draws with
  DRAWPRIMITIVE (52: triangle list, start 0, one primitive). The plan's
  premise that fixed function must be on the GPU with the cap is confirmed.
- **DrawPrimitiveUP arrives as a buffer.** The runtime copies the user
  vertices into a buffer of its own (handle 5) and binds it with
  SETSTREAMSOURCE2 (80). No SETSTREAMSOURCEUM was seen.
- **One SetStreamSource sends sixteen records.** Binding stream 0 sent
  SETSTREAMSOURCE2 for streams 0-15, with handle 0 for the other fifteen.
- **Vertex shaders** arrive as CREATEVERTEXSHADERFUNC (74) with the DX9
  token stream (handle 1, 44 bytes, first token FFFE0101h; handle 2, 56
  bytes). Declarations arrive separately (71), so do SETVERTEXSHADERFUNC
  (76) and DELETEVERTEXSHADERFUNC (75).
- **Constants** arrive as SETVERTEXSHADERCONST (48): register 0, count 1,
  then the four floats.
- **Indexed draws** arrive as SETINDICES (51) and DRAWINDEXEDPRIMITIVE (53).
- **Two streams**: a declaration with a stream 1 element (handle 7),
  SETSTREAMSOURCE2 for streams 0 and 1 (handles 8 and 0Ah), and one
  DRAWPRIMITIVE.
- A scissor record (79) opens each device.

### Buffers stay in the runtime's system memory (runs A to E)

- **Runs A and B:** no execute-buffer callback was called. Claiming
  `HWVERTEXBUFFER` and `HWINDEXBUFFER` changed nothing. Every buffer the
  driver saw was named by a CreateSurfaceEx handle over system memory, as
  today.
- **Run C:** claiming `DDSCAPS_EXECUTEBUFFER` without working callbacks
  broke both APIs. V9XD32 stopped at DX7 device creation
  (`Stage=5-device`, exit -1, both depths). V9XD9 `/hwvp` stopped after
  CreateVertexBuffer, at the first Lock. No callback was reached.
- **Run D:** handing the execute-buffer table to DirectDraw (it had been
  built and never registered: `ddhal_core.c`, `lpDDExeBufCallbacks = 0`)
  gave the same result.
- **Run E:** CanCreateSurface, CreateSurface and Lock logged every surface
  with `DDSCAPS_EXECUTEBUFFER`. None arrived.
- **Run E, debug runtime:** the Summer 2004 `D3D9D.DLL` (copied from the
  4570, with `debug=5` and `LoadDebugRuntime` 1) printed "Device doesn't
  support mip-maps" and "No hardware acceleration is available in the
  current mode". CreateDevice failed with `D3DERR_NOTAVAILABLE` for both
  HARDWARE and MIXED. The debug runtime was not run under build A, so
  whether this is run C's cap or the debug runtime's stricter checks on
  this driver at all is **not separated**.

So, how a Windows 98 DX8/9 driver gets the runtime's vertex and index
buffers into its own memory is not known. It is not the driver-only
DevCaps bits, nor the execute-buffer table as this tree builds it.

## What it changes in the plan

- **Phase 0's first questions are answered.** The device exists, and the
  records arrive as the plan assumed: declarations, DX9 tokens, constants,
  sixteen streams, and untransformed fixed function. Steps 2 to 6 stand.
- **Step 1 is not answerable from this tree.** Two routes, to choose
  from:
  - Find the 9x path for driver-allocated buffers. Leads: the DX7 DDK's
    CreateD3DBuffer rules for execute buffers and their surface caps, and
    a Win9x DX8 driver that is known to place buffers in video memory,
    measured the way W98NV50 was (`api-coverage-from-w98nv50.md`).
  - Keep the runtime's system-memory buffers, and copy each draw's
    referenced vertex range into the arena as one bulk copy, with no
    conversion. That keeps a copy per draw, but not the per-vertex work
    the profile measured. It also works for user-memory draws and for
    buffers the heap cannot hold.

  The second can ship first and the first replace it, since steps 2 and
  3 do not depend on where a buffer lives.
- 3DMark 2001 SE and 3DMark03 were not run under the claimed caps. That
  was planned, but was left once the buffer question took the boots.

## State left on the t630

- Boot 28 runs main `488b409f`'s `ati` package, re-installed and checked:
  V9XD32 `Result=PASS` at both depths.
- `LoadDebugRuntime` is back to 0, and `WIN.INI` is byte-identical to its
  original (SHA-256 `2578F49C...`).
- Left in place, inert, since the agent makes no deletes:
  `C:\WINDOWS\SYSTEM\D3D9D.DLL`, `C:\V9XOL\V9XODS.EXE`,
  `C:\V9XDIAG\V9XD9H.EXE` (V9XD9 with `/hwvp`) and
  `C:\V9XDIAG\V9XHWVP.LOG`.
- The probe's `/hwvp` mode is on the measurement branch only.
