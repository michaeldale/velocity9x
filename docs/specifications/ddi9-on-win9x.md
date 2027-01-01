# DDI 9 on Windows 9x, and shader tokens 1.2 to 3.0

Step 0 of [`../plans/directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md).
Desk work, 2026-12-06: headers, one fetched source file, and the DDI 8
records. Nothing here was run on a machine for this note. Each claim is
marked:

- **header** or **header comment**: read in a named header, line cited;
- **Wine**: read in Wine's source; what an implementation does, which is
  evidence of what works, not of what is required;
- **measured**: in a decision or probe named beside it;
- **tree**: today's code, file and line cited at `999f9205`;
- **inferred**: reasoned from the above;
- **recalled**: from memory of public documentation, not checked here. A
  premise for the step named, not a fact.

## Sources

| Short | What |
|---|---|
| WK | Windows 10 SDK 10.0.18362.0 on this machine, `C:\Program Files (x86)\Windows Kits\10\Include\10.0.18362.0\`: `um\d3dhal.h`, `um\ddrawi.h`, `shared\d3d9types.h`. The only local header with the DDI 9 DP2 payload structs |
| MW | MinGW-w64 headers (path in [`ddi8-on-win9x.md`](ddi8-on-win9x.md)): `ddk\d3dhal.h`, `d3d9caps.h`, `d3d9types.h` |
| DDK8 | `C:\everything\vmhal9x\d3dhal_ddk.h`, `ddrawi_ddk.h` |
| Wine | `dlls/wined3d/shader_sm1.c`, wine-mirror master, fetched 2026-12-06: the opcode tables and token reader |

The plan said MW `ddk\d3dhal.h` would supply the DDI 9 payloads. It does
not: MW has the op numbers (`:395-418`), the GetDriverInfo2 types and their
payloads (`:646-789`), and no DP2 payload past DDI 7. DDK8 has the op
numbers only. WK has all of them, and is the source for section 4.

WK is a Windows 10 SDK. Its DDI 9 structs are older than its date: they
sit under `DIRECT3D_VERSION >= 0x0900` beside the DX7 and DX8 ones, and
ops 97-98 (`SETCONVOLUTIONKERNELMONO`, `COMPOSERECTS`, WK `d3dhal.h:976-977`)
are Direct3D 9Ex, which the 9x runtime does not have (plan premise 5,
recalled). That the 9x DX9.0c runtime uses exactly these layouts is
inferred, not shown; step 1's DP2 walk is where a mismatch would show.

## 1. Measured so far

- A DX9 program's runtime on the i5-4570, DirectX 9.0c 4.09.00.0904,
  sends `DXVERSION` with `902`, then `GETD3DCAPS9` (10h); declined, it
  falls back to the DX8 sequence (measured, boot 111,
  [`../decisions/2026-10-29-haswell-ddi8-step2.md`](../decisions/2026-10-29-haswell-ddi8-step2.md)).
- Nothing after an answered `GETD3DCAPS9` has been seen. Every DDI 9
  record in section 4 is unmeasured.

## 2. GetDriverInfo2 at DDI 9

The mechanism is DDI 8's ([`ddi8-on-win9x.md`](ddi8-on-win9x.md) section
2): the answer overwrites the 16-byte header at `lpvData`, the size to
honour is the header's `dwExpectedSize`, an unknown type gets
`dwActualSize` 0 and `DDERR_CURRENTLYNOTAVAIL` with `DDHAL_DRIVER_HANDLED`
(header comment, WK `d3dhal.h:1990-2100`).

The tree answers `DXVERSION`, `GETD3DCAPS8`, `GETFORMATCOUNT` and
`GETFORMAT`, and only for a DDI 8 object (tree, `d3d_core.c:9403-9470`).

| Type | No. | Payload after the header (WK `d3dhal.h`) | Step 1 |
|---|---|---|---|
| GETD3DCAPS9 | 10h | a bare `D3DCAPS9` over the header (section 3) | answer |
| GETEXTENDEDMODECOUNT | 11h | `dwModeCount` (out), `dwReserved` (`:2228-2233`) | answer 0, or decline (open question 2) |
| GETEXTENDEDMODE | 12h | `dwModeIndex` (in), `D3DDISPLAYMODE mode` (out) (`:2241-2246`) | not asked if the count is 0 (inferred) |
| GETADAPTERGROUP | 13h | `ULONG_PTR ulUniqueAdapterGroupId` (out), `dwReserved1`, `dwReserved2` "must be 0" (`:2255-2260`) | answer, a per-adapter constant |
| GETMULTISAMPLEQUALITYLEVELS | 16h | `D3DFORMAT Format` (in); a DWORD bit-field, `bFlip` bit 0 and `MSType` bits 31:1 (in); `QualityLevels` (out) (`:2262-2268`) | decline, or answer 0 levels |
| DEFERRED_AGP_AWARE, FREE_DEFERRED_AGP | 18h, 19h | "NT only" (header comment, `:2159-2160`) | decline |
| DEFER_AGP_FREES | 20h | not marked NT-only; no payload struct | decline |
| GETD3DQUERYCOUNT | 21h | `dwNumQueries` (out) (`:2272-2276`) | 2 where the engine counts pixels, else 0 |
| GETD3DQUERY | 22h | a union: `dwQueryIndex` (in), `D3DQUERYTYPE QueryType` (out) (`:2278-2285`) | index 0 `EVENT`, 1 `OCCLUSION`; not asked with a count of 0 |
| GETDDIVERSION | 23h | `dwDXVersion` (in, "9 for DX9"), `dwDDIVersion` (out, `DX9_DDI_VERSION` = 4) (`:2288-2295`) | answer 4 |

- **Sizes.** Every payload is DWORDs after the 16-byte header, so on
  x86 `ULONG_PTR` is 4 bytes and `DD_GETADAPTERGROUPDATA` is 28 bytes
  (inferred). Each handler checks `dwExpectedSize` against its own size,
  as the DDI 8 ones do (tree, `d3d_core.c:9409`).
- **`DXVERSION`** carries `DD_RUNTIME_VERSION` (header comment, WK
  `:2195-2197`); boot 111 saw `902`. **`GETDDIVERSION`** carries a
  separate `dwDXVersion` that the comment says is `9` for DX9. Which of
  the two the runtime sends first, and whether `GETDDIVERSION` comes at
  all on 9x, is open question 1.
- **Queries.** `D3DQUERYTYPE` (MW `d3d9types.h:305-320`): `VCACHE` 4,
  `RESOURCEMANAGER` 5, `VERTEXSTATS` 6, `EVENT` 8, `OCCLUSION` 9,
  `TIMESTAMP` 10 to `CACHEUTILIZATION` 18. `VCACHE` doubles as the old
  `D3DDEVINFOID_VCACHE` 4 (WK `:2303`). Issue flags: `D3DISSUE_END` 1,
  `D3DISSUE_BEGIN` 2 (MW `:324-325`).
- **No queries at step 1.** The plan said to claim `EVENT`. An `EVENT`
  needs the driver to answer `ISSUEQUERY` with a `RESPONSEQUERY` record,
  and where that record is written is question 7, unanswered locally. A
  claimed query the driver never answers could leave a program waiting
  on it, so step 1 answers a count of 0 and records whether the runtime
  accepts that.
- **Who gets DDI 9.** An object whose runtime sent `DXVERSION` 900h or
  above, on an engine whose Direct3D ops set `ddi9`
  (`V9X_D3D_ENGINE_OPS`, `d3d_internal.h`; the Oland's only), and a
  program not listed `=8` in `[Velocity9x.Direct3DDdi]`. A `DXVERSION`
  below 900h clears it. Not the engine cap bit the plan proposed: every
  `engine_caps` bit is taken, and the ati image's 16-bit `_TEXT` had 3
  bytes to spare for the code that would stamp a second word
  (`docs\decisions\2026-12-02-hd5450-hdmi-audio-from-the-driver.md`).
  The decision is kept with the object's DDI level (`v9x_d3d_object_ddi9`
  beside `v9x_d3d_object_ddi6`) and cleared when Callbacks3 or Misc2
  re-decide that level. That the runtime asks Callbacks3 before
  `DXVERSION` is inferred; were it after, `GETD3DCAPS9` is declined and
  `V9XD7.LOG` shows it.

## 3. D3DCAPS9

**Header** (MW `d3d9caps.h:317-406`, `pack(4)` on i386, `:23-25`). The
first 53 fields are `D3DCAPS8`'s in the same order and types, with
`MaxPixelShaderValue` renamed `PixelShader1xMaxValue`
(`:384`). Then:

| Offset | Field | Step 1 value | Why |
|---|---|---|---|
| D4h | `DevCaps2` | 0 | no stream offset, no displacement maps, no StretchRect from textures (`:37-43`) |
| D8h | `MaxNpatchTessellationLevel` (float) | 0.0 | no N-patches |
| DCh | `Reserved5` | 0 | |
| E0h | `MasterAdapterOrdinal` | `AdapterOrdinal` | one adapter per group (inferred: the runtime fills ordinals itself; open question 3) |
| E4h | `AdapterOrdinalInGroup` | 0 | |
| E8h | `NumberOfAdaptersInGroup` | 1 | |
| ECh | `DeclTypes` | 0 | none of `UBYTE4` to `FLOAT16_4` (`:242-251`); FLOAT1-4, D3DCOLOR, SHORT2/4 need no bit (recalled) |
| F0h | `NumSimultaneousRTs` | 1 | |
| F4h | `StretchRectFilterCaps` | 0 | open question 4 |
| F8h | `VS20Caps` (16 bytes) | all 0 | VS 0 |
| 108h | `PS20Caps` (20 bytes) | all 0 | PS 1.1 |
| 11Ch | `VertexTextureFilterCaps` | 0 | |
| 120h | `MaxVShaderInstructionsExecuted` | 0 | |
| 124h | `MaxPShaderInstructionsExecuted` | 0 | |
| 128h | `MaxVertexShader30InstructionSlots` | 0 | |
| 12Ch | `MaxPixelShader30InstructionSlots` | 0 | |

Size **304 bytes** (130h): 212 for the DDI 8 part (`ddi8-on-win9x.md`
section 3), 36 for the nine DWORDs from `DevCaps2`, 16 and 20 for the two
shader-caps structs (`:299-312`), 20 for the last five. Inferred from the
field list; the host test `test_d3d_caps9.c` asserts the offsets and
step 1 compares with the runtime's `dwExpectedSize`.

**Building it.** `v9x_d3d_caps8` (tree, `d3d_core.c:9424`) fills the first
212 bytes; `D3DCAPS9` is that, the DX9 bits below, and the tail. The DX8
values carry over unchanged unless a row below says otherwise.

**Cap bits new in DX9** (header, MW `d3d9caps.h`; the DX8 list is
`ddi8-on-win9x.md` section 3):

| Group | New in DX9 | Step 1 |
|---|---|---|
| Caps2 | `CANAUTOGENMIPMAP` 40000000h, `DYNAMICTEXTURES` 20000000h, `CANMANAGERESOURCE` 10000000h (`:264-266`) | none |
| Caps3 | `ALPHA_FULLSCREEN_FLIP_OR_DISCARD` 20h, `LINEAR_TO_SRGB_PRESENTATION` 80h, `COPY_TO_VIDMEM` 100h, `COPY_TO_SYSTEMMEM` 200h (`:253-256`) | none |
| PrimitiveMiscCaps | `INDEPENDENTWRITEMASKS` 4000h, `PERSTAGECONSTANT` 8000h, `FOGANDSPECULARALPHA` 10000h, `SEPARATEALPHABLEND` 20000h, `MRTINDEPENDENTBITDEPTHS`, `MRTPOSTPIXELSHADERBLENDING`, `FOGVERTEXCLAMPED` (`:116-122`); driver-only `FOGINFVF` 2000h (WK `d3dhal.h:2314-2315`) | none |
| RasterCaps | `SCISSORTEST` 01000000h, `SLOPESCALEDEPTHBIAS` 02000000h, `DEPTHBIAS` 04000000h, `MULTISAMPLE_TOGGLE` 08000000h (`:139-142`) | none until scissor and depth bias are drawn (open question 5) |
| SrcBlendCaps, DestBlendCaps | `BLENDFACTOR` 2000h (`:90`) | none |
| LineCaps | `ANTIALIAS` 20h (`:75`) | none |
| StencilCaps | `TWOSIDED` 100h (`:204`) | none |
| TextureCaps | `NOPROJECTEDBUMPENV` 200000h (`:178`) | as DX8 |
| TextureFilterCaps | `MINFPYRAMIDALQUAD`, `MINFGAUSSIANQUAD`, `MAGFPYRAMIDALQUAD`, `MAGFGAUSSIANQUAD` (`:183-194`) | none |
| DevCaps | driver-only `HWVERTEXBUFFER`, `HWINDEXBUFFER`, `SUBVOLUMELOCK` (WK `d3dhal.h:2311-2313`, as in DDI 8) | as DDI 8 |

`D3DCAPS2_DYNAMICTEXTURES` is the one a DX9 title is likely to test
(recalled: titles lock dynamic textures every frame and fall back or
refuse without it). Whether the 9x runtime emulates dynamic textures
without the bit is not known; step 7's own test only needs the default
pool.

**The shader fields** at each later step (header limits, WK `d3dhal.h`
and MW `d3d9caps.h:271-296`):

| Field | PS 2.0 (step 4) | PS 3.0 (step 4) |
|---|---|---|
| `PixelShaderVersion` | `FFFF0200h` | `FFFF0300h` |
| `PixelShader1xMaxValue` | at least 1.0; 8.0 or more where the IR runs fp32 (recalled: SM2 parts reported 8 to FLT_MAX) | same |
| `PS20Caps.Caps` | 0 | `ARBITRARYSWIZZLE` 1, `GRADIENTINSTRUCTIONS` 2, `PREDICATION` 4, `NODEPENDENTREADLIMIT` 8, `NOTEXINSTRUCTIONLIMIT` 10h (`:280-284`), each only when the lowering takes it |
| `PS20Caps.NumTemps` | 12 (`D3DPS20_MIN_NUMTEMPS`, `:289`) | 32 |
| `PS20Caps.NumInstructionSlots` | 96 (`D3DPS20_MIN_NUMINSTRUCTIONSLOTS`, `:293`) | 512 (`D3DPS20_MAX`, `:292`) |
| `PS20Caps.DynamicFlowControlDepth`, `StaticFlowControlDepth` | 0, 0 | 24, 4 (`:286-291`) |
| `MaxPShaderInstructionsExecuted` | at least 96 (recalled rule: not below the slot count) | at least 65535 (recalled) |
| `MaxPixelShader30InstructionSlots` | 0 | 512 to 32768 (`D3DMIN30SHADERINSTRUCTIONS`, `D3DMAX30...`, `:295-296`) |

The PS 3.0 column's minima are what SM3 requires of a device; which of
them the runtime checks before accepting `FFFF0300h` is not stated in any
header. Step 4 claims the documented minima and reads back what the
runtime reports to the application.

## 4. The formats

New format operations (header, WK `ddrawi.h:190-228`, the same values as
DDK8 `ddrawi_ddk.h:397-438`): `PIXELSIZE`, `CONVERT_TO_ARGB`,
`OFFSCREENPLAIN`, `SRGBREAD`, `BUMPMAP`, `DMAP` 20000h, `NOFILTER` 40000h
("cannot be used with texture filtering"), `MEMBEROFGROUP_ARGB`,
`SRGBWRITE` 100000h, `NOALPHABLEND` 200000h, `AUTOGENMIPMAP` 400000h,
`VERTEXTEXTURE` 800000h, `NOTEXCOORDWRAPNORMIP` 1000000h.

- **`VERTEXTEXTURE`.** WK carries the same comment as DDK8: "cannot be
  used by vertex texture sampler" (WK `ddrawi.h:223-224`). A second header
  does not settle it. Recalled: drivers set the bit on formats a vertex
  sampler can read, the opposite of the comment. Irrelevant until step 5
  offers vertex texture fetch; until then no format sets it.
- **Float formats** (MW `d3d9types.h`): `R16F` 111, `G16R16F` 112,
  `A16B16G16R16F` 113, `R32F` 114, `G32R32F` 115, `A32B32G32R32F` 116.
  Out of scope (plan section 5).
- **DDI-only depth formats** (WK `d3dhal.h:2325-2333`): `D32` 71, `S1D15`
  72, `D15S1` 73, `S8D24` 74, `D24S8` 75, `X8D24` 76, `D24X8` 77,
  `X4S4D24` 78, `D24X4S4` 79; and `W11V11U10` 65, "eliminated in DX9 but
  was exposed in DX8.1 so the drivers still need it" (WK `:2305-2306`).
- The DDI 8 format list (`v9x_d3d_formats8`, tree, `d3d_core.c:9436`)
  serves DDI 9 unchanged at step 1. The DX9 runtime's `GETFORMATCOUNT`
  passes `900h` in `dwReserved` (vmhal9x's comment, cited in
  `ddi8-on-win9x.md` section 2); nothing in a header says what a driver
  should do with it.

## 5. The DP2 records

**Op numbers** (header, WK `d3dhal.h:952-977`, MW `ddk\d3dhal.h:395-418`,
DDK8 `d3dhal_ddk.h:954-977`; the same values). 78 and 92 are unassigned in
all three. **Payloads** from WK `d3dhal.h:1257-1623`; `wStateCount` counts
records, as at DDI 8.

| Op | No. | Payload, then what follows |
|---|---|---|
| CREATEVERTEXSHADERDECL | 71 | `dwHandle, dwNumVertexElements`; that many `D3DVERTEXELEMENT9` (`:1460-1465`) |
| DELETEVERTEXSHADERDECL | 72 | `D3DHAL_DP2VERTEXSHADER { dwHandle }` (`:1261-1276`) |
| SETVERTEXSHADERDECL | 73 | `dwHandle`: "a legacy FVF handle or a DX9 declaration handle. Bit 0 is set for DX9 declaration" (`:1267-1269`) |
| CREATEVERTEXSHADERFUNC | 74 | `dwHandle, dwSize`; `dwSize` bytes of tokens (`:1468-1473`) |
| DELETEVERTEXSHADERFUNC | 75 | `dwHandle` |
| SETVERTEXSHADERFUNC | 76 | `dwHandle`; 0 "means fixed function pipeline" (`:1270-1271`) |
| SETVERTEXSHADERCONSTI | 77 | `dwRegister, dwCount`; `dwCount` x 4 integers (`:1291-1298`) |
| SETSCISSORRECT | 79 | a `RECT` (`:1517`) |
| SETSTREAMSOURCE2 | 80 | `dwStream, dwVBHandle, dwOffset, dwStride`; the offset in bytes (`:1476-1482`) |
| BLT | 81 | `dwSource, RECTL rSource, dwSourceMipLevel, dwDest, RECTL rDest, dwDestMipLevel, Flags` (`DP2BLT_POINT` 1, `DP2BLT_LINEAR` 2) (`:1520-1533`) |
| COLORFILL | 82 | `dwSurface, RECTL rRect, D3DCOLOR Color` (A8R8G8B8) (`:1535-1541`) |
| SETVERTEXSHADERCONSTB | 83 | `dwRegister, dwCount`; `dwCount` BOOLs (`:1291-1298`) |
| CREATEQUERY | 84 | `dwQueryID, D3DQUERYTYPE QueryType` (`:1565-1570`) |
| SETRENDERTARGET2 | 85 | `RTIndex, hRenderTarget` (`:1585-1590`) |
| SETDEPTHSTENCIL | 86 | `hZBuffer` (`:1592-1596`) |
| RESPONSECONTINUE | 87 | "can come only from driver" (`:967`) |
| RESPONSEQUERY | 88 | "can come only from driver"; `dwQueryID, dwSize` (`:968`, `:1618-1622`) |
| GENERATEMIPSUBLEVELS | 89 | `hSurface, D3DTEXTUREFILTERTYPE Filter` (`:1598-1603`) |
| DELETEQUERY | 90 | `dwQueryID` |
| ISSUEQUERY | 91 | `dwQueryID, dwFlags` (`D3DISSUE_*`) (`:1578-1583`) |
| SETPIXELSHADERCONSTI | 93 | as 77 (`:1390-1397`) |
| SETPIXELSHADERCONSTB | 94 | as 83 |
| SETSTREAMSOURCEFREQ | 95 | `dwStream, dwDivider` (`:1485-1491`) |
| SURFACEBLT | 96 | as BLT; "no flags currently defined" (`:1543-1552`) |

`D3DVERTEXELEMENT9` is 8 bytes: `WORD Stream, WORD Offset, BYTE Type,
Method, Usage, UsageIndex` (MW `d3d9types.h:294-301`); the list ends with
stream `FFh`, type `UNUSED` 17 (`D3DDECL_END`, `:329`). Types FLOAT1 0 to
FLOAT16_4 16 (`:271-289`); usages POSITION 0 to SAMPLE 13 (`:236-249`).

What the fields mean, where no header says:

- **Declaration and function replace DDI 8's vertex shader.** DDI 8's
  `CREATEVERTEXSHADER` 45 and `SETVERTEXSHADER` 47 carried an FVF or a
  shader handle (`ddi8-on-win9x.md` section 5). At DDI 9 the stream
  format comes from `SETVERTEXSHADERDECL` (73) and the program from
  `SETVERTEXSHADERFUNC` (76). Inferred: with software vertex processing
  the runtime sends 73 with an FVF code (bit 0 clear) and 76 with 0, as
  DDI 8 sent 47 with an FVF. Whether 45-48 still arrive at DDI 9 is open
  question 6; the DP2 walk accepts both.
- **SETSTREAMSOURCE2** adds a byte offset to DDI 8's 49. A driver that
  does not set `D3DDEVCAPS2_STREAMOFFSET` is sent offset 0 (inferred from
  the cap's name; open question 6).
- **Constants.** One header struct for all three kinds; the comment says
  what `dwCount` counts (`:1293-1296`). The BOOL width is not stated:
  `BOOL` is a 4-byte int in the Win32 headers, so `dwCount` DWORDs
  (inferred). Integer constants are 4 x INT32 each.
- **Queries and responses.** `ISSUEQUERY` with `D3DISSUE_END` marks the
  point an `EVENT` signals. The driver answers through
  `D3DHAL_DP2RESPONSE` records `{ BYTE bCommand, BYTE bReserved, WORD
  wStateCount, DWORD dwTotalSize }` (`:1609-1615`), `dwTotalSize` counting
  the header. Where the driver writes responses is **not in any local
  header**: no field of `D3DHAL_DRAWPRIMITIVES2DATA` names a response
  buffer (`:1625-1652`). Recalled: the runtime polls with an otherwise
  empty DP2 carrying the query op, and the driver writes the response
  into the command buffer in place and sets `dwErrorOffset`. Open
  question 7, and the reason step 1 claims `EVENT` and nothing else.
- **SETRENDERTARGET2 and SETDEPTHSTENCIL** split DDI 7's
  `SETRENDERTARGET` 41. With `NumSimultaneousRTs` 1, `RTIndex` should
  be 0 (inferred).
- **BLT, SURFACEBLT, COLORFILL, GENERATEMIPSUBLEVELS** are DX9's
  StretchRect, UpdateSurface, ColorFill and AutoGen paths (recalled).
  With `StretchRectFilterCaps` 0, no `AUTOGENMIPMAP` format and the
  runtime's own emulation, whether they arrive is open question 4. If one
  arrives unsupported it is refused through the parse-unknown callback,
  as DDI 8's unclaimed ops are (`ddi8-on-win9x.md` section 5).
  **BLT arrives, measured 2026-12-20:** GTA San Andreas's StretchRect on
  the Cezanne, 52-byte entries, count 1. Refused, each one was followed
  by a device reset (contexts and FlipToGDISurface calls matched the
  unparsed BLTs on three runs), so the driver now copies it
  (`v9x_d3d_ddi9_blt`, d3d_core.c).
- **SETSTREAMSOURCEFREQ** only with instancing claimed (plan step 5).

**Render states new in DX9** (header, MW `d3d9types.h:1019-1051`):
`SCISSORTESTENABLE` 174, `SLOPESCALEDEPTHBIAS` 175,
`ANTIALIASEDLINEENABLE` 176, tessellation 178-184, two-sided stencil
185-189, `COLORWRITEENABLE1-3` 190-192, `BLENDFACTOR` 193,
`SRGBWRITEENABLE` 194, `DEPTHBIAS` 195, `WRAP8-15` 198-205,
separate alpha blend 206-209. DDI only (WK `d3dhal.h:1968-1976`):
`MAXVERTEXSHADERINST` 196 and `MAXPIXELSHADERINST` 197, default
`D3DINFINITEINSTRUCTIONS` `FFFFFFFFh`, the ps_3_0 execution limit the
application set. Retired in DX9: 10, 30, 164 (WK `:1873-1877`).

**Sampler and stage states.** "`D3DSAMP_*` states are only visible at
the API level; the runtime simply maps these to `D3DTSS_*` for drivers"
(header comment, WK `d3dhal.h:1818-1822`), at the DX8 numbers
(`ADDRESSU` 13 to `MAXANISOTROPY` 21, `ADDRESSW` 25) plus `SRGBTEXTURE`
29, `ELEMENTINDEX` 30, `DMAPOFFSET` 31 (`:1853-1865`). `D3DTSS_CONSTANT`
32 is new (MW `d3d9types.h:1184`); `D3DTSS_MAX_DX9` is 33 (WK `:59`). Up
to 16 samplers (`D3DHAL_SAMPLER_MAXSAMP`, `:1831`) and 4 vertex samplers
(`:1836`). So a `ps_2_0` sampler `sN` arrives as `TEXTURESTAGESTATE`
records with `wStage` N, 0 to 15 (inferred from the 16-sampler limit and
the mapping comment). How vertex samplers (`D3DVERTEXTEXTURESAMPLER0` =
257, MW `:201-205`) are numbered in `wStage` is not stated; irrelevant
until step 5. The tree drops every stage state above 3 for a shader
(tree, `d3d_core.c:5551-5559`), which plan step 4 changes.

## 6. Shader tokens, 1.2 to 3.0

### Token layout (header, MW `d3d9types.h:360-660`; WK `shared\d3d9types.h:950-951`)

- **Version:** `FFFF0000h | major << 8 | minor` for pixel, `FFFE...` for
  vertex (`:646-647`). Pixel 1.2 `FFFF0102h` to 3.0 `FFFF0300h`; 2.x is
  `FFFF0201h`. `ps_2_a` and `ps_2_b` have no token of their own: both are
  2.x with different `PS20Caps` (recalled).
- **Instruction token:** opcode 15:0; length 27:24 from 2.0 (`:368-370`),
  counting the DWORDs after this token (Wine skips by it, below);
  predicated bit 28 (`D3DSHADER_INSTRUCTION_PREDICATED`, `:470`): a
  predicate source token follows the destination; co-issue bit 30, 1.x
  only; opcode-specific control 23:16 (`:484`), which holds the
  comparison for `ifc`, `breakc`, `setp` in bits 18:16 (WK
  `d3d9types.h:950-951`): GT 1, EQ 2, GE 3, LT 4, NE 5, LE 6 (MW
  `:1622-1632`), and for `texld` the flags `PROJECT` 10000h and `BIAS`
  20000h (`:472-473`), so `texldp` and `texldb` share opcode 66.
- **Destination token:** register number 10:0; type 30:28 with high bits
  12:11 (`D3DSP_REGTYPE_MASK2`, `:526-529`); relative addressing bit 13
  (`:572-589`, VS 3.0 outputs only, recalled); write mask 19:16; modifier
  23:20 now a bit set: `_sat` 1, `_pp` 2, `_centroid` 4 (`:509-517`);
  shift 27:24, which is 1.x only (recalled).
- **Source token:** as above, with swizzle 23:16 and modifier 27:24
  (`:624-641`). New after 1.x's 0-6: `_x2` 7 and `_x2neg` 8 (1.4), `_dz`
  9 and `_dw` 10 (1.4 `texld`/`texcrd` projection), `_abs` 11 and
  `_absneg` 12 (2.0+ VS and 3.0 PS, recalled), `_not` 13 (boolean
  sources). Relative addressing bit 13: from 2.0 an **extra token
  follows** naming the address register and its component; in 1.x VS the
  address is implicitly `a0.x` and no token follows (Wine
  `shader_get_param`).
- **Register types** (`:533-554`): TEMP 0, INPUT 1, CONST 2, ADDR 3 in
  VS = TEXTURE 3 in PS, RASTOUT 4, ATTROUT 5, OUTPUT 6 (texcrdout before
  3.0), CONSTINT 7, COLOROUT 8, DEPTHOUT 9, SAMPLER 10, CONST2-4 11-13
  (more constant banks; a parser maps them to CONST, as WK's
  `D3DSI_GETREGTYPE_RESOLVING_CONSTANTS` does, `d3dhal.h:1686-1710`),
  CONSTBOOL 14, LOOP 15 (`aL`), TEMPFLOAT16 16, MISCTYPE 17 (`vPos` 0,
  `vFace` 1, `:558-561`), LABEL 18, PREDICATE 19 (`p0`).
- **`dcl`** is two tokens after the opcode: a usage token (usage 3:0,
  usage index 19:16; for a sampler, texture type 30:27: 2D 2, cube 3,
  volume 4, `:484-495`) then a destination token. It never has a
  relative-address token (Wine `shader_sm1_read_semantic`).
- **`def`, `defi`, `defb`:** a destination token, then four floats, four
  INT32s, or one BOOL DWORD (Wine `shader_sm1_read_instruction`).
- **Comment:** opcode `FFFEh`, size in DWORDs 30:16 (`:651-655`).
- **Length rule:** below 2.0 the length comes from a per-opcode count;
  from 2.0 from bits 27:24 (Wine `shader_skip_opcode`). A 2.0+ parser
  must still check the length against the opcode's shape, which is how it
  refuses a malformed stream without trusting runtime validation (the DDI
  8 rule, `ddi8-on-win9x.md` section 6).

### Register limits by version (header, WK `d3dhal.h:2424-2494`)

| PS | `v` | `r` | `t` | `c` | `i` | `b` | `oC` | `p` |
|---|---|---|---|---|---|---|---|---|
| 1.1-1.3 | 2 | 2 | 4 | 8 | | | | |
| 1.4 | 2 | 6 | 6 | 8 | | | | |
| 2.0 | 2 | 12 | 8 | 32 | 16 | 16 | 4 | |
| 2.x | 2 | 32 | 8 | 32 | 16 | 16 | 4 | 1 |
| 3.0 | 10 | 32 | 0 | 224 | 16 | 16 | 4 | 1 |

`i` and `b` for 2.0 are recalled (WK lists them from 2.1); `s` is 16 from
2.0 (sampler count, section 5). VS (`:2341-2412`): 16 inputs, 12 temps
(32 from 2.x), 8 texture outputs to 2.x and 12 outputs at 3.0, constants
"at least" 96 for 1.1 and up to 8192 from 2.0, 16 integer and 16 boolean,
one address register, loop step at most 128, initial value and iteration
count at most 255 (`:2404-2412`), 2048 labels at 3.0 (`:2344`).

### Opcodes

Numbers from the header (MW `d3d9types.h:372-459`). Parameter tokens
(destination included, `def`'s immediates counted) and the version range
from Wine's tables; a range of "any" is Wine accepting it everywhere and
leaving validation to the runtime.

| Op | No. | Tokens | PS | VS |
|---|---|---|---|---|
| MOV, RCP, RSQ, EXP, LOG, FRC, ABS, NRM, EXPP, LOGP | 1, 6, 7, 14, 15, 19, 35, 36, 78, 79 | 2 | any | any |
| ADD, SUB, MUL, DP3, DP4, MIN, MAX, SLT, SGE, DST, POW, CRS | 2, 3, 5, 8-13, 17, 32, 33 | 3 | any | any |
| MAD, LRP | 4, 18 | 4 | any | any |
| M4x4, M4x3, M3x4, M3x3, M3x2 | 20-24 | 3 | any | any |
| LIT | 16 | 2 | | any |
| SGN | 34 | 4 in 2.x, 2 in 3.0 | | 2.0+ |
| SINCOS | 37 | 4 in 2.x, 2 in 3.0 | 2.0+ | 2.0+ |
| DP2ADD | 90 | 4 | 2.0+ | |
| CMP | 88 | 4 | 1.2-3.0 | |
| CND | 80 | 4 | 1.0-1.4 | |
| DCL | 31 | 2 (usage, dst) | any | any |
| DEF, DEFI, DEFB | 81, 48, 47 | 5, 5, 2 | any | any |
| MOVA | 46 | 2 | | 2.0+ |
| CALL, LABEL | 25, 30 | 1 | 2.x+ | 2.0+ |
| CALLNZ | 26 | 2 | 2.x+ | 2.0+ |
| RET, ELSE, ENDIF, ENDREP | 28, 42, 43, 39 | 0 | 2.x+ | 2.0+ |
| IF, REP | 40, 38 | 1 | 2.x+ | 2.0+ |
| IFC, BREAKC | 41, 45 | 2 | 2.x+ | 2.x+ |
| BREAK | 44 | 0 | 2.x+ | 2.x+ |
| LOOP / ENDLOOP | 27 / 29 | 2 / 0 | 3.0 | 2.0+ |
| SETP | 94 | 3 | any | any |
| BREAKP | 96 | 1 | any | any |
| TEX (`texld`, `texldp`, `texldb`) | 66 | 1 to 1.3, 2 in 1.4, 3 from 2.0 | any | |
| TEXCOORD (`texcrd` in 1.4) | 64 | 1 to 1.3, 2 in 1.4 | 1.0-1.4 | |
| TEXKILL | 65 | 1 | 1.0-3.0 | |
| TEXBEM, TEXBEML, TEXREG2AR, TEXREG2GB, TEXM3x2PAD/TEX, TEXM3x3PAD/TEX/VSPEC | 67-74, 77 | 2 | 1.0-1.3 | |
| TEXM3x3SPEC | 76 | 3 | 1.0-1.3 | |
| TEXREG2RGB, TEXDP3TEX, TEXDP3, TEXM3x3 | 82, 83, 85, 86 | 2 | 1.2-1.3 | |
| TEXM3x2DEPTH | 84 | 2 | 1.3 | |
| TEXDEPTH | 87 | 1 | 1.4 | |
| BEM | 89 | 3 | 1.4 | |
| PHASE | FFFDh | 0 | 1.4 (Wine: any) | |
| DSX, DSY | 91, 92 | 2 | 2.x+ | |
| TEXLDD | 93 | 5 | 2.x+ | |
| TEXLDL | 95 | 3 | 3.0 | 3.0 |
| TEXM3x3DIFF | 75 | 2 | never (Wine 0.0-0.0) | |

Wine lists `setp` and `breakp` from version 0; they need a predicate
register, which exists from 2.x (`D3DPS_PREDICATE_MAX_V2_1`, WK
`d3dhal.h:2459`), so the core accepts them from 2.x only (inferred). The
1.x counts are what `d3d_ps11.c` already uses for 1.1 (tree); the new
1.2-1.4 rows are what plan premise 2 makes required.

### Semantics the interpreter must reproduce

The reference interpreter (plan step 2, `d3d_shader9_ref.c`) is the
oracle for every back end; each rule below is a golden test in
`tests\host\test_d3d_shader9_ref.c`, its expected value worked by hand.
**Documented** means checked on 2026-12-06 in Microsoft Learn's page
for the instruction, `learn.microsoft.com/en-us/windows/win32/
direct3dhlsl/<name>---ps` (`texld---ps-2-0` for texld; the registers
pages as named). Where a page is silent, the interpreter's choice is
named.

- **Sources:** swizzle, then modifier (as 1.1). `_abs` then negate for
  `_absneg`. `_dz`/`_dw` (1.4) are not run yet.
- **Destination:** write mask, then `_sat` to [0, 1]. `_pp` permits
  fp16 and changes nothing in an fp32 interpreter. `_centroid` matters
  only with multisampling, which is declined throughout.
- **Documented:**
  - `rcp`: 1/x on a replicate swizzle, 1 gives exactly 1, 0 gives
    infinity. The sign of that infinity is not stated: positive here.
  - `rsq`: 1/sqrt(|x|), 0 gives infinity.
  - `exp`: 2^x to every channel.
  - `log`: log2(|x|), and 0 gives -FLT_MAX, not -infinity.
  - `pow`: |src0|^src1. The page also offers exp(src1 · log(src0)), which
    drops the abs, and leaves 0^0 unstated. Here 0 to a positive power is
    0, and to the power 0 is 1.
  - `nrm`: all four components times 1/sqrt(x² + y² + z²), FLT_MAX for a
    zero vector. So w is scaled too.
  - `frc`: x - floor(x).
  - `crs`: the right-handed cross of xyz; w is not written.
  - `cmp`: src1 where src0 >= 0, else src2, per channel.
  - `dp2add`: src0.x·src1.x + src0.y·src1.y + src2's replicate.
  - `lrp`: src0·src1 + (1 - src0)·src2.
  - `sincos`: in 2.x it takes two constant sources holding
    `D3DSINCOSCONST1`/`2`, writes x = cos and y = sin, and leaves the
    other components undefined except w. In 3.0 there are no constants
    and the others are untouched. Here they are left alone in both.
- **Flow control, documented:**
  - `rep i#`: `i#.x` turns, at most 255.
  - `loop aL, i#`: `i#.x` turns, aL starting at `i#.y` and stepping by
    `i#.z`. The value of aL after the loop is not stated: here it returns
    to what it was.
  - Nesting: 24 dynamic, and 4 loop/rep and 4 call deep (flow-control
    page).
  - `setp_comp`: per channel into p0. `(!p0)` negates.
  - `if_comp`: the page's pseudocode reads as jumping when the comparison
    holds; its own example runs the block when it holds. The example is
    taken, as HLSL's `if` would.
- **Texture, documented:**
  - `texld`: a 2D sampler reads `.xy`, cube and volume `.xyz`.
  - `texldp`: every coordinate over w.
  - `texldb`: w is added to the level of detail, at most ±3 at 2.x
    (-16 to +15 at 3.0).
  - `texldl`: the level is w.
  - `texldd`: explicit gradients.
  - `dsx`/`dsy`: "adjacent pixels", the formula hardware-defined. Here
    they are fine derivatives, each row and each column its own; texld's
    implicit level reads the same differences.
  - `texkill`: the pixel goes when any of x, y, z is below 0; w is not
    tested. At 2.0 it reads the register its operand names (the page
    states the register for 1.4 only).
- **Outputs, documented (Output Depth Register page):**
  - `oDepth` replaces the interpolated depth.
  - At 2.x it is written once, by `mov`, outside flow control.
  - At 3.0 it is written on every path if on any.
  - Its range is [0, 1]; clamping is not stated, and only `_sat` clamps
    here.
  - Fog after the shader up to 2.x, and the shader's own at 3.0, is
    recalled, not checked.
- **3.0 inputs (ps_3_0 registers page):**
  - `v0-v9`, with semantics by `dcl`.
  - `vPos`: the pixel's x and y, z and w undefined. The pixel-centre
    offset is not stated.
  - `vFace`: below 0 is a back face; compare with 0 only.

### Pixel shader 1.4

Checked on 2026-12-06 in Microsoft Learn's ps_1_x pages
(`direct3dhlsl/dx9-graphics-reference-asm-ps-registers-ps-1-x`,
`-instructions-ps-1-x`, `-instructions-modifiers-ps-1-x`,
`-registers-modifiers-source` and its sub-pages, `texld---ps-1-4`,
`phase---ps`, `texcrd---ps`, `bem---ps`, `texdepth---ps`,
`texkill---ps`, `cnd---ps`, `cmp---ps`, `-ps-differences`). The
interpreter's choices where a page is silent are named.

- **Registers:**
  - r0-r5, c0-c7, t0-t5, v0-v1, six stages. r0 is the output.
  - v# only in phase 2. t# is read only by texld, texcrd and texkill.
  - Ranges: c# -1 to 1 (so constants are held there when read);
    r# +-PixelShader1xMaxValue, which a 1.4 device claims at least 8.
- **phase:**
  - Splits phase 1 from phase 2; with none, everything is phase 2.
  - Temporaries' alpha does not persist across it. The interpreter
    sets it to 0; the page says only that it must be written again.
- **texld:**
  - `texld rN, src` samples stage N (the destination's number) at
    the source's coordinates. The source is t# in either phase, or r#
    in phase 2.
  - D3DTTFF_PROJECTED is ignored at 1.4.
  - A cube stage takes three coordinates, other stages two (the
    interpreter's reading of the stage type).
- **texcrd:** copies the source's first three channels; the fourth is
  undefined (the interpreter writes the source's fourth where the mask
  names it).
- **_dz and _dw (texld, texcrd):** x and y over z or w, each 1 where
  the divisor is 0; z and w undefined (left as read here). _dz is
  phase 2 only.
- **bem:** `bem dst.rg, src0, src1`:
  - r = src0.r + M00 src1.r + M10 src1.g
  - g = src0.g + M01 src1.r + M11 src1.g
  - M is the bump matrix of the stage the destination's number names.
    Phase 1 only, once per shader.
- **texdepth r5:** the depth is r5.r / r5.g, 1 where r5.g is 0.
- **texkill:** the operand register's first three components (t# or r#).
- **cnd:** per component, src1 where src0 > 0.5 (1.1-1.3 test r0.a).
  **cmp:** src1 where src0 >= 0.
- **Source modifiers:**
  - bias, invert (1 - x), negate, _bx2 (2(x - 0.5)) and _x2 (1.4
    only); negate applies last.
  - Modifiers on constants fail 1.4 validation.
  - The order against the swizzle is not stated; swizzle first here,
    as for 1.1.
- **Destination modifiers:** _x2 _x4 _d2 _sat at every 1.x; _x8 _d4
  _d8 at 1.4.
- **Clamping:** _sat clamps to [0, 1]. The pages do not say whether
  results without it are clamped; the 1.1 rule (held to
  +-PixelShader1xMaxValue, ddi8-on-win9x.md section 6) is kept.
- **Here (step 4e):** a DDI 9 `ps_1_4` create goes to the 2.0 table, and
  an engine's 2.0 lowering runs it by these rules (vi_ps20.h on the
  Oland). With PS 2.0 claimed, PixelShader1xMaxValue is 8. 1.1 programs
  on the same engine still run through vi_ps11, which holds results to
  [-1, 1]: below the caps' 8, a mismatch left until 1.1 moves to the new
  core. A co-issued pair must write different channels; one that does
  not is refused, not run.

### Pixel shader 1.2 and 1.3

Checked on 2026-12-06 in Microsoft Learn's `texreg2ar---ps`,
`texreg2gb---ps`, `texreg2rgb---ps`, `texm3x2pad---ps`,
`texm3x2tex---ps`, `texm3x2depth---ps`, `texm3x3---ps`, `texdp3---ps`,
`texdp3tex---ps`, `cnd---ps`, the ps_1_x instructions and registers
pages and the differences page. 1.1's rules (ddi8-on-win9x.md section 6)
hold except where stated.

- **Registers (1.1 to 1.3):** r0-r1, c0-c7, t0-t3, v0-v1. In 1.1-1.3, t#
  is the texture register its stage's instruction writes; arithmetic
  reads and writes it "just like temporary registers". c# ranges over -1
  to 1 at every 1.x version, so constants are held there whatever
  PixelShader1xMaxValue is (the interpreter used to hold 1.1-1.3 to
  +-max; at 1.0 the two agree).
- **New in 1.2:** `cmp`, `dp4` (two slots each), `texreg2rgb`, `texdp3`,
  `texdp3tex`, `texm3x3`. **New in 1.3:** `texm3x2depth`. The
  instructions table marks `texreg2gb` as 1.1, while its own page lists
  1.2 and 1.3 only; the parser accepts it from 1.0, as before.
- **cnd at 1.1-1.3:** src0 must be r0.a, compared > 0.5 (strictly), so
  per-component on the replicated alpha gives the same result.
- In each form below `tex t(n)` comes first and m > n; "set m" is
  stage m's coordinates (x y z).
- **texreg2ar / texreg2gb / texreg2rgb t(m), t(n):** sample stage m at
  t(n)'s (a, r), (g, b), or (r, g, b). A 2D stage takes two, a cube
  three. The first two "cannot" take `_bx2` and need unsigned data.
- **texm3x2pad t(m), t(n), then texm3x2tex t(m+1), t(n):** u = set m .
  t(n).rgb, v = set m+1 . t(n).rgb, then stage m+1 is sampled at (u, v).
  The page gives only rgb as written; the interpreter writes all four
  sampled channels.
- **texm3x2depth t(m+1), t(n) (1.3):** z = set m . t(n).rgb (the pad),
  w = set m+1 . t(n).rgb; the depth is z / w, or 1.0 where w is 0. The
  page leaves clamping to [0, 1] to the shader; t(m+1) is unusable
  after.
- **texm3x3 t(m+2), t(n) (1.2):** texm3x3tex without the lookup; the
  register gets (u', v', w', 1).
- **texdp3 t(m), t(n) (1.2):** set m . t(n).rgb replicated to all four.
  **texdp3tex:** stage m sampled at (that, 0, 0), a 1D lookup.
- None of these pages mentions D3DTTFF_PROJECTED; as at 1.1 only tex
  and texbem project here.
- **Here (step 4e):** DDI 9 `ps_1_2` and `ps_1_3` creates go to the 2.0
  table and run through the same 1.x lowering. `ps_1_1` stays on the 1.1
  table (3DMark 2001 SE's 1.1 shaders run there on the Oland); the 2.0
  lowering takes 1.1 too, for the host tests. Volume stages are refused:
  a texm3x3 lookup needs a cube stage, and texbem, texreg2ar/gb,
  texm3x2tex and texdp3tex need a 2D one.

## 7. Open questions, and the step that settles each

| # | Question | Settled by |
|---|---|---|
| 0 | What does the runtime require of a driver that answers `GETDDIVERSION` 4? | **measured** (2026-12-06-ddi9-step1-requirements.md): `D3DDEVCAPS2_STREAMOFFSET`, `D3DCAPS2_DYNAMICTEXTURES`, `D3DPRASTERCAPS_SCISSORTEST`, and an empty response span (question 7) |
| 1 | Does the 9x runtime send `GETDDIVERSION`, and before or after `GETD3DCAPS9`? Does it require 4? | **measured** (2026-12-06-ddi9-step1-handshake.md): after `GETD3DCAPS9`, with `dwDXVersion` 9; declined, the runtime falls back to DDI 8 |
| 2 | Does a declined `GETEXTENDEDMODECOUNT` or `GETMULTISAMPLEQUALITYLEVELS` stop device creation? | step 1; answer 0 if it does |
| 3 | Does the runtime trust the driver's adapter ordinals in `D3DCAPS9`? | step 1, T17's read-back |
| 4 | Do BLT, SURFACEBLT, COLORFILL, GENERATEMIPSUBLEVELS arrive with their caps 0? | step 1, per-op counts |
| 5 | Do scissor and depth bias need drawing before the RasterCaps bits, or does the runtime fall back? | step 1 claims neither; a title that needs them asks |
| 6 | At DDI 9 with software vertex processing: 73/76 or 45/47; 80 or 49; is the stream offset ever non-zero? | step 1, per-op counts |
| 7 | Where does the driver write `RESPONSEQUERY`, and how does the runtime poll an `EVENT`? | **inferred** (boots 350-352): the runtime reads `[dwCommandOffset, dwErrorOffset)` back as `D3DHAL_DP2RESPONSE` records, so responses go over the command buffer and end at `dwErrorOffset`; a call with none returns an empty span. **Measured** 2027-01-01 (M-Y594FB boot 160): records written there answer `EVENT` and `OCCLUSION`, one a query, each `{88, 0, 1, 20} {id, 4} DWORD`; `GetData` with `FLUSH` brings further DP2 calls until the answer comes |
| 8 | Is `D3DCAPS9` 304 bytes to this runtime? | **measured**: `dwExpectedSize` 130h (boot 342) |
| 9 | Does `wStage` above 7 reach the driver for samplers 8-15? | step 4, V9XD9's `s15` row |
| 10 | Which PS 3.0 minima does the runtime check before accepting `FFFF0300h`? | step 4 |
| 11 | The `VERTEXTEXTURE` format op's sense | step 5, only if vertex texture fetch is offered |
| 12 | Each recalled semantic in section 6 | step 2, against Microsoft Learn, before its golden test |
