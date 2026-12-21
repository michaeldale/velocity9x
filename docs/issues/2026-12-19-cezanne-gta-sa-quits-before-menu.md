# Cezanne: GTA San Andreas quits after its title screen, before the menu

Date: 2026-12-19. Status: open. The quit stopped once the heap grew
from 16 to 236 MiB (boot 234); the game now hangs at its title screen.
M-VEYK4N (GitHub issue
27, Ryzen 9 5900HX, Cezanne `1002:1638`, Windows 98 SE on ReBIOS),
branch `cezanne-outstanding` (99ed2910, all six ati files, boot 231).

## Reported

The owner, on the boot 227-231 builds: the game starts clean and shows
the NVIDIA logo video; the spray animation that follows plays its sound
but shows no picture and the game waits there; after a key press the
title screen shows, then the game ends before the menu. Earlier builds
did not reach the title screen. No change between boot 230 (HAL only
current) and boot 231 (all six files current).

## Measured (boot 231, the owner's run, 2026-12-19 10:09 UTC)

- `wait-fault` on the game's process: it exited after about 35 s with
  **no fault dialog**. A start by the agent ended after about 3 s, also
  without a dialog (probably not in the foreground; not established).
- `C:\V9XDIAG\V9XTRACE.INI`, which the HAL writes on a fault inside it,
  is from build 8bb3c28e (the boot 214 CP hang), not this run.
- The HAL's D3D logs (`V9XPS.LOG`, `V9XD7.LOG`; both cap their lines a
  boot and append across boots, so this run's share may be cut short):
  the game made its device several times (resets around the videos),
  each with an 800x600 flip chain and six pixel shaders (5Ch-B0h
  bytes), and DXT1 textures of 512x512 and 1024x1024 (FourCC
  31545844h) through the core's TEXBLT (`texblt-cells`), the SW_4KB_S
  path. The last device took about 650 DrawPrimitives2 batches with
  render-target moves (`setrt-moved`). **No refusal or failure is
  logged.** After the last teardown, flip chains alternate 800x600 and
  640x480.
- V9XTRACE.EXE's snapshots before and after are the same apart from
  `EngineCaps`, and every D3D counter in them reads 0 with `EngineType`
  0. The snapshot does not see the Cezanne's driver state. That matches
  the snapshot that was not written on boot 223. A defect of its own.

## Hypotheses, none tested

1. **Video memory.** The ati family has no `read_video_memory` hook,
   so the DirectDraw heap is VBE's 48 MiB, while the carve-out is
   512 MiB (RCC_CONFIG_MEMSIZE, [register probe](../decisions/2026-12-06-cezanne-register-probe.md)).
   GTA SA's stated minimum is a 64 MiB card. BAR0 sits at E0000000h
   with BAR2 at F0000000h, so the CPU can reach at most 256 MiB through
   it; its size was not read (sizing writes config space).
2. A Direct3D call the game treats as fatal returns failure without
   reaching the logs (a creation DirectDraw handles itself, for one).
   The game's exit code was not captured.
3. The spray video: sound without picture points at the video path
   (DirectShow's renderer), which may be unrelated to the exit.

## The heap made 236 MiB (boots 233-234)

Michael chose to enlarge the heap before measuring. The row now maps
the carve-out up to the TMR, which moved from 64 MiB to just below the
CP's window (236-240 MiB). The CPU writes that window through BAR0 at
240 MiB on this card, so BAR0 reaches past 244 MiB and is the full
256 MiB the engine already assumed. The family's 16 MiB mapping had
held the heap to 16 MiB, not VBE's 48: the panel's 48 is VBE's report.

Boot 233: `DpmiMap=0ec00000:ok`, `VddReserve ... vram=247463936`
(236 MiB), SETUP_TMR status 0 at the new place, every firmware load
and the engine's draw, texture and depth checks passed. Boot 234 (the
machine restarted once more in between; the owner was playing):
V9XD32 `Result=PASS` at 32 and 16 bpp, `AvailableTextureMem` 0EA00000h
(234 MiB). V9XD9 run while the owner had GTA open: 123 PASS, 35 FAIL
(Draw among them); run again with nothing else open: **158 PASS, 0
FAIL**.

GTA SA on boot 234, the owner: the game **no longer quits**. It stops
at the title screen, and moving the mouse paints the title black where
the cursor passes: a hang with the cursor still drawn. That fits
memory having been the reason it quit, though the exit itself was never
measured. The hang is the next fault.

## Boots 237-238: a HAL fault at teardown, fixed; the exit is not ours

Boot 237: GTA closed on its own this time, at the title, and the HAL
**faulted as it went**. V9XTRACE.INI showed C0000005 at B04052B5, the
eleventh byte of `v9x_surface_offset`, with EAX the surface whose
DestroySurface had just returned. The stack ran through
V9xD3dContextDestroy into `v9x_d3d_refresh_target`. The runtime had
destroyed the context's render target, a render-target texture the
title is drawn through (`setrt-moved` 831D8418), before the context.
Fixed in d7eb7cae: DestroySurface clears any context's target or Z
buffer naming the surface.

Also found: the V9XTRACE.EXE installed in SYSTEM was from 2026-12-03
and answered `Error=abi-mismatch`, and the V9XSNAP.INI read until then
was a file from 2026-12-01 (V9XTRACE rotates V9XSNA1-7 and names the
newest in V9XSNAL.TXT). The snapshots' "every counter 0" was the stale
tool and file, not the driver. The current V9XTRACE.EXE went in with
the fix.

Boot 238 (d7eb7cae HAL and V9XTRACE.EXE): GTA ran 22 s and closed,
**with no fault**; V9XTRACE.INI still holds boot 237's. The snapshot
after it: 2 contexts created and destroyed, 652 flips, none declined or
still drawing, no engine timeouts, no texture or surface refusals.
`Dp2RefusedBuffers` 8 is answered DD_OK with nothing drawn, so it is no
error to the game. Nothing the driver answers tells the game to stop.
The decision is made above the driver (the D3D9 runtime or the game),
where the HAL's logs do not reach. A D3D9 call trace from the game's
process would show the failing call; the owner says the game runs under
SoftGPU in QEMU.

## Boot 238: a D3D9 call trace (V9XD9TR) — no Direct3D call fails

`tools\diag\d3d9_trace_proxy_win32.c` (`scripts\build-d3d9-trace-
proxy.ps1`): a d3d9.dll for the game's folder that detours the real
Direct3DCreate9, patches the vtables of the objects it returns, and
logs every creation, reset and failure to `C:\V9XDIAG\V9XD9TR.LOG`.
Three attempts missed or broke. The game's packed executable takes
Direct3DCreate9 from the real module; "d3d9.dll" by name answers the
real module once the proxy has loaded it; and the game loads d3d9.dll
once to check for it and frees it. The second attempt therefore left a
patched export pointing into the freed proxy, and the game faulted there
(invalid page fault at 030138C0 in the owner's screenshot, the tool's
fault). The fourth, pinned in memory, traced the whole run.

The run (GTA 1.0 behind a HOODLUM loader; 24.6 s):
- Direct3DCreate9 (SDK 31), the usual adapter, format and depth checks;
  CheckDeviceMultiSampleType answers D3DERR_NOTAVAILABLE for each
  probe, which is our caps and expected.
- CreateDevice: 800x600 full screen, A8R8G8B8, D24S8, FLIP, interval
  immediate, software vertex processing; AvailableTextureMem 0E600000h.
  One Reset (interval one).
- 135 DXT3 and other textures, 3 vertex and 4 index buffers, 8 vertex
  declarations, 6 pixel shaders; 653 frames presented, 1306 draws, 1306
  buffer locks. **Not one hooked call failed.**
- After frame 653 the game made **no Direct3D call for about 29 s**,
  then released the device and the interface and exited normally.

So Direct3D 9 is not where it stops. The silent stretch matches the
owner's view: a logo or the spray video with sound and no picture, then
the close. GTA plays its videos through DirectShow, whose renderer
draws through DirectDraw. That path is the next suspect, with the
game's own logic after a video that did not show.

## Boot 239: the video plays on the desktop; in the game the screen
## shows a page the video is not drawn on

Windows Media Player 6.4 playing `movies\Logo.mpg` in a window: the
owner saw and heard all of it. The agent's screenshots showed one frozen
frame, because they read GDI's shadow while the renderer writes video
memory directly (ScreenShadow is on). No DirectDraw HAL counter moved
during playback, and the snapshot listed no DirectDraw process. Our
DirectDraw offers no overlay, no FourCC surfaces and no stretch blit
(dd16.c, ddhal_core.c), on every card, so DirectShow's renderer draws an
RGB picture into the primary surface, the GDI page at offset 0.

During GTA (V9XRNAU, read-only, HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS):
on the desktop the scanout reads 0; 42 s into a GTA run, 6 s before it
exited, it read **001E7800h**, exactly one 800x600 page (3328-byte
rows, the 256-byte DCN pitch) above it, with pitch 340h. The game had
presented 653 frames in the traced run, an odd count, leaving its FLIP
chain's second page on screen. A video drawn into the GDI page then
plays unseen, with its sound: what the owner sees. Hardware of the time
gave DirectShow a YUV overlay, which shows over whichever page is
scanned out; this driver gives none. The one reading came 40 s into
the probe's slow cycle, so it is not proved to fall inside the video
rather than the teardown.

Ways out, none chosen: a DirectDraw overlay on the Cezanne's DCN 2.1
(a second plane: a real feature, and the one the renderer expects), or
the scanout returning to the GDI page when an exclusive program stops
presenting and something draws into that page (a policy that would
show other games' stale page while they pause). Either way, a second
reading inside the video should come first.

## Boots 247-249: the overlay exists now; GTA's renderer never asks

The Cezanne has a DirectDraw overlay since 9aa66b64
(docs\decisions\2026-12-20-cezanne-dcn21-overlay-sequence.md). Media
Player's renderer uses it: on boot 248 it asked for an overlay five
times in another format (refused: the overlay is RGB only), then
created three 640x480 RGB overlay surfaces, showed them and flipped
every frame ([log](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot248-mplayer2.LOG)).
The owner: "the video looks good".

GTA San Andreas on boot 247: still no picture ("no I don't see this").
On boot 249, with the HAL logging every overlay request (a6d3a71a), a
whole GTA run added no line at all: nothing in the game's process
asked the driver whether it could create an overlay, in any format.
The driver's counters for that boot
([snapshot](../probe/cezanne-gta-sa-2026-12-19/V9XTRACE-boot249-after-gta.INI))
show 652 flips and no lock of any surface, so the renderer did not
reach the HAL through DirectDraw at all. It draws through GDI, into the
page the screen is not showing, as found on boot 239.

So the overlay alone does not bring GTA's video back. Why the renderer
in GTA does not try DirectDraw (while Media Player's does) is not
known. A guess, not tested: the game holds the display in exclusive
mode, and DirectShow's renderer falls back to GDI then. The owner said
on 2026-12-19 that this bug happens "with every directx9 card" on
Windows 98, which fits a renderer drawing through GDI under a
flipping full-screen program on any hardware.

What is left is the second way out above: show the GDI page while GDI
draws to the screen and the exclusive program has stopped presenting,
and return to the program's page at its next flip.

## 2026-12-20: why SoftGPU shows the video, and the fallback

The owner saw GTA's videos under QEMU with SoftGPU, and asked us to look
at how it does it. SoftGPU ships the open-source vmdisp9x (16-bit driver,
VxDs) and vmhal9x (32-bit DirectDraw HAL); read from their GitHub sources
on 2026-12-20, not run:

- vmhal9x `flip32.c` DoFlipping: if the adapter reports
  FB_SUPPORT_FLIPING, `FBHDA_swap(offTo)` moves the visible start (a real
  page flip); otherwise `CopyFront` copies the target into the fixed
  visible frame buffer.
- Bochs VBE (QEMU std, VirtualBox VGA, `vxd_vbe.c`) sets
  FB_SUPPORT_FLIPING: the start address moves, as here.
- VMware SVGA-II (`vxd_svga.c`, the adapter SoftGPU's 3D acceleration
  runs on) does not: a "flip" copies the page into the one buffer the
  screen shows. Whatever GDI draws after the last flip is on that buffer
  too, so a renderer drawing through GDI is seen. The owner's QEMU setup
  is not known, but SoftGPU's Direct3D needs the SVGA adapter.
- No overlay (UpdateOverlay null, no DDCAPS_OVERLAY), no FlipToGDISurface,
  nothing about DirectShow.

So SoftGPU shows the video because its flips copy, not because of
anything GTA or DirectShow is told. a7ac7b35 gets the same result only
where it matters: the screen shadow copies GDI's drawing to the page on
screen once GDI has drawn 16 times with no flip between, under a
program holding exclusive mode. Real page flips stay for everything
else. Built and gated; its first deploy to M-VEYK4N failed with the
machine offline (nothing staged), and it is not yet run.

## Boot 251: the intro video is seen; the game exits with code 13

M-VEYK4N, 2026-12-20, the whole ati set from e73d3c5e (the code of
5e95bf12: the fallback with its DGROUP fix), all six files hash-matched;
V9XD32 `Result=PASS` first
([evidence](../probe/cezanne-gta-sa-2026-12-19/boot251-fallback/)).

- The owner: "I saw the intro." **The video is seen** for the first
  time on this driver: the fallback put GDI's drawing on the page the
  screen shows.
- "It's not playable. After title screen it stops", and asked: "close
  back to desktop". The exit as before (boots 237-238), now with its
  code: `WatchExitVia=1`, **`ExitProcess(13)` called from 00823B2Dh in
  gta_sa.exe** (image base 400000h). No fault, no engine timeout or
  reset; 1,308 flips, no draw into the page on screen. The game ends
  itself; what it checks before calling exit with 13 is not known.
- `V9XTRACE.INI` in the capture is the old a02f2c68 teardown fault of
  boot 237, not this run.

## Why it quits: a caps test the driver fails (read from the executable)

Read statically from the owner's `gta_sa.exe` (1.0, HOODLUM; image
base 400000h, the original `.text` unpacked in the file), 2026-12-20,
with capstone. Nothing here ran on the machine.

- 00823B2Dh is the C runtime's `exit` calling ExitProcess; `exit` is
  called from the startup code with WinMain's (748710h) return value.
  WinMain returns `msg.wParam` of its last peeked message once the
  game's quit flag (C17050h) is set. The game's one PostQuitMessage
  passes 0, so **13 is a stale wParam, most likely VK_RETURN (0Dh)** from
  a key press, not an error code.
- Five places set the quit flag. The one on this path: WinMain's init
  step after the title (the game state at C8D4C0h goes 4 to 6 there)
  calls 5BA160h, and **sets the flag when it returns false**. That is
  the owner's "after title screen it stops".
- 5BA160h loads the text, then returns false if any of three
  renderer inits fails: 5D5AC0h (cars), 5DD6B0h (grass; always true),
  5D7EC0h (buildings). The car init is a pipeline build (5D9F80h, a
  RenderWare pipeline with no device call) **and a caps test,
  5D8980h**, which reads `RwD3D9GetCaps` (7FAD20h, the D3DCAPS9 the
  device gave) and fails unless all of:
  - `MaxTextureBlendStages` > 1 (offset 94h)
  - `MaxSimultaneousTextures` >= 2 (98h)
  - `TextureOpCaps` bit 13, **D3DTEXOPCAPS_BLENDFACTORALPHA** (2000h)
  - `TextureOpCaps` bit 24, **D3DTEXOPCAPS_MULTIPLYADD** (1000000h)
  - `ShadeCaps` bit 9, D3DPSHADECAPS_SPECULARGOURAUDRGB (200h)
- The Cezanne's caps on boot 251 (`V9XD32-b251.TXT`):
  `T19TextureOpCaps=0x00A0104F`, `T19ShadeCaps=0x00084208`, and four
  stages with pixel shaders (d3d_core.c). **Both TextureOpCaps bits are
  missing.** No card of ours sets either: the HD 4600 reports
  0x00E0104F, and neither name appears in `src/`. GTA San Andreas
  therefore stops here on every Velocity9x card, not only the Cezanne.
- This agrees with boot 238's trace: no Direct3D call failed, and the
  game released the device and returned normally. The test reads cached
  caps and makes no call.

Not checked: whether the building inits pass (two more pipeline builds,
5D7AA0h and 5D6750h, read as making no device call), and what lies past
this point.

The fix, where pixel shaders run: BLENDFACTORALPHA is already drawn
through the stages' ps.1.1 program (d3d_ps.c, for Age of Mythology's
sea) but never claimed. MULTIPLYADD (Arg0 + Arg1 x Arg2, a `mad`) is
not translated, and needs the stage's COLORARG0/ALPHAARG0.

## Boot 253: the menu is reached; the game draws wrong

820a4053 (MULTIPLYADD drawn, both caps claimed), V9XHAL.DLL alone on
M-VEYK4N, hash matched. The owner: **"Yes i come to the menu"**, the
first time on this driver; "But when starting the game its glitchy".
What is wrong is not known yet; the owner offered a video.

V9XD9 passed on this boot, run while the owner had the game open (it
ended the game; my mistake). V9XD32 was refused the screen
(`DDERR_EXCLUSIVEMODEALREADYSET`) for the same reason, so it has no
result on this build.

### The logs after the glitchy game and a crash (boot 253, 20:21)

Read-only capture with the game still open
([evidence](../probe/cezanne-gta-sa-2026-12-19/boot253-mad/)): file list,
one V9XTRACE snapshot with no DirectDraw object opened, V9XTRACE.INI and
the logs. The owner reported "Now on start I have a crash" while
starting HyperSnap for photos.

- **The crash is the game's.** V9XTRACE.INI (build 820a4053): C0000005
  at **007480DBh in gta_sa.exe**, after the driver's last call
  (FlipToGDISurface) had returned. That address is in the game's window
  procedure, the WM_ACTIVATEAPP (1Ch) case. In game state 2 or 4 (its
  two intro-video states) it calls through the video pointer at
  C920D8h without checking it for null. A focus change during the intro
  videos, here most likely HyperSnap, crashes it on any driver.
- **The glitches: fogged vertices are refused.** `Dp2RefusedFvf=6888`,
  last FVF **0x21C4**: XYZRHW, diffuse, specular, one texture set, and
  the driver-only D3DFVF_FOG (2000h). V9XD7.LOG's `dx8-fvf` lines show
  it on ops 3Ah and 3Ch. The game asks for software vertex processing
  (boot 238), so the runtime transforms its vertices and, because the
  driver claims D3DPMISCCAPS_FOGINFVF (required of a PS 2.0 driver by
  the 9.0c runtime; d3d_caps9.c), writes the fog value as a separate
  field. `v9x_dp2_fvf_layout` refuses any such vertex on purpose: the
  field's place in the vertex is not documented. Every fogged draw, most
  likely the whole world, is dropped. 145 log lines are kept, so the
  split between GTA and the V9XD9 run on the same boot is not known;
  the last refusal is GTA's.
- Also logged: 45 refusals with FVF 0 on op 3Bh (a draw with neither
  an FVF nor a declaration the core holds), owner not known.

Next: place the fog value by measurement. Log the stride and the first
vertex's dwords of a refused FOG draw, then lay it out (between
specular and the texture coordinates, if the bytes say so) instead of
refusing it.

## Boots 255-256: the fog value placed; the world draws, slowly

Boot 255, 9208b750 (the probe): `V9XFOG.LOG` logged eight refused
draws, all FVF 21C4h, stride 36, op 3Ch. Dword 6 of each vertex,
between specular and the coordinates, is the same for vertices at one
position whatever their colour, and falls with distance linearly in
1/rhw (0.9844 at 36.1, 0.9805 at 43.9): the fog factor. Dwords 7-8 are
the coordinates. The owner's photo of that build
(`owner-photo-boot255-fog-refused.jpg`): sky, a few poles, flat grey;
the in-game intro (the drive into Los Santos) black with sound.

Boot 256, c419621f (the value placed, carried as the specular alpha):
`Dp2RefusedFvf=0`; 8,738,117 triangles drawn, 1,866 flips. The owner's
photo (`owner-photo-boot256-fog-placed.jpg`
[here](../probe/cezanne-gta-sa-2026-12-19/boot256-fog/)): the street at
Grove Street drawn and textured, CJ, walls, trees, the bike. A blue band
stands where the far buildings should be. "now its better but its not
perfect. It's slow. And not everything is drawing"; "The gameintro
shows only 2 frames. It's crucial slow".

Open, not yet looked into:
- **The speed.** No profile taken. On the same run:
  `DrawsIntoPresented=98829` (submitted batches aimed at the page the
  panel was last told to show), and **259 Direct3D contexts created and
  destroyed** by one run of the game. Either may cost time; neither is
  shown to.
- The far buildings (the blue band).
- `Dp2Unparsed=257`, last op 81 (BLT).

## Boots 256-257: the speed was uncached video memory; the picture freezes

V9XPROF on boot 256 (c419621f; GTA started by the profiler, the owner
playing; 349,194 samples, none lost;
[evidence](../probe/cezanne-gta-sa-2026-12-19/boot257-wc/)). From 60 s
on, **97% of samples in V9XHAL.DLL**, under 1% in the game and D3D9.DLL.
By exact function (wdis listings of the build's objects):

| Share | Function |
|---|---|
| 36.5% | `d3d_core!v9x_d3d_texblt_chain`, on its byte-copy store into video memory |
| 21.7% | `d3d_vi!v9x_d3d_vi_arena_copy`, each draw's vertices and programs |
| 18.3% | `d3d_vi!v9x_d3d_vi_texture_write_cells` |
| 13.3% | `gfx9_standard!v9x_gfx9_standard_offset` |

All are CPU stores to the frame buffer. The Cezanne row had never opted
in to write-combining. Its BIOS covers E0000000 up with an explicit UC
MTRR (`Mtrr0=e0000000 e0000800`, `MtrrWrite=refused`), and the 16 MiB
`PatWrite` came from elsewhere. 8485f817 gives the row Carrizo's
settings: BAR256, the PAT fallback, and the CP window's cover. Boot
257's `V9XBOOT.INI`: **`PatWrite=ok pages=0000EC00`**, the whole
236 MiB.

The owner on boot 257: **"The game itself seems to run fluently but i
am totally blind and can just trigger frames by reentering from the
menu"** (pressing Enter to resume). So the speed is fixed, and the
display is a separate fault. The snapshot after that run:
- `D3dContextCreates=1525` (259 on the shorter boot 256 run, 17 on
  boot 253): the count grows with time in game.
- `FlipHandled=3445`, few for minutes of play.
- `DrawsIntoPresented=901219`.
- V9XD7.LOG has 58 `gdi2-caps9` lines this boot; the runtime reads the
  caps at each device creation and reset.

Read together, the game seems to lose and reset its device over and
over, a frame drawn at each reset. That is a hypothesis: neither the
reason for a reset nor where an in-game frame goes is measured yet. The
present trace keeps only its last 32 events, which were the menu's
normal flips.

## Boots 258-259: the reset was the refused StretchRect; playable

Each reset followed a StretchRect the driver handed back to the
runtime. Three runs, at three sizes:

| Boot | Unparsed BLTs (op 81) | Contexts | FlipToGDISurface |
|---|---|---|---|
| 253 | 14 | 21 | 27 |
| 256 | 257 | 259 | 264 |
| 257 | 1,522 | 1,525 | 1,535 |

GTA's colour filter copies the back buffer every frame in game; the
menus do not.

- b145c6fa copies the BLT in the driver (`v9x_d3d_ddi9_blt`). Boot 258
  ([evidence](../probe/cezanne-gta-sa-2026-12-19/boot259-blt/)): the
  logged records confirm the 52-byte layout (source handle, rectangle,
  mip; destination handle, rectangle, mip; flags). GTA copies its
  800x600 back buffer into an 800x600 texture, flags 0. Every one was
  still refused because the destination is a held texture, which the
  check excluded (1,073 BLTs, 1,075 contexts). "No same behavour".
- 931d4b0a takes held destinations. Boot 259: **"Now its playable ...
  i am not blind anymore"**, but "lagging in a classical way" and "The
  game seems slower than before", glitches as before. The snapshot:
  `D3dContextCreates=2`, `Dp2Unparsed=0`, `CountFlipToGDISurface=4`,
  `FlipHandled=2174`, `DrawsIntoPresented=0`, 30,860,377 triangles.
  The reset loop is gone. The 901,219 draws "into the presented page" on
  boot 257 were part of it.

Open:
- **The speed again.** Not profiled on this build. The likely new cost
  is the BLT itself: 800x600x4 bytes read from video memory and written
  back by the CPU each frame. Moving it to the engine (SDMA or a
  textured quad) would remove the reads.
- The glitches, and the far buildings (the blue band).

## Boots 259-260: the BLT on SDMA; fast, flickering

V9XPROF on boot 259 (931d4b0a, 396,038 samples;
[evidence](../probe/cezanne-gta-sa-2026-12-19/boot260-sdma-blt/)):
**92.7% of the in-game samples in `v9x_d3d_ddi9_blt_copy`**, the CPU
reading the back buffer. The texture-upload functions that led the
boot 256 profile are no longer in the top entries.

9280442c sends a BLT with equal rectangles to the engine's copy (SDMA0,
`ops->copy`). eng_soc15.c drains the CP before a copy and settles SDMA
before the next CP batch. Boot 260, the owner: **"Its run fast. No
slowness anymore. But it has gliches and it flickers hard."** The
snapshot: `Dp2Triangles=213163656` (30,860,377 on boot 259),
`FlipHandled=7009`, 2 contexts, no unparsed commands, no engine
timeouts or resets, `DrawsIntoPresented=0`. The counters show nothing
of the flicker. A video was asked for.

Open: the hard flicker and the glitches, and the far buildings.

## Boot 261: the flicker was the BLT copying the shown page

The owner's FLICKER4.MP4 (boot 260), 16 consecutive frames at 60 fps
([sheet](../probe/cezanne-gta-sa-2026-12-19/boot260-sdma-blt/FLICKER4-16-consecutive-frames.png)):
the colour grading alternates frame by frame, the sky pink then a pale
green-white, and a light bar at the top centre comes and goes. SDMA
ordering was ruled out by reading: the CP is drained before a copy, and
the next CP batch settles SDMA and syncs its caches.

1725663e takes a BLT source in the flip chain as the context's bound
target, the frame being drawn, as `v9x_d3d_ddi7_set_target` already
rebinds a target that names the shown page. Boot 261: all eight logged
`dx9-blt-rebound` lines are handle 4 naming surface 831D846C while the
bound target was 831BD8C0
([lines](../probe/cezanne-gta-sa-2026-12-19/boot261-rebound/)). So the
handle did name the other page, and GTA's filter had blended the
previous, already-filtered frame. The owner: **"Ite flicker is gone.
The graphical issues still exits ... I mean the glitches"**.

Open: the glitches (the white, untextured-looking blocks in the
courtyard in FLICKER4.MP4) and the far buildings (the blue band).

## Boots 262-264: the handle table was full of GTA's managed textures

Boot 261's log: `Dp2RefusedBuffers=155380`, 109 `csex-full` (the 4,096
CreateSurfaceEx entries full) and 1,779 `unknown-handle`.

- 8172bc03 guessed that destroyed held copies were never freed, and
  dropped them by memory on DestroySurface. Boot 262: the owner's photos
  ([sheet](../probe/cezanne-gta-sa-2026-12-19/boot263-census/owner-photos-boot262-radar-broken.png))
  show the radar, a blue disc before, as a black square with white
  blocks. The table still filled (20 `csex-full`), and 488,161 buffers
  were refused. Reverted in b0670e4c, and the owner confirmed the radar
  back on boot 263.
- 42aa9874's census, boot 263
  ([lines](../probe/cezanne-gta-sa-2026-12-19/boot263-census/)): 4,096
  used, 4,093 held, all GTA's; 3,353 textures, **3,108 of them
  system-memory surfaces**, the runtime's copies of managed textures;
  740 buffers; 4,230 handles entered and 119 retired since boot,
  handles 1 to 5,449. DirectDraw's CreateSurface and DestroySurface were
  equal at 2,470. The owner: "The mor I play the more glitches I got".
- e528e4f9 makes the table 16,384 entries. Boot 264
  ([evidence](../probe/cezanne-gta-sa-2026-12-19/boot264-16k/)): V9XD32
  and V9XD9 pass first. After the owner's run, **`Dp2RefusedBuffers=1`**
  (1,458,749 on boot 263), no `csex-full`, 370 million triangles. The
  owner: **"It's far more stable. But some textures are still not
  drwan ... things which are 20 meters away are not drawn. When i go or
  drive this things are drawn in the way i go"**, and "buildings far
  away are also half drawn".

Also on boot 264: 123 `setrt-refused`. 78 pair a back buffer with depth
5EDh, the transient the target code already describes. 45 pair texture
724h with the main depth 8, reason not logged. 45 in several minutes is
too few to explain objects missing every frame.

Open:
- The late objects and the half-drawn buildings. GTA's draw-distance
  setting and its own streaming are not ruled out; a video and the
  setting were asked of the owner.
- Why texture 724h is refused as a target.

## Boot 265: the white band is screen-fixed; not a refused target

The owner's gtaglitchrunner.mp4 (boot 264; one frame a second in
[this sheet](../probe/cezanne-gta-sa-2026-12-19/boot264-16k/owner-video-gtaglitchrunner-1fps.png)):
a flat white band sits in the same place on screen in every frame, just
below the horizon and about a third of the width, whichever way the
camera turns. It covers the far road and buildings. It is the "blue
band" of boot 256, white since StretchRect is copied. Draw Distance on
the owner's slider: "5 lines".

0d3090aa logs the size, caps and format of a refused render target. On
boot 265, after the owner's daylight run ("nothing changed"), the boot
logged **no `setrt-refused` at all**. The 45 refusals of texture 724h on
boot 264 came from that boot's other processes, V9XD32 and V9XD9, run
first. The empty-effect-texture idea is ruled out.

Not measured, next to test: a hard-edged band at fixed screen height,
in front of distant geometry, is what GTA's lower sky band would look
like drawn in front of the world instead of behind it (a depth test or
an order the driver changes). The draw that makes the band is not
identified.

## Boot 271: depth grabs; the band is not corrupt depth tiles

The 1.10.0 build (bd23174e grab) with `V9XTRACE -grab:900x5`, owner
playing at 1920x1440. Five colour frames and five depth buffers
(`SW_4KB_Z`, D24S8, cut at 8 MiB = the first 1088 rows), decoded with
`tools/diag/zgrab.py`.
[Frame 2](../probe/cezanne-gta-sa-2026-12-19/boot271-zgrab/frame2-960.png)
and [frame 3](../probe/cezanne-gta-sa-2026-12-19/boot271-zgrab/frame3-960.png)
show the fault; frame 4 looks at the ground and is clean.

- The untiling is right: frame 4's depth
  ([image](../probe/cezanne-gta-sa-2026-12-19/boot271-zgrab/frame4-depth-960.png))
  is a smooth ground plane with CJ's silhouette where the colour frame
  has him. No cell has bits 31:24 set.
- Frame 3: two edges cross the full width at rows 339 and 618, at
  x=1100, 1500 and 1800 alike. Neither is a multiple of 8 or 32. Below
  339 the colour turns to flat sky colour and the depth to a smooth
  plane, FD790D at row 339 to FD7A8D at row 393, rising slowly with x
  (0.9901 of full scale). The distant scenery beside it holds FF79xx
  (0.998). Something nearly screen-parallel wrote depth in front of the
  far scenery there; the near hill on the left (FAxxxx) still covers it.
- Frame 2: the cream patches carry one constant depth, FFFB4B, while
  the scenery around them holds FFD0xx-FFD9xx, nearer. There the far
  scenery is missing, not hidden: what shows is the background, at a
  depth the scenery would have passed.

Killed: corrupt depth tiles. The edges fall on arbitrary rows and the
values inside the band are smooth planes, not garbage. Open, not
distinguished by these grabs: a far-plane polygon drawn at the wrong
depth (frame 3) and far geometry not drawn at all in screen-row bands
(frame 2) may be one fault or two. Next: a draw capture of one faulty
frame, to find the primitive that writes FD79xx and what its vertices
carry.

## Boot 275: the sky writes the band's depth

48d6a318 logs each frame's DDI 8/9 draws beside the grab
(`V9XDRAW<n>.BIN`, `tools/diag/drawlog.py`). Eight grabs, 650 to 1435
draws a frame, all kept.

- Draws 17-19 of every in-game frame are the sky background: FVF 144h
  (XYZRHW, diffuse, one texture), fixed function, a list of six
  triangles and two fans, together covering the whole screen, depth
  0.989-0.991. States ZENABLE 1, ZWRITE 1, ZFUNC 8 (ALWAYS), blending
  on. Draws 20-22 (sun, clouds) the same at 0.9997-1.0.
- The far world after it: FVF 21C4h at 0.9996-0.99999, ZFUNC 4
  (LESSEQUAL). Against the sky's 0.990 each of those fails.
- The states are tracked: hundreds of draws a frame log ZWRITE 0. GTA
  asks for the sky's depth write.

So with nothing between them the sky would hide every far object on
screen, not bands. Something clears depth between the sky and the
world, and in some strips of the sky that clear loses. The boot's
counters fit a depth clear every frame: 14512 Clear2 calls, 7002 of
them with colour, none refused, none through the plain-depth engine
path (`Dp2Clear2EngineDepth=0`): GTA's D24S8 clears go through
`v9x_hal_depth_stencil_fill`, which the Cezanne draws on the CP
(`v9x_d3d_vi_depth_fill`). Not measured yet: where that clear sits in
the frame. 6ce42a67 logs each Clear2 in sequence.

## Boot 276: no clear between the sky and the world

With 6ce42a67, all seven in-game frames run the same way: a full-screen
depth and stencil clear to 1.0, then the sky (records 19-22), then the
world. Nothing clears depth after the sky. The killed hypothesis: a
depth clear racing the sky's draws.

Frame 5 (station, train) shows the fault: sky-coloured holes with hard
edges behind the station building. Its depth: 0.99039 in the holes,
the sky's value; the left building, at 0.9901-0.9908 by its draw
(record 614), shows and holds about the same; the far objects drawn over
the hole (records 316-317 and others, 0.9998-0.9999, LESSEQUAL) are
missing. So the driver does what the logged states say: everything
farther than the sky's 0.990 fails against it. With a usual projection
0.990 is a few metres from the camera, so on hardware where GTA looks
right the sky cannot both write and test at those states and that
depth. Unexplained: what differs. 3a398e80 and the next build log the
sky's vertices, every render state and every VIEWPORTINFO and ZRANGE in
sequence.

## Boot 277: the target switch turns depth on

With d6ac384e (render states in sequence), all six in-game frames:
each frame ends with ZWRITEENABLE 0, ZENABLE 0, ZFUNC ALWAYS (the
HUD), and GTA sends no depth state again until after the sky. Between,
it renders to texture targets with no depth and switches back to the
back buffer with its D24S8. The draws on the texture targets log 0/0,
the sky 1/1. `v9x_d3d_set_target_lcl` applies the DDK's DX5
SetRenderTarget rule (a depth surface attached turns depth test and
write on); at DDI 8 the runtime owns both states and a target switch
changes neither.

Fixed in eacec512: `v9x_d3d_ddi7_set_target` keeps ZENABLE and
ZWRITEENABLE for a DDI 8 context, and `v9x_d3d_describe_draw` drops
depth test and write when no depth surface is bound. e6981c5f does the
same in the DX6 `V9xD3dSetRenderTarget` callback and logs every
binding.

## Boots 278-279: fixed

- Boot 278 (eacec512): the owner, "YESSSSSSS", "It's fully working",
  "Even Inside houses": the indoor blackness of boot 271 is gone too
  ([cutscene](../probe/cezanne-gta-sa-2026-12-19/boot279-fixed/boot278-indoor-cutscene-960.png)).
  Grabs 1, 2, 3 and 5 draw the sky at 0/0. Grab 7, at night, still drew
  it at 1/1 with holes
  ([frame](../probe/cezanne-gta-sa-2026-12-19/boot279-fixed/boot278-night-holes-960.png))
  after the same records as grab 5; nothing logged sets ZENABLE there.
  Not explained.
- Boot 279 (e6981c5f), two runs: every sky of eleven in-game frames at
  0/0, every binding through the DP2 records, none through the callback.
  So the callback is not what grab 7 took; the cause of grab 7 is not
  found and did not recur. The night run's pictures are whole at night
  ([02:01](../probe/cezanne-gta-sa-2026-12-19/boot279-fixed/night-0201-960.png))
  and at dawn
  ([05:37](../probe/cezanne-gta-sa-2026-12-19/boot279-fixed/dawn-0537-960.png)).

Left open from the owner (chat, 2026-12-21): the radar glitches
sometimes on entering a house ("a heisenbug"); not looked at. Their
list for other programs: ATI3DCIF, OpenGL and Glide untested; no
256-colour modes (Anno 1602); sound on one output only, none on HDMI or
the second output; Moorfrosch slow and crashing; Settlers IV.
