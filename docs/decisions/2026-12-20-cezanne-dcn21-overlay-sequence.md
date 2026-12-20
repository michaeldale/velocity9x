# The DCN 2.1 overlay sequence, from Linux DC (not yet run)

Date: 2026-12-20. Phase 1 of
[the overlay plan](../plans/ati-cezanne-dcn21-overlay.md). Everything here
is a reading of Linux v6.12's display core (drivers/gpu/drm/amd/display/
dc: hwss dcn20/dcn21, hubp dcn10/20/21, dpp dcn10/20, mpc dcn10/20, dccg
dcn21; dcn_2_1_0_offset.h and _sh_mask.h). None of it has touched the
card. Byte offsets are (index + segment base) x 4 with DCN_BASE 12h,
C0h, 34C0h (renoir_ip_offset.h); the checks against offsets already
measured agree (HUBPREQ0 primary address 0EB28h, HUBP0 DCHUBP_CNTL
0EACCh, OTG0_CONTROL 14004h). The DPP clock DTOs are the only registers
here in base index 1.

## Strides

Pipe 1 is pipe 0 plus: HUBP/HUBPREQ/HUBPRET +370h, DPP_TOP/CNVC/DSCL/CM
+5ACh, MPCC +6Ch. Fields are the same for every pipe.

## Bring-up (dcn20_program_pipe, dcn20_enable_plane, dcn20_update_dchubp_dpp)

0. OTG0 master update lock (OTG0_OTG_GLOBAL_CONTROL0 14140h
   OTG_MASTER_UPDATE_LOCK_SEL 0; OTG0_OTG_MASTER_UPDATE_LOCK 1412Ch bit
   0, wait for bit 8). Everything below takes effect at the next
   VUPDATE after the unlock.
1. Power: DC_IP_REQUEST_CNTL 0D5C8h bit 0 = 1; DOMAIN3_PG_CONFIG 0D518h
   (DPP1) POWER_GATE bit 8 = 0, wait DOMAIN3_PG_STATUS 0D51Ch [31:30] =
   0; DOMAIN2 (HUBP1) 0D510h/0D514h the same; IP_REQUEST_EN = 0.
   POWER_FORCEON (bit 0) set by the BIOS keeps a domain on regardless.
2. HUBP1 clock (HUBP1_HUBP_CLK_CNTL 0EE40h bit 0), the DEDCN21-133 bit
   (HUBP1_HUBPREQ_DEBUG 0EE4Ch = 1 << 26), and HUBP0's system aperture
   and L1 TLB copied (0EF4Ch, 0EF50h, 0EF84h).
3. **DPP clock before any DPP1 register**: DPP_TOP1_DPP_CONTROL 10BC0h
   bit 4; DPPCLK1_DTO_PARAM 00568h (copy DPPCLK0's 00564h);
   DPPCLK_DTO_CTRL 005D8h bit 4. dccg21_update_dpp_dto warns of a hard
   hang on a DPP register access with no clock.
4. HUBP1: VTG_SEL 0 (OTG0) in DCHUBP_CNTL 0EE3Ch; HUBPREQ_DEBUG_DB
   0EE48h = 1 << 8; then the requestor, deadline and TTU registers
   (below).
5. DPP1 format: CNVC_CFG1_FORMAT_CONTROL 10BECh, CNVC_SURFACE_PIXEL_FORMAT
   10BE8h; input CSC bypass for RGB (CM1_CM_ICSC_CONTROL 10D18h = 0) or
   BT.709 coefficients for YCbCr; DPP memory power (10F34h, 10CD8h,
   10CCCh).
6. MPC: MPCC1 TOP_SEL 11D30h = 1, BOT_SEL 11D34h = 0, OPP_ID 11D38h =
   0, UPDATE_LOCK_SEL 11D44h = 0, CONTROL 11D3Ch (TOP_BOT_BLENDING,
   global alpha FFh for opaque), gains 11D48h-11D50h = 1F000h;
   MPC_OUT0_MUX 12114h = 1. MPCC0 stays. Linux inserts at the bottom; the
   overlay needs the insert-above path.
7. **Position and size are DPP1's scaler output**: DSCL1_RECOUT_START
   10CB4h, _SIZE 10CB8h, DSCL1_MPC_SIZE 10CBCh (the stream's active
   size); outside RECOUT the MPCC shows pipe 0. Unscaled: DSCL_MODE 0
   (444 bypass), autocal and control 0, line buffer configured anyway.
   Upscale: mode 1 (RGB), ratios (src/dst x 2^24) and inits ((ratio +
   taps + 1) / 2), 2 taps with the hard-coded coefficients
   (DSCL_2TAP_CONTROL 10C68h), avoiding the coefficient RAM.
8. Viewport (source rectangle): HUBP1 PRI_VIEWPORT_START/DIMENSION
   0EE14h/0EE18h and the SEC copies 0EE24h/0EE28h.
9. Surface: no DCC (0EED8h), linear (TILING_CONFIG 0EE0Ch = 0),
   ADDR_CONFIG copied, pitch in pixels less one (0EE8Ch; linear pitch
   "32 pixel aligned" by dc_hw_types.h, unverified), pixel format
   (0EE04h).
10. Address: FLIP_CONTROL 0EEDCh vsync flip, VMID settings copied, high
    then low (0EE9Ch, 0EE98h).
11. Unblank: DCHUBP_CNTL BLANK_EN and TTU_DISABLE 0.
12. Colour management as pipe 0's; the output gamma (MPCC OGAM) moves to
    the top MPCC (inferred, not measured).
13. Unlock; poll FLIP_PENDING clear.

Removal (dcn10_plane_atomic_disconnect, mpc1_remove_mpcc,
dcn20_plane_atomic_disable): lock, MPC_OUT0_MUX 0, MPCC1 selects 0Fh,
unlock, wait MPCC1_MPCC_STATUS idle, blank HUBP1 and wait for no
outstanding requests, HUBP and DPP clocks off, power gates back on.

## Pixel formats

Codes shared by HUBP and CNVC: ARGB1555 1, RGB565 3, ARGB8888 8,
AYCrCb8888 (packed 4:4:4) 12, NV12 65, P010 67, and others. **No packed
4:2:2 (YUY2, UYVY) exists in DC.** The overlay offers RGB formats first;
YUY2 would need a CPU conversion to AYCrCb8888 (byte order unverified).

## Request timing (DLG, TTU, RQ)

DC writes every one of them (hubp21_program_requestor,
hubp2_program_deadline, hubp2_setup_interdependent) from the DML. For a
linear plane on the same OTG most can be copied from pipe 0: the RQ
sizes, the timing-only ones (REF_FREQ_TO_PIX_FREQ, DST_DIMENSIONS,
BLANK_OFFSET, the QoS watermarks and levels). The per-line delivery
deadlines (PER_LINE_DELIVERY 0EFE4h and _PRE) scale with the plane's
width: copying the full-screen value gives a later deadline than a
narrower plane needs, the underflow direction. Prefetch, VBLANK and FLIP
parameters copied for want of the DML (a guess). DCN 2.1's VBLANK_5/6
and FLIP_3/4 are not double-buffered.

## Hazards

Watermarks are global and sized for one plane, so heavy memory traffic
could underflow the overlay (HUBP_UNDERFLOW_STATUS in DCHUBP_CNTL
[30:28], cleared by bit 31). The cursor is per pipe: for it to show over
the overlay HUBP1's and DPP1's cursors must be programmed too. No DMCUB
cooperation is needed for these steps on DCN 2.1 (its surface-flip
workaround and hardware lock are off for this ASIC).

## Phase 0 on the card (boot 239, read only)

`V9XRNAU /overlay` (new mode; RNAU.VXD's windows grew to match) read 341
registers on M-VEYK4N at the 1024x768x16 desktop: no hang, all accepted
([capture](../probe/cezanne-gta-sa-2026-12-19/V9XRNAU-boot239-overlay-phase0.INI)).
DPP1's block was not read.

- **Power**: DOMAIN0-3 PG_CONFIG 0 (not gated, not forced) and
  PG_STATUS 10000000h each (PGFSM_PWR_STATUS 0: on). Pipe 1 needs no
  ungating. DC_IP_REQUEST_CNTL is 1 as the BIOS left it.
- **DPP clocks**: DPPCLK0 and DPPCLK1 DTO_PARAM 0 and DPPCLK_DTO_CTRL 0:
  the DTOs are off for pipe 0 too, so the DPP clock is the global one and
  pipe 1 should need only DPP_TOP1_DPP_CONTROL's DPP_CLOCK_ENABLE (pipe
  0's DPP_TOP0 reads F0000010h, bit 4 set). Not yet tried.
- **HUBP1**: DCHUBP_CNTL 000F001Bh (blanked, no outstanding requests,
  VTG_SEL 1: OTG1), HUBP_CLK_CNTL 00500000h (clock off), surface
  format 8 left over, pitch and address 0. HUBP0: DCHUBP_CNTL
  100F0002h, CLK_CNTL 00F11111h.
- **Request sizes**: DCHUBP_REQ_SIZE_CONFIG HUBP0 055D0300h, HUBP1
  055D1B00h (they differ); DCN_EXPANSION_MODE 55h both.
- **MPC**: MPCC0 TOP_SEL 0, OPP_ID 0, CONTROL FFFF0461h; MPCC1 TOP_SEL
  1, BOT_SEL 1, OPP_ID 1, CONTROL FFFF0461h, STATUS 1 (idle); MPC_OUT0_MUX
  0. Both MPCC OGAM modes 0 (bypass), so the output gamma does not move
  with the top MPCC.
- **The desktop is scaled by pipe 0**: HUBP0's viewport 1024x768
  (0EAA8h 03000400h) and DSCL0 SCL_MODE 1 (RGB scaling) with RECOUT and
  MPC_SIZE 2560x1440 (05A00A00h): the panel runs 2560x1440 and the
  video BIOS stretches every mode to it. So the overlay's RECOUT is in
  2560x1440 coordinates, and DPP1's scaler is needed for every overlay,
  not only for a stretched one: a rectangle in desktop pixels maps by the
  same factors (2.5 and 1.875 here).

## Phase 2 on the card (boot 239, first writes)

V9XOVL.EXE with OVL.VXD (new; writes only to pipe 1, MPCC1, OPP 0's mux
and OTG 0's lock). The sequence is the one above cut down by Phase 0:
pipe 1 made a copy of pipe 0 register by register (147 operations: the
HUBP, HUBPREQ and DPP blocks, MPCC0's gains and alpha settings), with
its own surface address and pitch, then put above MPCC0 in OPP 0's tree.
It ran in three steps under OTG 0's lock: up A (clocks, then copies,
address, VTG_SEL 0, MPCC1 top DPP1 / bottom MPCC0 / OPP 0 / mode
TOP_BOT_BLENDING), up B (unblank, mux to MPCC1), and down (mux back,
MPCC1's settings as found, blank, drain, clock gates as found). The
surface was a 1024x768x16 off-screen DirectDraw surface with colour
bars, at GPU address F4_0018_0000, pitch 2048 bytes
([state](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot239-state.INI),
[run](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot239-show1.INI)).

- No hang; the desktop came back and the machine stayed up.
- The lock status (bit 8) set on the first poll every time.
- HUBP1 took the address: EARLIEST_INUSE F4_0018_0000 right after up B
  and still 10 s later.
- Ten seconds in, HUBP1's DCHUBP_CNTL read 800F0002h: unblanked, not
  in blank, UNDERFLOW_STATUS 0. MPCC1_STATUS 2 (busy) and the mux at 1.
- After down: HUBP1 1Bh as found, its clock 00500000h, DPP_TOP1's clock
  bit off, mux 0. MPCC1_STATUS read 0, where it read 1 (idle) before.
  Pipe 0's UNDERFLOW_STATUS read 1 before the run and after it, so the
  flag was already set at boot and proves nothing either way.
- The owner had asked to wait, and the run went ahead, but they saw
  it: "the colors was white yellow green, blue, pink in this order"
  (chat, 16:55 UTC). So the plane reached the panel. Five colours named
  for eight bars drawn (white, yellow, cyan, green, magenta, red, blue,
  grey), and blue before pink where the pattern has magenta first: a
  recollection, or a wrong colour order (a channel swap would move
  bars). Frame, diagonal and bar order are to be checked on a watched
  rerun. Agent screenshots read the GDI shadow and show no overlay.
- **After removal the panel stayed black** ("I don't see anything now",
  then "I write blind"); the owner restarted. Windows kept running (the
  agent answered). Read after it: the mux at 0 (MPCC0), MPCC0 untouched,
  HUBP0 unchanged, MPCC1 restored to the selects found (top DPP1, bottom
  1, OPP 1) and MPCC1_STATUS 0, neither idle nor busy.
  Hypotheses, neither yet tested:
  - (a) MPCC1 was left wired to DPP1 when DPP1's clock was gated, and
    stalled the MPC. Linux's removal sets every select to 0Fh and waits
    for MPCC_IDLE before blanking the plane (mpc1_remove_mpcc,
    mpc1_assert_idle_mpcc); this run did neither.
  - (b) Switching OPP 0's mux back from MPCC1 is itself what blanks the
    output.

## Phase 2, second run (boot 240, watched)

The removal now sets MPCC1's selects to 0Fh, as Linux does, then pauses
10 s ([run](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot240-show2.INI)).
The owner watched: "I saw it", and on both runs "there was a diagonal
line too", so the pitch is right.

- After the mux went back and MPCC1's selects were set to 0Fh, the
  owner saw the normal desktop.
- MPCC1_STATUS read 0, not idle, and stayed 0. The probe's idle wait
  ran out and skipped the clock gating.
- The rest of the removal was then run a step at a time with the owner
  watching ([blank](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot240-blank.INI),
  [gate](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot240-gate.INI)):
  - HUBP1 blanked, with its requests drained at the first poll: desktop;
  - VTG_SEL back to 1, then DPP_TOP1's and HUBP1's clocks off as the
    BIOS left them: desktop.

So hypothesis (b) is dead: switching the mux back does not blank the
output. Blanking and gating are also safe once MPCC1 is out of the tree
with 0Fh selects. Run 1's black screen came from writing back the
selects found (top DPP1, bottom MPCC1 itself, OPP 1). Whether it was
those selects alone, or those selects combined with the gating, was not
split. MPCC_IDLE never sets on this hardware in this state, so the
probe no longer waits for it.

## Phase 3, a rectangle (boot 242)

`V9XOVL show 15 256 192 512 384`: a 512x384 surface (pitch 1024 bytes)
over the desktop's middle quarter
([run](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot242-rect.INI)).
- HUBP1's viewport was 512x384 (01800200h).
- DPP1's RECOUT was mapped through pipe 0's 1024x768 to 2560x1440: start
  (640, 360) (01680280h), size 1280x720 (02D00500h). The scaler stayed
  in autoscale with the ratio registers 0, as pipe 0's.
- Every batch ran, including the full removal (selects 0Fh, then blank
  and gate after the pause).
- Fifteen seconds in, HUBP1 read 800F0002h, with no underflow, though
  the per-line timing (DLG) was copied from the full-width plane.
- Afterwards the owner reported the desktop "normal". What the box looked
  like comes in the owner's recording.

Two earlier attempts that day: the first ran the old full-screen build
by mistake (V9XOVL.EXE not redeployed). Its removal stopped before the
gating, as on boot 240, and was finished with `blank` and `gate`. The
second was refused by the pre-check: after a removal MPCC1 never reads
idle again. The pre-check now also accepts MPCC1 with its top select
0Fh.

The bar order the owner first described ("white yellow green blue
pink") was answered by the photos: every photo shows all eight bars in
order. Their first two photos (boot 242,
[1](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot242-autoscale-photo1.jpg),
[2](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot242-autoscale-photo2.png))
showed a scaling fault instead: the source short of its box, the next
row's start after it, garbage below.

## Phase 3 again: the scaler by hand (boots 245-247)

Autoscale copied from pipe 0 does not stretch pipe 1 to its RECOUT:
DSCL has no viewport register to derive a ratio from. V9XOVL and the
driver now set the scaler as Linux does (dpp1_dscl_set_manual_ratio_
init): autocal off, ratio = source / destination in 19 fraction bits
shifted left 5, init = (ratio + 3) / 2 (2 taps). Boot 245, 384x288 into
the desktop's middle quarter: H ratio 004CCCC0h (0.3), V 00666660h
(0.4), no underflow. The owner's photo
([boot 245](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot245-stretch-photo.jpg))
shows one clean box over the desktop: all eight bars in order, the
frame, the diagonal corner to corner.

## Phase 4: the driver's overlay (boots 246-247)

48aaa2ac and 9aa66b64 (ddhal_overlay.c, soc15_scanout.c, dd16.c):
- Boot 246: GetCaps showed the overlay caps and an overlay surface was
  created with a 768-byte row, but UpdateOverlay failed with
  DDERR_NOSTRETCHHW (88760136h) before the driver saw it. The runtime
  also wants DDFXCAPS_OVERLAYSTRETCHX/Y and SHRINKX/Y.
- Boot 247, with those: V9XOVL dd showed, moved (SetOverlayPosition)
  and hid the overlay, every call DD_OK. Photos:
  [shown](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot247-dd-shown-photo.jpg),
  [moved](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot247-dd-moved-photo.jpg).

**Media Player 6.4** (MPLAYER2.EXE, DirectShow's Video Renderer),
boot 247, a video played in a window:
- During playback OPP 0's mux read 1 and MPCC1 busy (2): the renderer
  took the overlay, though the driver claims no colour key
  ([read](../probe/cezanne-gta-sa-2026-12-19/V9XOVL-boot247-mplayer2-playing.INI)).
- HUBP1 then held a 640x480 RGB565 surface with a 1,280-byte row
  ([read](../probe/cezanne-gta-sa-2026-12-19/V9XRNAU-boot247-mplayer2-after.INI)).
- The owner: "the video looks good".
- A second playback in the same session did not use the overlay
  (mux 0, HUBP1 blanked, no HAL calls counted in 32 s). Why the
  renderer chose differently is not known.

The mouse was jerky and left copies of the pointer that cleared only
when something was drawn there, in both playbacks: with the overlay
and without it. So that is not the overlay; it matches the owner's
Settlers IV report ("black artefacts on mouse movements") and is filed
apart.
