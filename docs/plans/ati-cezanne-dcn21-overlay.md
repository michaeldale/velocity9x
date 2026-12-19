# Cezanne: a DirectDraw overlay on DCN 2.1's second pipe

Started 2026-12-19 (Michael chose it over returning the scanout to the
GDI page). Branch `cezanne-outstanding`. Machine M-VEYK4N (GitHub 27).

## Why

GTA San Andreas plays its videos through DirectShow, and on the
Cezanne the owner hears them and sees nothing
([issue](../issues/2026-12-19-cezanne-gta-sa-quits-before-menu.md)).
This driver offers DirectDraw no overlay, no FourCC surface and no
stretch blit, on any card, so DirectShow's renderer draws an RGB
picture into the primary surface, the GDI page at offset 0. In the game
the scanout shows the second page of its FLIP chain: V9XRNAU read
HUBPREQ0_DCSURF_PRIMARY_SURFACE_ADDRESS 001E7800h twice during runs on
boot 239 (one 800x600 page up; the desktop reads 0). The second
reading fell in the usual video window (25-35 s in); pipe 1's address
read 0. Windowed, in Media Player, the same video plays with picture.

The renderer of the time asks the driver for an overlay first, which
shows over whatever page is scanned out. DCN 2.1 has four pipes and the
video BIOS drives only pipe 0 (boot 58: HUBP1-3 blanked, OTG0 alone
running), so pipe 1 can be that overlay.

## What DirectShow needs (Windows 98, DirectX 9's Video Renderer)

- Caps: DDCAPS_OVERLAY, DDCAPS_OVERLAYSTRETCH (the video is stretched
  to the window or the screen), dwMaxVisibleOverlays 1, the min/max
  stretch factors, alignment fields; overlay surface pixel formats the
  decoder can write (RGB, or a FourCC such as YUY2 if the hardware takes
  one). Destination colour keying (DDCKEYCAPS_DESTOVERLAY) is what the
  renderer prefers for windowed playback; whether it is required is to be
  checked.
- Surfaces: CanCreateSurface and CreateSurface accept DDSCAPS_OVERLAY
  (a flipping chain of them), placed in the heap on the alignment the
  plane needs.
- Callbacks: UpdateOverlay (show, hide, source and destination rects,
  colour key), SetOverlayPosition, and Flip of an overlay chain, which
  moves the plane's address at the vertical update as pipe 0's flips do.

## Phases

0. **Read pipe 1, DPP1, MPC and the power gates on the card** (done
   2026-12-20, boot 239: powered, DTOs off, desktop scaled 1024x768 to
   2560x1440 by pipe 0; [record](../decisions/2026-12-20-cezanne-dcn21-overlay-sequence.md)), read
   only (V9XRNAU grows the registers Phase 1 names). Gate: the state the
   video BIOS leaves, recorded; nothing written.
1. **The bring-up sequence from Linux DC** (dcn20/dcn21 hwseq, hubp,
   dpp, mpc, dccg): power-up of HUBP1/DPP1, DPP clock, surface config,
   viewport, the DLG/TTU/RQ minimum for a linear surface, DPP bypass and
   scaler, MPC tree insertion and removal; which pixel formats HUBP takes
   (packed 4:2:2 or 4:2:0 only). Written up as a decision record before
   any write. (Done 2026-12-20 from source, same record: no packed 4:2:2
   in DC; position is DPP1's RECOUT; DPP clock before any DPP1 access.)
2. **A plane on the card, outside DirectDraw**: a probe (V9XOVL) that
   puts an unscaled ARGB8888 rectangle from the heap on top of the
   desktop through pipe 1, holds it for a few seconds, and takes it down,
   reading back every register. Gate: the rectangle on the monitor (owner
   or a photo; screenshots cannot see a plane), the desktop untouched
   after, no hang. The register arithmetic as pure functions with host
   tests (`dcn21_overlay.c` beside `dcn21_scanout.c`).
3. **Scaling**: DPP1's scaler for an upscale (the video's size to the
   window's or the screen's), then the format the decoder writes (RGB565
   or XRGB8888 first; a YCbCr format if HUBP takes one DirectShow
   offers). Gate: V9XOVL stretched rectangles exact in a photo.
4. **DirectDraw overlay plumbing** in V9XDISP.DRV's caps and V9XHAL.DLL's
   callbacks, Cezanne only (engine cap stamped by the row). Host tests
   for the policy (rect clipping, stretch limits, placement). Gate: Media
   Player's video through an overlay (its properties name the renderer's
   mode), then GTA's videos with picture.
5. **Release behaviour**: the plane taken down on mode change, DOS box,
   exclusive-mode exit and process death (DDHELP), so a crashed player
   cannot leave a plane on screen.

## Risks

- A plane programmed without DML-computed request parameters can
  underflow (garbage lines) or, by Linux's account, hang the pipe; Phase
  1 is to say how Linux handles a plane it did not size with DML, and
  Phase 2 holds the plane for seconds only.
- Power gating handled by the DMCUB firmware on DCN 2.1 would need its
  cooperation; Phase 0 reads the gate status first.
- The owner restarts the machine by hand after a hang; every write
  phase gets a heads-up and a short window.

## Fallback

If pipe 1 cannot be brought up safely, the same DirectDraw overlay can
be composited in software: on each overlay flip the HAL stretches the
overlay surface into the page being scanned out. No DCN writes; CPU
cost and tearing. Phase 4's plumbing serves both.
