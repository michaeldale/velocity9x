# Changelog

All notable Velocity9x changes are recorded here. The project uses semantic
version numbers for product milestones; diagnostic builds retain a separate
build identifier so exact guest-tested binaries remain traceable.

## 1.15.0 - 2027-01-02

- **`ati` package, HD 5000 to HD 7000 cards on a 4K monitor: 1.14.0's 1600x1200 and
  1920x1080 reach PCs with an AMD processor**, Athlon 64 to the FX and Jaguar
  generations, whatever the board. Only some Intel boards had them. The write to the
  BIOS's copy in memory is measured on an FX-6300 with an HD 5450 and an Athlon II with
  an HD 7570 ([record](docs/decisions/2026-12-31-amd-shadow-write.md)).
- **`ati` package, the same cards and monitors: 1920x1080 fills the screen, and smaller
  sizes keep their shape.** 1.14.0 left a dark border round 1920x1080 and stretched
  sizes such as 1280x960 wide inside it. Seen and fixed on an HD 7570, whose owner finds
  1920x1080, 1600x1200 and 1280x960 right. Full-screen DOS windows are not covered, and
  no game has been run
  ([record](docs/decisions/2026-12-31-route-m-hd7570-4k-run.md)).
- **`ati` package, HP t630: games in 256 colours work** at 320x200, 320x240, 640x400,
  640x480, 800x600 and 1024x768.
  Its BIOS has no such modes, so games that asked for one were refused. Measured with
  Quake II's software renderer. Radeon HD 5000 to HD 8000 cards whose BIOS lacks them
  should get them too; none has been tried. Ryzens with Radeon Vega (Cezanne) get the same
  six sizes in another way; Anno 1602 and Infogrames' games play on a 5900HX, by its owner
  ([record](docs/issues/2026-12-31-no-256-colours-on-newer-radeons.md)).
- **Every package: programs that make and destroy many textures or buffers run faster.**
  The driver read two large tables through each time one was destroyed, and now looks it
  up. AquaMark 3 on an HD 4600 goes from 26 to 29 frames a second, its terrain scene from
  12 to 19; on an HP t630 it gains 1 %. No other card or game tried
  ([record](docs/issues/2027-01-01-aquamark3-terrain-destroy-scans.md)).
- **Every package: less repeated work on each draw in DirectX 8 and 9.** Shader constants
  are copied in one go, and the pixel shaders the driver writes for older drawing are kept
  instead of written again. AquaMark 3 gains 2 % on an HP t630 and 1 % on an HD 4600. No
  other card or game tried
  ([record](docs/issues/2027-01-01-t630-aquamark3-slower-since-december.md)).
- **Need for Speed Porsche no longer crashes during races.** It reads a few pixels just above
  the picture, and DirectDraw's own view of video memory had nothing there. Every package now
  puts memory in front of it. On a Ryzen with Radeon Vega (Cezanne) its owner raced twice on
  the map that had always crashed. On an HD 4600 the same read does not fail either; other makes have
  not been tried
  ([record](docs/issues/2027-01-01-nfs-porsche-reads-above-the-back-buffer.md)).
- **`ati` package, 3DCIF games: strips of rectangles and quadrangles are drawn, and games that
  ask ATI's way are told the colour layout.** Formula 1's menu is made of such strips and
  stayed empty; its full-screen pictures had wrong colours. Both are right now, by the
  owner of a Ryzen with Radeon Vega
  ([record](docs/issues/2026-10-16-3dcif-games-on-a-testers-rage-pro.md)).
- **`ati` package, Radeon HD 5000 to HD 8000, the HP t630 and Ryzen with Radeon Vega (Cezanne):
  small 16-bit sizes.** 320x200, 320x240, 400x300, 512x384 and 640x400 are offered where the card's
  BIOS has none. Assault Rigs for 3D Rage needs 400x300 for its menus and ended in a black
  screen; it is playable on a Ryzen with Radeon Vega now, though its logo and its Escape menu
  have wrong colours. On an HD 5450 such a picture has a black border
  ([record](docs/issues/2027-01-01-assault-rigs-needs-400x300.md)).
- **GTA San Andreas starts at the desktop's own resolution.** It quit there, and only there:
  Direct3D 9 leaves the game's window with the wrong inner size when the resolution does
  not change. Should help other full-screen DirectX 9 games that start in a window with a
  title bar; none tried
  ([record](docs/issues/2027-01-01-cezanne-gta-sa-quits-at-the-desktops-size.md)).
- **PCs where the driver speeds up video memory page by page, the HD 4600 among them:
  DirectX 8 and 9 games load textures faster.** DirectX 8 texture uploads and DirectX 9
  textures that a game rewrites went to the card at 33 to 66 MB/s, and now go 40 to 200
  times faster. Measured on an HD 4600 with test programs; no game timed. Other PCs of
  the kind (Ivy Bridge, Sandy Bridge, GeForce GT 630) should gain too; none has been
  tried ([record](docs/issues/2027-01-01-hd4600-dx9-dynamic-texture-writes-slow.md)).
- **Games are offered every resolution the card has.** On cards with more than 32 display
  modes the driver left the rest out of the list DirectDraw games choose from, the large
  32-bit ones first: an HD 5450 offered only 640x480, 800x600 and 1024x768 in 32-bit
  colour, and now offers all 16. Measured on that card; no game tried
  ([record](docs/issues/2027-01-01-directdraw-lacks-32-bpp-modes.md)).
- **`ati` package, Radeon HD 5000 to HD 8000 and the HP t630: the card draws the mouse
  pointer itself.** Programs that draw straight onto the screen no longer wipe it out or
  leave copies of it behind. Measured on a t630 and an HD 5450; no game tried. In 256
  colours, pointers that invert what is under them, such as the text bar, can look
  different from before. With a second monitor on, the pointer is drawn as before
  ([record](docs/decisions/2027-01-01-dce-hardware-cursor.md)).
- **`ati` package, Ryzen with Radeon Vega (Cezanne): the chip draws the mouse pointer itself
  too, in 256 colours as well.** Anno 1602's pointer no longer flickers and Lucky Luke's is
  no longer repeated over its menu, by the owner of a 5900HX. In 256 colours, pointers that
  invert what is under them are drawn as before
  ([record](docs/issues/2026-12-31-software-pointer-lost-or-copied-by-directdraw.md)).
- **`ati` package, Radeon HD 5000 to HD 7000 (not GCN or Trinity): a speed-up of 1.14.0
  is turned off.** One HD 5450 stopped drawing anything 3D until a restart, in
  3DMark 2001 SE. With each draw sending all its settings to the card again it finished
  the one run made. It is not a whole cure: 3DMark03's Game Test 1 and CPU Test 1 still
  stop the same card, and once the whole PC, and the cause is not known. Far Cry is likely to lose about 1 frame a second in 28
  ([record](docs/issues/2026-12-31-hd5450-cp-stall-3dmark2001.md)).
- **`nvidia` package, GeForce GT 630 (GF108): DirectDraw's fills and copies run on the
  card.** The CPU did them before and reads this card's memory at under 1 MB a second: a
  copy of a 512x512 picture at 8 bpp took 579 ms and takes 0.09. DirectDraw programs get
  58 MiB of video memory, 6 less than before. The graphics
  engine runs the nouveau project's microcode, which is in the package under its MIT
  licence (NOTICES.TXT). Every byte compared is right on one owner's card
  ([record](docs/decisions/2026-12-31-gf108-driver-2d.md)).
- **`nvidia` package, GeForce GT 630 (GF108): Direct3D 7 and 8, OpenGL and Glide run on
  the card**, with pixel shaders 1.0 to 1.3 and hardware transform and lighting for
  DirectX 7 and 8, vertex shaders 1.1 included. The CPU did all of it before. On one
  owner's card 3DMark 2001 SE gives 5651, and the Rollcage demo draws right in its Direct3D
  and its Glide build.
  The Quake 3 demo draws right too, at 44 fps in 800x600
  ([Direct3D](docs/decisions/2026-12-31-gf108-direct3d.md),
  [OpenGL, Glide and vertices](docs/decisions/2026-12-31-gf108-opengl-glide-and-vertices.md)).
- **`nvidia` package, GeForce GT 630 (GF108): DirectX 9 with pixel and vertex shaders 2.0
  runs on the card**, with float textures, clip planes and occlusion queries. Shaders 3.0
  are not offered. Our tests pass on the card; no DirectX 9 game has been tried yet.
  DirectX 8 shaders that use five or six textures no longer get black for the last two.
- **`nvidia` package, GeForce GT 630 (GF108): the 3D core runs at its rated clock.** The
  card starts at half of it, and the driver now takes the level its own BIOS lists for
  full 3D work, 810 MHz core and 1,620 MHz shader at 1.08 V. 3DMark 2001 SE goes from 5002
  to 5651 and the chip reached 63 degrees in it, on one owner's card. The memory stays at
  the clock the BIOS set
  ([record](docs/decisions/2026-12-31-gf108-clocks-filters-and-1440x900.md)).
- **`nvidia` package, GeForce GT 630 (GF108): a 1440x900 monitor gets 1440x900**, at 8, 16
  and 32 bpp, from the second restart after installing. The card's BIOS offers 1280x800 at
  most. Checked in the display's registers on one owner's card; nobody has looked at the
  monitor yet, and no game has been run at that size
  ([record](docs/decisions/2026-12-31-gf108-clocks-filters-and-1440x900.md)).
- **`nvidia` package, GeForce RTX 3080: OpenGL and Glide run on the card**, with NVIDIA's
  firmware files in place as for Direct3D. The Quake 3 demo gives 98.9 fps in 800x600x32,
  and Half-Life draws right in OpenGL. Games that prefer Glide, such as Mortal Kombat 4 and
  Tarzan, now use it here
  ([record](docs/decisions/2026-12-31-ga102-opengl-and-glide.md)).
- **Every package, on a processor with SSE4.1: Direct3D 8 and 9 games no longer stop for
  seconds when they take a picture of the screen.** Max Payne did at 1920x1080 on an RTX
  3080. The call took 2.4 seconds there and takes 0.1. Measured on that card with a test
  program ([record](docs/issues/2027-01-01-max-payne-front-buffer-freeze.md)).
- **`nvidia` package, GeForce RTX 3080: water in Half-Life 2: Episode Two is there, and
  reflects.** The driver told the game that the card has no user clip planes; DirectX 9
  programs get six, cut on the card. Seen in one saved game
  ([record](docs/issues/2027-01-01-episode-two-water-invisible.md)).
- **`ati` package, HD 5000 and later cards that run DirectX 9 vertex shaders: user clip
  planes.** Games built on Half-Life 2's engine would have lost their water's
  reflections there as on the RTX 3080 above. The cutting is exact on a Radeon HD 5450
  and an HP t630; no such game has been run on a Radeon
  ([record](docs/issues/2027-01-01-episode-two-water-invisible.md#the-radeons)).
- **DirectX 9, every card: textures in the signed format `Q8W8V8U8` arrive, and games may
  make 8,192 vertex shaders.** Such textures read as zero and locking part of one gave a
  wrong address. Half-Life 2: Episode One drew its bumped models black for it, and lost
  others past its 2,048th shader. Seen right on an RTX 3080; the format is tested on two
  Radeons as well ([record](docs/issues/2027-01-01-episode-one-black-models.md)).
- **DirectX 8 and 9, every card: a draw under a pixel shader is no longer called
  impossible for what the texture stages were left at.** Programs that ask first
  (`ValidateDevice`) may leave such things out
  ([record](docs/issues/2027-01-01-fear-black-rooms.md)).
- **DirectX 8 and 9, every card: a program that throws away the texture it is drawing into
  no longer crashes.** Half-Life 2: Episode Two stopped at its loading screen for it, on
  some starts and not on others. Measured on an RTX 3080
  ([record](docs/issues/2027-01-01-episode-two-dies-while-loading.md)).
- **DirectX 9, every card: a program can take a screenshot the usual way.** The surface
  `GetFrontBufferData` copies into was refused. `ColorFill` and `UpdateSurface` work too,
  where they did nothing and could stop a program's drawing. Measured in VMware only
  ([record](docs/issues/2027-01-01-dx9-screenshot-surface-refused.md)).
- **DirectX 8 and 9, every card: F.E.A.R. draws its rooms.** They were black but for the
  lamps. The driver did not say it accepts dithering, and Direct3D then refused every
  material the game checked with dithering on. Seen right on an RTX 3080; no other card tried
  ([record](docs/issues/2027-01-01-fear-black-rooms.md)).
- **`nvidia` package, GeForce RTX 3080: full-screen games get up to 256 MiB for textures
  and pictures, from 64**, at most a quarter of the PC's memory. Games that needed more
  loaded their textures again in every frame. A F.E.A.R. scene at 1024x768 goes from 3 to
  46 frames a second and Hitman: Blood Money's menu at 1280x1024 from 2 to 8.6. At the
  desktop's own resolution the limit is still 94 MiB, and F.E.A.R. can still be very slow
  there ([record](docs/issues/2027-01-01-rtx3080-games-reload-textures-every-frame.md)).
- **`nvidia` package, GeForce RTX 3080: Direct3D 9's occlusion and event queries.**
  Half-Life 2: Episode One sets its exposure by them and was black with HDR on without.
  Counts are exact in every case tested. Other cards have none yet
  ([record](docs/issues/2027-01-01-episode-one-black-models.md#hdr-exposure)).
- **`nvidia` package, GeForce RTX 3080: a texture without mipmaps is drawn as fast as one
  with them.** A 256x256 one was 48 times slower in a speed test, and two at once 100
  times. No game has been compared yet. The GeForce GT 630 has the same change, not run
  ([record](docs/issues/2027-01-01-rtx3080-one-level-textures-slow.md)).
- **`nvidia` package, GeForce RTX 3080: 8-bit grey and alpha textures (`L8`, `A8`,
  `A8L8`) for DirectX 8 and 9.** Hitman: Blood Money quit at launch without them
  ([record](docs/issues/2027-01-01-blood-money-quits-no-l8.md)).
- **DirectX 9 on the GeForce RTX 3080 and on Radeons from the HD 5000 on: vertices with
  small whole numbers, normalised bytes and shorts, and 16-bit floats.** Hitman: Blood Money
  crashed after its films for want of them, and its films were black for want of `ColorFill`.
  It reaches its menu and first scene now, slowly. Run on the RTX 3080 only
  ([record](docs/issues/2027-01-01-blood-money-quits-no-l8.md#the-second-end-ubyte4)).
- **`ati` package, Radeon X1200 (RS690): Direct3D goes to the chip through a command
  ring**, for a quarter of the processor time a triangle took. 3DMark 2001 SE gives 687
  on an HP t5730, from 543, one run each by its owner; part of the gain is from other
  changes since. No game has been run
  ([record](docs/plans/ati-rs690-command-ring.md)).
- **`ati` package, Radeon X1200 (RS690): two textures in one pass, and a 24-bit depth
  buffer with stencil.** 3DMark 2001 SE gives 740 on the HP t5730 at 1024x768 in 16-bit
  colour. A triangle with one texture costs the processor about 8 % more. No game has
  been run ([record](docs/decisions/2027-01-01-x1200-two-stages-z24.md)). Known fault:
  the PC stopped twice in 3DMark while our own frame capture tool was on, and in none of
  five runs without it; the cause is not known
  ([record](docs/issues/2027-01-01-x1200-offline-in-3dmark2001-z24.md)).
- **Every package: a crash report names a program's first fault.** The driver's recorder
  could call an exception handler of the program's that was gone, and then recorded its
  own faults over the real one
  ([record](docs/issues/2027-01-01-crash-recorder-calls-a-dead-filter.md)).
- **Every package with Glide: Mortal Kombat 4 is no longer black.** Three Glide calls for
  triangles that run off the screen drew nothing. Run on the RTX 3080 only
  ([record](docs/issues/2026-12-31-glide-clipped-triangles-not-drawn.md)).
- **`nvidia` package, GeForce RTX 3080 and GT 630: old Direct3D games that ask for colour
  keys or two of Direct3D 5's texture blends get them.** Rollcage drew its smoke and lights
  as black rectangles without. Measured on both
  ([record](docs/issues/2026-12-31-texture-blends-not-claimed.md)).
- **`intel-gma` package: Intel HD Graphics in Ivy Bridge GT1 laptops
  (`8086:0156`, such as the Pentium 2020M) is recognised**, using the HD 4000's code with
  the HD 2500's limits. From one owner's DOS survey; not run on one yet
  ([record](docs/decisions/2026-12-31-ivybridge-gt1-mobile-0156.md)).
- **`nvidia` package, GeForce 9500 GT: the brightness control of 1.14.0 is taken out.** It
  changed nothing on the monitor, as the card's owner found, and it can make Quake III
  too dark in full screen, which counts on it. Brightness on this card is still to be solved
  ([record](docs/issues/2026-12-03-github-39-nvidia-no-gamma-ramp.md)).
- **`ati` package, Radeon HD 5000 to HD 8000 and the R7 of the HP t630: brightness
  sliders work** in games that use DirectDraw's or Windows' brightness control. The
  driver claimed none on these cards. Measured on an HD 5450 and a t630, on the
  HD 5450 down to the video output, also in Quake III
  ([record](docs/issues/2026-12-31-no-gamma-ramp-on-most-cards.md)).
- **`intel-gma` package, HD 2000 to HD 4600: every page of a full-screen game starts on a
  4 KiB step in video memory.** At 800x600 every second one did not, and two HD 4000s
  flashed there with vsync on. Gone on one of them, by its owner; the laptop is owed
  ([record](docs/issues/2026-12-31-github-102-x230-hd4000-dx9.md)).
- **Every package with Direct3D: closing a Direct3D program no longer reads a surface that
  may be freed.** DxDiag faulted there on an HD 4000; found by reading, not reproduced.
- **`intel-gma` package, HD 3000, HD 2500, HD 4000, HD 4400 and HD 4600: brightness sliders
  work** the same way, but not on the laptop HD 4600. Measured on an HD 4600, also in Quake III
  ([record](docs/issues/2026-12-31-no-gamma-ramp-on-most-cards.md)).
- **`ati`, `nvidia` and `vbe` packages: full-screen games that use the Windows pointer
  show it cleanly.**
  Moving the mouse while the card was drawing left old picture or a black square round
  the pointer. On GCN Radeons the pointer was missing from
  most pages of such games and is there now. In our tests on an HD 5450, an HP
  t630 and the Ryzen of the owner who reported it both are gone, and a mouse move costs
  0.03 to 0.18 ms where it took 1.8 or more. Its owner reports
  Settlers IV free of it. No NVIDIA card has been run on it.
  Games in 256 colours that flip had no pointer at all and have it now, measured on the
  HD 5450 and the t630. Intel HD Graphics are not helped by it
  ([record](docs/issues/2026-12-30-pointer-over-flipped-pages-square-and-missing.md)).
- **`nvidia` package, GeForce 210, 9500 GT, 9800 GT and GTS 250: no black strip at the
  bottom** of full-screen games that show two pages in turn. A page was cleared while
  the monitor still drew its last 40 lines. Measured before and after on a 9500 GT; the
  GTS 250's owner reports it gone
  ([record](docs/issues/2026-12-30-gts250-bottom-strip-cleared-while-shown.md)).
- **`nvidia` package, GeForce 9500 GT, 9800 GT and GTS 250: textures no longer
  stretch into stripes** in games such as Quake III. The card kept the first texture's
  wrap setting for the rest of the frame. Measured on a 9500 GT; a GTS 250
  owner reports Quake III and 3DMark 2001 SE's shadows right
  ([record](docs/issues/2026-12-30-nv50-stale-sampler-stretches-textures.md)).

## 1.14.0 - 2026-12-30

- **`ati` package, Radeon HD 5000 to HD 7000 (not GCN or Trinity): DirectX 9
  with pixel shaders to 3.0.** New for every Direct3D program on them are a
  stencil buffer, textures up to 4096 pixels, depth bias and anisotropic
  filtering. DirectX 9 programs also get hardware transform and lighting and
  vertex shaders 1.1 and 2.0, run by the card. On an HD 5450 the project's
  DirectX 9 tests pass, 3DMark03 gives 1,694 and AquaMark 3 11,274; with the
  processor working out the vertices they gave 553 and 2,395. 3DMark03's
  processor score fell from 191 to 125. The Far Cry demo's level opens at
  about 31 frames a second. An HD 7570 passes the same tests and runs
  3DMark 2001 SE; no DirectX 9 game was run on it, and no other card tried
  ([vertex shaders](docs/decisions/2026-12-29-terascale-vertex-shaders.md),
  [speed](docs/decisions/2026-12-30-hd5450-far-cry-frame-time.md)).
- **`intel-gma` package, HD 2500 and HD 4000 (Ivy Bridge): faster Direct3D,
  and DirectX 9 with shader model 3.0.** From sdz (GitHub PR 97). These chips
  now draw most of Direct3D the way the HD 4600 does. New on them are hardware
  T&L, vertex shaders, stencil buffers, four-channel float textures and
  textures up to 4096 pixels.
  - Measured by sdz on a desktop i7-3770K's HD 4000, with vsync off: 3DMark
    2001 SE went from 7744 to 25827, 3DMark 2000 from 13963 to 26282 and
    3DMark 99 from 24442 to 43560. 3DMark03's game tests now run, at 3369. The
    HD 4600's scores did not change.
  - The HD 2500 takes the same path and passes the project's tests on one owner's
    PC but for two float copies, which fail on the HD 4600 too; no game was run on
    it. The laptop HD 4000 (`8086:0166`) has not run it. No game's picture has been
    compared on an HD 4000 for flicker, which the HD 4600 showed at high thread
    counts before its fix.
- **`nvidia` package, GeForce RTX 3080: what follows needs twelve firmware files
  from NVIDIA**, as Direct3D on this card has since 1.13.0. We don't ship them. The
  [README](README.md#geforce-rtx-3080-nvidias-firmware-files) lists them, where to
  get them and how to check them, and so does the package's `INSTALL.TXT` from this
  release on. Without them the card does 2D and page flips only.
- **`nvidia` package, GeForce RTX 3080: the doubled texture blend is drawn.**
  Hitman 2 uses it throughout, and those surfaces were drawn at half the
  brightness.
- **`nvidia` package, GeForce RTX 3080: DirectX 8, with pixel shaders up to
  1.3.** The card's drawing engine now runs them, with up to four textures and
  environment and DOT3 bump mapping, cube maps, border colours, 16x
  anisotropic filtering and mip level bias. All of 3DMark 2001 SE runs, its
  Nature test included
  ([record](docs/decisions/2026-12-29-ga102-cube-maps-and-samplers.md)).
- **`nvidia` package, GeForce RTX 3080: stencil buffers, and alpha kept in
  32-bit render targets.** Games use the first for shadows and mirrors. Tested
  with our own test program and 3DMark 2001 SE; no game that draws shadows this
  way has been run
  ([record](docs/decisions/2026-12-29-ga102-stencil-and-alpha-targets.md)).
- **`nvidia` package, GeForce RTX 3080: DirectX 9, with pixel shaders up to
  3.0.** New with it are volume textures, all five blend operations, blending
  by a constant colour, two-sided stencil and textures up to 4096 pixels.
  The project's DirectX 9 tests pass on the card. Half-Life 2 runs there, and
  F.E.A.R. draws without glitches by its owner's account, slowly when it was
  tried, before the card worked out the vertices. No game known to use 3.0
  shaders has been run
  ([2.0](docs/decisions/2026-12-29-ga102-directx9.md),
  [3.0](docs/decisions/2026-12-30-ga102-pixel-shaders-3.md)).
- **`nvidia` package, GeForce RTX 3080: sRGB textures and targets**, for
  DirectX 9 games that light in linear space. Portal with `-dxlevel 90` has its
  HDR lighting, where it was far too bright. It stopped the card once before the
  fix to locked textures below, and has not since
  ([record](docs/issues/2026-12-30-rtx3080-portal-directx-9-far-too-bright.md)).
- **`nvidia` package, GeForce RTX 3080: games have their vertices worked out by
  the card.** Hardware transform and lighting for DirectX 7 to 9, and vertex
  shaders: 1.1 in DirectX 8, up to 2.0 in DirectX 9. Half-Life 2's opening goes
  from between 19 and 28 frames a second to a steady 29 at 1920x1080, and
  3DMark 2001 SE from 8,610 to 13,108. Portal, which crashed before its menu,
  starts. No DirectX 7 game was tried
  ([DirectX 9](docs/decisions/2026-12-30-ga102-vertices-on-the-chip.md),
  [7 and 8](docs/decisions/2026-12-30-ga102-directx-7-and-8-vertices-on-the-chip.md)).
- **`nvidia` package, GeForce RTX 3080: float textures and render targets**
  in DirectX 9, 16 and 32 bits a channel, which games use for high dynamic
  range. The project's own tests pass on the card; no game that uses them has
  been run
  ([record](docs/decisions/2026-12-30-ga102-float-formats.md)).
- **`nvidia` package, GeForce RTX 3080: 94 MB for games' surfaces instead of 46**
  in the mode Windows started in. At 1920x1080 the screens alone take 32 of it.
  A part of Half-Life 2 that ran at 2 frames a second for want of texture memory
  runs at 19 to 23. Other full-screen modes use the PC's memory and are as
  before
  ([issue](docs/issues/2026-12-29-rtx3080-half-life-2-waits-for-the-card.md)).
- **`nvidia` package, GeForce RTX 3080: games that clear the screen run
  faster.** The card now does it where it draws, without copying the picture out
  and in. 3DMark 2001 SE went from 7,116 to 8,645
  ([issue](docs/issues/2026-12-29-rtx3080-half-life-2-waits-for-the-card.md)).
- **`intel-gma` package, GMA 900, 950, 3100 and 3150: more of DirectX 9.**
  New are all five blend operations, blending by a constant colour, depth
  bias, mip level bias, border and mirror-once textures, anisotropic filtering
  up to 4x, and volume textures. DirectX 7 and 8 games are
  offered depth bias too, which some use to keep a layer from flickering into
  the surface under it.
  - Tested with our own test program on a GMA 950. Half-Life, Unreal
    Tournament and the UT2004 demo look right there. Of those only Unreal
    Tournament's detail textures use depth bias, and they look the same
    without it. The other three chips have not run any of this
    ([record](docs/decisions/2026-12-29-gen3-dx9-states.md)).
- **`intel-gma` package, the same chips: a depth buffer no longer runs out of
  video memory while there is room elsewhere.** 3DMark03 stopped at Game Test
  4 with "Could not create render target depth-stencil surface". It asked for
  640x480, a width the driver only tried in the chip's own small memory. That
  test now runs on a GMA 950. 16-bit luminance textures, which 3DMark03's last
  test needs, are new too
  ([record](docs/decisions/2026-12-29-gen3-depth-of-any-width-in-the-pool.md)).
- **`intel-gma` package, the same chips: pixel shaders 1.2 to 1.4 in DirectX 9
  no longer lose their results.** Surfaces lit by such shaders came out smooth
  or solid white. 3DMark03's Game Tests 2 and 3 now show their textures and bump maps
  on a GMA 950
  ([record](docs/decisions/2026-12-29-gen3-has-three-u-registers.md)).
- **`vbe` package: 3D in the mode Windows started in is drawn in system
  memory**, on a PC with 128 MB of RAM or more, as other full-screen modes
  have been since 1.13.0. On an i5-4570 3DMark 2000 at the desktop's own size
  drew about ten times as fast, and showing a frame in a window fell from 11.6
  to 0.13 ms
  ([record](docs/decisions/2026-12-29-vbe-first-mode-in-system-memory.md)).
  No other PC has run it. It keeps up to 16 MB of RAM for as long as Windows
  runs, and that is then all the memory programs get for surfaces.
- **3D drawn on the CPU uses every core
  [VelocityCore](https://github.com/michaeldale/velocitycore) offers**, in
  Direct3D, OpenGL, Glide and ATI 3DCIF. Install VelocityCore and it works by
  itself, with no setting and no other build of Velocity9x; without it nothing
  changes. On an i5-4570 Half-Life went from 30 to 65 frames a second on
  Direct3D in a small window, and Quake 2 at 640x480 from 18 to 51 on OpenGL
  and from 14 to 43 on Glide; on an Atom N280 netbook Half-Life went from 2.3
  to 2.9. `VelocityCore=0` under `[Velocity9x]` in `SYSTEM.INI` turns it off.
  The same cards as below; run with up to three extra cores, no game played
  ([Direct3D](docs/decisions/2026-12-30-velocitycore-in-every-build.md),
  [the others](docs/decisions/2026-12-30-opengl-and-glide-on-velocitycore.md)).
  - **What it speeds up:** 3D that Velocity9x draws on the CPU, so the `vbe`
    package first of all. Games your graphics chip draws, the desktop and DOS
    programs are as fast as before.
  - **How to check it:** after a game, `C:\V9XDIAG\V9XVC.INI` has a new date and
    `Shared` is more than 0. During a game in a window, VelocityCore's panel shows
    the extra cores at work. The
    [README](README.md#velocitycore-more-cpu-cores-for-3d) has the details.
  - VelocityCore is experimental and can lock up Windows: back up first.

  Replace any copy of `GLIDE2X.DLL`, `GLIDE3X.DLL` or `ATI3DCIF.DLL` in a
  game's folder with this release's, whatever your card: older ones no longer
  start.
- **Direct3D drawn on the CPU: distant surfaces are smooth.** A texture's
  smaller copies are used at a distance, where the full size was used
  everywhere and far ground looked grainy. Half-Life runs as fast as before.
  OpenGL and Glide drawn on the CPU already did this, and now choose the copy
  for eight pixels at a time, which is quicker. The same cards as below; seen
  on the same PC ([record](docs/decisions/2026-12-30-software-d3d-mip-levels.md)).
- **Direct3D drawn on the CPU: textures are in perspective, and Half-Life uses
  it.** Half-Life turned the driver's Direct3D down for want of it and ran on
  Windows' own software Direct3D. Its picture is now closer to an HD 4600's.
  Textures on surfaces far from their starting point no longer smear, in
  OpenGL and Glide drawn on the CPU too. The perspective costs speed: 13.9
  frames a second at Ballance's menu, 15.6 before. The same cards as below;
  seen on the same PC, in Half-Life's demo and one map
  ([record](docs/decisions/2026-12-30-software-d3d-perspective.md)).
- **Direct3D drawn on the CPU: specular highlights are drawn**, the shine on lit
  surfaces. The same cards as below; measured with a test program on the same
  PC, no game run ([record](docs/decisions/2026-12-30-software-d3d-specular.md)).
- **Direct3D drawn on the CPU: fog is drawn.** 3DMark 2000's distant trees and
  hills fade into the sky as on an HD 4600, where they stood out dark. The same
  cards as below; seen on the same PC
  ([record](docs/decisions/2026-12-29-software-d3d-fog.md)).
- **Direct3D drawn on the CPU: every blend is offered.** 3DMark 2000's
  landscape is lit as on an HD 4600, where it was one dark green, and glows no
  longer stand in black boxes. The same cards as below; seen on the same PC
  ([record](docs/decisions/2026-12-29-software-d3d-all-blends.md)).
- **Direct3D drawn on the CPU: textures with see-through parts are cut out.**
  3DMark 2000's trees stood in black boxes and its cockpit panels were solid
  black. This is the `vbe` package, and cards without a 3D engine in the
  `nvidia` and `vm` packages. Seen on an i5-4570 with the `vbe` package only
  ([record](docs/decisions/2026-12-29-software-d3d-texture-alpha.md)).
- **`ati` package: the Mobility Radeon HD 4570 (`1002:9553`) gets hardware
  DirectDraw, Direct3D, OpenGL and Glide.** It ran on the generic `vbe` driver
  before. On one tester's laptop every probe draws right and 3DMark 2000
  completes at 1671. No game has been run, and there is no DirectX 9
  ([record](docs/decisions/2026-12-29-m92-mobility-hd4570.md)).
- **`ati` package, HD 5000 to HD 7000 cards on a 4K monitor: 1600x1200 and
  1920x1080**, where 1280x1024 was the largest size. For Intel boards with an
  Ivy Bridge, Haswell, GM965 or G33-class chipset only, and after the second
  restart. Worked out from an HD 7570's video BIOS; not run on any PC yet. If the
  screen stays dark after the second start, `RECOVER.TXT` has the way back
  ([record](docs/decisions/2026-12-30-route-m-hd7570-phase0.md)).
- **`nvidia` package: GeForce GTS 250 (`10DE:0615`) recognised**, on the
  GeForce 9500 GT's path, at its start-up clocks (GitHub issue 100). The
  GeForce 9800 GT, the same chip, gets page flips with it. Built from the
  owner's survey; neither card has run
  ([record](docs/decisions/2026-12-30-gts250-g92-from-a-survey.md)).
- **`intel-gma` package: the laptop HD Graphics 3000 (Sandy Bridge,
  `8086:0126`) is recognised**, as the desktop one is (GitHub issue 96). On one
  HP laptop 3DMark 2001 SE completes at 3535
  ([record](docs/decisions/2026-12-29-hd3000-mobile-0126-claimed-unrun.md)).
  - Where the video BIOS leaves out a Sandy Bridge screen's own size, such as
    1366x768, the driver adds it after the second restart. Not run on any PC yet
    ([record](docs/issues/2026-12-30-github-96-hd3000-laptop-panel-size.md)).
- **`ati` package: the Radeon HD 6250 (`1002:9804`), recognised since 1.13.0, has
  run.** On its owner's Lenovo G475 the desktop is right and 3DMark 2000 completes at
  2141, on a test build of 1.13.0. What 1.14.0 adds to the HD 5000 to HD 7000 cards,
  DirectX 9 among it, has not run on one (GitHub issue 95).
- **`nvidia` package, GeForce 9500 GT and GeForce 210: moving windows in 32-bit
  colour is done by the card.** The driver left it to the processor. On one 9500
  GT a 256x256 screen copy went from 35.8 to 0.1 ms, as fast as in 16-bit colour.
  Not run on a GeForce 210
  ([record](docs/issues/2026-12-17-github-39-9500gt-ut99-pistol-32bpp-windows.md)).
- **`nvidia` package, GeForce 9500 GT: programs can set the screen's brightness**,
  such as Unreal Tournament's slider. On one card the setting reaches its colour
  table; no game has been tried
  ([record](docs/issues/2026-12-03-github-39-nvidia-no-gamma-ramp.md)).
- **`nvidia` package, GeForce 9500 GT: boards with other clocks than the one
  measured can run at their own full speed.** The driver reads the speed, and the
  voltage it needs, from the card's own BIOS, and raises the clocks only when the
  voltage is already high enough or the board has only one. A board whose voltage
  is too low stays at its start-up speed, as before. On one such card the clocks
  went from 400/800 to 550/1350 MHz; no game has been run on it since
  ([record](docs/issues/2026-12-05-g96-reclock-another-boards-level3.md)).
- **DirectX 8 games on cards offered DirectX 7: the sky no longer hides what
  is behind it.** Max Payne's first room had most of its walls missing on a
  GeForce RTX 3080 and is whole there now. The change is in code every such
  card shares; no other card has run it
  ([issue](docs/issues/2026-12-28-rtx3080-first-games-faults.md)).
- **Fixed: missing models and a black screen in DirectX 9 games of the Source
  engine**, such as Portal and Half-Life 2: Episode Two. Pixel shaders with many
  registers, with several outputs, or past the 1,024th were refused, and so was
  each copy of the screen a game asked for with a filter. In code every card
  with DirectX 9 shares; the games were run on a GeForce RTX 3080 only, our
  tests on an HD 4600 and a GCN Radeon too. The HD 4600 still refuses about
  one in ten of Portal's shaders
  ([shaders](docs/issues/2026-12-30-portal-pixel-shaders-refused.md),
  [copies](docs/issues/2026-12-30-stretchrect-filter-refused.md)).
- **Fixed: a part of a float, L16 or compressed texture locked by a game was
  handed out at a wrong address**, on every card that offers those formats. In
  Portal whole walls showed blocks of colour. Tested on an RTX 3080, an HD 4600
  and a GCN Radeon
  ([record](docs/issues/2026-12-30-float-texture-lock-address.md)).
- **DirectX 8, and DirectX 9 on cards with pixel shaders 3.0: the farthest surface
  that can be drawn keeps its edges.** Rounding put a corner a hair past it, and the
  driver cut a sliver off. 3DMark03's fill-rate tests showed it as faint
  wedges. Seen right on a GeForce RTX 3080; no other card has run it
  ([issue](docs/issues/2026-12-30-rtx3080-3dmark03-fill-rate-glitches.md)).
- **Cards with pixel shaders: no more dots where a surface is drawn in two
  passes.** Max Payne showed white dots on a wall seen through a doorway. The
  two passes were cut to the doorway by different code and ended up a hair
  apart in depth. Seen right on a GeForce RTX 3080; no other card has run it
  ([issue](docs/issues/2026-12-29-two-passes-cut-apart.md)).
- **Cards with pixel shaders: surfaces facing away are no longer drawn.** Games
  ask for that to be left out, and the driver ignored it for everything drawn
  through a pixel shader, so a wall could cover the picture when the camera
  stood inside it. 3DMark 2001 SE's archers are visible again. Tested on a
  GeForce RTX 3080, an HD 4600, a GMA 950 and two Radeons
  ([issue](docs/issues/2026-12-29-rtx3080-dragothic-archers-covered.md)).
- **All packages: 2D games that copy sprites with a transparent colour are much
  faster.** The driver read each sprite from video memory one byte at a time. It
  now reads whole blocks, and uses SSE4.1 where the processor and Windows have
  it. Moorfrosch XXL on a Ryzen with Radeon graphics goes from a few frames a
  second to about 35, and its owner calls it fluent. The same copies, and fills
  done by the processor, no longer draw into the picture still on screen, which
  could flicker. Tested on two Radeons, an HP t630 and that Ryzen; no other
  family has run it
  ([issue](docs/issues/2026-12-29-keyed-blits-read-video-memory-by-the-byte.md)).
- **Every package with a screen copy (`ati`, `nvidia`, `vbe`): no more square
  of an old picture, or of black, round the Windows pointer in full-screen
  games that flip their pages.** Measured with a test program that moves the
  pointer every frame: on an HP t630 1 frame in 118 has it, 117 before; on an
  HD 5450 with two pages 2 in 237, 114 before. With three pages a line one pixel
  high can still flash there.
  On GCN Radeons the pointer is still missing from most pages of such games
  ([record](docs/issues/2026-12-30-pointer-over-flipped-pages-square-and-missing.md)).
  - The pointer also stays in the picture on screen until the next one has
    replaced it. It was taken out early on cards that change pictures at the
    next refresh, and blinked. On a Ryzen with Radeon graphics it was gone after
    118 of 237 flips and is now after none. While it moves there, up to 10
    pixels of an older picture can show beside it.
  - Not all of it is gone: that Ryzen's owner sees less flicker in Settlers IV,
    but still some, and black squares.
- **All packages: scrolling by an odd number of pixels is faster.** Where the
  processor does the copy, it moved single bytes unless both ends lined up. It now
  moves whole blocks. One such move of a 780x380 picture went from about 310 to
  32 ms on an HP t630, and from 681 to about 6 on a Ryzen. Its owner calls dragging
  Settlers IV's map "fast and smooth" now
  ([issue](docs/issues/2026-12-29-cezanne-settlers-iv-with-the-mouse.md)).
- **`ati` package, Radeon HD 5000 and later: a picture moved down over itself is
  no longer torn into repeated strips.** It happened when the picture was as wide
  as its surface, as Settlers IV's map is when it scrolls
  ([issue](docs/issues/2026-12-30-radeon-full-width-copy-down-repeats.md)).
- **Cards offered DirectX 8 or 9: games in a window show their frames through
  the card again.** The CPU copied each frame instead. On a GeForce RTX 3080
  Hitman 2 fell to under one frame a second and is back at 67. On an HD 4600
  all of the UT2004 demo's frames now go through the card; the gain there is not
  measured, and no other card has run the change
  ([issue](docs/issues/2026-12-29-ddi8-windowed-presents-by-the-cpu.md)).
- **Cards with pixel shaders: pictures meant to fade or be hidden do so.** Max
  Payne's health figure stood in its cutscenes and its comic strips were
  black; Hitman 2's fog, shadows and sky were wrong and its credits invisible;
  and Hitman: Codename 47 had green behind its texts. The owner of an RTX 3080
  confirms all of them right. The HD 4600 has run its checks with the change; no
  other card has
  ([issue](docs/issues/2026-12-28-rtx3080-first-games-faults.md)).
- **DirectX 9 programs with more than 256 pixel shaders no longer lose parts
  of the picture,** on every card that draws them: the Far Cry demo's trees and
  sea were missing. There is room for 1,024. On the same Radeons and on the GCN
  ones, DirectX 9 fixed-function draws also get coordinates made from the
  vertex's position, and texture matrices, which were ignored: the demo's
  ground was flat. The game was run on an HD 5450; a test program shows both
  faults and both fixes on a GCN Radeon (R7E)
  ([record](docs/decisions/2026-12-30-hd5450-far-cry-demo.md)).
- **`ati` package, Radeon HD 5000 to HD 7000 (not GCN): text and pictures that take
  only their shape from a texture are drawn.** They came out as solid blocks, as
  every menu text in Grand Prix 4 does on a Radeon HD 6250 (GitHub issue 95). Its
  owner's log shows the game drawing that way. Seen right with a test program on an
  HD 5450; the game has not been run with it
  ([record](docs/decisions/2026-12-29-terascale-decal-stage.md)).

## 1.13.1 - 2026-12-29

- **`intel-gma` package, HD 2500 to HD 4600 class on a monitor above 165 MHz,
  a 4K one for example: the sizes the BIOS offers are back.** Since 1.12.0 an
  HD 4000 on a 4K monitor lost 1600x1200, and 1024x768 was stretched. The driver
  now replaces the monitor's timing only when the BIOS offers nothing past
  1024x768. A PC that already runs 1.12.0 or 1.13.0 needs two restarts. One that
  needs the replacement (GitHub issue 81) loses the larger sizes for one start,
  then has them again. Tested without hardware only
  ([record](docs/decisions/2026-12-29-hd4000-sizes-over-165-mhz.md)).
- **`intel-gma` package, HD 4600 class: textures with a transparent colour stay
  right after a DirectX 8 or 9 program has run.** Their transparent parts were
  drawn until the next restart. Contributed by sdz (GitHub PR 98), who measured
  it on a Dell Precision M4800; on an i5-4570 the fault does not appear and
  nothing changed
  ([issue](docs/issues/2026-12-28-hd4600-colour-key-after-ddi8.md)).
- **`ati`, `nvidia` and `vbe` packages: moving the mouse over a full-screen
  program no longer brings back old pieces of picture.** Seen in Flight
  Simulator 98 on an HD 7570 with its menu open, and gone there in our test.
  Changes for the pointer trail its owner sees on the instrument panel are in
  too, but we could not reproduce that, so it is not confirmed. A DirectDraw
  program drawing in a window under the pointer is up to 0.9 ms a frame slower
  on three Radeons
  ([issue](docs/issues/2026-12-09-fs98-flip-cursor-trail.md)).

## 1.13.0 - 2026-12-28

- **`intel-gma` package, Intel HD Graphics on 4th-generation Core (HD 4600
  class): hardware transform and lighting, vertex shaders 1.1 to 3.0, and
  much faster Direct3D.** For DirectX 7 to 9 programs. Pixel shaders 1.2 and
  1.3, bump mapping, cube maps, DXT textures, and float textures and render
  targets for DirectX 9 are new too. Contributed by sdz (GitHub PR 93).
  Measured on an i5-4570 at 1024x768 in 32-bit colour: 3DMark 2001 SE 5954
  where the driver before scored 4331, and 27528 with vsync off. 3DMark03,
  the UT2004 demo and the Quake 3 demo run and draw right there. The Dell
  Precision M4800 also gets 32 MiB more texture memory
  ([record](docs/decisions/2026-12-28-pr93-haswell-on-the-4570.md)).
- **`intel-gma` package, the same graphics: sound over HDMI**, with a separate
  audio driver such as WDMHDA. Contributed by steam-roku (GitHub PR 90), whose
  ZBOX plays sound at 1920x1080, 640x480 and 1024x768, and after a DOS window.
  The other chips of this kind have not been heard. Not over DisplayPort, nor
  to a monitor the BIOS drives as DVI.
- **`intel-gma` package, Intel HD Graphics on 4th-generation Core (HD 4600
  class): Direct3D textures with a transparent colour are drawn.** The
  driver dropped every such draw, which is why Incoming lost its menu text
  and some textures (GitHub issue 91). Measured with our test program on an
  HD 4600; Incoming itself has not been run. The same code serves 2nd and
  3rd-generation Core graphics, where it has not run
  ([record](docs/decisions/2026-12-27-hsw-colour-key-in-the-pixel-kernel.md)).
- **Every package: with vsync on, a Direct3D, OpenGL or Glide draw no longer
  changes the picture still on the screen.** Straight after a page flip the
  old page is shown until the monitor's next refresh. On the Radeon X1200,
  X1300 and X600, the HD 5000 to HD 7000 cards on the same path and several
  older cards, a program that did not clear the screen first could draw into
  it during that time. The driver now waits, as it already did on Intel,
  Rage 128 and newer Radeon cards. Measured on an
  HD 7570: 120 of 120 such draws reached the screen early with 1.12.0, none
  with this. On an X1300 its owner reports that it fixes the band across the
  top of the screen in Final Reality and System Shock 2 (GitHub issue 43)
  ([record](docs/issues/2026-12-06-github-43-x1300-stale-band-at-top.md)).
- **`ati`, `nvidia` and `vbe` packages: the mouse pointer stays on screen over
  a full-screen program that copies each frame there.** In Flight Simulator 98
  the pointer showed over the sky only while it moved. Measured on an HD 7570:
  there 1% of the time before, 76 to 78% now; it is still lifted during each
  copy, so it may flicker. Dragging the view with the left button held no longer
  tears the top of the picture into stripes. The other packages' cards have not
  run either change
  ([issue](docs/issues/2026-12-09-fs98-flip-cursor-trail.md)).
- **`ati` package, Radeon HD 5000 to HD 7000 cards that are not GCN or
  Trinity: DirectX 8 pixel shaders.** Pixel shader 1.1, two textures in one
  pass, cube maps, DXT compressed textures and signed bump maps. 24-bit
  depth is new too, on Trinity as well. 3DMark 2001 SE runs to its score on
  an HD 5450 and an HD 7570, and the UT2004 demo plays on the HD 5450. The
  other cards of this kind run the same code and have not been tried
  ([HD 5450](docs/decisions/2026-12-28-terascale-ps11-step8-real-programs.md),
  [HD 7570](docs/decisions/2026-12-28-terascale-ps11-hd7570.md)).
- **`ati` package, Radeon X1200 (RS690): hardware drawing is no longer
  refused on PCs that place the chip's memory differently.** On an HP t5730
  the driver ran with no hardware 2D or Direct3D (GitHub issue 94). It asked
  for address alignment the chip does not need, and would then have drawn in
  the wrong place. Both are fixed: that PC now runs 3DMark 2001 SE on the
  chip, slowly. It showed vertical stripes there; textures now start on the
  chip's 64-byte rows, and its owner reports the stripes gone and Hard
  Truck 2 right
  ([record](docs/issues/2026-12-28-github-94-t5730-x1200-no-engine.md)).
- **`ati` package, Radeon X1200 (RS690): more graphics memory for games, and
  faster writes to it.** The driver used 16 MB however much the BIOS had set
  aside. It now asks the chip and uses as much as the BIOS lets the CPU
  reach, up to 64 MB; on the HP t5730 that is still 16 MB. Writes to that
  memory are now write-combined, as on the X1300 and X600;
  `C:\V9XDIAG\NOWC.TXT` turns that off. 3DMark 2001 SE went from 266 to 543
  on the t5730.
- **`ati` package, Radeon X1200 and X1300, the Mobility X1300 included:
  256-colour palettes go into the chip's own colour table.** The driver
  loaded them through the old VGA ports. A ThinkPad T60 showed wrong colours
  on a 256-colour desktop (GitHub issue 47), not yet run there. An HP t5730
  showed garbage in Age of Empires (GitHub issue 94), which its owner reports
  fixed
  ([record](docs/issues/2026-12-28-github-94-t5730-x1200-no-engine.md)).
- **All packages with Direct3D: a game that streams many textures no longer
  loses them.** After 4,096 of the driver's texture records were in use,
  each new texture was drawn black or white until the game's display was
  reset. The limit is now 16,384. Measured on an HP t630. It is the likely
  cause of black buildings in GTA San Andreas after half an hour on a
  Ryzen 9 5900HX, not yet confirmed there
  ([record](docs/issues/2026-12-28-cezanne-gta-sa-buildings-black.md)).
- **`ati` package: AMD Radeon HD 6250 (`1002:9804`) recognised.** This is
  the graphics in the AMD C-50, as in the Lenovo G475 (GitHub issue 95).
  Hardware 2D, page flips and Direct3D, on the HD 5450's code. Built from
  one owner's report and Linux's driver; nobody has run it. The screen
  modes are the video BIOS's, up to 1024x768 on that laptop, not its
  panel's 1366x768. The chip's relatives are not covered
  ([record](docs/decisions/2026-12-28-hd6250-palm-from-a-survey.md)).
- **`nvidia` package: GeForce GT 630 (`10DE:0F00`, GF108) recognised.** Page
  flips and 64 MiB of video memory for DirectDraw, where the generic `vbe`
  package has 14 MiB and no flips. The CPU draws everything, Direct3D
  included. Other cards sold as GT 630 have other ids and are not covered.
  Flips run at the monitor's 60 Hz and our Direct3D test passes on one card;
  no game has been run
  ([record](docs/decisions/2026-12-28-gf108-flips-and-cpu-direct3d.md)).
- **`nvidia` package: GeForce RTX 3080 (`10DE:2216`, GA102) recognised.**
  DirectDraw fills and copies at 8 and 32 bpp run on one of the card's
  copy engines, which needs no NVIDIA firmware: copying a 512x512 picture
  inside video memory takes 0.07 ms where the CPU takes 352 ms. 16 bpp
  modes are the converted ones below, where the CPU does the 2D drawing.
  Page flips run in hardware, timed to the refresh, in the mode Windows
  started in ([record](docs/decisions/2026-12-27-ga102-hardware-flips.md)).
  Road Rash plays smoothly with the change below
  ([record](docs/decisions/2026-12-27-ga102-driver-copy-engine.md)).
- **`nvidia` package, GeForce RTX 3080: early Direct3D 7 on the card, only
  with firmware files from NVIDIA that you fetch yourself.** Their licence
  does not let us ship them; without them Windows' own software Direct3D is
  used. 3DMark 99 runs to its score. By the owner's account FIFA 2000,
  Mortal Kombat 4 and Disney's Tarzan play. Half-Life's whitish glitches have
  not been seen since its depth buffer became 16-bit; longer play is owed.
  Its busy scenes run at the game's own limit of 72 frames a second. Hitman:
  Codename 47 plays without artifacts and now starts in a window too, by the
  owner's account. At 1920x1080 it starts in a window only: full screen the
  game turns that size down itself. Its briefing text has a green background
  while it is typed, not explained yet
  ([record](docs/decisions/2026-12-28-ga102-hitman-memory.md),
  [record](docs/decisions/2026-12-28-ga102-direct3d-7.md),
  [faults](docs/issues/2026-12-28-rtx3080-first-games-faults.md)).
- **`nvidia` package, and `vbe` on an NVIDIA card: a DOS window shows all its
  text.** On an RTX 3080 the last letter of each string and whatever was typed
  were missing. Fixed there by its owner's account; no other NVIDIA card has
  been tried
  ([record](docs/decisions/2026-12-27-nvidia-dos-window-text.md)).
- **The same two packages: a DOS prompt keeps its letters every time it goes
  full screen.** On an RTX 3080 they were gone from the second time on. Fixed
  there with the `nvidia` package, by its owner's account; not run with `vbe`
  or on another card
  ([record](docs/issues/2026-12-27-rtx3080-dos-window-and-full-screen-dos.md)).
- **`vbe` package and the RTX 3080: full-screen programs that flip show
  every frame.** Their flips were declined, and every other
  frame was seen while it was being drawn. In a mode other than the one
  Windows started in, programs now draw in system memory and the driver
  copies each finished frame to the screen; reading a frame back is far
  faster too. On `vbe` a game run in the desktop's own mode is not helped.
  Copied frames are not timed to the refresh
  ([record](docs/decisions/2026-12-27-copied-modes-for-cards-without-flips.md)).
- **`vbe` package: 16 bpp modes on a card whose BIOS has none**, such as the
  GeForce RTX 3080. Games that ask for 640x480 in 16-bit colour had no mode
  to use. The driver draws them in system memory and converts the picture to
  a 32-bit screen. Flips are not timed to the monitor's refresh. Tested in a
  VMware guest, and on an RTX 3080, whose owner's photos show the test
  pictures right
  ([record](docs/decisions/2026-12-27-vbe-converted-16bpp-modes.md)).

## 1.12.0 - 2026-12-26

- **`ati` package, Radeon R7 240 and R7 250 class (Oland): DirectX 9
  programs get hardware vertex processing, with vertex shader 2.0.** The GPU
  runs the program's vertex shaders, or its transforms and lighting, and
  reads vertex buffers in place. Measured on an R7 250 in an i5-4570:
  3DMark03 completes at 2451, 1104 before, and at 3170 with this release's
  later changes. The other Oland cards and the FirePro W4100, W7000 and W9000
  share the code and have not run it
  ([record](docs/decisions/2026-12-24-oland-hardware-vertex-processing.md),
  [3170](docs/decisions/2026-12-26-gcn-vertex-constant-rows.md)).
- **`ati` package, Carrizo: a DirectX 9 draw could use old vertices.** Found
  on the R7 250, where about one draw in 1,000 of a test went missing. The
  Carrizo has shared the code since 1.11.0; no missing draw was seen there.
  It passes the driver's tests with the fix (same record).
- **`ati` package, Carrizo and Cezanne: a DirectX 9 object could be drawn
  black.** A vertex shader's colours are now held to 0..1, as Direct3D
  holds them. In 1.11.0 since DirectX 9 vertex shaders began running on the
  GPU. Found and checked on the R7 250, on a rock in 3DMark03; the other
  two pass the driver's tests with it. Vertex fog is held the same way
  ([issue](docs/issues/2026-12-24-gcn-hwvp-colour-not-clamped.md)).
- **`ati` package, Radeon R3E and R3 (`1002:9854`, `1002:9850`): DirectX 9
  with pixel shaders up to 3.0 and vertex shader 2.0.** Also two textures in
  one pass, compressed textures, stencil, cube and volume textures, and
  128 MiB of video memory instead of 16. The GPU processes the vertices. On
  the 9854 3DMark 2001 SE and 3DMark03 complete (1742); the 9850's owner
  reports 3DMark03 completing at 1024x768
  ([record](docs/decisions/2026-12-26-mullins-directx9.md),
  [vertices](docs/decisions/2026-12-26-mullins-hardware-vertices.md)).
- **`ati` package, GCN Radeons: the driver no longer gives up on a chip that
  is only slow.** It halted the 3D engine when everything queued took longer
  than a fixed wait. It now gives up only when the chip stops making
  progress. Seen on the R3E in a test, whose PC also stopped twice around
  it; checked there and on an R7 250 and a Carrizo, not on the Cezanne
  ([record](docs/decisions/2026-12-26-mullins-hardware-vertices.md)).
- **`ati` package, GCN Radeons: long lists of points no longer stall a
  DirectX 9 program.** Past 8,192 points the processor read them back from
  video memory, at up to 69 ms a draw. 20 draws of 20,000 points went from
  1,382 to 25 ms on the R3E, and as far on an R7 250 and a Carrizo; not
  timed on the Cezanne. 3DMark03's score did not change
  ([record](docs/decisions/2026-12-26-gcn-long-point-lists-in-place.md)).
- **`ati` package, GCN Radeons: programs that transform vertices on the
  processor no longer crawl.** The processor read them back from video
  memory. 3DMark03's CPU Test 1 went from 0.2 to 6.8 frames a second on a
  Carrizo and CPU Test 2 from 1.8 to 2.4; its score does not count them. Also
  run on the R3E and an R7 250; not timed on the Cezanne
  ([record](docs/decisions/2026-12-26-gcn-cached-vertex-buffers.md)).
- **`ati` package, GCN Radeons: AquaMark 3 is drawn right.** Most of each
  scene was missing or covered by flat white. The driver kept 48 vertex
  shaders and the program makes more than 256; it now keeps 2,048, and 256
  pixel shaders. Four more ways of mixing textures work with a vertex shader.
  Run on a Carrizo, and on a Cezanne by its owner, who reports it looking
  good (19892); an R7 250 and the R3E pass the driver's tests and 3DMark03
  with it
  ([record](docs/decisions/2026-12-26-gcn-hwvp-shader-tables.md),
  [Cezanne](docs/decisions/2026-12-26-gcn-vertex-constant-rows.md)).
- **`ati` package, GCN Radeons: faster with many vertex and index buffers.**
  Past 1,024 of them the processor read the rest back from video memory for
  every draw. The limit is now 4,096. AquaMark 3 went from 6472 to 10735 on a
  Carrizo. Also run on an R7 250, the R3E and the Cezanne
  ([record](docs/decisions/2026-12-26-gcn-buffer-pool-slots.md)).
- **`ati` package, GCN Radeons: less processor work for each DirectX 9 draw.**
  A vertex shader's constants are copied only as far as it reads them, not all
  256. AquaMark 3 went from 10735 to 12445 on a Carrizo. Also run on an
  R7 250, the R3E and the Cezanne
  ([record](docs/decisions/2026-12-26-gcn-vertex-constant-rows.md)).
- **`ati` package, Radeon R3E and R3: the drawing engine starts at every
  mode change.** Now and then it did not, and the first frame of a game
  could keep the old depth buffer, after a pause
  ([record](docs/decisions/2026-12-26-mullins-directx9.md)).
- **`nvidia` package, GeForce 205 to 505 class (GT218) and 9500 GT: vertical
  sync "Always off" should no longer show half-drawn frames.** The driver let
  a game draw into the frame still on screen, seen as black flashes in 3DMark
  2001 SE and as a flickering weapon in Unreal Tournament. "Always off" now
  goes no faster than the screen's refresh on these cards. A 9500 GT's owner
  confirms the cause: with "Always on" the weapon stays solid (GitHub issue
  39). The fix itself has not yet run on a card
  ([issue](docs/issues/2026-11-26-gt218-vsync-off-clears-scanned-buffer.md)).
- **`nvidia` package: GeForce 9800 GT (`10DE:0605`, `0601`, `0614`,
  `0414`) recognised.** It takes the 9500 GT's path, without page flips
  until the card's video BIOS has been read, and stays at its start-up
  clocks. Not run on a card
  ([issue](docs/issues/2026-12-25-9800-gt-installed-as-9500-gt.md)).
- **Glide 2, every package that has it: Unreal Tournament runs in 3dfx
  mode.** It showed a black window: our library answered 0 for the screen
  size, and ten other calls the game uses were missing. Depth bias now works,
  in Glide 3 as well. Played on the GMA 950 netbook (30 frames a second
  standing in DM-Deck16][) and on a Cezanne by its owner, with no draw
  refused in either match
  ([record](docs/decisions/2026-12-23-unreal-tournament-glide.md)).
- **`intel-gma` package, Ivy Bridge and Haswell: more sizes on a monitor the
  video BIOS cannot drive at its own size.** With a 2560x1440 monitor on DVI
  the BIOS offered nothing past 1024x768. The driver now gives it the largest
  size the monitor also accepts within the DVI limit, usually 1920x1080, and
  adds 1440x900. The new sizes appear after the second restart. The BIOS
  changes were measured on an i5-4570 over VGA with the records made by hand;
  not yet run on a DVI monitor (GitHub issue 81,
  [record](docs/decisions/2026-12-23-hd4600-vbios-modes.md)).
- **`intel-gma` package, desktop GMA 950 (945G): full-screen programs at
  640x480 hold a steady picture.** The driver raised a display setting the
  video BIOS had right, and the screen ran out of pixels. It now leaves that
  setting alone, as it already does on the 915G. Confirmed by a 945G's owner
  in 3DMark 2001 SE (GitHub issue 84,
  [issue](docs/issues/2026-12-24-github-84-945g-640x480-unsteady.md)).
- **`intel-gma` package: a smaller texture memory when Windows will not give
  32 MiB.** On a GMA 900 laptop with 8 MiB of its own the driver asked once,
  was refused and went without, so 3DMark 2000 ran out of video memory. It
  now asks for 16, 8 and then 4 MiB. The retry was tested on the GMA 950
  netbook with the refusal forced; not yet run on that laptop (GitHub issue
  83, [issue](docs/issues/2026-12-24-github-83-gma900-pool-pages-refused.md)).
- **`ati` package, Cezanne: the fix for the first draws after a restart is
  confirmed.** It shipped in 1.11.0 without having run on the machine. V9XD9
  `/hwvs`, run first after a restart, now passes all 34 rows
  ([issue](docs/issues/2026-12-23-cezanne-first-shader-draws-after-boot-missing.md)).
- **`ati` package: the Radeon R3 in the AMD A4-6210 (Beema, `1002:9850`) is
  claimed.** It is the R3E's chip under another id and uses its code: Direct3D
  up to DirectX 9, OpenGL, and DirectDraw on the graphics chip. Added from a
  DOS survey; its owner reports the desktop, Quake III Arena and 3DMark2001 SE
  right at 640x480 to 1024x768 (GitHub issue 86,
  [record](docs/decisions/2026-12-24-mullins-9850-a4-6210.md)).
- **`ati` package, GCN Radeons: the left 32 pixels of 3D scenes at 800x600
  are right.** Drawing past the screen's right edge left wrong depth values at
  its left, so parts of the scene were missing there. Seen in 3DMark2001 SE on
  the R3E and the HP t630, and gone on both; the A4-6210's owner confirms it.
  Not looked at on the others (GitHub issue 86,
  [issue](docs/issues/2026-12-24-github-86-9850-3dmark2001-800x600-flicker.md)).
- **`ati` package, GCN Radeons: a program is told when there is no room for a
  texture.** Before, Windows placed the texture where the chip could not read
  it, and everything drawn with it was dropped. In 3DMark2001 SE on the R3E,
  3,926 dropped batches became none (same issue).
- **`ati` package, HD 2000 and later: OpenGL no longer hangs at 1600x1200.**
  Copying a picture of more than about 1,100 lines could fill the copy
  engine's queue exactly, which the engine took for an empty one, and stop it.
  Shorter copies could do it when they followed each other without a pause.
  Reported on the A4-6210, reproduced and fixed on the HP t630 and the
  R3E. The R7 250, HD 7570 and Cezanne run the same check and never showed the
  fault; the HD 2000 to HD 4000 cards have the check and have not run it (same
  issue).

## 1.11.0 - 2026-12-23

- **`ati` package, Carrizo and Cezanne: DirectX 9 programs get hardware
  vertex processing, with vertex shader 2.0.** The GPU runs the program's
  vertex shaders, and its transforms and lighting when it has none; before,
  DirectX did both on the CPU. DirectX 8 programs still use the CPU. On the
  Carrizo the program's vertex and index buffers are also kept in video
  memory and drawn from there. 3DMark03 completes on the HP t630 (2691; 287
  on 1.10.0), and its grabbed frames match a run with the vertex work on the
  CPU. The hardware vertex probe passes on both chips
  ([frames](docs/decisions/2026-12-22-gcn-hwvp-frame-check-and-profile.md),
  [buffers](docs/decisions/2026-12-22-gcn-resident-vb-drawn-in-place.md),
  [Cezanne](docs/decisions/2026-12-23-cezanne-table-fog.md)). On the Cezanne
  the first draws after a restart could be missing; that is fixed in the
  source and not yet run there
  ([issue](docs/issues/2026-12-23-cezanne-first-shader-draws-after-boot-missing.md)).
- **`ati` package, Carrizo and Cezanne: DirectX 9 shader draws (pixel
  shader 1.1 to 3.0) read the program's vertices where they are.** Before, the driver rebuilt every
  vertex on the CPU into its own layout, which a profile of 3DMark03 on the
  Carrizo put at a quarter or more of its CPU time. Now the GPU fetches them
  in the program's own layout. Draws that need table fog, a viewport smaller
  than the screen, or depth clipping still go the old way. On the HP t630
  (Carrizo), V9XD9 passes all 158 rows, and 340,507 of 3DMark03's draws went
  the new way
  ([record](docs/decisions/2026-12-21-gcn-hwvp-step3-fetch-wired.md);
  [ps_1_1](docs/decisions/2026-12-21-gcn-3dmark03-profile-after-fetch-and-ps11.md)). On
  the Cezanne V9XD9 passes all 158 rows too
  ([record](docs/decisions/2026-12-23-cezanne-glide-textures-and-flat-shading.md)).
- **`intel-gma` package, HD 4600: DirectX 9 shader draws (pixel shader 1.1 to
  3.0) read the program's vertices where they are**, as on Carrizo above. A
  profile of 3DMark03 had put 39 % of its main thread in the driver
  rebuilding vertices; that work is now about 24 %. The vertices take 4 MiB
  of the extra texture memory, so programs see 57 MiB instead of 61. Draws
  that use table fog or a smaller viewport still go the old way. Triangles
  that cross the near or far plane, or reach far outside the screen, are cut
  on the way; the old way left out any that reached more than 8192 pixels
  out. In 3DMark03 1.4 % of these draws still go the old way. On the i5-4570,
  V9XD9 passes all 158 rows and 3DMark03 completes
  ([record](docs/decisions/2026-12-22-haswell-dx9-vertices-in-place-measured.md),
  [cutting](docs/decisions/2026-12-22-haswell-depth-and-band-cut-in-place.md)).
  Some solid black areas in 3DMark03 were there before this change; whether
  they are right is not known.
- **Every package: a Direct3D 8 or 9 program that switches render targets
  keeps its own depth settings.** The driver turned depth testing and writing
  back on at each switch, as Direct3D 7 asks, overriding a program that had
  turned them off. In GTA San Andreas on the Cezanne that hid far roads and
  buildings behind a white band below the horizon and darkened interiors; the
  owner confirmed both gone, and grabbed night and dawn frames are whole
  (GitHub issue 27,
  [issue](docs/issues/2026-12-19-cezanne-gta-sa-quits-before-menu.md)). One
  night frame before the second fix still showed the band, and its cause is
  not found.
- **`intel-gma` package, GMA 900, 950, 3100 and 3150: Direct3D up to
  DirectX 8 draws triangles from a vertex buffer.** A vertex shared by
  several triangles is now sent once, and the chip discards the triangles
  facing away. In 3DMark 2001 SE on a GMA 950 the driver's own triangle work
  fell from 26 % of the program's processor time to 17.5 %. It needs the
  full 32 MiB of extra texture memory, and takes 1 MiB of it; without that,
  drawing is as before. Checked on the GMA 950 and a GMA 900 laptop
  ([GMA 950](docs/decisions/2026-12-22-gen3-vertex-buffer-draws-on-the-netbook.md),
  [GMA 900](docs/decisions/2026-12-23-gma900-vertex-buffer-draws.md)).
- **`intel-gma` package, the same chips: DirectX 9 pixel shader draws use the
  vertex buffer too,** with shapes that leave the screen cut by the driver.
  Fog now also works after a pixel shader 2.0 program, which was not drawn
  before; that part is tested on the host only. 3DMark03 on the GMA 950
  still stops at Game Test 4 for want of video memory. Measured on the GMA
  950 netbook only
  ([record](docs/decisions/2026-12-22-gen3-dx9-draws-from-the-vertex-buffer.md)).
- **`intel-gma` package, GMA 900 and 950: the extra texture memory is no
  longer lost after a warm restart, and pictures a program draws into can use
  it.** On one owner's GMA 900 laptop 3DMark 2001 SE could not start at
  1024x768 in 32-bit colour; it now runs every test (268, later 288). The GMA
  3100 and 3150 also get the second part, not run
  ([issue](docs/issues/2026-12-22-gma900-pool-refused-after-warm-restart.md),
  [record](docs/decisions/2026-12-22-gen3-render-target-in-the-pool-netbook.md)).
- **`intel-gma` package, GMA 4500MHD: laptop panel controls** (brightness,
  scaling and gamma) on the settings page. Contributed by sdz (GitHub PR 76)
  and reworked here; the reworked version has not been run on the chip.
- **`intel-gma` package, GMA 4500, X4500 and 4500MHD: the 3D command ring is
  checked and retried when it starts.** Contributed by sdz (GitHub PR 77) for
  the 4500MHD and extended to its sister chips; not run on one here
  ([record](docs/decisions/2026-12-22-gm45-ring-head-reset.md)).
- **`intel-gma` package, GMA 900 to X3100 and GM45: the driver no longer
  takes a busy chip for a stopped one.** It gave up after about 0.64 s on one
  frame, then drew without its faster paths until the next mode change; it now
  gives up only when the chip finishes nothing for that long. Measured on the
  GMA 950 and 900 only
  ([issue](docs/issues/2026-12-23-gen3-drain-gives-up-on-a-busy-chip.md)).
- **Indexed Direct3D draws with flat shading and one colour go to the chip
  whole** on the Intel GMA 900 to 3150 and the HD 4600, as smooth
  shaded ones do. Half-Life draws most of its world so. Measured on the
  GMA 950 only.
- **Every package: a triangle reaching far off the screen is cut to it
  instead of left out.** On the GMA 900 and 950, the Voodoo5 and the RIVA
  128ZX, a triangle with a corner more than 4096 or 2048 pixels out was
  missing. Checked on the GMA 950, and on the HD 4600 for no harm. The Rage
  128 still leaves such triangles out
  ([issue](docs/issues/2026-12-23-gen3-dx8-drops-triangles-past-the-limit.md)).
- **`intel-gma` package: the Intel HD Graphics in low-power Haswell
  Celerons (`8086:0A0E`) installs.** It uses the HD 4600's code with this
  smaller chip's own limit on vertex threads. Added from one owner's DOS
  survey (GitHub issue 80); nobody had run it at release. The owner has
  since: 1920x1080 at 32 bits, and 3DMark2001 SE completes at 2243
  ([record](docs/decisions/2026-12-23-haswell-ult-gt1-0a0e.md)).
- **Every package: flat-shaded Direct3D triangles have the right colour.**
  In most DirectX 8 and 9 drawing the driver blended the corner colours
  instead of using one, and in strips and fans it could take the wrong
  corner's. Checked against Direct3D's own software renderer on the
  HD 4600, GMA 950, a VMware guest, Carrizo and Cezanne; other cards share the fix
  and are tested on the host only
  ([record](docs/decisions/2026-12-23-flat-shading-takes-the-right-vertex.md)).
- **Every package: DirectX 8 programs that send ready-placed triangles have
  them cut at the near and far planes,** as DirectX 9 programs already did.
  Before, the parts outside were drawn
  ([issue](docs/issues/2026-12-23-dx8-pretransformed-depth-not-cut.md)).
- **`ati` package, Carrizo and Cezanne: with hardware vertex processing, a
  viewport smaller than the screen no longer draws outside itself.**
  Measured on both
  ([Cezanne](docs/decisions/2026-12-23-cezanne-glide-textures-and-flat-shading.md)).
- **`ati` package, Carrizo and Cezanne: with hardware vertex processing,
  distance fog set as a fog table is drawn right.** Before, it was missing,
  or a model came out in solid fog colour. A program's first vertex shader
  could also be replaced by one from the last program or device. Measured on
  [Carrizo](docs/decisions/2026-12-23-gcn-vertex-shaders-under-table-fog.md) and
  [Cezanne](docs/decisions/2026-12-23-cezanne-table-fog.md).
- **DirectX 9 programs are told that table fog goes by distance from the
  eye,** on the chips with the full DirectX 9 driver. GTA San Andreas's
  character shaders give a fog value that only makes sense with that.
  Probes pass on Carrizo and the HD 4600, and the owner of the Cezanne
  confirms the game's characters
  ([record](docs/decisions/2026-12-23-dx9-claims-eye-depth-fog.md)).
- **`ati` package, GCN cards: a texture a program has just drawn is finished
  before the next draw reads it.** On the Cezanne small copies from texture
  to texture read the old contents, which turned character shadows in GTA San
  Andreas into flickering squares. The owner confirms the game; probes pass
  on Cezanne and Carrizo
  ([record](docs/decisions/2026-12-23-gcn-ring-waits-before-sampling.md)).
- **`ati` package, Cezanne: textured Glide draws are no longer black, and
  OpenGL textures are drawn by the GPU instead of the CPU** (GitHub issue 27).
  The driver did not tell Glide and OpenGL that this chip takes textures in
  video memory
  ([issue](docs/issues/2026-12-21-cezanne-glide-textures-black.md)). The
  Glide and OpenGL probes pass on the owner's machine; no game tried yet
  ([record](docs/decisions/2026-12-23-cezanne-glide-textures-and-flat-shading.md)).
- **Every package: live mode switches close the display VDD's mode change
  once, and a failed switch closes it too.** The VDD was told twice that a
  successful switch had finished, and not at all that a failed one had.
  Switching and a DOS box afterwards measured on the HD 4600, GMA 950 and
  Carrizo
  ([issue](docs/issues/2026-12-19-vdd-mode-change-bracket-unbalanced.md)).
- **`ati` package, Rage Pro, Rage XL and Rage Mobility: a translucent
  triangle with a texture that has no transparency of its own is drawn.**
  The driver refused it when the program asked for the two transparencies to
  be multiplied. Textures with their own transparency are still refused
  ([plan](docs/plans/mach64-texel-times-vertex-alpha.md)). Host-tested only;
  not yet run on a card.
- **Every package: a report sent from V9XTRACE includes the Radeon clock
  record, `V9XCLK.TXT`, when there is one.** It holds the clock speeds the
  driver found and set
  ([issue](docs/issues/2026-12-16-leftovers-from-closed-github-issues.md)).
- **Every package: an MS-DOS window switched to full screen shows its text
  at once.** It showed only a cursor until a key was pressed or the program
  printed something, because the text font was loaded that late. Seen and
  fixed on VMware, QEMU and the HD 4600; the same code is in every package
  but was not run on other cards
  ([record](docs/issues/2026-12-15-vm-dos-box-text-without-glyphs.md)).
- **`vm` package, VMware: Restart in MS-DOS mode shows DOS.** The screen stayed
  on an empty desktop while DOS ran behind it, which looked like a lock-up
  (GitHub issue 40). The closing screen now shows at shutdown too. Checked on
  VMware Workstation 26; QEMU did not have the fault
  ([issue](docs/issues/2026-12-23-vm-restart-in-ms-dos-mode-keeps-the-desktop.md)).

## 1.10.0 - 2026-12-21

- **`ati` package, Ryzen 5000 graphics (Cezanne): Direct3D up to DirectX 9,
  with pixel shader 3.0** (GitHub issue 27). Textures, mipmaps, two stages,
  16- and 24-bit depth, stencil, cube and volume textures, DXT and anisotropic
  filtering. On one owner's Ryzen 9 5900HX, V9XD32 passes at 32 and 16 bpp and
  V9XD9 passes all 158 rows
  ([first light](docs/decisions/2026-12-19-cezanne-direct3d-first-light.md),
  [DirectX 9](docs/decisions/2026-12-19-cezanne-dx9-device-first-run.md)).
  - **Video memory:** DirectDraw now has 236 MiB, up from 16.
  - **Speed:** the driver's writes to the card are write-combined.
  - **GTA San Andreas plays**, smoothly by the owner's account
    ([issue](docs/issues/2026-12-19-cezanne-gta-sa-quits-before-menu.md)).
    Known faults:
    - A white band sits below the horizon in the middle of the screen,
      hiding far roads and buildings.
    - Objects about 20 m away appear late.
    - Switching away from the game during its intro crashes it. That is
      the game's own bug.
- **Cezanne: 800x600 and 1600x1200 at 16-bit colour no longer shear.** The
  display needs each row to be a multiple of 256 bytes. Confirmed by the owner
  ([record](docs/decisions/2026-12-18-cezanne-scanout-pitch-256.md)).
- **Cezanne: a DirectDraw overlay**, on the display's second pipe, stretched
  and moved. Media Player 6.4 used it for a windowed video, and the owner saw
  it play cleanly; a second playback in the same session did not use it, cause
  unknown.
  - **Known fault:** the mouse pointer is jerky and leaves copies while a
    video plays, with or without the overlay
    ([issue](docs/issues/2026-12-20-cezanne-pointer-trails-during-video.md)).
  - **Known fault:** in the Glide probe every textured draw comes out black;
    untextured Glide, OpenGL and Direct3D are right
    ([issue](docs/issues/2026-12-21-cezanne-glide-textures-black.md)).
- **`ati` package, Radeon R7E (Carrizo): DirectX 9 with pixel shader 3.0.**
  The 1.9.0 driver offered only a DirectX 7 device. Measured on an HP t630
  (GX-420GI) at 1024x768:
  - **New features:** two texture stages, D24S8 stencil, frame-buffer
    alpha, DXT, cube and volume textures, and indexed draws on the engine.
  - **Video memory:** DirectDraw now has 128 MiB, up from 16.
  - **3DMark03** completes with no warning: 287 3DMarks.
  - **3DMark 2001 SE** runs every test: 2083 3DMarks.
  - **Probes:** V9XD9 passes all 158 rows
    ([3DMark03](docs/decisions/2026-12-20-carrizo-3dmark03.md),
    [3DMark 2001 SE](docs/decisions/2026-12-20-t630-3dmark2001se.md)).
- **Oland XT, R7E (Carrizo) and R3E (Mullins): Direct3D's decal stage**
  (colour from the vertex, alpha from the texture) now uses the texture.
  Before, it drew at the vertex's alpha with no texture. V9XD9's decal row
  passes on the Cezanne and the Carrizo; not run on the Oland or the R3E.
- **DirectX 9, every card with pixel shaders:**
  - **New features:**
    - MULTIPLYADD and BLENDFACTORALPHA texture stages.
    - The per-vertex fog value (D3DFVF_FOG) is read where the runtime
      puts it.
    - DirectX 9's StretchRect is done by the driver.
  - **More textures:** a program can hold 16,384 live surfaces, up from
    4,096. GTA San Andreas's textures had drawn white or not at all once
    it held more.
  - **A crash fixed:** a program that destroyed its render target before
    its device no longer faults the driver.

  All of these came from GTA San Andreas and were measured on the Cezanne
  only.
- **`ati` and `vbe` packages: a video drawn through GDI behind a stopped
  full-screen program is now shown.** GTA San Andreas's intro video played
  sound with a frozen picture; on the Cezanne the owner now sees it.
- **Pixel shader 2.0 and 3.0 draws: each shared vertex is built once per
  draw**, not once per triangle. On an i5-4570's HD Graphics 4600,
  3DMark03 went from 790 to 826
  ([record](docs/decisions/2026-12-18-ps9-gather-cache.md)).
- **Intel GMA 900 (915G and 915GV): Direct3D games at 640x480 no longer shift
  sideways or go blank** (GitHub issue 56). The driver now keeps the BIOS's
  display FIFO watermark on these chips; ours ran the display short of data
  in that mode. Confirmed by the reporter with Unreal Tournament and Might
  and Magic 8. The 915GM keeps the driver's values
  ([issue](docs/issues/2026-12-17-github-56-915gv-640x480-shifted-and-blank.md)).
  GitHub issue 75 on the same chip (a flickering bar in DxDiag) has not
  tried it.
- **Intel GMA 3150: the panel's own size when the BIOS leaves it out** (GitHub
  issue 73). An Acer NAV50 stopped at 800x600 on a 1024x600 panel. The fix the
  GMA 950 and X3100 laptops have now covers this chip.
  - **Confirmed** by the reporter: 1024x600 appeared after two restarts.
  - **Not explained:** the first restart after the install hung and needed
    a power-off
    ([record](docs/decisions/2026-12-17-pineview-panel-slot-patch.md)).
- **Intel GMA 3150 and 3100: the extra texture memory is no longer refused over
  entries the BIOS never set** (GitHub issue 73). On the NAV50 that left 8 MB
  for everything, and 3DMark 2001 SE drew white textures.
  - **Confirmed** by the reporter: 3DMark 2001 SE draws correctly and
    scores 1098 at 640x480x16.
  - **Still open:** at 32 bpp a game can still run out of video memory
    ([record](docs/issues/2026-12-17-gma3150-texture-pool-refused-junk-gtt.md)).

## 1.9.0 - 2026-12-17

- **`vm` package: 3D on VMware, drawn by the host's graphics card** (GitHub
  issue 40, [plan](docs/plans/vm-family.md)). Run on VMware Workstation 26
  only. It needs "Accelerate 3D graphics" on in the virtual machine's display
  settings; without it, 3D stays on the CPU as in 1.8.0.
  - **Direct3D up to DirectX 9, with pixel shader 3.0**, 16- and 24-bit
    depth, stencil, mipmaps, cube and volume textures and DXT. OpenGL and
    Glide use it too. Page flips are taken by the driver
    ([first draws](docs/decisions/2026-12-15-vm-svga3d-engine-draws.md),
    [DirectX 8](docs/decisions/2026-12-16-vm-pixel-shaders.md),
    [DirectX 9](docs/decisions/2026-12-16-vm-directx9-shaders.md)).
  - **What ran.** 3DMark 99 MAX, 3DMark 2001 SE and 3DMark03 complete with no
    draw refused, and the Aliens vs. Predator 2 demo plays
    ([3DMark03](docs/decisions/2026-12-16-vm-3dmark03.md),
    [demo](docs/decisions/2026-12-16-vm-avp2-demo.md)).
  - **Memory.** 3D takes part of the virtual machine's RAM: a quarter from
    256 MiB up, at most 128 MiB, and an eighth below that. A 512 MiB machine
    gave it 96 MiB, a 256 MiB one 64.
  - **Known fault.** Small holes in the elephant's ears in 3DMark03's Pixel
    Shader 2.0 test, cause unknown
    ([issue](docs/issues/2026-12-16-vm-3dmark03-elephant-ears.md)).
  - QEMU has no 3D of this kind and is unchanged
    ([record](docs/decisions/2026-12-16-vm-qemu-recheck.md)).
- **All packages: a switch for the debug files and the serial port output**
  (GitHub issue 48). `DebugOutput=0` in the `[Velocity9x]` section of
  `SYSTEM.INI` stops both after a restart. They stay on without it. A few
  small files that the settings page reads are still written
  ([README](README.md#turning-off-the-debug-files)).
- **Intel: PCs with 512 MB or less get the extra texture memory too**
  (GitHub issue 59). It needed Windows to report a full 512 MB, which a 512 MB
  PC never does, so textures went missing or white there. Now 32 MB from 512 MB
  up, 16 MB from 256 MB, and 8 MB on anything over 128 MB. The reporter's
  laptop draws all four 3DMark 2001 SE game tests right with it
  ([record](docs/issues/2026-12-17-gen3-texture-pool-refused-at-512-mib.md)).
- **Intel laptops: the panel's own size even when the screen reports none**
  (GitHub issue 59). On GMA 950 and X3100 laptops whose BIOS leaves it out,
  the size now comes from the BIOS's panel table if there is no EDID. It
  appears after two restarts and has to be chosen in Display Properties. A
  Fujitsu P1620 shows its 1280x768 sharp and full, by its owner's report
  ([record](docs/decisions/2026-12-17-panel-timing-from-the-vbt.md)).
- **OpenGL: large videos play in VLC, and textures upload much faster**
  (GitHub issue 69). Video over 1024 pixels wide, 720p and up, was blank.
  Textures up to 4096 are taken now, enough for 4K, and shrunk on a card that
  can't hold them. Converting a frame is about 20 times faster: on an HD 4600,
  720p and 1080p test clips play at full speed. Programs are now told each
  card's own largest texture, not 1024 for all
  ([record](docs/issues/2026-12-16-vlc-large-video-textures.md)).
- **Direct3D 8 and 9 programs no longer draw without textures, or crash, when
  something else opened DirectDraw first,** such as an HTML desktop. Found by sdz
  on the HD 4000 (GitHub PR 70); the same fault is fixed on every card that
  offers DirectX 8 shaders or compressed textures. Run on the HD 4000, HD 2500,
  GMA 950 and VMware. Not run on the others it applies to: the GeForce FX 5200,
  210 and 9500 GT, the Radeon R7 250 and its GCN 1 relatives, and the HD 3000.
  DirectX 6 and 7 games start at a newer interface level on all of them; if one
  breaks, `<program>=6` in the `[Velocity9x.Direct3DDdi]` section of
  `SYSTEM.INI` puts it back
  ([issue](docs/issues/2026-12-17-ddi8-over-a-ddi6-object-untextured.md)).
- **Intel HD 2500 and HD 4000 (Ivy Bridge): faster windows, clocks shown.** From
  sdz (GitHub PRs 71 and 72). Moving windows and drawing icons now use the
  graphics chip, and the settings page shows the core and memory clocks. Run on
  both chips
  ([record](docs/decisions/2026-12-17-github-prs-70-71-72-ivy-bridge.md)).
- **Direct3D: 16-bit grey (L16) volume textures are filled.** They were left
  black in every release that offers L16; 3DMark03 uses two. Run on the HD
  4600 and VMware. The R7 250 shares the path and was not run
  ([record](docs/decisions/2026-12-16-vm-3dmark03.md)).
- **`intel-gma` package: the desktop GMA 900 of the Intel 915G and 915GV
  (`8086:2582`) installs.** It uses the laptop GMA 900's code, whose
  hardware layout it matches in an owner's survey (GitHub issue 56,
  [record](docs/decisions/2026-12-15-915gv-gma900-2582-alias.md)). On that
  owner's 915GV both 3DMarks, Might and Magic 8 and Quake 2 run.
- **`intel-gma` package: page flips work when the BIOS leaves a second
  display pipe running.** On the 915GV above, every flip was declined and
  full-screen Direct3D flickered. Its owner reports the flicker gone from 3DMark
  ([record](docs/decisions/2026-12-16-915gv-second-pipe-declined-every-flip.md)).
- **`intel-gma` package: a suspected fix for Direct3D games at 640x480 on the
  same 915GV.** There Unreal Tournament's picture jumps sideways and Might and
  Magic 8 goes blank, then hangs the PC. The display was asked to refill its
  buffer past full in that mode alone. The change has not been run on that PC
  ([issue](docs/issues/2026-12-17-github-56-915gv-640x480-shifted-and-blank.md)).
- **Direct3D: textures coloured by the game's constant colour (the texture
  factor) draw properly on every card that runs pixel shaders.** They were
  drawn as solid shapes in the vertex colour; Madagascar's footprints were
  white squares (GitHub issue 50). Run on the HD 2500, the HD 4600 and
  VMware ([record](docs/issues/2026-12-14-hd2500-dx9-render-target-textures.md)).
- **`intel-gma` package: DOS games that flip VESA pages no longer jump or
  flicker on Haswell graphics (HD 4600 and its siblings).** The video BIOS
  offers more pages than the display can show, and Duke Nukem 3D drew into
  one still on the screen. From sdz (GitHub PR 57), seen on a laptop; the
  desktop HD 4600 has the same fault. The 16-bit modes are not covered yet
  ([record](docs/decisions/2026-12-16-dos-prs-57-58.md)).
- **All packages: a full-screen DOS game is no longer thrown back into text
  by a text mode left over from its start.** From sdz (GitHub PR 58), who
  saw it with Doom and Duke Nukem 3D using FM synth. The rule was reworked
  here; sdz confirms both games stay full screen with it. Run on HD 4600
  graphics only
  ([record](docs/decisions/2026-12-16-dos-prs-57-58.md)).
- **`ati` package: the Radeon HD 4670 (`1002:9490`) installs, with Direct3D,
  OpenGL, 2D and page flips on the card.** Every release probe passes on one
  tester's Dell card
  ([record](docs/decisions/2026-12-16-rv730-hd4670-direct3d.md)). The card
  stopped partway through 3DMark 2001 SE when draws were queued, so the driver
  finishes each one before the next, which costs speed; the benchmark then ran
  to the end twice. The cause is not known
  ([issue](docs/issues/2026-12-16-rv730-3dmark2001se-machine-hang.md)).
- **Eleven more cards install, each on the code of a card with the same
  chip.** One has been run: the GMA 950 in a 945GM laptop
  ([record](docs/decisions/2026-12-15-eleven-sibling-ids-claimed-unrun.md)).
  - **`intel-gma`:** the GMA 950 in 945GM laptops (`8086:27A2`) and 945G
    desktops (`8086:2772`). The owner of a Fujitsu P1620 (945GM) reports the
    desktop, Quake III and 3DMark 2001 SE right (GitHub issue 59).
  - **`ati`:** the Radeon HD 6450, 7450 and R5 230 (`1002:6779`), and the
    HD 7350, 8350 and R5 220 (`1002:68FA`). A GDDR5 HD 6450 may run at its
    BIOS's memory clock rather than its full one.
  - **`nvidia`:** the GeForce 205, 310, 315, 405, 505 and 8400 GS Rev. 3
    (`10DE:0A62`, `0A63`, `0A66`, `0A67`, `0A7B`, `10C3`, `10C5`).

## 1.8.0 - 2026-12-15

- **New `vm` package: VMware's SVGA II (`15AD:0405`) and QEMU's standard
  VGA (`1234:1111`).**
  - **Modes.** The driver sets its own modes through each adapter's
    registers: 42 modes from 640x480 to 1920x1200 at 8, 16 and 32 bpp,
    1366x768 included.
    QEMU takes widths only in multiples of 8, so its 1366 rows scan out
    1368 wide.
  - **VMware.**
    - The host draws the mouse pointer, in colour, through VMware's
      cursor commands.
    - The command FIFO is up, with traces kept on so CPU drawing still
      reaches the window.
    - GDI copies stay on the CPU: VMware's own copy command was correct
      but slower.
  - **QEMU.** DirectDraw flips through DISPI's offsets.
  - **Both.**
    - A full-screen DOS box goes and comes back.
    - Direct3D runs on the software HAL: V9XD32 passes on both.
    - QEMU's standard VGA moves here from `vbe`, which now names no card.
  - **Not supported.** VirtualBox is not in this release: it was not
    measured.
  - **Known issue.** DOS text mode in a full-screen box shows the cursor
    but no characters, under `vbe` as well.

  Records:
  [modes](docs/decisions/2026-12-14-vm-phase1-register-modes.md),
  [QEMU std](docs/decisions/2026-12-15-qemu-std-moves-to-vm.md),
  [1366](docs/decisions/2026-12-15-vm-1366-padded-pitch.md),
  [DOS box](docs/decisions/2026-12-15-vm-dos-box-round-trip.md),
  [FIFO](docs/decisions/2026-12-15-vm-svga-fifo-and-traces.md),
  [pointer](docs/decisions/2026-12-15-vm-host-cursor-bypass3.md),
  [flips](docs/decisions/2026-12-15-vm-dispi-flips.md),
  [text-mode issue](docs/issues/2026-12-15-vm-dos-box-text-without-glyphs.md).
- **`intel-gma` package, HD 4600 (all three Haswell rows): window moves,
  scrolling and selection boxes on the blitter.** GDI screen copies,
  inversions, brush XORs and icon draws go to the blitter. The code was
  contributed by sdz (GitHub PR 54).
  - On the i5-4570, a 256x256 screen copy took 34 µs against 1,388 at
    16 bpp, and 69 against 2,120 at 32 bpp.
  - Inversions and XORs are about 150 times faster.
  - The GDI pixel checks pass at 16 and 32 bpp.
  - Icons at 32 bpp gain less here than on sdz's M4800 (194 against
    36 µs), not yet explained.
  - Ivy Bridge and Sandy Bridge are left on the DIB Engine.

  [Record](docs/decisions/2026-12-15-haswell-gdi-blitter-on-the-4570.md).
- **`intel-gma` package, HD 4600: the desktop comes back where it should
  after a DOS game.** A full-screen DOS game that pages its display left
  the desktop shifted down by the page with stale memory below it,
  because the BIOS's mode set did not reset the display start. The driver
  now resets it after every mode set. Contributed by sdz (GitHub PR 55).
  Reproduced and fixed on the i5-4570 with a DOS pager: offset y=480
  without the fix, 0 with it
  ([record](docs/decisions/2026-12-15-haswell-dos-display-origin.md)).
- **`intel-gma` package, HD 4600 laptops: DirectDraw flips on the built-in
  panel.** On the laptop's own eDP panel every flip was declined, so
  3DMark flickered. The scanout now also checks Haswell's separate eDP
  transcoder. Measured on the Precision M4800; the owner's own 3DMark
  re-run is not yet reported
  ([issue](docs/issues/2026-12-13-haswell-edp-flips-declined.md)).
- **Velocity9x tab: a Panel page on laptops, and clocks on the HD 4600.**
  The page sets the built-in panel's image size, scaling filter,
  backlight, contrast, saturation and gamma. It appears when the driver reports a panel, and it is offered
  on the mobile HD 4600 so far. Backlight is limited to listed machines,
  for now sdz's Dell. The HD 4600 also reports its core and memory
  clocks. Contributed by sdz (GitHub PRs 51 and 52). Run on the M4800:
  every control applies, firmware settings restore, and settings survive
  a mode change, a restart and a DOS box
  ([record](docs/decisions/2026-12-14-haswell-memory-clock.md)).
- **OpenGL: lighting on cards and paths without hardware T&L.**
  3D Flying Objects drew its flag white because lighting was done only by
  the T&L path, which the GMA 950 lacks and which refuses two-sided
  lighting. The OpenGL driver now lights on the CPU wherever T&L does
  not. V9XGLP's lighting checks match 48 of 48 on the HD 4600 and the
  GMA 950; the flag is drawn in colour on the HD 4600, and the reporter
  has not run it
  ([issue](docs/issues/2026-12-14-gl-flying-objects-unlit.md)).
- **Direct3D: Ballance draws its sky.** Ballance sends DirectX 7 state
  blocks. The driver refused them, which dropped the rest of each batch:
  96 % of the game's drawing. State blocks are now kept in the driver.
  Measured on the i5-4570 with the demo
  ([issue](docs/issues/2026-12-14-ballance-black-sky-spikes-hd4600.md)).
- **`intel-gma` package, HD 2500 (Ivy Bridge): Madagascar runs.**
  - A8R8G8B8 render-target textures are offered, as on Haswell. Their
    absence crashed Madagascar after its intro.
  - DirectX 8 targets aimed at the page on screen are drawn into the back
    buffer, which removed the tearing.
  - A decal texture stage now draws its texture.
  - Measured on the reporter's HD 2500: Madagascar reaches its menu and
    plays with no tearing.
  - The decal fix, for the white footprints, has not been run by the
    reporter.

  [Issue](docs/issues/2026-12-14-hd2500-dx9-render-target-textures.md).
- **Optional 3D startup logo.** It is off by default: the **3D startup
  logo** box on the Velocity9x tab, or `StartupLogo=1`. When on, a
  full-screen Direct3D, OpenGL or Glide game plays a short Velocity9x logo
  as it starts, and Escape skips it. It played in Direct3D and OpenGL on the
  HD 4600 and in Glide 2 on the GMA 950, and the games carried on after it
  ([record](docs/decisions/2026-12-13-startup-logo-first-runs.md)).
- **`ati` package, Carrizo (R7E): the engine clock is held at level 4
  (480 MHz).** DB3D's per-pixel rows took 9 % less time at the median
  (3 to 22 %), and its CPU rows did not move. Two DB3D runs passed with no
  reset once the owner's own clock tool was closed. Run on one machine
  ([record](docs/decisions/2026-12-13-carrizo-sclk-driver-final.md)).
- **HAL built with Open Watcom's `-ox` for the Haswell path and seven
  shared files.** DB3D's CPU-bound rows ran about 10 % faster on the
  HD 4600. 3DMark 2000 did not move, and neither did the GMA 950. Probes
  pass on four machines
  ([record](docs/decisions/2026-12-13-hal-ox-merged-checks.md)).

## 1.7.0 - 2026-12-13

- **`intel-gma` package: the HD Graphics 4600 in laptops (`8086:0416`)
  installs.** It uses the desktop HD 4600's code. A user ran 1.6.0 on a
  Dell Precision M4800 with this id added by hand: OpenGL (Quake 2) and
  3DMark worked, with some Direct3D issues and some DOS games jittery in
  full screen, not yet looked at. Not run on any machine we reach
  ([record](docs/decisions/2026-12-13-haswell-mobile-0416-alias.md)).

- **OpenGL: Minecraft 1.7.10's blocks are textured again.** The game sets
  OpenGL 1.2's `GL_TEXTURE_MAX_LEVEL` and uploads only that many mipmap
  levels; the OpenGL driver refused the setting, judged the block atlas
  incomplete and drew every block in a flat colour. `MAX_LEVEL` now
  bounds the levels a texture needs, and the LOD settings Minecraft sets
  are accepted. Measured on the reporter's HD 2500 (report V9X-5N8FTF)
  ([record](docs/decisions/2026-12-11-minecraft-1710-texture-max-level.md)).
- **`intel-gma` package, GMA 950 (945GSE) laptops whose BIOS has no mode
  for the panel: the panel's own size, untested at a new size.** The
  BIOS-slot patch the GM965 laptops use now runs on the 945GSE too. The
  netbook's BIOS has the GM965's layout, and the patch wrote and used a
  slot there at the panel's own 1024x576. A panel size the BIOS lacks
  (GitHub issue 49's 1280x800) has not been run
  ([record](docs/decisions/2026-12-12-945gse-panel-slot-patch.md)).
- **`vbe` and `ati` packages (the Radeons whose desktop goes through the
  screen copy): no more mouse pointers left behind on the screen.** When
  a game or benchmark held the screen through DirectDraw (3DMark 99's and
  2000's splash, Flight Simulator 98 in full screen), moving the mouse
  left copies of the pointer behind, which disappeared again when the
  pointer passed back over them. Windows leaves the pointer where it is
  while DirectDraw has the screen and takes it away later; the driver
  never copied that place to the screen. It does now. Confirmed by the
  owner of an HD 7570 with his own mouse; one or two pointers can still
  be left just as 3DMark's main window opens. In Flight Simulator 98 the
  pointer over the 3D view now shows only while it moves (still open)
  ([issue](docs/issues/2026-12-09-fs98-flip-cursor-trail.md)).
- **`ati` package, Ryzen 5000 graphics (Cezanne): groundwork for 3D, no
  Direct3D yet.** The graphics engine's command processor now stays
  running for the whole session, and at the first DirectDraw start of
  each boot the driver draws a small rectangle and two shaded triangles
  off screen and checks every pixel, writing the result to
  `C:\V9XDIAG\V9XS15DR.TXT`. Nothing is shown and nothing more is
  claimed; both passed on one owner's Ryzen 9 5900HX
  ([record](docs/decisions/2026-12-12-cezanne-first-3d-rectangle.md)).

## 1.6.0 - 2026-12-11

- **Direct3D cards with one texture stage (Intel HD Graphics Ironlake,
  Radeon X1300 and X1200, HD 2400 and 2600, HD 5000 to 7000 series):
  DirectX 8 hardware in dxdiag and 3DMark 2001 SE.** dxdiag showed "DDI
  Version: 5" and said hardware Direct3D 8 was not available, and 3DMark
  2001 SE offered no hardware renderer (GitHub issue 28). These programs
  open DirectDraw before they load DirectX 8, and the driver gave them
  the DirectX 5 interface, which DirectX 8 cannot use. Every program now
  gets the DirectX 6 interface; dxdiag on an X1300 reports DDI 6
  ([issue](docs/issues/2026-12-10-dx8-unavailable-when-ddraw-precedes-d3d8.md)).
  Older Direct3D games on these cards now also go through it; one that
  runs worse can be given the old interface by listing it `=5` under
  `[Velocity9x.Direct3DDdi]` in `SYSTEM.INI`.
- **Diagnostic reports say whether the desktop can reach the display's own
  size.** A new `Display=` line in `V9XHW.INI`, `V9XMODES.INI` and the
  settings page's clipboard report gives the monitor's or panel's own size,
  where it came from, and whether a mode offers it (`listed`, `route-p`
  for a panel size the driver adds, `unpublished` when nothing does), so a
  machine stuck below its screen's size shows in reports without anyone
  having to ask.
- **A failed start no longer leaves Windows in 16 colours for good.** When
  the driver could not set its mode, Windows fell back to its VGA driver
  and stayed there at every boot until someone changed the colour depth
  by hand. The driver now records the last mode it set, and at the next
  logon puts it back, so the following boot is in colour again. It stops
  after three tries if the driver keeps failing, and never changes a 16
  colour setting chosen while the driver was working.
- **A fresh install starts at the screen's own size.** At the first logon
  after installing, the desktop switches to the monitor's or panel's own
  size when one of the driver's modes offers it, with no dialog. It
  happens once: a size chosen later in Display Properties is kept, and a
  machine that already had Velocity9x keeps its mode.
- **Radeon X1300: a monitor's own size when the video BIOS has no mode for
  it.** The driver writes the monitor's own timing over a mode the
  monitor cannot show (1856x1392) in the BIOS's in-memory copy, and the
  BIOS then offers the monitor's size itself. On a 1920x1080 monitor the
  BIOS now lists 1920x1080, and its owner runs the desktop there: sharp
  over DVI, slightly soft over VGA, which they put down to the cable
  ([record](docs/decisions/2026-12-11-route-m-x1300-check3-owner-confirms.md)).
  One card and one monitor so far.
- **DirectDraw colour fills wider or taller than 2048 pixels work.** They
  were refused with DDERR_UNSUPPORTED on every card, which a 1920 or
  wider desktop makes easy to reach with a surface wider than the screen.
  They are now drawn by the CPU; fills up to 2048 still use the card
  ([record](docs/decisions/2026-12-11-wide-fill-past-2048.md)).
- **HD 4600: DirectX 9 with pixel shader 3.0.** The card now takes
  DirectX 9's own driver interface and runs pixel shaders 2.0 and 3.0 on
  its execution units, including flow control, the high constants,
  `vPos` and `vFace`, and texture LOD and derivatives. It also gains an
  8-bit stencil, volume textures, DirectX 9's blending modes, an
  A8R8G8B8 render target with its alpha kept, and L16 textures. 3DMark03
  now runs all four game tests (766 3DMarks at 1024x768); its Troll's
  Lair shows stencil shadows and Mother Nature its PS 2.0 water
  ([record](docs/decisions/2026-12-11-haswell-3dmark03.md)). Vertex
  shaders still run on the CPU. The HD 4000 and HD 3000 stay at
  DirectX 8.
- **Direct3D on cards with pixel shaders: DOTPRODUCT3 into alpha too.** In
  DirectX 8 and 9 programs, a texture stage that takes the same dot
  product into both colour and alpha could not be turned into a pixel
  shader, so the driver's shader path refused it. It is now drawn as one
  shader instruction on every card with pixel shaders: the HD 2500 to
  HD 4600, the GMA 900, 950, 3100 and 3150, the GCN 1 Radeons, and the
  GeForce 210 and 9500 GT. Checked through OpenGL's
  `DOT3_RGBA` on the HD 4600 and GMA 950; no Direct3D game using it has
  been run.
- **OpenGL on the HD 4600: a pixel format with destination alpha.** At 32
  bpp the OpenGL driver offers a fourth format with 8 alpha bits beside
  24-bit depth and an 8-bit stencil. Alpha is drawn, masked, cleared,
  blended with (`GL_DST_ALPHA`) and read back. The OpenGL, Glide and
  3DCIF files must match the display driver's (render interface version
  11).
- **OpenGL: cube maps, texture combine and dot3 bump mapping.**
  `GL_ARB_texture_cube_map`, `GL_ARB_texture_env_combine` and
  `GL_ARB_texture_env_dot3` are offered and drawn on the card as pixel
  shaders on the HD 2500, 3000, 4000 and 4600 and the GMA 900, 950, 3100
  and 3150. They have been checked on the HD 4600 and the
  GMA 950 only. Programs that do not use them see a longer extension
  list and nothing else; Quake 2 on the GMA 950 runs as before. On the
  HD 4600, with the format above, the Doom 3 demo now starts on the
  driver and plays its first map, windowed with shadows off; the picture
  is dark and many surfaces show a fine striped pattern, not yet
  explained.

## 1.5.0 - 2026-12-10

- **`ati` package, Radeon R7 250 and other GCN 1 cards: compressed
  textures in DirectX 9 programs.** DirectX 9 copies a program's managed
  textures to the card in a way the driver laid out wrongly for DXT
  textures, so they drew as blocks of coloured noise. In 3DMark03's
  first game test the aircraft were garbled, the ground was a
  checkerboard and propellers were grey squares. The propellers and
  ground now draw right. The same copy now fills all six faces of a cube
  map, where only the first was filled: the driver never recorded a
  mip-mapped cube's other five faces, so they kept whatever video memory
  held and the aircraft drew in rainbow colours. A cube map's smaller
  mip levels were also placed where the card does not read them, so
  small and distant reflective parts shimmered green and purple. Game
  Test 1's aircraft now draw in clean polished metal with their markings.
  The cube fix applies to every GCN card in the package; it was measured
  on the R7 250 only.
- **`ati` package: the Mobility Radeon X1300 (`1002:7149`) recognised.**
  The laptop X1300, as in some ThinkPad T60s, is the same RV515 chip as
  the desktop X1300 and now takes its path. Its owner reports a test
  build working on a T60 at 1600x1200, 32-bit colour (report
  V9X-498VHM); not run here
  ([record](docs/decisions/2026-12-08-rv515-mobility-7149-survey.md)).
- **`ati` package: the Radeon X600 (`1002:5B62`).** DirectDraw fills,
  copies and page flips on the card, and Direct3D in hardware at 16 and
  32 bpp with 24-bit depth, stencil and two texture stages in one pass.
  The whole 64 MiB is used. 3DMark 2000 scored 2153 and the Quake 3 demo
  ran at 34.4 fps on one card
  ([plan](docs/plans/ati-rv380-x600.md)).
- **`ati` package: the Mobility Radeon HD 4200 (`1002:9712`).**
  DirectDraw, and Direct3D, OpenGL and Glide on the chip, using AMD's
  RS780 microcode, on one Toshiba laptop: every release test passes but
  the wide fill below, and 3DMark 2000 scored 1267
  ([record](docs/decisions/2026-12-10-1.5.0-release-checks-hd4200.md)). Its
  1366x768 panel is now offered at its own size, where the video BIOS
  stretched 1024x768 across it
  ([record](docs/decisions/2026-12-09-rs880-panel-native.md)).
  A DirectDraw fill on a surface wider than about 2048 pixels fails on
  this chip and on the HD 2400 and HD 2600 it shares code with
  ([issue](docs/issues/2026-12-09-r6-fill-fails-2080-wide-surface.md)).
- **`ati` package, Radeon HD 7570: mouse pointers left behind in Flight
  Simulator 98.** In full screen, every pointer position left a copy of
  the pointer over the cockpit. The driver saved the pointer itself as
  the background it covered; it no longer does
  ([issue](docs/issues/2026-12-09-fs98-flip-cursor-trail.md)). Not yet
  confirmed by the owner.
- **`intel-gma` package, GM965 laptops whose BIOS has empty panel
  slots: the panel's own size.** An Acer Aspire 4720Z now runs at its
  1280x800, confirmed by its owner on a clean install (GitHub issue 46).
- **Every package: OpenGL textures up to 1024 x 1024 (was 512).** VLC's
  OpenGL video output showed a white picture for any video over 512
  pixels wide or tall; it now plays. Cards that draw OpenGL in software
  get the texture at half size
  ([issue](docs/issues/2026-12-09-gl-icd-512-texture-cap-vlc.md)).
- **Every package with Glide: a 3dfx card's own `GLIDE2X.DLL` is no
  longer replaced.** Since 1.1.0 our Glide carried a version number above
  the Voodoo 1's 1.00, so installing Velocity9x on a machine with one
  replaced it. Our Glide files now carry a version below every 3dfx one
  and still rise with each release, and the updater replaces only a Glide
  file that is ours.

## 1.4.1 - 2026-12-08

- **Every package: Check for updates can install it.** 1.4.0's
  `V9XHAL.DLL` was 4,283,392 bytes, and every installed updater (0.60.0
  to 1.3.0) unpacks each file into a 4 MiB buffer, so updating to 1.4.0
  stopped with "Could not unpack v9xhal.dll" (reported on a Radeon R7E;
  reproduced from 0.60.0 on an 86Box guest). Nothing was installed or
  changed when it stopped. 2.6 MB of that file was zero-initialised data
  that the linker wrote out as zeros; the build now leaves it for Windows
  to fill in at load, and the HAL is 1,666,048 bytes with the same image
  in memory. The package build now refuses any file the installed
  updaters cannot unpack. The driver is otherwise 1.4.0's.

## 1.4.0 - 2026-12-08

- **`ati` package, Radeon R7 250 and other GCN 1 cards: DirectX 9.0c
  with pixel shader 3.0.** On Windows 98 with the DirectX 9.0c runtime
  the driver now offers DirectX 9's own driver interface (DDI 9), where
  it offered DirectX 8's. Programs see pixel shader 3.0: flow control,
  32 temporaries, 512-instruction shaders, `vPos` and `vFace`, gradients
  and `texldl`/`texldd`, and depth output. Vertex shaders are run by
  DirectX's software vertex processing, as before (vertex shader version
  0). With it come the fixed-function parts of DirectX 9 that pixel
  shader 3.0 requires: two-sided stencil on a D24S8 depth buffer, blend
  operations, the blend factor and colour write masks, depth and
  slope-scale bias, anisotropic filtering, border colour and mirror-once,
  volume textures, sized points and point sprites, 4096-texel textures,
  render targets with alpha (A8R8G8B8), and the L16 format. 3DMark03
  runs all four game tests to its score on an R7 250 (1101 3DMarks; it
  could not run before). Measured on the Oland XT (1002:6610) only; the
  Oland 6611 and the recognised Cape Verde, Pitcairn and Tahiti cards
  take the same path, not run. The R3E (Mullins) and R7E (Carrizo) keep
  DirectX 6's driver interface, without pixel shaders. Without the
  DirectX 9 runtime nothing changes
  ([handshake](docs/decisions/2026-12-06-ddi9-step1-handshake.md),
  [pixel shader 2.0](docs/decisions/2026-12-06-ps20-on-the-oland.md),
  [pixel shader 3.0](docs/decisions/2026-12-07-ps30-claim.md),
  [3DMark03](docs/decisions/2026-12-07-r7-250-3dmark03.md)).

- **`intel-gma` package, GMA 900, 950, 3100 and 3150: DirectX 9.0c with
  pixel shader 2.0, DXT and render targets with alpha.** With the
  DirectX 9.0c runtime these chips now offer DDI 9 and pixel shader 2.0,
  lowered to the chip's own fragment program (which is shader model 2.0's
  size), and pixel shaders 1.2 to 1.4 run through the same path. DXT1,
  DXT3 and DXT5 textures are published for the first time; A8R8G8B8
  render targets, alpha clears and destination-alpha blending work. When
  stolen memory has no room for a depth buffer, it now goes in the
  32 MiB texture memory in system RAM. 3DMark03's first three game tests
  draw on the GMA 950 (the first does not look right), then it stops
  with "Could not create render target depth-stencil surface", so no
  score. Measured on the GMA 950 netbook;
  the other three chips share the engine, not run
  ([DDI 9](docs/decisions/2026-12-07-gen3-ddi9.md),
  [pixel shader 2.0](docs/decisions/2026-12-07-gen3-ps20-draw.md),
  [DXT](docs/decisions/2026-12-07-gen3-dxt.md),
  [alpha](docs/decisions/2026-12-07-gen3-framebuffer-alpha.md),
  [depth in system RAM](docs/decisions/2026-12-07-gen3-depth-in-pool.md)).

- **`nvidia` package: the GeForce FX 5200 (PCI 10DE:0322) is supported,
  with its 2D engine and Direct3D.** A third NVIDIA generation (NV34)
  beside the RIVA 128 and the GeForce 210/9500 GT. The VBE BIOS sets
  modes; the card's own engine does GDI's and DirectDraw's solid fills
  and screen copies, overlapping copies included, at 8, 16 and 32 bpp,
  and from this release every GDI raster operation, pattern brushes and
  text, and page flips paced at 60 Hz. The driver maps all 128 MB of
  video memory, so DirectDraw has 125.7 MB where it had under 15 MB.
  Direct3D draws on the card's 3D engine with mipmaps, colour keys, DXT1,
  DXT3 and DXT5, two texture stages, 16 and 24-bit Z and an 8-bit
  stencil, through the DirectX 8 interface without pixel shaders:
  V9XD32 passes (it draws at 32 bpp). Half-Life runs at 9.5 fps, half of
  each frame spent sending data over PCI; OpenGL and Glide are drawn by
  the CPU. Measured on one PCI board (GitHub issue 45): byte-exact blits
  and a clean 23-minute soak. The card's video memory is not
  write-combined: on that board (a SiS 630 chipset) write-combining
  froze the machine within minutes in ordinary use, Notepad included
  ([record](docs/decisions/2026-12-06-nv34-no-shadow-freezes.md),
  [results](docs/decisions/2026-12-06-nv34-config-b-and-full-bar1.md),
  [flips](docs/decisions/2026-12-06-nv34-page-flips.md),
  [GDI](docs/decisions/2026-12-07-nv34-rops-and-pattern-brushes.md),
  [Direct3D](docs/decisions/2026-12-07-nv34-direct3d-hal.md)).

- **`ati` package: the Ryzen 5000 series' Radeon graphics (Cezanne, PCI
  1002:1638) is claimed.** Modes come from the VBE BIOS, as with the
  `vbe` package. The driver loads the chip's firmware through its
  security processor at the first DirectDraw start, then does
  DirectDraw's fills and copies on its SDMA engine and page flips
  through the display hardware; it also turns on DisplayPort audio
  after every mode set, which the BIOS leaves off. No Direct3D on the
  engine yet. Measured on one owner's Ryzen 9 5900HX through remote
  help. **Known issue:** at 800x600 in 16-bit colour the picture was
  reported as horizontal stripes; 1024x768 is fine. That mode may not
  have worked under `vbe` either; not settled
  ([DP audio](docs/decisions/2026-12-06-cezanne-dp-audio-afmt-memory-power.md),
  [engines](docs/decisions/2026-12-06-cezanne-psp-ring.md),
  [issue](docs/issues/2026-12-06-cezanne-tier0-against-vbe.md)).

- **`nvidia` package: the GeForce G210 (PCI 10DE:0A60) is claimed.** It is
  the GeForce 210's GT218 chip under the id its OEM boards carry; the
  package bound only 0A65, so on such a card it stopped at boot and
  Windows stayed at 16 colours (GitHub issue 44). It now gets the
  GeForce 210's support unchanged. Not yet run on an 0A60 card.

- **`nvidia` package, GeForce 9500 GT: the settings page shows the video
  memory and clocks, and the clocks are raised only to the card's own
  speeds.** The page showed 14 MB (the VBE window) and no clocks; it now
  reads the memory size from the card and the clocks the driver records
  at startup. The driver raised core and shader to one measured board's
  550/1400 MHz on any card in the same start-up state; it now reads the
  card's own performance table from its BIOS and raises them only when
  that table says 550/1400 (GitHub issue 39). Host-tested; not yet run
  on a card
  ([record](docs/issues/2026-12-05-g96-reclock-another-boards-level3.md)).

- **`ati` package: the Radeon HD 7570 runs at full speed.** Its BIOS
  starts the card at 100 MHz engine and 150 MHz memory at 900 mV. The
  driver now raises the voltage and the clocks to the card's own top
  performance level (650/800 MHz at 1000 mV on the reporter's card),
  using the routines in the card's BIOS, and first starts the GDDR5
  memory controller's program as AMD's Linux driver does, without which
  the BIOS will not raise the memory. On the reporter's card 3DMark 99
  went from 4153 to 17620 and 3DMark 2000 from 2313 to 10010 (GitHub
  issue 36). The BIOS interpreter can now run indirect register
  programs, which other Radeon BIOS routines may also use; those have
  not been re-run on other cards
  ([record](docs/decisions/2026-12-04-turks-clocks-from-the-vbios.md)).

- **`intel-gma` package, HD 4000 and HD 4600: 3DMark 99 no longer
  freezes the machine.** At the texture test the 3D engine could stop
  for good after about half a million draws, most often with vsync off,
  and the whole machine locked up. The driver never applied the
  hardware workarounds that Linux's Intel driver applies before using
  these chips' 3D engines; it now does. On the reporter's HD 4000, with
  vsync off, the texture tests ran five times and then the whole
  benchmark completed (10,072 3DMarks), where every run before froze.
  Not run on an HD 4600
  ([record](docs/issues/2026-12-04-ivb-3dmark99-fill-rate-hang.md)).

- **`intel-gma` package, HD 3000 to HD 4600 and GMA X3100 to 4500: Flight
  Simulator 98 under Direct3D draws its sky and textures.** The game
  turns colour keying on for its whole scene, and the driver refused
  every textured draw while it was on, leaving a black sky and blank
  buildings. A texture without a colour key now draws normally, as on
  every other card. Measured on an HD 4000; not run on the older chips,
  which shared the refusal only for two-texture draws
  ([record](docs/issues/2026-12-04-fs98-d3d-black-sky-untextured.md)).

- **OpenGL: textures in BGRA and GL 1.2's packed pixel types, and the
  proxy texture.** Minecraft 1.5.2's title screen drew as blank boxes on
  an HD 2500: the OpenGL driver refused 76 of its 78 texture uploads, so
  no texture had a picture. It now takes the BGR and BGRA formats, GL
  1.2's packed types (`5_6_5` and the `_REV` types), and
  `GL_PROXY_TEXTURE_2D`, which Minecraft uses to find the largest texture
  size. On the reporter's HD 2500 the title screen now draws with its
  textures and no OpenGL errors each frame; a world has not been played
  (GitHub issue 29,
  [record](docs/issues/2026-12-04-minecraft-152-bgra-uploads-refused.md)).

- **OpenGL: GL 1.2's `GL_RESCALE_NORMAL`.** In a Minecraft 1.5.2 world
  the game printed `1280: Invalid enum` every frame: it turns this
  setting on and off around every animal and item it draws, and the
  driver refused it. The driver now accepts it and lights those models
  as with `GL_NORMALIZE`. Measured in the reporter's world on the HD
  2500 (GitHub issue 29,
  [record](docs/issues/2026-12-04-minecraft-152-bgra-uploads-refused.md)).

- **OpenGL: colour blend factors on either side.** `glBlendFunc` now
  takes `GL_SRC_COLOR` and `GL_ONE_MINUS_SRC_COLOR` as source factors
  and `GL_DST_COLOR` and `GL_ONE_MINUS_DST_COLOR` as destination
  factors, as OpenGL 1.4 does. Minecraft 1.5.2 sets them for the shimmer
  on enchanted items and printed `1280: Invalid enum` in its console
  while one was on screen; the shimmer was drawn with whatever blend
  came before it. On the reporter's HD 2500, in the reporter's world:
  175 such errors before, none after (GitHub issue 29, report
  V9X-XAWBKC,
  [record](docs/issues/2026-12-04-minecraft-152-bgra-uploads-refused.md)).

- **OpenGL: the texture matrix is applied.** `glMatrixMode(GL_TEXTURE)`
  was kept but never applied to texture coordinates, and both texture
  units shared one stack. Each unit now has its own, and it transforms
  that unit's coordinates. Minecraft 1.6.4 scales its lighting through
  it, so caves and unlit rooms drew fully bright; on the reporter's
  HD 2500 a room now darkens away from its torch and goes dark without
  one (GitHub issue 29,
  [record](docs/issues/2026-12-04-minecraft-152-bgra-uploads-refused.md)).

- **`ati` package, Radeon HD 5000 and HD 6000: cloned monitors no longer
  flicker in 3D.** A page flip moved only the first display controller,
  so a monitor cloned on a second one kept showing the buffer the game
  was drawing into. Flips now move every controller showing the same
  surface. Not yet run with cloned monitors
  ([record](docs/issues/2026-12-05-hd5770-cloned-monitor-flicker.md)).

- **Glide 2: Quake II's and Half-Life's 3Dfx Mini Driver, and Descent 3,
  find the Glide driver.** The 3dfx MiniGL these games ship limits its
  window to 640x480 when Glide reports a 2 MiB frame buffer, and gave up
  at 800x600; Glide now reports 4 MiB. `grSstQueryBoards`, the only Glide
  call Descent 3 makes to look for a card, said there was none and now
  says one. On a Radeon X1300 both games draw through Glide at 800x600;
  Descent 3 lists Glide but was not run in game
  ([record](docs/issues/2026-12-05-glide2-minigl-and-descent3-refused.md)).

- **`intel-gma` package, HD 2000 to HD 4600: alpha-tested surfaces no
  longer cut holes in what is behind them.** In Minecraft 1.5.2 the
  ground behind tall grass and flowers showed the sky. With the alpha
  test on, the driver did not tell the chip that pixels may be thrown
  away, so it could write depth for the see-through parts of a sprite
  before discarding them, and anything drawn behind them later was
  hidden. It now sets that flag for every alpha-tested draw, in
  Direct3D and OpenGL alike. Measured in the reporter's world on the HD
  2500; not run on Sandy Bridge or Haswell, which take the same change
  (GitHub issue 29,
  [record](docs/issues/2026-12-04-minecraft-152-bgra-uploads-refused.md)).

- **`intel-gma` package, HD 2500 and HD 4000: pixel shaders for DirectX 8
  programs.** Ivy Bridge now offers DirectX 8's driver interface, as
  Haswell and Sandy Bridge do, so programs see pixel shader 1.1, DOT3
  and environment bump mapping, and DXT textures. 3DMark 2001 SE had
  called Nature, both bump-mapping tests and both pixel shader tests
  "not supported by hardware" on the HD 2500; they now run. Shaders that
  discard pixels (`texkill`) now discard them on Ivy Bridge, and it draws
  two texture stages in one pass again, which DirectX 8 programs need.
  Measured on the reporter's HD 2500 (all test programs pass, 3DMark 2001
  SE completes); not run on an HD 4000, and no frame was checked by eye
  ([record](docs/decisions/2026-12-05-ivb-ddi8-ps11.md)).

## 1.3.0 - 2026-12-04

- **`ati` package: Direct3D twice as fast on GCN and Evergreen cards whose
  BIOS marks video memory uncached.** On those machines the driver
  write-combined the frame buffer but not the 3D engine's command and
  vertex area. On an R7 250 in an i5-4570, 3DMark 2001 SE went from
  2537 to 5299. Carrizo, Mullins and the Evergreen cards get the same
  change, not run on them yet
  ([record](docs/decisions/2026-12-04-r7-250-cp-window-uncached.md)).

- **`ati` package: HDMI audio on the HD 5450, HD 5570 and HD 5770.**
  These cards' BIOS drives the HDMI port as DVI and leaves the audio
  clock unset, so an HD Audio driver such as WDMHDA played into
  nothing. After every mode change the display driver now switches the
  port to HDMI, sets the audio clock and turns on the audio packets, as
  Linux does, but only when the monitor's EDID says HDMI with audio;
  DVI monitors are left alone. When the BIOS does not return the EDID's
  extension block, the driver reads it over the card's own DDC lines,
  and for an output timing it does not list it works the audio clock
  out from the pixel PLL. Measured on an HD 5450 with WDMHDA 26D into an
  HDMI capture: test tones at 32 to 48 kHz, WAV and MP3 files, and
  Quake 3's game sound at 1024x768. The HD 5570 and HD 5770 share the
  code but have not been run with it; DisplayPort audio is not done
  ([record](docs/decisions/2026-12-02-hd5450-hdmi-audio-from-the-driver.md),
  [formats](docs/decisions/2026-12-02-hd5450-hdmi-audio-format-round.md),
  [audio clock](docs/decisions/2026-12-02-hd5450-pixel-pll-audio-clock.md)).

- **`intel-gma` package: Direct3D back on Ironlake.** Since 1.1.0,
  which gave Ironlake its 128 MB of video memory, the 3D engine never
  started there and Direct3D was not offered: a limit in the driver's
  helper refused the engine's command area above 64 MB. The limit is
  now 128 MB. Not run on an Ironlake yet
  ([record](docs/issues/2026-12-04-ironlake-ring-refused-above-64-mib.md)).

- **`intel-gma` package: more video memory on the GMA 3100 (G33/G31)
  and GMA 3150 (Pineview).** These chips get the 32 MiB texture pool in
  system memory that the GMA 950, GMA 900 and GMA X3100 already have.
  On a G31 at 1280x1024x32, Direct3D's texture memory went from 2 MiB
  to 34 MiB. Not run on a Pineview
  ([record](docs/decisions/2026-12-03-g31-texture-pool.md)).

- **OpenGL: glCopyTexImage2D and glCopyTexSubImage2D.** Both were
  missing: a program calling them got an OpenGL error and nothing
  copied. Minecraft 1.0 does it every frame at its title screen and
  printed "1282: Invalid operation" over and over. Measured on the
  reporter's Ivy Bridge HD 2500, where the errors are gone. V9XGL.LOG
  now also names the command behind each OpenGL error
  ([record](docs/issues/2026-12-03-minecraft-copytexsubimage-stub.md)).

- **Every package: Direct3D draws kept inside the viewport.** A game
  that draws through a viewport smaller than the screen had its
  triangles drawn past the viewport's edges, onto whatever lay beside
  it. 3DMark 2001 SE's Advanced Pixel Shader draws its water's
  refraction and reflection side by side, and the water came out
  brown-red (a FirePro W9000, GitHub issue 15). The driver now cuts
  every draw to the viewport. Measured on a Radeon R7 250, where the
  water now reflects the sky and the probes pass; other cards share the
  code but have not been run with it
  ([record](docs/issues/2026-12-03-si-aps-water-red.md)).

- **Every package with pixel shaders: points and lines drawn under a
  shader.** A DirectX 8 program that drew points or lines with its own
  pixel shader got nothing on screen. They are now drawn as one-pixel
  quads, as without a shader. Measured with a new probe check on a
  Radeon R7 250 and a GMA 950; no game known to us draws them so
  ([record](docs/issues/2026-12-03-si-aps-water-red.md)).

- **`nvidia` package: 256-colour full-screen games drawn whole.** In an
  8 bpp mode, a game's back buffer was given wider rows than the
  screen: 768 bytes against 640. The engine wants its surfaces on 256
  bytes, and the driver's check for this missed the rounding. Each
  flipped frame showed as five striped copies across the screen
  (SpongeBob: Operation Krabby Patty on a GeForce 9500 GT). Back buffers
  now share the screen's row length in every mode. Measured on that one
  machine, with one frame of the game grabbed; the owner has not yet
  played it
  ([record](docs/issues/2026-12-01-g96-spongebob-768-pitch.md)).

- **`nvidia`, `ati` and `vbe` packages: the Windows pointer over
  full-screen games that flip pages.** Without a hardware cursor, the
  pointer was drawn only into Windows' own picture. A game that flips
  its own pages and keeps the Windows pointer showed none: Age of
  Mythology on a GeForce 9500 GT, in 0 of 6 grabbed frames. The
  DirectDraw driver now draws the pointer into each page as it is
  flipped on screen, in black and white or in colour at 16 and 32 bits.
  It is now in 6 of 6 frames. Measured on that one machine; at 32 bits
  and in other games it has not been seen on screen
  ([record](docs/decisions/2026-12-01-flip-cursor.md)).

- **`3dfx` package, Voodoo4 and Voodoo5: specular lighting drawn.** A
  Direct3D draw whose vertices carried specular colour was refused and
  not drawn at all. In 3DMark 2000 that was about 14,000 draws, most of
  the Adventure test's scenery, which stayed nearly black. The chip has
  one colour iterator, so the specular is now added in a second pass per
  triangle. Where that would not be exact (an alpha-scaled blend, or an
  alpha test without depth writes) the draw is drawn without its
  specular. On the Voodoo5 no draw is refused now and the scene draws;
  the 3DMark 2000 score went from 571 to 475, the cost of drawing what
  was skipped. Not run on the Voodoo4 or in a game
  ([record](docs/decisions/2026-12-01-voodoo5-3dmark2000.md)).

## 1.2.0 - 2026-12-01

- **All packages: one build for Windows 95 and Windows 98.** Windows 95
  refused the mini-VDD with Code 24 ("not a valid device") because it
  carried the Windows 98 DDK's version stamp. Every mini-VDD is now
  stamped for Windows 95 (SDK 400h), keeping the Windows 98 services it
  uses and checking the system version before the one Windows 98-only
  path (the Rage 128's AGP ring). Measured on vico's Radeon 9200 SE under
  Windows 95, and with every release probe passing on the GMA 950 and the
  X1300 under Windows 98
  ([issue](docs/issues/2026-11-28-rv280-windows95-code24-minivdd.md)).
- **Stencil buffers, Direct3D and OpenGL**, on the GMA 950/900 (Gen3)
  and on the GeForce 9500 GT and 210 (NV50). Direct3D gets the D24S8 Z
  format and the stencil render states, with depth and stencil cleared
  apart. OpenGL gets pixel format 3, D24S8, with `glStencilFunc`,
  `glStencilOp`, `glStencilMask` and the stencil clear. The GeForce
  cards also gain the D24X8 format. The new V9XD32 test T24 (a mask,
  a depth-only clear that keeps the stencil, INCR on depth fail and the
  write mask) passes at 16 and 32 bpp on the netbook and the 9500 GT, and
  V9XGLP's stencil scene passes on both. Tux Racer 1.1, which wants a
  stencil format, picks format 3 by itself. It now starts on the 9500 GT,
  where it stopped with "Unable to create GL context" (GitHub issue 30).
  On the netbook it races. The GeForce 210 has not run it; engines
  without a stencil now refuse a stencil Z surface when it is created
  ([plan](docs/plans/stencil-buffers.md),
  [Gen3](docs/decisions/2026-11-29-gen3-stencil-on-the-netbook.md),
  [9500 GT](docs/decisions/2026-12-01-g96-stencil-tux-racer.md),
  [refusal](docs/decisions/2026-11-30-hd4000-m-p2bqpt-first-run.md)).
- **All packages, OpenGL: colour clears on the engine.** A clear that
  writes all three colour channels now goes through the card's fill, as
  Direct3D's clears already did, instead of a CPU loop that read every
  pixel back. Tux Racer's menu went from 2.6 to about 300 frames a
  second on the 9500 GT, and from about 5 to 9.5 on the netbook (other
  changes came in between there). Measured on those two only
  ([record](docs/decisions/2026-12-01-g96-stencil-tux-racer.md)).
- **All packages: source colour-keyed blits, and the colour-key
  capabilities that need them.** DirectDraw's `DDBLT_KEYSRC` copies are
  done with the key on the CPU, and the driver now says it can, so
  games that load textures by keyed copies get them. Croc drew every
  surface untextured before
  ([record](docs/decisions/2026-11-29-source-colour-keyed-blits.md),
  [issue](docs/issues/2026-11-29-colour-keyed-managed-textures-never-upload.md)).
  The first build claimed the wrong capability bit, which lost the key
  of keyed textures on the X1300; fixed before this release
  ([issue](docs/issues/2026-11-30-x1300-colour-key-lost-after-srcblt-caps.md)).
  The colour-key test T20 passes on the X1300 and the Carrizo (16 and 32
  bpp)
  ([Carrizo](docs/decisions/2026-12-01-carrizo-colour-key-on-main.md)).
- **`ati` package, Radeon 9200 SE/9250 (RV280): colour-keyed Direct3D
  draws, DECALALPHA and ADD.** Keyed draws were refused; they now key by
  the alpha test, on the texel's own alpha when nothing else uses it. The
  DECALALPHA and ADD texture blends are drawn. Croc's title logo and
  textures draw whole on vico's card under Windows 95; the orange crate
  and a screen after the intro video are still reported wrong
  ([issue](docs/issues/2026-11-30-rv280-colour-keyed-draws-refused.md)).
- **`nvidia` package, GeForce 9500 GT: Age of Mythology's sea.** It was
  flat grey: one pass blends two textures by the blend factor's alpha,
  which the texture units have no operation for, and a shader stage's
  magnification filter was refused. Both are drawn now, and the sea is
  blue with waves. The menu's frame rate (about 4 fps, one engine drain
  per batch) is not changed
  ([issue](docs/issues/2026-11-29-g96-age-of-mythology-4-fps.md)).
- **`ati` package, Radeon X1300 and X1200 (RS690): hardware gamma.**
  The gamma ramp was written only on the older Radeons, so Quake 3 on the
  X1300 was dark and its brightness setting did nothing. The driver now
  writes the newer chips' colour lookup table (Linux radeon's
  sequence), and Quake 3 reports hardware gamma. Measured on the X1300;
  the RS690 has not run it. A program killed while its ramp is set
  leaves it on the desktop until a restart
  ([issue](docs/issues/2026-11-30-x1300-quake3-dark-no-hardware-gamma.md)).
- **`nvidia` package, RIVA 128/128ZX: the frame buffer write-combined,
  and a screen shadow at 16 bpp.** A windowed present took about 80 ms;
  write-combining takes it to 55 ms. GDI scrolls went from 81 to 141 ms
  to 14 to 16 ms with the screen shadow
  ([record](docs/decisions/2026-11-30-riva128-write-combining.md)).
- **First runs recorded** on the G31/G33 (GMA 3100), a second HD 4000,
  the G41, the HD 7570 (Turks), the Voodoo5 5500 (every probe passes but
  Glide's, which fails on 3dfx's own driver too) and the Carrizo, W4100,
  W7000 and W9000 of GitHub issue 15
  ([G31](docs/decisions/2026-11-30-audit-m-ac698p-voodoo5-m-xe3n3x-g31.md),
  [Voodoo5](docs/decisions/2026-12-01-voodoo5-first-velocity9x-probes.md),
  [Carrizo](docs/decisions/2026-11-30-issue15-gdi-on-the-carrizo-under-ati.md)).

## 1.1.0 - 2026-11-28

- **`nvidia` package, GeForce 9500 GT: core and shader at the card's
  rated clocks.** The video BIOS leaves the G96 at core 400 and shader
  800 MHz; its own performance table says 550 and 1400, and the NVIDIA
  driver raises them when it loads. The driver now does the same once a
  boot, before the 2D/3D engine starts, with nouveau's sequence. Memory
  was already at its 500 MHz and the voltage at the top level's 1.00 V.
  Only a 9500 GT found exactly as measured is changed; any other card or
  clock state is left alone. Measured on M-Z2T02D (GitHub issue 30)
  ([plan](docs/plans/nvidia-g96-reclock.md),
  [record](docs/decisions/2026-11-28-g96-clocks-measured.md)). The
  clocks before and after are written to `C:\V9XDIAG\V9XN5CLK.INI`, and
  a V9XTRACE report carries them as `[EngineClock]`.
- **`nvidia` package, GeForce 210 and 9500 GT: video memory
  write-combined when the BIOS leaves no MTRR free.** On the 9500 GT's
  machine nothing the CPU wrote to the card was write-combined, the
  engine's command buffers included. The driver now uses the CPU's page
  attributes instead, as the `vbe` package does. There, 3DMark 2001 SE
  under a profiler went from 1106 to 2077 and the Quake 3 demo from about
  45 to 62.9 fps
  ([record](docs/decisions/2026-11-28-g96-pushbuffer-write-combined.md)).
- **All packages: a 32-bit texture the 3D engine cannot sample is
  refused instead of drawn black.** The Rage 128 Pro, SiS 6326,
  Voodoo4, Rage XL, RIVA 128 and ViRGE accepted A8R8G8B8 or X8R8G8B8
  textures they never listed and drew them black (or white). Creating
  one now fails with `DDERR_INVALIDPIXELFORMAT`, as for any format the
  driver does not list. Measured on the ViRGE; not yet run on the
  others ([record](docs/decisions/2026-11-28-unpublished-32bit-textures-refused.md)).

- **`intel-gma` package, Gen3: GDI screen-to-screen copies on the
  blitter** (GitHub PR 32, by arturaslt). A window dragged or scrolled is
  a `SRCCOPY` the DIB Engine did by reading uncached video memory; the
  blitter now does it, waiting for each copy before BitBlt returns. An
  overlapping copy goes in bands, a long scroll as several streams. On
  the GMA 950 netbook the copies match the DIB Engine's own drawing
  pixel for pixel (V9XGDI `/accel`); the PR measured them 13 to 47 times
  faster there. Fills and text stay on the CPU. `GdiAccel=0` in
  SYSTEM.INI turns the copies off
  ([plan](docs/plans/gen3-gdi-blitter.md),
  [record](docs/decisions/2026-11-28-pr32-gen3-gdi-cursor-on-main.md)).
- **`intel-gma` package, Gen3: the hardware cursor** (PR 32). A
  monochrome pointer is shown by the display engine's 64x64 cursor
  instead of being drawn into the screen; the I-beam and colour cursors
  stay in software. On on the netbook (`HwCursor=on`); seen right by the
  PR's author, not by us. `HwCursor=0` in SYSTEM.INI turns it off
  ([plan](docs/plans/gen3-hardware-cursor.md)). Both run on the GMA 950
  only; the GMA 900, 3150 and 3100 take the same code unmeasured.
- **OpenGL display lists and texture coordinate generation**, in the
  driver's shared OpenGL code: `glNewList`, `glCallList(s)`, the list
  names and queries, and `glTexGen` in its three modes. Before, they did
  nothing, so Tux Racer drew its terrain untextured and lost its speed
  dial (report V9X-VK1M80), and Minecraft drew no world (V9X-JVGQM2).
  Tux Racer now draws both on an HD 4600, and a probe of lists and
  texgen passes on a GeForce 9500 GT. Image commands inside a list
  (`glTexImage2D` and the like) still run when called, not when the list
  runs. Minecraft has not been run
  ([record](docs/decisions/2026-11-28-opengl-display-lists-and-texgen.md)).
- **NVIDIA GeForce 9500 GT (G96, `10DE:0640`), `nvidia` package:**
  DirectDraw and GDI fills and copies on the 2D engine, the GeForce
  210's channel brought up on a G9x chip. Run on one owner's card
  through remote help (GitHub issue 30): DirectDraw's pixel checks and
  the GDI and mode-switch tests pass at 640x480x8. Page flips go
  through the GeForce 210's VGA start-address path, which this card's
  video BIOS uses instruction for instruction; they wait for the
  retrace on the card, but the picture has not been seen. Direct3D on
  the chip's own 3D class (NV84_3D), with the Z buffer kept at 24 bits
  because that class has no 16-bit Z: the Direct3D probe passes at 16
  and 32 bpp, pixel shader 1.1 included, except its 16-bit precision
  check. Its DXT colours differ from the GeForce 210's by up to 4
  levels: the card decodes DXT1 by NVIDIA's own rule, which it matches
  pixel for pixel. 3DMark 2001 SE runs every test to its score, with
  its frames presented by engine flips. OpenGL runs on the GeForce
  210's path with no change: V9XGLP passes and the Quake 3 demo draws
  correctly on the card (44.1 fps windowed); no Direct3D game run yet
  ([record](docs/decisions/2026-11-28-g96-2d-engine-first-run.md),
  [flips](docs/decisions/2026-11-28-g96-flips-from-the-vbios.md),
  [Direct3D](docs/decisions/2026-11-28-g96-direct3d.md),
  [DXT](docs/decisions/2026-11-28-g96-dxt-decode.md),
  [3DMark 2001 SE](docs/decisions/2026-11-28-g96-3dmark2001se.md),
  [OpenGL](docs/decisions/2026-11-28-g96-opengl.md)).
- **V9XD32: a DXT mismatch is judged again by NVIDIA's DXT1 colour
  decode** (as rgbcx models it), and passes as `pass-nv-decode` when the
  whole image matches it; the first judging is unchanged
  ([record](docs/decisions/2026-11-28-g96-dxt-decode.md)).

- **Ironlake (HD Graphics, `8086:0042` and `0046`): DirectDraw and
  Direct3D get the BIOS's 128 MiB, not 16.** The driver mapped 16 MiB
  of the aperture, so the heap stopped there; at 1366x768x32 the
  screen buffers and depth buffer left almost no room for textures,
  which made the issue 28 laptop slow at that size. The heap now runs up
  to the engine's reserve near the top of the 128 MiB. Not yet run on an
  Ironlake
  ([record](docs/decisions/2026-11-28-ironlake-heap-and-settings-blits.md)).
- **Settings page: DirectDraw on the GMA 950 to Ironlake reads "Engine
  fill and copy".** It said "CPU fill and copy" on every one of them:
  their engine blits without the capability bits the page read. The
  page now counts the engine's ring as the HAL does
  ([record](docs/decisions/2026-11-28-ironlake-heap-and-settings-blits.md)).
- **Intel GMA X4500 on the G41 (`8086:2E32`), `intel-gma` package:**
  claimed on the G45's path from one owner's DOS survey (GitHub
  issue 34), whose BARs and BIOS match the G45's. Before, the package
  did not bind it. Not run on one
  ([record](docs/decisions/2026-11-28-g41-gma-x4500-from-a-survey.md)).
- **AMD Radeon HD 7570 (Turks, `1002:675D`), `ati` package:** claimed
  on the Evergreen path from one owner's DOS survey of a Dell OEM card
  (GitHub issue 36). It takes the HD 5570's path: DirectDraw on the DMA
  engine, page flips, and Direct3D and OpenGL on the 3D engine, with
  Turks's PFP microcode (its ME is the HD 7470's, byte for byte) and
  Linux's configuration for the chip. Before, the package did not bind
  it. Not run on one
  ([record](docs/decisions/2026-11-28-turks-hd7570-from-a-survey.md)).
- **FirePro W4100 (Cape Verde, `1002:682C`), W7000 (Pitcairn,
  `1002:6808`) and W9000 (Tahiti, `1002:6780`), `ati` package:**
  claimed on the Oland XT's path from one owner's DOS surveys (GitHub
  issue 15), each with its own AMD microcode and the engine setup
  Linux gives it. Pitcairn and Tahiti have two shader engines where
  the Oland has one; the setup for that is Linux's and has not run.
  Before, the package did not bind them. Not run on any of the three
  ([record](docs/decisions/2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md)).

## 1.0.0 - 2026-11-27

1.0 supports Windows 98 SE only. Each card in the README carries a 1.0
tier (Supported, Experimental or Recognised) and the date it was last
run; a nine-card round in one Pentium III machine and the remote-help
fleet ran this build's code between 21 and 27 November. What was left
for a later release is listed in the
[1.0 plan](docs/plans/release-1.0.0.md#not-in-10).

- **GMA 900: the texture pool, as on the GMA 950.** With 8 MiB of video
  memory and no pool, 3DMark 2000 stopped at its first test for lack of
  video memory. The 915GM now gets the 945's 32 MiB of textures in system
  memory. Its page table was also being read as the GM965's, because
  this BIOS places it where the GM965's sits; it is now told apart by
  the chip's own register. On a Lenovo 3000 C100 through remote help:
  the pool maps, every release probe passes, 3DMark 2000 completes
  ([record](docs/decisions/2026-11-26-gma900-m8z30st-release-probes.md)).
- **GeForce 210: mipmaps, cube maps, signed and DXT textures.** Every
  texture had been read at its top level only, and cube maps and the
  signed formats were advertised but drawn wrong. Textures with mipmaps,
  cubes and DXT now go through a 32 MiB pool in the card's tiled layout.
  On the GeForce 210 V9XD32 passes whole for the first time, and
  3DMark 2001 SE runs on DXTC with nothing refused. 3DMark 2001 SE's Car
  Chase draws a patch of ground near-white; the cause is open
  ([plan](docs/plans/nvidia-gt218-ps11.md)).
- **GCN Radeons and the GeForce 210: specular before fog is clamped.**
  Texture times diffuse plus specular was fogged without being clamped
  to 1 first, so fogged highlights came out too bright. V9XD32 now passes
  whole on the Oland XT; Carrizo and Mullins take the same code and were
  not run
  ([issue](docs/issues/2026-11-17-t19-ffspecfog-mismatch-oland-gt218.md)).
- **Radeons and `vbe` with the desktop copy: no square around the mouse
  over a full-screen game.** The copy of the desktop put back stale
  desktop under the cursor while a DirectDraw program owned the screen.
  Fixed at 640x480, measured on the Oland R7 250 with a new probe
  (V9XCURSQ); on an HD 5450 at 320x240 the square remains, a known issue
  ([issue](docs/issues/2026-11-13-evergreen-cursor-square-over-fullscreen-game.md)).
- **Every package: RECOVER.TXT puts back every file an update replaced.**
  Its rollback copied only `V9X*.*` from the backup, leaving the Glide
  and 3DCIF DLLs at the new version. Not run by hand in Safe Mode.
- **S3 and ATI Mach64: the screen comes back after Stand By, and the
  monitor can sleep again.** Before, the screen stayed off after a
  resume. The S3 driver now tells Windows it supports the monitor's
  low-power states, so Windows asks it to turn the monitor back on. On a
  Mach64 the driver also turns the monitor back on whenever the display
  mode is set, which Windows does after every resume. Measured on 86Box
  only, on a ViRGE/DX and a Mach64 VT2: Stand By and resume, and a
  monitor off/on cycle, bring the desktop back. No physical card was run,
  and Radeons are unchanged
  ([issue](docs/issues/2026-11-24-s3-ati-screen-off-after-standby-86box.md)).
- **Every package: INSTALL.TXT is written for users.** It was the
  bring-up text ("not a release driver", cold-copy the VM disk, capture
  COM1). It now covers what to have ready, the Have Disk steps, the
  Velocity9x tabs and how to send a report; the serial checkpoints and
  test programs moved to a section for testers. FIRSTBOOT.TXT is
  unchanged.
- **Radeon HD 7470 (and by the same code the HD 5450, HD 5570 and
  HD 5770): the first Direct3D program no longer hangs the machine.**
  0.56.1 began flushing the Evergreen engine's caches once per group of
  batches, measured on the HD 7660D only. On an HD 7470 the released
  0.56.1 hangs in the Direct3D probe where 0.56.0 runs. These cards now
  flush after every batch again, as in 0.56.0; the HD 7660D keeps its
  groups. With the fix the Direct3D probe passes at 32 and 16 bpp on the
  HD 7470, with every other release probe. The HD 5450, HD 5570 and
  HD 5770 have not been run on it; why a group hangs the card is not
  known
  ([issue](docs/issues/2026-11-22-caicos-hd7470-hangs-in-direct3d-from-0.56.1.md)).
- **Every package: a Lock of the back buffer waits for a pending flip.**
  A program that locked the back buffer straight after a vsync `Flip`
  wrote into the page still on screen; draws and copies already waited.
  Measured on the HD 4600 with dispbench's FlipSafety check: 93 of 93
  locks early before, 0 of 119 after, at 16 and 32 bpp; on the Oland
  6610, 114 of 114 and 117 of 117 early on 0.59.0, 0 of 119 after
  ([issue](docs/issues/2026-11-21-haswell-lock-does-not-wait-for-pending-flip.md)).
- **`ati` package: gamma ramps only on the Mach64-class cards.** The
  driver accepted a gamma ramp on every ATI card with an engine and
  wrote it into the Mach64 DAC's registers, which on the Rage 128,
  Radeons, Evergreen and GCN are something else: brightness sliders did
  nothing there, and 768 bytes went to an unknown register. Now only the
  Rage II and Rage Pro classes (Rage IIC, Rage XL, Mobility-M and their
  aliases) claim gamma; elsewhere `SetDeviceGammaRamp` fails, as on the
  `vbe` package. On the Oland 6610: accepted and written before, refused
  after ([issue](docs/issues/2026-11-09-ati-gamma-hook-writes-mach64-dac-on-evergreen.md)).
- **Every package: two Direct3D programs at once no longer crash
  DirectDraw's helper.** A program's pending triangles were drawn by
  whichever process next touched DirectDraw, under state naming the
  first program's textures; on the Oland, UT2004 with a second program
  beside it made `DDHELP.EXE` fault in `V9XHAL.DLL` and left the screen
  unreadable. Only the process that queued them draws them now; anywhere
  else they are dropped. The same case passes on the Oland and the
  HD 4600
  ([issue](docs/issues/2026-11-23-ddhelp-destroysurface-runs-another-process-draw.md)).
- **Every package: the Velocity9x tabs appear in Display Properties
  after a Have Disk install.** The tabs' registration carried a check
  value worked out from neighbouring entries, which right after a
  driver install can be wrong; Display Properties then moved the tabs
  under Settings, Advanced. The value is now computed the way Windows'
  own Display control panel computes it, the registration is repaired
  at every logon, and a copy Windows moved is removed. Measured on fresh
  86Box ViRGE/DX, Mach64 VT2 and Millennium guests
  ([record](docs/decisions/2026-11-24-1.0-b10-have-disk-ati-matrox.md)).
- **Every package: the README's Tested column says what was checked.**
  It read "HOST-AUDITED; GUEST ACTIVATION NOT YET TESTED" for every
  package; now each names the cards its last release check ran on and
  the record
  ([issue](docs/issues/2026-08-30-package-status-string-is-hardcoded.md)).
- **Radeon HD 2000 and later, GeForce 210, Rage 128, Matrox and
  Radeon 9250: offscreen render targets give their video memory back.**
  Each OpenGL back buffer or Direct3D render target these engines placed
  was never freed; on the Oland 20 of them lost 24.6 MB until restart.
  Now 0 on the Oland and the HD 7660D; the other engines take the same
  code and were not run
  ([issue](docs/issues/2026-11-15-placed-render-targets-never-freed.md)).
- **Every package: the diagnostic logs are bounded.** `V9XGL.LOG`,
  `V9XGLIDE.LOG`, `V9XGLD3.LOG`, `V9XCIF.LOG`, `V9XD7.LOG` and
  `V9XPS.LOG` are renamed to `.OLD` at 2 MiB instead of growing without
  limit (64 MB seen on the X1300). The first rename keeps the old log
  whole, once.

## 0.60.0 - 2026-11-21

- **`ati` package: the ATI Radeon X1300 (RV515, `1002:7146`)**, on the
  Radeon X1200's engine with the R500's own shader and rasterizer state:
  DirectDraw fills, copies and page flips on the chip, and hardware
  Direct3D at 16 and 32 bpp with 16-bit Z, one texture stage, specular,
  fog, colour keys and mipmaps. V9XD32 passes with no failures at both
  depths; 3DMark 2000 completes, and its owner saw no glitches in it.
  The owner also reports Forsaken, GTA2, Half-Life and Quake 3 running,
  the last a little dark. One card through remote help; modes from the
  VBE
  ([registers](docs/decisions/2026-11-21-rv515-register-probe.md),
  [2D](docs/decisions/2026-11-21-rv515-directdraw-engine.md),
  [flips](docs/decisions/2026-11-21-rv515-flips.md),
  [Direct3D](docs/decisions/2026-11-21-rv515-d3d-hal.md),
  [colour key and mipmaps](docs/decisions/2026-11-21-rv515-colour-key-mipmaps.md)).
  **Known issues on the X1300:** System Shock 2 draws something wrong at
  the top of the screen that its owner says affects the draw distance
  (not yet traced); Quake 3 is darker than on period cards and its
  brightness setting does little; V9XDDP's bilinear mip checks read black,
  as on the X1200; no Direct3D 8, two-texture or 3DCIF run.
- **X1300 and X1200: flip buffers on 4 KiB.** The X1300's display
  controller drops the low 12 bits of a flip address, so at 800x600 every
  other frame was shown from the wrong place and the owner saw Forsaken
  and GTA2 jitter. The driver now places a flip chain's back buffers on
  4 KiB, and the owner reports both games fixed. The X1200 takes the same
  placement, not measured on one
  ([record](docs/decisions/2026-11-21-rv515-flip-address-alignment.md)).
- **X1300 and X1200: colour keys on textures with alpha.** Keyed
  ARGB1555, ARGB4444 and ARGB8888 textures were refused, which left
  Incoming's menu text and effects undrawn. Matching texels are now
  rewritten into the key so the chip's key discards them; Incoming's
  refused draws fell from 245,485 to 0 and its menu reads on the X1300
  ([record](docs/decisions/2026-11-21-rv515-incoming-colour-key-alpha-formats.md)).
  XRGB8888 textures are offered on both too.
- **Glide 3, every package: 3dfx's 60/30/15 Hz demo runs.** The wrapper
  answered no state-size query, so the demo quit at start; it now saves
  and restores state and vertex layout, takes partial mip downloads and
  frame-buffer reads, and converts ALPHA_8 textures, which held the
  demo's menu. Its owner reports it working on the X1300
  ([record](docs/decisions/2026-11-21-demo6030-glide3.md)). Known issue:
  the Glide 3 log, `C:\V9XDIAG\V9XGLD3.LOG`, keeps growing while a game
  runs (64 MB after one evening's runs on the X1300); delete it if it
  gets large.
- **Display Properties:** hardware Direct3D is offered on the settings
  page for the cards that are granted it at run time (Cedar, Carrizo,
  Mullins, both Olands), which the page called "not advertised"; the
  Advanced tab gains controls for 2D acceleration, software Direct3D's
  system-memory textures, write combining and per-program interface
  exceptions, all keys the driver already read; two faults in it seen on
  a ViRGE guest are fixed.
- **`ati` package: the Oland 6611 (Radeon HD 8570 / R7 240, `1002:6611`)
  claimed** on the Oland XT's path. A read-only survey of a tester's Dell
  card found the same six compute units, two render backends, memory row
  size and BAR layout the Oland XT path assumes. On that card the
  DirectDraw and Direct3D probes give the Oland XT's results; no game has
  run on it yet
  ([record](docs/decisions/2026-11-20-oland-6611-survey.md)).
- **Five ids claimed from the Linux driver tables, without a survey of
  the card:** Matrox Millennium II AGP (`102B:051F`) and Mystique AGP
  (`102B:051E`), Radeon 9200 (`1002:5961`, `1002:5962`) and the HD
  Graphics 3000's second desktop id (`8086:0122`). Each takes its PCI or
  first id's path unchanged. Nothing has run on any of them
  ([record](docs/decisions/2026-11-20-bus-siblings-claimed-unrun.md)).

## 0.59.0 - 2026-11-20

- **`intel-gma` package: Intel HD Graphics 2500 (Ivy Bridge GT1,
  `8086:0152`) claimed**, on the HD 4000's path, from one DOS survey of an
  ASRock board (GitHub issue 29). GT1 has a third of the HD 4000's
  execution units, so its Direct3D asks for at most 36 vertex and 48
  pixel shader threads where the HD 4000 path asked for 70 and 64.
  Nothing has run on one
  ([record](docs/decisions/2026-11-20-ivybridge-gt1-hd2500.md)).
- **`intel-gma` package, GMA 900 to Ironlake: write-combining where the
  BIOS leaves no MTRR free**, through the page attribute table as on the
  HD 4600. Found on an Ironlake laptop (GitHub issue 28) whose BIOS uses
  all eight MTRRs, so the screen and the 3D engine's memory were written
  uncached; on the desktop Ironlake write-combining took 3DMark 2000 from
  1246 to 2909. Machines whose MTRR is free are unchanged. Not yet run on
  a machine that needs it
  ([record](docs/decisions/2026-11-20-intel-gen3-5-pat-write-combining.md)).
- **`ati` package, GCN Radeons: a 24-bit depth buffer.** Direct3D 8 games
  that want 24-bit depth at 32-bit colour found none and stopped: the
  Unreal Tournament 2004 demo quit at its device setup on the Oland XT. It
  now runs at 32 bpp (DM-Rankin botmatch 28.36 fps). Measured on the
  Oland only ([record](docs/decisions/2026-11-20-gcn-z24-depth.md)).

## 0.58.0 - 2026-11-20

- **`intel-gma` package: Intel HD Graphics 3000 (Sandy Bridge desktop,
  `8086:0112`).** DirectDraw fills, copies and page flips run on the chip
  at 8, 16 and 32 bpp, on the HD 4000's path with Sandy Bridge's own GT
  wake-up, and the driver asks for the chip's top clock (1100 MHz on the
  i3-2105, where it idled at 850). Hardware Direct3D built for the chip's
  own 3D pipeline, with two texture stages, and for DirectX 8 programs
  pixel shader 1.1, DXT textures and cube maps; OpenGL and Glide through
  the same engine. The driver's probes pass; 3DMark 2000, 3DMark 2001 SE
  and the Quake 3 demo run on it. Measured on one i3-2105
  ([record](docs/decisions/2026-11-19-sandybridge-bcs-blits-and-flips.md),
  [clock](docs/decisions/2026-11-19-sandybridge-render-clock-rp0.md),
  [Direct3D](docs/decisions/2026-11-20-sandybridge-gen6-direct3d-v9xd32.md),
  [pixel shaders](docs/decisions/2026-11-20-sandybridge-ddi8-ps11.md)).
- **Vsync off on Radeon GCN cards no longer shows half-drawn frames**
  (`ati` package: Oland, Carrizo, Mullins; Evergreen cards take the same
  change). With vsync off a flip was called done before the screen took
  it, so games drew into the frame still being shown: on an R7 250 3DMark
  2001 SE showed missing sky, cars and HUD. A flip without vsync now
  takes effect at the next line and tears as it should. Measured on the
  R7 250 only
  ([record](docs/decisions/2026-11-20-gcn-vsync-off-hretrace-flips.md)).

## 0.57.0 - 2026-11-19

- **Direct3D 8 programs get their mipmaps back** (`intel-gma`, `ati`,
  `nvidia` packages, wherever DirectX 8's interface is offered). The driver
  read DirectX 8's mip filter with DirectX 7's numbering, so a point mip
  filter switched mipmapping off and a linear one gave nearest-level only;
  3DMark 2001 SE's distant road and grass speckled on the HD 4600. Not yet
  run on hardware
  ([issue](docs/issues/2026-11-19-ddi8-mip-filter-read-as-dx7.md)).

- **`intel-gma` package, HD 4600: textures in system memory.** The driver
  maps 32 MiB of locked RAM into the GTT at boot and offers it to Direct3D
  for textures, as on the GMA 950 and GMA X3100. On the i5-4570, 3DMark
  2001 SE's Car Chase went from 185 mip trees refused for room in two
  minutes to none, and no longer drops to 1 fps. For now on that one
  machine only (its PCI subsystem id); every other Haswell keeps stolen
  memory alone
  ([record](docs/decisions/2026-11-19-haswell-texture-pool-phase3.md)).

- **Vsync off ("Always off") no longer shows half-drawn frames.** An
  unsynced flip on Haswell, Ivy Bridge, Rage 128, Evergreen, RS690 and
  RV280 was called done before the screen took it, so the game drew into
  the frame on screen. It is now held until the chip reports it taken, as
  on Gen3 since 0.40.0. Measured on the HD 4600 only.
- **`intel-gma` package, HD 4600 and HD 4000: vsync off runs above the
  refresh rate with ordinary tearing.** The plane scans a copy target, and
  each flipped frame is copied into it by the blitter, so a frame tears
  once. The target is a screen-sized block of video memory taken only while
  a game flips unsynced. On the HD 4600 3DMark 2001 SE ran at 33-156 fps
  with vsync off; Car Chase, short of texture memory on this machine with
  vsync on too, dips further. Not run on the HD 4000
  ([record](docs/decisions/2026-11-19-haswell-vsync-off-async-flips.md)).

## 0.56.2 - 2026-11-19

- **`intel-gma` package: Ironlake mobile HD Graphics (`8086:0046`)
  claimed**, as an alias of the desktop Ironlake (`8086:0042`): the same
  Gen5 graphics, BARs and memory configuration, from one DOS survey of
  an Acer Aspire 4740 (GitHub issue 28). Nothing has run on one. Its
  BIOS lists 640x480, 800x600 and 1024x768 only, so the panel's
  1366x768 is not offered
  ([record](docs/decisions/2026-11-19-ironlake-mobile-0046-from-a-survey.md)).

## 0.56.1 - 2026-11-19

- **`intel-gma` package, Ivy Bridge HD 4000: the render clock raised to
  its top speed.** The driver asked for the GPU's highest clock (RP0)
  on Haswell only; Ivy Bridge stayed where the BIOS left it. It now asks
  on Ivy Bridge too, with that chip's register fields. On the desktop
  i5-3570K the HD 4000 runs 1150 MHz idle and under load, and 3DMark
  2001 SE at its saved settings went from 1743 to 2555, 3DMark 2000 from
  3121 to 4169. Not run on the mobile HD 4000
  ([record](docs/decisions/2026-11-19-ivybridge-render-clock-rp0.md)).
- **`ati` package, Evergreen class (Trinity, Cedar, Caicos): XRGB8888
  textures.** A texture in the 32 bpp desktop's own format was created
  and drawn without an error but came out black. It is now offered and
  sampled as opaque, as on the R600 class. On the HD 7660D, V9XD32's
  T22X goes from black to exact and V9XD32 passes at 32 and 16 bpp. Not
  run on Cedar or Caicos
  ([record](docs/decisions/2026-11-19-evergreen-xrgb8888-textures.md)).
- **`ati` package, Evergreen class: longer Direct3D batches, and the GPU's
  caches flushed per group of batches instead of after every one.** As
  on GCN since 0.55.0. On the HD 7660D, 3DMark 2000 went from 3821 to
  4130 and 3DMark 2001 SE from 1906 to 2462. Not run on Cedar or Caicos
  ([record](docs/decisions/2026-11-19-evergreen-batch-flush-groups.md)).
- **`ati` package, Trinity (HD 7660D): the engine clock its VBIOS allows
  at the boot voltage.** The BIOS boots the APU's graphics at 200 MHz and
  nothing raised it. The driver now runs the VBIOS's own SetEngineClock
  to the highest clock its PowerPlay table lists at the boot voltage:
  304 MHz on the measured A10-5700. 3DMark 2000 went from 4130 to 4228
  and 3DMark 2001 SE from 2462 to 2628. The outcome is in
  `C:\V9XDIAG\V9XCLK.TXT`. The table's 608 and 760 MHz need a higher
  voltage and are not set
  ([record](docs/decisions/2026-11-19-trinity-engine-clock-200mhz.md)).

## 0.56.0 - 2026-11-18

- **`intel-gma` package, HD 4600 (and Ivy Bridge, not run): Direct3D
  batches a slot long, and indexed calls drawn whole.** The shared core
  cut every batch at 64 triangles where a slot holds 293. Indexed lists
  too large for one slot went through the per-triangle copy; they now go
  as pieces of a slot each, two texture stages included. On the i5-4570,
  3DMark 2001 SE went from 3388 to 3888 with the game's vsync
  ([record](docs/decisions/2026-11-18-haswell-batch-size-and-indexed-pieces.md)).
- **`ati` package, Oland: the clocks the card's VBIOS allows at its boot
  voltage.** The BIOS left the R7 250 at 300 MHz engine and 300 MHz DDR3,
  with no power management running. The driver now runs the VBIOS's own
  SetEngineClock and SetMemoryClock before the engines start, to the
  highest level its PowerPlay table lists at the boot voltage: 400 MHz and
  1000 MHz on the measured card. 3DMark 2001 SE went from 4234 to 4797.
  The outcome is in `C:\V9XDIAG\V9XCLK.TXT`
  ([record](docs/decisions/2026-11-18-oland-clocks-left-by-the-bios.md)).
- **All packages, adapters whose VBE BIOS says they are not VGA
  compatible (the Matrox Millennium P650): 256-colour palettes through
  VBE, and the BIOS's line length left alone.** The P650's BIOS keeps the
  palette in its own registers in VESA modes, so palettes written to the
  VGA ports never reached the screen. At 640x480 in 256 colours the
  driver's line-length correction also scrambled the picture. The palette
  now goes through VBE function 4F09h, and the line length is not reset.
  No other card on record reports itself this way. It runs on the P650
  (palette loaded through the BIOS, line length kept), and its owner
  reports 640x480 to 1280x1024 at 8, 16 and 32 bpp look right. A
  VGA-compatible card's path is
  unchanged: on 86Box's Mach64 VT2, 640x480x8 kept the ports and drew
  correctly
  ([record](docs/decisions/2026-11-18-p650-vbe-palette-and-stride.md)).
- **`intel-gma` package, HD 4600: the picture's size set to the mode's
  under the panel fitter.** Once, on the i5-4570's VGA port into a 1080p
  capture after a boot with no display, the BIOS left 1920x1080 timing
  with the fitter on and the source size at 1920x1080 under a 1024-pixel
  surface, so games were drawn twice across. The driver now writes the
  mode's size when the fitter is on and the size differs, as Linux's
  i915 does. The state did not come back in three tries, so the write has
  not yet run on hardware; `PipeSource=` in `V9XHW.INI` says what it did
  ([issue](docs/issues/2026-11-18-haswell-vga-1080p-pipe-source-left-at-native.md)).

## 0.55.0 - 2026-11-18

- **`ati` package, GCN (Oland, Carrizo, Mullins): Flip no longer waits
  for the GPU.** A flip is queued behind the frame's last command-processor
  and SDMA fences and written once both have passed, so the CPU builds
  the next frame while the GPU finishes this one, one frame ahead at
  most. The vertex arena is reused a quarter at a time, behind a fence,
  instead of draining the GPU every 2 MiB. On the Oland, 3DMark 2000 with
  vsync off went from 8157 to 8579; with the game's vsync it stays at
  the refresh (3959, 3985). Carrizo and Mullins pass the release checks;
  their speed was not measured
  ([record](docs/decisions/2026-11-17-oland-queued-flips.md)).
- **`ati` package, GCN and Evergreen: the command processor's window is
  write-combined, and Direct3D batches are larger and cheaper.** The
  window holding the ring, the vertex arena and the shader copies lay
  outside the write-combined range, so every vertex the CPU copied was
  an uncached write. GCN batches now carry up to 512 triangles instead
  of 64. They share one fence and cache flush per group, and the
  shader-cache sync runs only when arena memory is reused. On the Oland,
  3DMark 2001 SE went from 2601-2616 to 3670 with the game's vsync.
  Carrizo and Mullins pass the release checks, their speed not
  measured; the Evergreen cards have not run it
  ([record](docs/decisions/2026-11-18-gcn-batch-cost.md)).
- **`ati` package, Oland: indexed Direct3D lists are drawn whole.** Each
  call's vertices are converted and copied once, only the ones its
  indices name, and drawn with an index buffer, where the shared core
  converted and copied every corner of every triangle. 3DMark 2001 SE
  went from 3670 to 3989
  ([record](docs/decisions/2026-11-18-gcn-batch-cost.md)).
- **`ati` package, GCN: clears are drawn on the command processor, and
  its ring is 256 KiB.** A 3D device's colour fills and every Z16 fill
  are queued behind the frame's draws, where each used to make the CPU
  wait for the GPU to drain before the DMA engine took it. The 16 KiB
  ring held about fifteen batches; the CPU then waited for room in it.
  On the Oland, 3DMark 2001 SE went from 3989 to 4234. Carrizo and
  Mullins pass the release checks, their speed not measured
  ([record](docs/decisions/2026-11-18-gcn-batch-cost.md)).
- **Every package: two diagnostic register reads are sampled one draw
  in 16**, the retrace duty cycle and (GCN) the ring's write pointer.
  On the Oland they were 2 % of 3DMark 2000's CPU time.

## 0.54.0 - 2026-11-17

- **`ati` package: AMD Oland XT (1002:6610, GCN 1), new.** Measured on
  one card, in W9QI0DAD.
  - DirectDraw fills, copies and flips run on SI's DMA engine.
  - Direct3D runs through the graphics command processor, with DDI 8 and
    pixel shader 1.1: GCN code translated from the shader tokens. Also
    two texture stages, cube maps, the signed formats Q8W8V8U8 and V8U8,
    and DXT1-3 (sampled in 1D-thin tiles, which the measurements found;
    the linear layout does not sample by the documented rule).
  - OpenGL and Glide draw on the chip.
  - The VESA BIOS reports 16 MiB on a 2 GiB card, so the driver maps
    128 MiB of it, as the Evergreen rows do.
  - 3DMark 2001 SE completes with compressed textures, and Nature draws
    its lake ([record](docs/decisions/2026-11-17-oland-nature.md)). V9XD32
    T19 fails only on FfSpecFog, by 3 pixels at 16 bpp and 17 at 32 bpp.
    The GeForce 210 fails the same row, and neither is traced.
- **`ati` package, GCN: the ring's read pointer is read from memory.**
  On the Oland, the CP_RB0_RPTR register read past the write pointer.
  The driver then thought the ring was full and polled until 3DMark
  2001 SE's 3D engine stalled. The driver now reads the copy the
  command processor writes back to memory, as Linux does
  ([issue](docs/issues/2026-11-17-oland-3dmark2001se-cp-stall-hang.md)).
  Three runs since, with no stall. Carrizo and Mullins share this code
  and have not run it yet.
- **`ati` package, GCN: DX5 MODULATE keeps the texture's alpha.** On a
  texture with alpha, MODULATE multiplied in the vertex's alpha too. In
  3DMark 2001 SE's Nature that made the alpha test discard the tree
  leaves in most frames. Direct3D takes the texture's alpha alone, and
  now so does the driver, when an alpha test or a blend reads it
  ([record](docs/decisions/2026-11-17-oland-dx5-modulate-keeps-texel-alpha.md)).
  Measured on the Oland. Carrizo and Mullins share the code and have not
  run it.
- **`nvidia` package, GeForce 210: the same fix.** In Nature's later
  scenes the trees were bare; now they have their leaves, on one card
  ([record](docs/decisions/2026-11-17-gt218-dx5-modulate-keeps-texel-alpha.md)).
  3DMark 2000's helicopter tree popping is probably the same fault, but
  that test has not been re-run.
- **`ati` package, Evergreen, Trinity and the R600 class: the same
  fix.** Measured on a Radeon HD 2400 Pro: V9XD32's new MODULATE-alpha
  check fails before the fix and passes after, with every other check
  unchanged. Evergreen and Trinity are tested on the host only
  ([record](docs/decisions/2026-11-17-r6-eg-dx5-modulate-keeps-texel-alpha.md)).
- **V9XD32: a check for this fault** (`T20ModAlphaOk`), published apart
  from T20's verdict, since other back ends may still have the fault.

## 0.53.1 - 2026-11-16

- **`nvidia` package, GeForce 210: page flips.** Every Flip used to be
  declined, and DirectDraw's fallback left frames on screen while they
  were still being cleared and drawn: in 3DMark 2001 SE's Car Chase,
  246 of 295 recorded frames were black or half-drawn
  ([issue](docs/issues/2026-11-16-gt218-3dmark2001se-car-chase-cleared-frames-on-screen.md)).
  The card scans out through its VGA emulation in the modes the VESA
  BIOS sets, so a flip now writes the start address the way the card's
  own BIOS does (CR0C, CR0D, CR35 and CR34, unlocked through CR3F),
  measured on the card with the picture captured
  ([record](docs/decisions/2026-11-16-gt218-flips-through-vga-crtc.md)).
  On one card a 3DMark 2001 SE run flipped 9,336 times with none
  declined, and 16 of 16 sampled Car Chase frames were whole. Not
  measured: tearing, flips at 16 bpp, and whether the 3DMark 2000 tree
  popping ([issue](docs/issues/2026-11-16-gt218-3dmark2000-helicopter-trees-pop.md))
  had the same cause.

## 0.53.0 - 2026-11-16

- **Every package: one display per Windows session.** When a second
  device is bound to Velocity9x, Windows 98 loads a second copy of the
  driver for it. A second device is typically a card's second head,
  forced onto one of our rows by Have Disk. That copy now refuses to
  start, instead of setting a mode on the one card the desktop runs on.
  Before, opening the Settings tab of Display Properties could switch
  the screen to VGA text mode under the running desktop. A Radeon 9250
  on the `vbe` package did this, and an 86Box guest with a second card
  reproduces it. In 86Box the fix holds through the Settings tab and
  live mode switches. On the reporter's 9250 the screen stays good when
  the Settings tab is opened ([issue](docs/issues/2026-11-13-vbe-radeon-9200-sixteen-thumbnails.md)).
  The refused copy also no longer overwrites the boot record, which had
  made a healthy boot read as unconfirmed.
- **`ati` package: the ATI Radeon 9250 (RV280, `1002:5960`).** Modes
  through the VESA BIOS; DirectDraw fills and copies on the 2D engine,
  page flips at the vertical blank; Direct3D, OpenGL and Glide on the
  R200 3D engine, written by the CPU with the command processor off. On
  one card through remote help V9XD32 passes at 16 and 32 bpp, as do
  the OpenGL and Glide probes, and 3DMark 2000 completes (905, 871 on
  the merged build); the Quake 2 demo runs through OpenGL at 54.7 fps
  (640x480 windowed). One OpenGL probe's depth-tested quad is still
  wrong in a narrow band
  ([issue](docs/issues/2026-11-15-rv280-gl-geomscan-band.md)). The
  Radeon 9200SE (`1002:5964`) is listed as the same chip and has not
  been tried. The card's second head stays unclaimed
  ([Direct3D](docs/decisions/2026-11-15-rv280-d3d-hal.md),
  [OpenGL and Glide](docs/decisions/2026-11-15-rv280-render-interface.md),
  [applications](docs/decisions/2026-11-15-rv280-3dmark2000-quake2.md),
  [plan](docs/plans/ati-rv280-radeon-9250.md)).
- **`nvidia` package, GeForce 210: OpenGL draws.** In 0.52.0 every
  textured OpenGL draw was dropped, so Quake II and Quake 3 showed a
  black or frozen picture. The OpenGL driver now knows the engine and
  keeps textures in video memory; on the reporter's card the Quake 3
  demo runs with every draw on the engine. Quake 3 then drew garbage in
  the frame's top rows and streaked textures, because the depth buffer
  and its colour copy shared 64 KiB pages; each now has its own. On the
  test card the garbage went from 13 frames of 14 to none of 21. Not
  yet checked on the reporter's card at 1024x768x32, and Quake II's
  SwapBuffers message on exit is not traced
  ([describe](docs/decisions/2026-11-16-gt218-opengl-describe.md),
  [pages](docs/decisions/2026-11-16-gt218-tiled-64k-pages.md)).
- **`nvidia` package, GeForce 210: DirectX 8 pixel shaders.** Pixel
  shader 1.1 programs are translated to the chip's own code, two
  texture stages draw in one pass, X8R8G8B8 textures are sampled, and
  the driver now offers the DirectX 8 interface. On the test card
  V9XD32's shader programs pass apart from cube maps and three pixels of one
  fog case; 3DMark 2000
  completes (4739) and 3DMark 2001 SE completes (2855) with every test
  listed, but parts of its frames are not drawn: cube maps, `texm3x3`
  shaders and some texture formats are still refused
  ([shaders](docs/decisions/2026-11-15-gt218-draw-shader-ddi8.md),
  [two stages](docs/decisions/2026-11-15-gt218-guard-band-two-stages.md),
  [plan](docs/plans/nvidia-gt218-ps11.md)).
- **`nvidia` package, GeForce 210: GDI on the engine from logon.**
  Screen copies and scrolls ran on the CPU at about 1,970 cycles a
  pixel until a DirectDraw program first started the engine; a logon
  step now starts it, and they run at 5 to 6. Fills stay on the CPU
  when the frame buffer is write-combined, where the CPU wins below
  full-screen sizes. Measured at 16 bpp only; a fresh install that adds
  the logon step has not been run
  ([logon](docs/decisions/2026-11-15-gt218-gdi-engine-at-logon.md),
  [write-combining](docs/decisions/2026-11-15-gt218-write-combining.md)).

## 0.52.0 - 2026-11-15

- **`ati` package: the ATI Radeon HD 2400 Pro (RV610, `1002:94C3`).**
  The HD 2600 XT's driver, with the RV610's own command-processor
  microcode, one pipe, four hardware contexts and no vertex cache: Direct3D
  and OpenGL through its shader core, DirectDraw fills, copies and page
  flips on its DMA engine. On one Sapphire card through remote help every
  release probe passes and 3DMark 2000 completes (2989). Depth testing is
  wrong after the driver first starts the command processor on a boot,
  until the next restart, as on the HD 2600 XT
  ([issue](docs/issues/2026-11-13-rv630-depth-constant-z.md)). The RV620
  and the Radeon HD 3200/4200 IGPs, which Linux treats alike, are not
  claimed
  ([record](docs/decisions/2026-11-15-rv610-hd2400pro-bring-up.md)).
- **`nvidia` package: the NVIDIA GeForce 210 (GT218, `10DE:0A65`).**
  The first Tesla-generation card. Modes are set through the VESA BIOS;
  DirectDraw and GDI fills and copies run on the 2D engine (GDI's
  pixels compared on the 16 bpp desktop only), and Direct3D on the 3D engine at 16 and 32 bpp with Z16 depth
  buffers. The 3D engine draws into tiled copies of the render targets,
  which the driver copies back to the linear surfaces Windows sees, and
  the screen cannot be flipped, so DirectDraw presents each frame by a
  copy; what those copies cost is not measured. On one card through
  remote help V9XD32's depth checks pass and 3DMark 2000 completes
  (2762, 3052, 2765). Two runs of five ended in a crash traced to
  3DMark 2000 reading past one of its own arrays, not to the driver.
  Not yet working: a Lock of a depth buffer (it reads tiled bytes),
  Z24S8 depth buffers, X8R8G8B8 textures, parts of V9XD32's T20 and
  T21, and other Tesla chips
  ([Direct3D record](docs/decisions/2026-11-14-gt218-3d-d3d-builders.md),
  [GDI record](docs/decisions/2026-11-14-gt218-gdi-engine-first-run.md),
  [plan](docs/plans/nvidia-gt218-3d-z.md)).
- **Release checks and test scripts:** every script that drives a test
  machine first updates its agent to the current build and refuses one
  older than 0.17.0. Waits for the desktop, 3DMark's start and its score
  now ask the agent instead of sleeping, and dismiss a logon box rather
  than time out on it; the VM scripts no longer run DOS commands in the
  guest. Six machines went to agent 0.18.0 on the first run; a full
  release-checks run on the new scripts has not been done yet.

## 0.51.0 - 2026-11-14

- **`intel-gma` package, Haswell (HD 4600 class): the graphics core now
  runs at its full clock.** Nothing set the core's clock, so it stayed at
  the 400 MHz the BIOS leaves, idle or busy, though the HD 4600 in our
  test machine can run at 1150 MHz. The driver now asks for the chip's
  maximum when it starts the engine, and the chip grants it at once and
  holds it under load. On that machine 3DMark 2001 SE scored 3159 at
  1150 MHz against 2357 at 400, on the same boot. UT2004's botmatch at
  16-bit with low textures ran 46.8 and 46.9 fps at the two clocks: the
  core's speed does not limit that game at those settings. The idle
  desktop now runs at 1150 MHz too (the driver keeps the core awake
  anyway), so expect more idle power and heat, which nobody measured.
  Measured on one desktop HD 4600 only; Ivy Bridge (HD 4000) is not
  included
  ([measurement](docs/decisions/2026-11-14-haswell-render-clock-400mhz.md),
  [driver](docs/decisions/2026-11-14-haswell-render-clock-rp0.md)).
- **`intel-gma` package, HD 4600 (Haswell): environment bump mapping and
  DOT3 bump mapping in Direct3D 8 and 9 programs.** A program that sets
  a bump-map texture stage (`BUMPENVMAP`, up to three stages) or a DOT3
  stage (`DOTPRODUCT3`) is now drawn, and the driver advertises both.
  3DMark 2001 SE's two bump tests, which read "Not supported by
  hardware", run: Environment Bump Mapping at 48.0 fps and DOT3 Bump
  Mapping at 29.0 fps, in a full run of all 21 tests that scored 2524.
  The texture factor is honoured in these stages and in cube-mapped
  ones. Measured on one HD 4600 at a 16-bit desktop; nobody has compared
  either test's picture with another card's
  ([issue](docs/issues/2026-11-14-haswell-3dmark2001se-dot3-renderer-fault.md)
  for a fault in the DOT3 test that turned out to be a test tool of
  ours). The GMA 900 and 950 class (Gen3), which also runs pixel
  shaders, shares the code: on a GMA 950 netbook both tests now run,
  Environment Bump Mapping at 10.2 fps and DOT3 Bump Mapping at 5.8 fps,
  in a full run that scored 988. DirectX 7 programs are unchanged
  ([record](docs/decisions/2026-11-14-dot3-and-bump-env-stage-ops.md)).
- **`intel-gma` package, GMA 900 and 950 class (Gen3): specular
  highlights.** The driver ignored a program's specular colour on these
  chips and did not advertise specular shading; it now adds the colour
  after the textures, as Direct3D defines, in every DirectX version, and
  advertises it. 3DMark 2001 SE's DOT3 test needed that. Measured on one
  GMA 950 netbook by a probe and by 3DMark 2001 SE; nobody has compared
  a lit scene's picture with another card's
  ([record](docs/decisions/2026-11-14-gen3-specular-and-bump-luminance.md)).
- **`intel-gma` package, GMA 900 and 950 class (Gen3): surfaces drawn
  with two textures at once were half a pixel up and to the left** of
  everything else in Direct3D, since two-texture drawing came to these
  chips in 0.49.0. They now line up. Found and checked with a
  probe; 3DMark 2000, 3DMark 2001 SE and Half-Life ran on the fix on a
  GMA 950 netbook
  ([record](docs/decisions/2026-11-14-gen3-specular-and-bump-luminance.md)).
- **`intel-gma` package, HD 4600 and Gen3: bump mapping with luminance**
  (`BUMPENVMAPLUMINANCE`) in Direct3D 8 and 9 programs, with one texture
  format for it on each: L6V5U5 on the HD 4600, X8L8V8U8 on the GMA 900
  and 950 class. Each chip read the other format wrongly in our probe,
  so that one is not offered. Checked by a probe only; no game or
  benchmark here uses it. Ivy Bridge (HD 4000) is not included
  ([record](docs/decisions/2026-11-14-gen3-specular-and-bump-luminance.md)).
- **`intel-gma` package, GMA X3100 (GM965): 32 MiB of texture memory in
  system RAM**, as the GMA 950 got in 0.49.0. The BIOS gives this chip at
  most 8 MiB, of which Direct3D could use about 4.5. The driver now maps
  32 MiB of ordinary RAM into the chip's address space at boot, on
  machines with at least 512 MiB, and textures go there first: on a GMA
  X3100 laptop textures see 36.5 MiB, and 3DMark 2000 stopped recreating
  its textures (1,629 creates in a run against 317,019) and scored 1706
  against 1224. The screen mapping grows from 16 to 64 MiB, write-combined.
  `V9X3D OFF` from DOS turns the pool off with the rest of the 3D. Measured
  on one machine; the first run of the test tool that maps the pool ended
  in a blue screen nobody could read, and fifty runs since have not
  repeated it
  ([decisions](docs/decisions/2026-11-14-intel-gm965-texture-pool-decisions.md),
  [driver](docs/decisions/2026-11-14-intel-gm965-texture-pool-driver-first-boot.md),
  [issue](docs/issues/2026-11-14-gm965-pool-map-probe-machine-stops.md)).
  Not run with the pool: a full-screen DOS box, a mode change from
  Display Properties, a game.
- **`intel-gma` package, GMA X3100 to Ironlake (Gen4 and Gen5): Direct3D
  no longer drops a draw while the chip is busy.** Before replacing a
  shader, the driver waited about 20 ms for the chip to finish earlier
  work and dropped the draw if it had not. 3DMark 2000 on a GMA X3100
  lost 78 draws that way; it now waits, and loses none. Run on the GMA
  X3100 only.

## 0.50.0 - 2026-11-14

- **`intel-gma` package, HD 4600: the Unreal Tournament 2004 demo runs,
  lit and with its floors whole.** It stopped at its first frame with
  "Critical Error". Five fixes, each measured on the i5-4570 with the
  botmatch DM-Rankin, 12 bots:
  - DXT1, DXT3 and DXT5 cube textures are offered and laid out; the
    runtime refused UT2004's compressed cube map. The layout rule is
    from Mesa, not the PRM, and no frame has shown a cube face.
  - Indexed draws whose base offset is not whole vertices are drawn;
    935 a run were skipped.
  - The doubled texture blend (MODULATE2X) is drawn on the chip. 73 %
    of UT2004's draws use it; they drew at half the light, and its
    lightmaps were dropped.
  - Cube textures in fixed-function stages draw through the pixel
    shader path; 11,577 batches a run were refused.
  - Two-texture triangles that reach past the 8K span are cut, not
    dropped; these were the see-through floor patches.

  The botmatch runs at 32.9 fps at the install settings, nothing
  refused, no engine timeouts. Whether the reflections look right is not
  judged
  ([issue](docs/issues/2026-11-13-haswell-ut2004-demo-dxt5-cube-create-refused.md)).
  The HD 4000 shares this code but keeps MODULATE2X off until one has
  run it; no Ivy Bridge ran this release.
- **`intel-gma` package, GMA 900, 950, 3100 and 3150: lightmaps drawn
  with the doubled blend.** A two-texture draw whose second stage is
  MODULATE2X now runs on the chip, and such triangles past the chip's
  guard band are cut instead of dropped. On the GMA 950 netbook UT2004's
  botmatch draws its lightmaps at 4.23 fps (0.49.0: 4.26 without them),
  nothing refused. A single doubled stage is still drawn at half the
  light; the shader route that would draw it cost 37 % of the frame
  rate and was left out.
- **`intel-gma` package, GMA X3100 (GM965) and the GMA 4500 family (G45,
  Q45, GM45): the screen and textures are written write-combined.** These
  four chips were left uncached when the GMA 950 and the Ironlake got
  write-combining in 0.30.1. On a GMA X3100 laptop writes to video memory
  went from 130 to 3,310 MB/s, a full-screen fill costs a 25th of what it
  did, texture uploads a 12th, and 3DMark 2000 ran to 1224 (774 on the
  0.48.0 code, a different build). On a GMA 4500MHD: 101 to 2,550 MB/s.
  The release probes pass on both. The G45 and Q45 take the same change
  and have not run it
  ([record](docs/decisions/2026-11-13-gm965-write-combining.md)).

## 0.49.0 - 2026-11-13

- **`ati` package: the Radeon HD 2600 XT (RV630, `1002:9588`) gets
  hardware acceleration.** It ran on the `vbe` package's software
  renderer before. DirectDraw fills and copies run on the DMA engine,
  flips go through the display controller at the blank, and Direct3D
  and OpenGL draw through the command processor on AMD's RV630
  microcode, with a 128 MiB heap. On the one card measured (a tester's
  machine through remote help, modes from the VBE): V9XD32 passes at 16
  and 32 bpp, fog and colour keys included; V9XGLP passes; 3DMark 2000
  and 3DMark 2001 SE run to a score; the Quake 3 demo's `demo001` ran at
  65.9 fps at 640x480x16
  ([plan](docs/plans/ati-rv630-hd2600xt.md),
  [Direct3D](docs/decisions/2026-11-13-rv630-direct3d-hal-first-light.md),
  [DMA copies](docs/decisions/2026-11-13-rv630-dma-copy-alignment.md)).
  Not run on it: Glide, 3DCIF, GDI and mode changes, full-screen DOS.
  Specular is built but no check judges it. The screen is not
  write-combined. Once, before a reset, its depth buffer held one
  constant value; not seen since
  ([issue](docs/issues/2026-11-13-rv630-depth-constant-z.md)).
- **`intel-gma` package, GMA 950 (945GSE, `8086:27AE`): 32 MiB of
  texture memory in system RAM.** The driver maps 32 MiB of ordinary RAM
  into the chip's address space at boot, on machines with at least
  512 MiB, and textures go there first. On the HP
  Mini netbook, 3,201 small textures fit where 390 did; Serious Sam's
  demo kept all 488 of its textures on the chip with no failed creates
  or evictions, where an October run failed 1,494; Half-Life and Quake 2
  run as before; 3DMark 2001 SE completes. `V9X3D OFF` turns the pool
  off with the rest of the 3D. Other Gen3 chips (GMA 900, 3100, 3150,
  other GMA 950 parts) get no pool until each is measured
  ([decisions](docs/decisions/2026-11-12-intel-gen3-texture-pool-decisions.md),
  [driver](docs/decisions/2026-11-12-intel-gen3-texture-pool-phase3.md),
  [games](docs/decisions/2026-11-12-intel-gen3-texture-pool-games.md)).
  Not run: a full-screen DOS box with the pool mapped.
- **`intel-gma` package, GMA 900, 950, 3100 and 3150: two texture
  stages in Direct3D, offered to every program.** Direct3D drew only the
  first stage of a multi-stage texture blend, so 3DMark 2001 SE's
  Dragothic dragon had flat white horns and neck. Stage 1 now runs on the
  chip's second texture unit; a third stage that multiplies by the
  vertex colour is folded into the first two, and any other third stage
  is still dropped. DirectX 6 and 7 programs are now offered the DirectX
  8 driver interface (DDI 6) too. With the texture pool above, Dragothic's
  sky also draws; the frames grabbed show no white left, though a full
  run has not been watched on the panel since
  ([issue](docs/issues/2026-11-07-gma950-3dmark2001se-dragothic-sky-white.md)).
  On the GMA 950 the release probes pass and Half-Life's Direct3D timedemo
  runs textured; the other chips are not run.
- **`intel-gma` package, HD 4600: 3DMark 2001 SE's Car Chase with
  compressed textures no longer hangs the chip.** A DXT texture with no
  room in video memory was handed to DirectDraw, which cannot place one;
  the render engine timed out, every later draw was refused and DDRAW.DLL
  faulted at every start until Windows restarted. The driver now reports
  such a texture out of video memory, so Direct3D 8 evicts and retries,
  as on Gen3. On the i5-4570 the full run with compressed textures
  completes (2519) with no timeout
  ([issue](docs/issues/2026-11-13-haswell-3dmark2001se-car-chase-dxt-gpu-hang.md)).
  How DirectDraw's placement hung the engine is not established. The HD
  4000 shares this code and is not run.

## 0.48.0 - 2026-11-12

- **Every package: DirectDraw and Direct3D surfaces may be wider than
  the screen.** The driver never told DirectDraw it allows them, so a
  program asking for one was refused: Direct3D 8 reported it as an
  internal driver error. 3DMark 2001 SE's Advanced Pixel Shader asks for
  a 1024x512 render target and failed at 640x480 on the GMA 950 and the
  HD 4600 alike. With the fix it runs on the HD 4600 at 640x480x32. On
  the GMA 950 it now stops on a genuine lack of video memory: its 7.7 MB
  is too small for this test at 32-bit colour
  ([record](docs/decisions/2026-11-12-gen3-aps-call-log.md)).
- **`intel-gma` package, GMA X3000/X3100/4500 and HD Graphics (Gen4 and
  Gen5): see-through textures that also write depth now draw.** The
  driver refused them and Direct3D dropped them, so Half-Life's grates,
  fences, ladders and some doors were invisible, as were parts of
  Incoming. They now draw in two passes, as colour-keyed ones have since
  0.44.0; the same limit applies: something drawn later behind the
  see-through part of such a texture can be hidden there. Half-Life
  confirmed by its reporter on a GMA 4500MHD
  ([record](docs/issues/2026-11-11-gen4-app-alpha-test-depth-write-draws-dropped.md)).
  On the GMA X3100, where this combination hung the chip before it was
  refused, V9XGLP and V9XD32 draw it in the two passes without a hang.
- **`intel-gma` package, GMA X3100 (GM965) laptops: the panel's own
  resolution.** The video BIOS on the one machine measured carries a
  1280x800 slot for its panel filled with 1024x768 timing, so VESA
  offered 1024x768 and the BIOS stretched it to the panel. At boot the
  driver now writes the panel's EDID timing into that slot in shadow RAM,
  only where the slot holds the bytes it planned against, and the BIOS
  sets 1280x800 with the panel fitter off; the owner confirmed the screen.
  Enabled on the GM965 only; the GMA 950 netbook and the GMA 4500MHD need
  their own BIOS read first
  ([record](docs/decisions/2026-11-12-gm965-panel-native-1280x800.md)).
- **Release checks:** V9XFBCMP now also checks offscreen surfaces wider
  than the screen, and V9XD32's T20 an alpha test with depth writes, so
  every release run covers both changes above.

## 0.47.0 - 2026-11-12

- **`ati` package, AMD Radeon R7E (Carrizo): the screen is
  write-combined.** Every earlier release wrote it uncached. On
  M-XP7053 at 1024x768x16, frame-buffer writes went from 204 to 4,779
  MB/s, a full-screen fill from 203 to 2,165 MB/s, bitmap-to-screen
  copies from 182 to 1,235 MB/s, and text costs 0.4 to 0.6 of what it
  did. Reading the screen is unchanged at 8 MB/s
  ([record](docs/decisions/2026-11-11-carrizo-catch-up-and-write-combining.md)).
  The same machine also ran Glide for the first time: every check of the
  Glide probe passes.
- **`ati` package, Radeon HD 5000-7000 (Evergreen, Trinity), R7E
  (Carrizo) and R3E (Mullins): moving windows, scrolling and anything
  else that reads the screen is many times faster.** These chips have no
  engine for desktop drawing, so Windows now draws the desktop into a
  copy in system memory, as the `vbe` package has since 0.46.0. On
  Carrizo, scrolling went from 8 to 630 MB/s and a 256x256 window move
  from 8 to 240 MB/s. Drawing that only writes runs at 0.35 to 0.5 of its
  old speed, text costs 1.7 times as much and lines 2.2 times. Windowed
  OpenGL is unaffected: Quake 3 in a window runs at 18.7 fps with the
  copy and without it. A file `C:\V9XDIAG\NOSHADOW.TXT` turns it off.
  Measured on Carrizo and on one R3E; the Evergreen cards and Trinity
  have it on by the same design, unmeasured
  ([record](docs/decisions/2026-11-12-ati-screen-shadow.md)).
- **`ati` package, AMD Radeon R3E (Mullins): the screen is
  write-combined.** Every earlier release wrote it uncached, at 32 MB/s
  on the one measured: desktop drawing went from about 30 MB/s to 1,170
  (scrolling) and 1,235 (a full-screen fill), level with the `vbe`
  package on the same card, while DirectDraw keeps its engine
  ([record](docs/decisions/2026-11-12-ati-screen-shadow.md)).
- **`vbe` package: the screen copy no longer reads the screen after a
  windowed program draws on it.** A windowed program that locks the
  screen, or presents into a window from video memory, used to have
  each rectangle read back into the desktop's copy at the card's read
  speed (5 MB/s on the AMD cards). It is now read back only when the
  desktop next draws there. Shared with the `ati` change above, where it
  took windowed Quake 3 from 2.5 to 18.7 fps; on `vbe` itself measured
  on one R3E only, where the desktop and the screen still agree after
  every test.
- **`intel-gma` package, Gen3 (GMA 900, 950, 3100, 3150): DirectX 8
  pixel shaders.** Pixel shader 1.1 programs run on the engine through
  the i915 fragment program, with four texture stages, cube maps and the
  signed bump-map formats. DirectX 8 programs now get the DirectX 8
  driver interface on Gen3, where they used to get the DirectX 6 one.
  Every Direct3D title can now use 32-bit textures (A8R8G8B8, X8R8G8B8),
  and textures up to 2048 pixels on a side, where 1024 was the limit.
  On the netbook's GMA 950, every pixel shader check passes at 16 and
  32 bpp, and 3DMark 2001 SE runs to the end (528), including the pixel
  shader tests. Advanced Pixel Shader reports itself unsupported; why
  was not measured
  ([first runs](docs/decisions/2026-11-11-gen3-ps11-netbook-first-runs.md),
  [32-bit textures](docs/decisions/2026-11-11-gen3-32bit-textures-netbook.md),
  [2048 textures](docs/decisions/2026-11-11-gen3-texture-size-2048.md)).
- **OpenGL, every package: non-square mipmapped textures draw on
  DirectX 6.1a.** The ICD now asks for a mip chain that ends when the
  shorter side reaches 1. On one Radeon HD 5570 (GitHub issue 16),
  the full chain was refused, so Quake 2 dropped 42 % of its triangles.
  With the fix it drops none
  ([issue](docs/issues/2026-11-11-evergreen-gl-nonsquare-mip-textures-dropped.md)).
- **Known issue, `intel-gma` Gen4 (GM965, GM45, G4x): a program's own
  alpha test with depth writes is not drawn.** Half-Life's grates and
  doors are missing, and Incoming's textures are transparent or missing
  (GitHub issue 22). The driver refuses that combination because it hung
  the GM965, and Gen4 has no fallback. Not fixed in this release
  ([issue](docs/issues/2026-11-11-gen4-app-alpha-test-depth-write-draws-dropped.md)).
- **`vbe` package: Direct3D on the software renderer draws 32-bit
  textures.** It used to refuse A8R8G8B8 and X8R8G8B8 textures and draw
  their triangles in plain vertex colour, white in the test that found
  it. It now samples both, alpha included, and offers them to programs
  that ask which formats it takes. Measured on one R3E
  ([record](docs/decisions/2026-11-12-vbe-soft-32bit-textures.md)).
- **Known issue, `s3` package, Trio64: a second or two of cyan garbage
  at Windows shutdown**, before the safe-to-turn-off screen (GitHub
  PR 24). Cosmetic, cause unknown, parked
  ([issue](docs/issues/2026-11-07-s3-shutdown-garble-before-safe-screen.md)).

## 0.46.0 - 2026-11-11

- **`vbe` package: moving windows, scrolling, and anything else that
  reads the screen is many times faster.** Windows now draws the
  desktop into a copy in system memory, and the driver copies each change
  to the screen. Since 0.39.0 the screen has been fast to write and stays
  slow to read: about 150 MB/s on an Intel HD 4600, 5 to 6 MB/s on the
  AMD cards measured. On the HD 4600, a 256x256 window move went from 103
  to 2,124 MB/s, an overlapping copy (what scrolling does) from 24 to
  2,665 MB/s, and ScrollDC from 153 to 6,957 MB/s; small areas gain
  less (2.5 times at 8x8). On a Radeon R3E, reads went from 5 MB/s to
  350-1,180 MB/s at 8, 16 and 32 bpp, and scrolling an 800x600 window
  from 400 ms to 2-3 ms. Scrolling up a document is no longer seven
  times slower than scrolling down (HD 4600). The cost is the extra
  copy: drawing that only writes runs at 0.3 to 0.8 of its old speed,
  text costs 1.3 to 1.9 times as much and lines 1.35 to 3.4 times. After a
  full-screen DOS box the desktop is back at once. A file
  `C:\V9XDIAG\NOSHADOW.TXT` turns it off
  ([record](docs/decisions/2026-11-11-vbe-screen-shadow-phase1.md)).
- **Known issue, `vbe` package: software OpenGL in a window presents
  slowly.** The back buffer is kept in video memory, so each present
  reads the screen's memory: about 70 ms a frame for a small window on a
  Radeon R3E, 1.5 s at 800x600 on one GTX 970 (GitHub issue 25). Not
  fixed in this release
  ([issue](docs/issues/2026-11-11-vbe-soft-gl-back-buffer-in-video-memory.md)).

## 0.45.0 - 2026-11-10

- **Withdrawn known issue, every card: a program that crashes or is
  killed while it has DirectDraw surfaces no longer crashes the next
  DirectDraw or Direct3D program.** The fix shipped in 0.30.0 and was
  never announced; since then the README and this changelog's 0.29.0
  entry told users to restart Windows after such a crash, which is not
  needed ([issue](docs/issues/2026-10-25-next-program-crashes-after-one-dies-holding-surfaces.md)).
- **Every card: leaving a full-screen DOS box repaints the desktop.**
  The driver now follows the screen-switch protocol of the Windows 98
  DDK's display samples: it stops drawing while DOS has the screen, and
  asks Windows to repaint every window when the screen comes back.
  Before, the desktop came back frozen and unrepainted. Measured on an
  emulated S3 ViRGE/DX (86Box), an Intel HD 4600 and an Intel GMA 950,
  where the return used to hang the machine. Text typed in a full-screen
  DOS box also no longer lands at the top-left corner
  ([record](docs/decisions/2026-11-10-dos-box-return-screen-switch-hook.md)).

## 0.44.0 - 2026-11-08

- **`intel-gma` package, GMA X3100, 4500, X4500, 4500MHD and Ironlake HD
  Graphics (Gen4 and Gen5): colour-keyed 3D that writes depth is
  drawn.** These draws were refused: the alpha test that implements the
  key, together with depth writes, hung the GMA X3100. Direct3D has no
  fallback on these chips, so a refused draw never reached the screen.
  Forsaken lost its 3D scenery, in both its Direct3D and its "software"
  executable. Such a draw is now done in
  two passes: depth first, then the keyed colour against that depth. One
  difference remains: depth is also written where a texel is keyed out.
  On a GM45 (HP t5740) Forsaken's menu room and credits backdrops draw,
  with no draw refused and no engine timeout. Gameplay was not run
  ([issue](docs/issues/2026-11-08-gen4-keyed-depth-write-draws-dropped-forsaken.md)).

## 0.43.0 - 2026-11-08

- **`vbe` package: the screen is written write-combined on machines
  whose BIOS memory ranges blocked it.** 0.39.0 write-combined the frame
  buffer through an MTRR, which many BIOSes refuse: they cover the PCI
  hole with uncached ranges, or make write-back the default and carve
  the hole out (`MtrrWrite=refused` in `C:\V9XDIAG\V9XBOOT.INI`). The
  driver now falls back to the page attribute table, as the HD 4600
  package does, and records `PatWrite=` in the same file. On an
  i5-4570 running the `vbe` package, screen writes went from 66 to
  11,357 MB/s, and large fills, bitmap copies and DirectDraw uploads
  rose with them. A machine where the MTRR route works is unchanged
  (checked on a Pentium III with a Rage 128 Pro). `C:\V9XDIAG\NOWC.TXT`
  still turns write-combining off. Not yet tested on an AMD CPU
  ([record](docs/decisions/2026-11-08-vbe-pat-write-combining.md)).

- **The full mode list returns after a Device Manager reinstall.** If
  Windows reinstalled the card from its cached copy of an older
  Velocity9x package, Display Properties showed only the package's seven
  basic modes, because the mode list's registry entry carried no family
  mark. The driver now finds the entry it is running on without the
  mark. Reproduced and tested in an emulator
  ([record](docs/decisions/2026-11-08-mode-sync-after-device-manager-reinstall.md)).

## 0.42.0 - 2026-11-08

- **AMD Radeon HD 5450, HD 5570, HD 5770, HD 7470 and HD 7660D at
  16 bpp: OpenGL windows of some widths draw again.** A window whose width was
  an odd multiple of 8 pixels (360, say) got a back buffer the 3D engine
  refused. Every clear and draw into it was dropped, and the window
  showed whatever was there before. Tested on the HD 7660D
  ([record](docs/decisions/2026-11-08-render-target-placement-trinity-rage128.md)).

- **ATI Rage 128: offscreen Direct3D render targets made after
  textures draw again.** Once Direct3D textures were in video memory, a
  new offscreen render target could start 4 bytes off the alignment the
  engine needs. Fills and draws into it were refused. This was the cause
  of the Direct3D test program's T4 and T16 failures since 0.37.0, which
  had been blamed on the program
  ([record](docs/decisions/2026-11-08-render-target-placement-trinity-rage128.md)).

- **OpenGL: a window the 3D engine refuses as a target is no longer
  left blank.** The OpenGL driver dropped every clear and draw into such
  a window without a word. It now makes the window's buffers again,
  wider than the window, and retries; `V9XGL.LOG` counts refused and
  remade targets. Tested on the HD 7660D against 0.41.0's display driver,
  which refuses some 16 bpp window widths
  ([record](docs/decisions/2026-11-08-gl-icd-refused-target-recovery.md)).

## 0.41.0 - 2026-11-08

- **AMD Radeon HD 5450, HD 5570, HD 5770, HD 7470 and HD 7660D: the
  screen is written write-combined.** The CPU wrote these cards' frame
  buffer uncached. On the HD 7660D, screen writes went from 313 to
  2,720 MB/s; large fills and bitmap copies to the screen are about ten
  times faster. Moving windows and scrolling read the screen back and
  gain little. Measured on the HD 7660D only; an empty
  `C:\V9XDIAG\NOWC.TXT` turns it off after a restart
  ([record](docs/decisions/2026-11-08-trinity-write-combining.md)).

- **AMD Radeon R3E (Mullins, GCN 2, `1002:9854`) is supported by the
  `ati` package.** DirectDraw fills, copies and page flips run on the
  chip's copy engine, and Direct3D, OpenGL and Glide on its 3D engine,
  at 16 and 32 bpp with one texture stage, using AMD's Mullins
  microcode. The 3D path is the Radeon R7E's, with its shaders rewritten
  for the older GCN 2 instruction encoding. Tested on one remote-help
  machine with a GX-412HC: the DirectDraw, Direct3D, OpenGL and Glide
  test programs pass. No game has run on it yet
  ([2D](docs/decisions/2026-11-08-mullins-directdraw-on-sdma.md),
  [3D](docs/decisions/2026-11-08-mullins-direct3d-hal.md),
  [OpenGL and Glide](docs/decisions/2026-11-08-mullins-opengl-glide-row-size.md),
  [plan](docs/plans/ati-mullins-gfx7.md)).

## 0.40.0 - 2026-11-07

- **Intel GMA 900, 950 and 3150: less geometry lost in Direct3D 8
  games.** On the GMA 950, 3DMark 2001 SE lost 2,551 batches of
  triangles in 0.39.0. It now loses none. Texture coordinates that were
  not numbers are drawn as 0, and a depth a rounding step outside the
  depth range is drawn at its edge. The driver also clips less: triangles within
  1,024 pixels of the screen go to the chip whole, as it was measured to
  draw them safely. Half-Life and 3DMark 2000 run with nothing lost.
  Measured on the GMA 950 only
  ([band](docs/decisions/2026-11-07-gen3-guard-band-merge.md),
  [depth](docs/decisions/2026-11-07-gen3-depth-edge.md)).

- **Intel GMA 900, 950 and 3150, and GMA X3100 to Ironlake: "Always
  off" vsync no longer flickers.** With the Velocity9x tab's vsync set
  to Always off, 3DMark 2001 SE on the GMA 950 showed frames half
  cleared, most of all as each test started. These chips take a new
  screen address only at the vertical blank, but the driver handed the
  old buffer back to the game as soon as it had written the address. It
  now keeps that buffer until the blank, as it always did with vsync on.
  Watched on the panel: no flicker. Measured on the GMA 950 only; the
  default setting, Game decides, was never affected
  ([record](docs/decisions/2026-11-07-gen3-unsynced-flip-held.md)).

- **AMD Radeon HD 5570 (Redwood, `1002:68D9`) is recognised by the `ati`
  package.** It takes the HD 5770's path: DirectDraw on the DMA engine,
  page flips, and Direct3D and OpenGL on the 3D engine. It uses Redwood's
  ME microcode (its PFP is the HD 5450's, byte for byte), and Linux's
  configuration for the chip: two render backends and 42 stack entries a
  stage. Under the `vbe` package the card could not flip pages, so
  fullscreen games flickered. **Not yet run on a card**: built from one
  reporter's survey
  ([issue 16](https://github.com/michaeldale/velocity9x/issues/16),
  [record](docs/decisions/2026-11-07-redwood-row-unmeasured.md)).

- **INSTALL.TXT warns against installing on Intel's second graphics
  device.** Intel graphics appear twice in Device Manager, often as
  "Standard PCI Graphics Adapter" and "Standard PCI Graphics Adapter
  (VGA)"; the driver belongs on the "(VGA)" one. Installed on the other,
  it cannot start and Windows stays at 16 colours. This is the likely
  cause of a VOGONS report of that symptom on two Eee PCs, still open:
  a direct install on the right entry came up at 256 colours on the
  first boot on our GMA 950 netbook
  ([record](docs/issues/2026-11-07-first-install-stays-at-16-colours.md)).

- **Known issue, GMA 950: Dragothic's sky draws white** in 3DMark 2001
  SE. 3DMark binds no texture for it, as for the HD 4600's Nature
  terrain. Whether this is the GMA 950's small texture memory is not
  measured; parked for a later version
  ([issue](docs/issues/2026-11-07-gma950-3dmark2001se-dragothic-sky-white.md)).

## 0.39.0 - 2026-11-07

- **The generic VBE driver writes to the screen write-combined.** Any
  card running the `vbe` package now has the CPU's writes to its frame
  buffer combined, where the BIOS's memory ranges allow it. Drawing that
  writes the screen (fills, bitmaps, text backgrounds, DirectDraw
  uploads) is up to 80 times faster on large areas. Measured on a Radeon
  R3E (FbWrite 31.7 to 2,513 MB/s), a Radeon HD 8570 (316 to 3,000
  MB/s) and, on a Pentium III, a Rage 128 Pro (49.9 to 240 MB/s).
  Moving windows and scrolling read the screen and gain little or
  nothing; that needs a chip's own engine. `C:\V9XDIAG\NOWC.TXT` turns it off
  ([record](docs/decisions/2026-11-07-vbe-write-combining.md)).

- **S3 Trio64V+ 86C765 has its own Have Disk name.** It shares PCI id
  `5333:8811` with the Trio64, so it installed as "S3 Trio32/64 86C764".
  The S3 package now lists "Velocity9x S3 Trio64V+ 86C765" once for
  each PCI revision S3's own Windows 95 INF named, on the same install as
  the Trio64. `V9XHW.INI` names the chip from CR2F and records its
  revision. Nothing about how the card is driven changes. Contributed by
  perchrh ([PR 23](https://github.com/michaeldale/velocity9x/pull/23)).
  Installed on an 86Box Trio64V+ (revision 40h) through Have Disk: the
  name is listed once, the driver starts, and `V9XHW.INI` names the
  chip. Not yet tried on a real card
  ([record](docs/decisions/2026-11-06-trio64vplus-have-disk.md)).

- **NVIDIA RIVA 128ZX: OpenGL, Glide and 3DCIF now draw on the 3D
  engine.** Before, the engine refused every draw from these three, so
  Glide and 3DCIF drew nothing and OpenGL ran on the CPU. Now a draw is
  taken when it covers the whole target and writes every colour channel.
  Its textures are placed in video memory, as Direct3D's already were.
  The renderer is named "Velocity9x RIVA 128". A scissor (3DCIF's, or a
  direct caller's) now goes to the chip's clip rectangle, measured exact
  on the card; OpenGL and Glide cut their geometry to it themselves. A
  colour write mask is still refused, and those draws are dropped: the
  chip has no channel mask.
  Measured on one tester's card through remote help:
  - the Glide 2 probe has 1 failure where it had 14. The one left is a
    50 % blend one step dark at 5:5:5;
  - the OpenGL probe passes, with ten fog, polygon-offset and blend checks
    that failed on the CPU now passing;
  - Direct3D's probe is unchanged.

  Not yet tried: 3DCIF or any game
  ([record](docs/issues/2026-11-07-riva128-render-interface-has-no-engine.md)).

- **NVIDIA RIVA 128ZX: Direct3D no longer drops draws when texture memory
  fills.** When the chip had no room for a texture, DirectDraw placed it
  anyway in a layout the chip cannot read, and every draw using that
  texture was silently dropped. 3DMark 99 Max lost 11,837 of 32,260 draws
  this way at 800x600x16. Such a texture is now refused as out of video
  memory, so the program manages its textures as on any full card.
  3DMark 99 Max then completes with all 40,951 draws drawn. Measured on
  one tester's card; the screen was not watched
  ([record](docs/decisions/2026-11-07-riva128-3dmark99-unplaced-textures.md)).

- **NVIDIA RIVA 128ZX: Direct3D draws opaque A4R4G4B4 textures under the
  alpha test.** These were refused and dropped: 2,204 of Half-Life's
  batches in its first map. The chip cannot ignore a texel's partial
  alpha, so the driver now keeps a copy of such a texture in which each
  texel either passes the game's alpha test or does not, and the chip
  tests that. On one tester's card, Half-Life's first map then drew about
  496,000 batches with none refused. Which surfaces these draws are was
  not identified; the scene looks the same as before
  ([record](docs/decisions/2026-11-07-riva128-a4r4g4b4-alpha-test.md)).

- **ATI Radeon X1200: the red terrain in 3DMark 2000 is traced, not
  fixed.** The tinted hillsides are one additive pass that 3DMark itself
  sends with saturated red specular, which this driver adds as asked.
  Whether Direct3D would show it is open: the next test is the same run
  under Microsoft's software renderer. For that hunt V9XTRACE gains a
  census of the distinct Direct3D draw states a program uses, off unless
  asked for (`-omit:2147483648`), so it costs one bit test per batch.
  The shared Direct3D code now keeps a texture stage's vertex alpha
  (COLOROP MODULATE with ALPHAOP SELECTARG DIFFUSE) for drivers that are
  handed stage states; on this machine the DirectX runtime never hands
  them over, so nothing drawn changes there
  ([record](docs/issues/2026-11-06-rs690-3dmark2000-pink-terrain.md)).

- **Correction, NVIDIA RIVA 128ZX: Glide did not regress in 0.37.0.** The
  0.37.0 notes said the Glide 2 probe drew no triangles on that release,
  against 1 failure on the build before. The earlier run had drawn on the
  tester's second card, a Voodoo 1, through 3dfx's own Glide. Velocity9x's
  Glide has never drawn on the RIVA: its render interface offers no 3D
  engine there, so Glide and 3DCIF draw nothing on any release so far.
  Direct3D and OpenGL are unaffected
  ([record](docs/issues/2026-11-06-riva128-glide-draws-nothing-on-0.37.0-candidate.md),
  [gap](docs/issues/2026-11-07-riva128-render-interface-has-no-engine.md)).

## 0.38.0 - 2026-11-07

- **OpenGL: `GL_EXT_compiled_vertex_array` on every card.** The ICD
  now offers `glLockArraysEXT` and `glUnlockArraysEXT`, with the
  extension's errors and its two `ARRAY_ELEMENT_LOCK_*_EXT` queries.
  Quake 3 and engines built on it use these when the extension is
  offered. The lock is recorded but nothing is cached yet: a locked
  draw is drawn exactly as an unlocked one, which the extension
  allows. It needs nothing from the 3D engine, so every package offers
  it, including those whose engine has one texture unit.
  Checked by host tests, and by V9XGLP's new `Cva` case on the HD 4600,
  GMA 950, Rage 128 Pro and Radeon X1200, where a locked draw reads back
  as drawn
  ([checks](docs/decisions/2026-11-06-gl-ext-compiled-vertex-array-checks.md)).

- **Radeon X1200 (RS690): OpenGL and Glide now draw, on the 3D engine.**
  In 0.37.0 they drew nothing on this chip. Every OpenGL, Glide and
  3DCIF draw was refused by the engine and dropped, since the chip has
  no software fallback. The 0.37.0 notes said OpenGL was unaffected;
  that was wrong. Those draws now run on the engine with their scissor
  and colour write mask. Both were measured in register probes first.
  Their textures are placed in video memory, as Direct3D's already
  were. The renderer is now named "Velocity9x Radeon X1200".
  Measured on one tester's machine through remote help:
  - the OpenGL probe's drawing checks pass, where all read black before;
  - the Glide 2 probe passes with 0 failures, where it had 14.

  Not yet tried: 3DCIF, 32 bpp, or any game
  ([record](docs/decisions/2026-11-06-rs690-opengl-draws-nothing.md)).

## 0.37.0 - 2026-11-06

- **ATI Radeon X1200 IGP (RS690, `1002:791F`) on the `ati` package.**
  DirectDraw fills and copies run on the chip's Radeon 2D engine, with
  page flips. Direct3D draws on its R300-class 3D core by register
  writes, at 16 and 32 bpp with a 16-bit depth buffer and one texture
  stage, covering:
  - blending, alpha test and specular;
  - vertex fog;
  - the DECALALPHA and ADD blends;
  - colour keys on RGB565 textures;
  - mipmaps.

  Each was measured in a register probe before the driver used it.
  Measured on one tester's machine through remote help (Win98 SE,
  1.5 GHz Sempron):
  - the desktop, mode switching, DirectDraw and the OpenGL probe pass at
    1024x768x16 and 1280x1024x32;
  - the Rollcage demo races with nothing refused;
  - 3DMark 2000 scores 1781, where the CPU renderer scored 7.

  Texture memory is limited to 16 MiB of the chip's 128 MiB.
  ([checks](docs/decisions/2026-11-06-rs690-0.37.0-checks.md),
  [3DMark 2000](docs/decisions/2026-11-06-rs690-dx8-3dmark2000.md),
  [Rollcage](docs/decisions/2026-11-06-rs690-rollcage-and-idle-wait.md),
  [plan](docs/plans/ati-rs690-x1200.md)).

  **Known issues on the X1200:**
  - **Glide and 3DCIF draw nothing.** Clears and flips work, but no
    triangle is drawn. Under the `vbe` package both run on the CPU, so
    keep that package for Glide games on this chip.
  - **3DMark 2000's first game test tints some distant hillside
    triangles salmon-red**
    ([issue](docs/issues/2026-11-06-rs690-3dmark2000-pink-terrain.md)).

  Not run: a DOS box, a game at 32 bpp, and the screen by eye.

- **Known issue, NVIDIA RIVA 128ZX: the Glide 2 probe draws no triangles
  on this release.** It failed 14 checks, against 1 on the development
  build the tester's card ran before. Whether 0.36.0 does the same is not
  known
  ([issue](docs/issues/2026-11-06-riva128-glide-draws-nothing-on-0.37.0-candidate.md)).
  Direct3D and the OpenGL probe are unchanged.

Release checks: the HD 4600, GMA 950, Rage 128 Pro, RIVA 128ZX and one
`vbe` machine ran the probes on this build
([record](docs/decisions/2026-11-06-0.37.0-release-checks.md)).

## 0.36.0 - 2026-11-06

- **Intel HD Graphics 4000 mobile (Ivy Bridge, `8086:0166`) on the
  `intel-gma` package**, as the desktop HD 4000's (`8086:0162`) path. Its
  laptop panel (LVDS, 1366x768) runs on pipe A behind the panel fitter,
  which scales the smaller modes to the panel. Measured on one tester's
  Lenovo laptop (i7-3632QM) through remote help: DirectDraw and page flips,
  Direct3D at 16 and 32 bpp with 16 and 24-bit Z, the OpenGL and Glide 2
  probes, and 3DMark 2000. Its NVIDIA GeForce (Optimus) is left alone. Not
  run: a DOS box, the panel by eye
  ([record](docs/decisions/2026-11-05-w9qi75e0-ivb-mobile-intel-gma.md)).

- **Ivy Bridge (HD 4000): 3DMark 2000 no longer locks the machine in its
  first game test.** Drawing two textures in one pass, which the HD 4600
  does, hard-locked the HD 4000 mobile about a minute into the Helicopter
  test. Ivy Bridge now draws one texture stage per pass, as it did before
  0.30.0; the default benchmark then completes. Measured on the HD 4000
  mobile; the desktop HD 4000 shares the change and has not run it. Which
  stage pairing hangs is not known
  ([issue](docs/issues/2026-11-05-ivb-mobile-hang-in-3dmark2000-game1.md)).

- **S3 ViRGE/DX, Trio3D and Trio3D/2X: mipmapped textures with bilinear
  filtering are filtered again.** Two of the chip's filter modes had each
  other's values, so a program asking for bilinear filtering within a mip
  level got point sampling, and close-up textures such as 3DMark 2000's
  sky were drawn in blocks. They now follow S3's ViRGE data book. Measured
  on a physical ViRGE/DX, the first time its Direct3D has run on silicon
  rather than an emulator: V9XDDP passes 197 of 227 checks, with none
  that passes on 86Box failing there, and 3DMark 2000 runs a custom
  800x600x16 benchmark with the sky filtered. Its default benchmark needs
  16 MiB and does not start on a 4 MiB card. The Trio3D chips share the
  code and have not run the fix
  ([record](docs/decisions/2026-11-04-virge-dx-silicon-3d-and-mip-filter-swap.md)).

- **S3 ViRGE/DX: Glide games' 16-bit and palettised textures are drawn.**
  The chip has no RGB565 texture format and no software fallback, so those
  textures were never drawn. The Glide driver now repacks them as
  ARGB1555, and the ViRGE takes Glide's usual texture-times-colour combine
  when every vertex is opaque. On the physical ViRGE/DX, the Glide probe
  went from six failures to one, the known missing fog
  ([record](docs/decisions/2026-11-04-virge-dx-silicon-3d-and-mip-filter-swap.md)).

- **S3 ViRGE/DX, Trio3D and Trio3D/2X: a colour fill straight after 3D
  drawing fills cleanly.** On a physical ViRGE/DX, the first fill after
  Direct3D work painted the last triangle's colour into every other
  eight-byte group of its first row. The driver now issues the one-pixel
  blit S3's own driver uses before each fill. V9XD32 now passes on the
  ViRGE/DX; V9XDDP is unchanged. The Trio3D chips share the code and have
  not run it
  ([record](docs/decisions/2026-11-04-virge-dx-silicon-3d-and-mip-filter-swap.md)).

- **S3 Trio64V2 (`5333:8901`): black is now black, not dark grey.** Its BIOS
  can leave the DAC's blank pedestal on, an NTSC-era lift of the black
  level that shows as washed-out grey on a VGA monitor and most on an LCD.
  The driver clears it after every mode set (SR1A bit 5, documented in
  S3's Trio64V2 data book) and leaves the register's other bits alone.
  `V9XHW.INI` reports what it found and left (`Sr1aFound`, `Sr1aLeft`,
  `BlankPedestal`). **Not run on a Trio64V2**: none is in the fleet. The
  Trio64 and Trio64V+ are unchanged: neither data book documents the
  control ([issue](docs/issues/2026-08-23-s3-pedestal-black-level.md)).
- **S3 Trio32, Trio64 and Trio64V+: the driver now asks the card's VBE 1.2
  BIOS which modes it has** and hides a mode the BIOS lacks, instead of
  offering it and failing at the mode set with a fall back to 640x480 and
  the "problem with your display settings" message. On a 2 MiB Trio32 that
  is 800x600x32, 1024x768x32 and 1280x1024x16 (86Box); on a 4 MiB Diamond
  Stealth64 Graphics 2000 (BIOS 2.05, run in an emulator of that BIOS),
  1024x768x32 and 1280x1024x16; on an older
  2 MiB Trio64 BIOS, 640x400x8. It never adds a mode the driver did not
  already offer. Contributed in pull request 19
  ([record](docs/decisions/2026-11-01-trio64-vbe12-mode-query.md)).
  - Cards on other packages with a VBE 1.2 BIOS now have their modes
    queried at startup too; their mode lists are unchanged. No such card
    has run it.

- Probes: V9XD32 accepts a chip's ordered dither on its flat triangles
  (reported as `DITHERED`, not `EXACT`) and expects triangles drawn in a
  cull direction the device does not advertise. With the fill fix above,
  the ViRGE/DX goes from ten failures to none; the Haswell control still
  passes exactly
  ([record](docs/decisions/2026-11-04-virge-dx-silicon-3d-and-mip-filter-swap.md)).

## 0.35.0 - 2026-11-04

- **Intel GMA 4500MHD (GM45, GS45 and GL40, `8086:2A42`): a test build,
  not yet run on one.** The `intel-gma` package now binds it and drives it
  exactly as the G45 and Q45, the same generation's desktop parts. It
  reports itself to Direct3D and OpenGL as "Velocity9x GMA 4500". Built
  from the survey of an HP t5740 thin client attached to issue 22; the
  first boot on one is the first measurement
  ([record](docs/decisions/2026-11-04-gm45-gl40-from-a-survey.md)).

- **AMD Radeon HD 7660D (Trinity, the A10-5700's graphics, `1002:9901`)
  is supported by the `ati` package**, tested on one tester's machine
  through remote help. Modes come from the VBE
  ([record](docs/decisions/2026-11-03-trinity-tier0-and-registers.md)).
  - DirectDraw fills and copies run on the DMA engine, and page flips go
    through the display controller
    ([record](docs/decisions/2026-11-03-trinity-directdraw-and-flips.md)).
  - Trinity is Cayman's generation, not Evergreen's: its command
    processor runs AMD's `ARUBA` microcode through Cayman's three-ring
    start, and its shaders are Cayman's VLIW4 form. A Cayman module
    converts the Evergreen shaders the HAL already builds
    ([record](docs/decisions/2026-11-03-trinity-cp-microcode.md),
    [record](docs/decisions/2026-11-03-trinity-first-3d-draw.md)).
  - Direct3D and OpenGL draw on the 3D engine. V9XD32 passes at 16 and
    32 bpp, V9XDDP completes, 3DMark 2000's default run completes, and
    the Quake 3 demo runs at 33.4 fps at 1280x1024x32 with every batch in
    hardware
    ([record](docs/decisions/2026-11-03-trinity-hal-direct3d-hang.md),
    [record](docs/decisions/2026-11-04-trinity-direct3d-opengl-gates.md)).
  - The HD 7470 was re-run on this build in another machine: V9XD32,
    V9XDDP and Quake 3 pass as before. The HD 5450 and HD 5770, which
    share the changed engine code, were not.
- **NVIDIA RIVA 128ZX (`12D2:0018`) is recognised by a new `nvidia`
  package**, measured on one tester's STB card (8 MiB) in a Windows 98
  first edition machine through remote help. Modes come from the VBE.
  The original RIVA 128 shares the id and has not run it
  ([record](docs/decisions/2026-11-02-m-7v636c-riva128-first-look.md)).
  - DirectDraw and GDI fills and copies run on the 2D engine at 8 and
    32 bpp; 16 bpp is drawn by the CPU. Page flips set the CRTC start
    address; whether they wait for the retrace has not been watched on
    the monitor
    ([record](docs/decisions/2026-11-02-riva128-2d-engine-writes.md),
    [record](docs/decisions/2026-11-03-riva128-crtc-start.md),
    [record](docs/decisions/2026-11-03-riva128-gdi-on-the-engine.md)).
  - The chip's 3D engine draws only 5:5:5 and its BIOS sets only 5:6:5,
    so the driver switches the DAC to 5:5:5 after each 16 bpp mode set.
    Nobody has yet looked at the colours on the monitor
    ([record](docs/decisions/2026-11-03-riva128-555-desktop.md)).
  - Direct3D draws on the 3D engine at 16 bpp with 16-bit Z and one
    texture stage: mipmaps (to 8x8), bilinear filtering, colour keys,
    specular, fog and DECALALPHA. V9XDDP passes 216 of its 227 checks;
    the trilinear blend, 32-bit textures (the chip has none) and
    FlipPixelOk fail. Half-Life and Unreal Tournament draw windowed,
    Thief fullscreen
    ([record](docs/decisions/2026-11-03-riva128-d3d-hal-first-light.md),
    [record](docs/decisions/2026-11-04-riva128-mipmaps.md),
    [record](docs/decisions/2026-11-04-riva128-half-life-d3d.md),
    [record](docs/decisions/2026-11-04-riva128-unreal-tournament.md),
    [record](docs/decisions/2026-11-04-riva128-thief.md)).
  - Two blends the chip lacks are drawn with its saturating add, by
    choice: SRCALPHA/ONE (exact for texels of full alpha without fog) and
    ONE/INVSRCCOLOR (brighter where both sides are bright). ONE/SRCALPHA
    is refused.
  - **Not finished.** 3DMark 2000 runs to the end at default settings,
    but 513,441 of its 515,626 draws are refused, for textures not placed
    in video memory and render targets the driver does not draw to. The
    RIVA has no software fallback, so those draws are not drawn, and its
    score (159) does not measure the card
    ([record](docs/decisions/2026-11-04-0.35.0-release-checks.md)).
  - The OpenGL probe passes on it; no OpenGL game, Glide or 3DCIF title
    has been run.
  - `NOTICES.TXT` carries NVIDIA's notice from rivafb's `riva_tbl.h` and
    `riva_hw.c`, whose register tables and engine bring-up the package's
    2D code follows.
- **Check for updates moves a card off the generic VESA package to its
  chip's package.** Until now the updater kept whatever package the
  driver was installed from, so a card set up on `vbe` before its chip
  family existed stayed on `vbe` through every update (report V9X-AW3C75:
  a Radeon R7E updated from 0.32.0 to 0.34.0 on `vbe` and lost Direct3D).
  `SIGNED.TXT` now lists, under the release signature, the hardware IDs
  each family recognises. When the card is on `vbe` and exactly one other
  family lists its ID, the updater downloads that family instead,
  installs the model for the card's ID, and updates the name Device
  Manager shows. It never moves a card from one chip family to another.
  The move is the installed updater's, and updaters older than 0.35.0
  ignore the new lines: a card on `vbe` today updates to 0.35.0's `vbe`
  package and moves at the release after, unless its chip's package is
  installed by hand. Measured on
  an 86Box Mach64 VT2 against a locally signed test release; the update
  server's handling of the new lines has not been checked
  ([record](docs/decisions/2026-11-01-updater-moves-vbe-to-chip-family.md)).
- `NOTICES.TXT` names every Evergreen microcode file the HAL carries:
  0.34.0's named only the HD 5450's `CEDAR` files, though the HD 7470's
  `CAICOS` and HD 5770's `JUNIPER` files, from the same linux-firmware
  radeon set under the same licence, were in it too. The HD 7660D's
  `ARUBA` files are named with them.

## 0.34.0 - 2026-11-01

- **AMD Radeon HD 7470 (Caicos, `1002:6778`) is recognised by the `ati`
  package**, measured on one tester's machine through remote help. Modes
  come from the VBE, up to 1400x1050 on its BIOS
  ([record](docs/decisions/2026-10-31-caicos-juniper-tier0-survey.md)).
  - Its 2 GiB of video memory sits above 4 GiB in the GPU's address
    space, so the Evergreen engines now carry 40-bit addresses
    ([record](docs/decisions/2026-10-31-caicos-register-probe.md)).
  - DirectDraw fills and copies run on the DMA engine, and page flips go
    through the display controller
    ([record](docs/decisions/2026-10-31-caicos-dma-write-probe.md),
    [record](docs/decisions/2026-10-31-caicos-page-flips.md)).
  - Direct3D and OpenGL draw on the 3D engine, with AMD's Caicos
    microcode (which differs from the HD 5450's) and Caicos's own GPU
    configuration. V9XD32 passes at 16 and 32 bpp. The Quake 3 demo
    timedemo runs at 34.6 fps at 640x480x16 with every batch in hardware
    ([record](docs/decisions/2026-10-31-caicos-cp-microcode.md),
    [record](docs/decisions/2026-11-01-caicos-direct3d-quake3.md)).
- **AMD Radeon HD 5770 (Juniper, `1002:68B8`) is recognised by the `ati`
  package**, measured on one tester's machine through remote help:
  DirectDraw on the DMA engine, page flips, and Direct3D and OpenGL on the
  3D engine with Juniper's microcode, eight hardware contexts, four
  render backends and its vertex cache. V9XD32 passes at 16 and 32 bpp.
  The Quake 3 demo runs at 49.3 fps at 1024x768x32 at maximum texture
  detail, 50.6 fps at 1280x1024x32 and 49.0 fps at 1600x1200x32, every
  batch in hardware
  ([record](docs/decisions/2026-11-01-juniper-bring-up.md)).
- **Fixed: OpenGL games ran at 1-2 fps at 1280x1024 and above at
  32 bpp** on the Evergreen cards (HD 5450, HD 7470, HD 5770). A
  DirectDraw copy larger than 4 MiB was declined to the CPU, which read
  video memory back for every frame the OpenGL driver presented. Such
  copies now go a row at a time on the DMA engine. The tester's report,
  reproduced on the HD 5770 at 1.3 fps and fixed to 50.6 fps; the fix is
  shared, and the other two cards were not run at those sizes
  ([record](docs/decisions/2026-11-01-juniper-owner-reports.md)).
- **Intel HD Graphics 4600: DirectX 8 and 9 programs get DDI 8 with
  pixel shader 1.1.** Also new on it: cube textures, the signed bump
  formats Q8W8V8U8 and V8U8, and DXT1, DXT3 and DXT5 textures. 3DMark
  2001 SE's Nature, Pixel Shader and Advanced Pixel Shader tests now run,
  and the full default benchmark completes with every test, 1834 3D marks
  (recorded, not compared). A shader the parser does not accept fails to
  create rather than draw wrong. DirectX 7 programs keep DDI 7. Known
  issue: Nature's distant terrain and mountains draw white
  ([record](docs/decisions/2026-10-30-haswell-ddi8-ps11-record.md),
  [record](docs/decisions/2026-10-30-haswell-dxt-textures.md)).
- **Fixed: DirectX 7 games flickered on the HD 4600**, with frames shown
  half drawn (3DMark 2000's helicopter missing, its HUD part drawn). A
  DirectX 7 program names its render target by surface handle each
  frame. A page flip moves those handles round the flip chain with the
  memory, and the driver followed the wrong one, drawing into the page on
  screen: 21,358 draws in one Game 1 run, now 0. Present in 0.33.0 too.
  Any engine serving DirectX 7 programs at DDI 7 takes the fix
  ([record](docs/issues/2026-11-01-haswell-3dmark2000-flicker-and-blocky-sky.md)).
- **Fixed: DirectX 6 and 7 programs point-sampled every texture**, which
  showed as a blocky sky in 3DMark 2000. The driver published the DX5
  filter words but not the DX6 linear and mip filter bits these programs
  test for, so they chose point sampling. Every engine now publishes
  the DX6 bits for the filters it draws. Measured on the HD 4600; the
  other engines take the same derivation unmeasured
  ([record](docs/issues/2026-11-01-haswell-3dmark2000-flicker-and-blocky-sky.md)).
- **No more floppy disk sets.** The shared HAL outgrew a 1.44 MB disk, and
  floppies are no longer a requirement (Michael, 2026-10-29 and
  2026-10-31). The packages and the gate no longer build them; use the
  zip.
- Known issue, HD 5450: the tester's card is no longer installed, so
  nothing in this release has run on one. Its code paths changed with
  the HD 7470's and HD 5770's (the same engine code); its streams are
  unchanged by construction and by the host tests.
- Known issues reported on the HD 5450 and still open: sets of trees
  vanish in 3DMark 2000's Helicopter test with the Pentium III
  optimisation (not seen by the driver: it refuses no draws, and the
  GPU's clipper is off), and 3DMark 2001's Lobby plants draw opaque (not
  re-run). On the HD 5770, DirectDraw offers 640x480 to 1024x768 at
  32 bpp from a 16 bpp desktop, but nothing larger: its BIOS lists more
  modes than DirectDraw's 32 slots
  ([record](docs/decisions/2026-11-01-juniper-owner-reports.md)).
- **The SiS 6326's frame buffer is write-combined,** as the Rage 128's is.
  On A8U4I5 at 800x600x16, CPU writes to the card went from 49.9 to
  89.3 MB/s. Texture upload through Lock is 3.6x faster, and GDI's fills
  and DIB copies 1.8x. 3D is unchanged. `C:\V9XDIAG\NOWC.TXT` turns it off
  ([record](docs/decisions/2026-10-29-sis6326-write-combining.md)).
- **SiS 6326 text keeps every column.** Half-Life's and Quake 2's console
  glyphs took a column from their neighbours, under Direct3D and OpenGL
  alike. The engine does not prestep U across a span, so the driver now
  corrects U for each triangle
  ([record](docs/decisions/2026-10-29-sis6326-u-prestep.md)).
## 0.33.0 - 2026-10-29

- **AMD Radeon R7E (Carrizo, GCN 3, `1002:9874`) is recognised by the `ati`
  package**, measured on one tester's HP machine (AMD GX-420GI) through
  remote help. Modes come from the VBE: 16 and 32 bpp up to 1600x1200,
  with no 8 bpp mode on this BIOS
  ([record](docs/decisions/2026-10-28-m-xp7053-carrizo-vbe-first-look.md)).
  - DirectDraw fills and copies run on the SDMA engine, and page flips go
    through the display controller at the vertical blank. Both engines
    run AMD's microcode, now in the tree under its licence (NOTICES.TXT)
    ([record](docs/decisions/2026-10-28-carrizo-directdraw-on-sdma.md),
    [record](docs/decisions/2026-10-28-carrizo-page-flips.md),
    [record](docs/decisions/2026-10-28-carrizo-cp-ring-test.md)).
  - Direct3D runs on the 3D engine at 16 and 32 bpp with a 16-bit depth
    buffer. Supported: textures in 565, 1555, 4444, 8888 and XRGB8888, mip
    chains, blending, specular, fog, colour keys and DECALALPHA. The depth
    buffer is tiled; a program that locks it gets it detiled, and V9XDDP's
    mixed CPU and engine depth check passes
    ([record](docs/decisions/2026-10-28-carrizo-d3d-hal-first-light.md),
    [record](docs/decisions/2026-10-28-carrizo-d3d-blend-and-shader-fixed-function.md),
    [record](docs/decisions/2026-10-29-carrizo-ddp-zero-rows.md)).
  - 3DMark 2000's default benchmark runs to its score, 3,001, with its
    frames drawn correctly
    ([record](docs/decisions/2026-10-29-carrizo-3dmark2000.md)).
  - OpenGL games draw on the engine: the Quake 3 demo timedemo runs at
    21.3 fps fullscreen with every batch in hardware. V9XGLP matches the
    HD 4600's results except for multitexture and lighting
    ([record](docs/decisions/2026-10-29-carrizo-opengl-quake3.md)).
  - Known limits: one texture stage, no transform and lighting on the
    card. Glide has not been run. The row stride of non-power-of-two
    textures is not measured.
- **Fixed, HD 5450: Quake 3's HUD icons vanished** behind walls and the
  weapon. Scissored depth clears were dropped; the command processor now
  draws them. The owner confirms the icons are fixed
  ([record](docs/decisions/2026-10-28-cedar-scissored-depth-clear.md)).
- **Fixed, HD 5450: an OpenGL window an odd multiple of 8 pixels wide**
  (360, for one) lost every clear and draw that used its depth buffer.
  Depth rows are now placed on 32 bytes
  ([record](docs/decisions/2026-10-29-cedar-z16-row-align.md)).
- **Fixed, every package: DirectDraw's mode list could miss 640x480 and
  800x600 at 32 bpp.** On a BIOS that offers more modes than DirectDraw's
  32 slots, the small 32 bpp modes took the slots first, and a 32 bpp
  desktop's own mode then pushed 640x480x32 out. On the HD 5450 that
  stopped programs from setting 640x480x32. 640x480, 800x600 and
  1024x768 now come first at every depth. It matches the HD 5450 owner's
  report about 3DMark 2001's 32 bpp resolution list, which they have not
  retested
  ([record](docs/decisions/2026-10-29-cedar-dd-mode-subset.md)).
- Known issue, HD 5450: the owner still sees sets of trees vanish and
  reappear in 3DMark 2000's Helicopter test with the 128 MiB heap. The
  driver counts no failed or refused draws during the benchmark; the
  cause is not found.
- **Frame grabs on any engine with page flips.** `V9XTRACE
  -grab:<interval>x<count>` writes every interval-th flip's presented
  frame, whole, as `C:\V9XDIAG\V9XGRAB0.BMP` to `V9XGRAB9.BMP`, so a
  frame that is wrong for a moment can be caught, and what was presented
  can be told from what was drawn. Ten 3DMark 2000 frames on the Ironlake
  ([record](docs/decisions/2026-10-27-frame-grab-and-probe-fixes.md)).
- **The Intel HD 4600's aperture is write-combined**, through the page
  attribute table, since its BIOS leaves no MTRR pair to give. CPU writes
  to video memory go 140 times faster (66 to 9,238 MB/s); GDI fills, text
  and texture uploads follow, and 3DMark 2000 went from 2344 to 3719 on
  the one machine measured. The HD 4400 and Ivy Bridge HD 4000 take the
  same path, untested. `C:\V9XDIAG\NOWC.TXT` turns it off
  ([record](docs/decisions/2026-10-28-haswell-pat-write-combining.md)).
- HD 4600 Direct3D batches drop a redundant render-target flush: about 5%
  off small batches; seven flush variants measured
  (`V9XTRACE -omit:<mask>`) showed the flushes are not where a batch's
  fixed cost goes ([record](docs/decisions/2026-10-28-haswell-flush-variants.md)).
- Probes: V9XD32 takes `-name` as well as `/name` and lists switches it
  does not know; the release probes refuse to run beside each other
  (`Result=BUSY`); V9XTRACE names its snapshot file in `V9XSNAL.TXT`.

## 0.32.0 - 2026-10-27

0.31.0 was opened after 0.30.1 and never released; its work is here.

- **AMD Radeon HD 5450 (Evergreen "Cedar", `1002:68F9`) is recognised by the
  `ati` package**, measured on one card. Modes still come from the VBE.
  - DirectDraw fills and copies run on the card's DMA engine
    ([record](docs/decisions/2026-10-26-cedar-directdraw-on-dma.md)).
  - Direct3D runs on its 3D engine through the command processor, which
    runs AMD's microcode, now in the tree under its licence (NOTICES.TXT)
    ([record](docs/decisions/2026-10-26-cedar-cp-runs-amd-microcode.md)).
  - Supported: Z16, textures in 565, 1555, 4444 and 8888, mip chains and
    every Direct3D filter, specular, vertex and table fog, and colour keys.
    V9XDDP fails only checks the GMA 950 also fails
    ([record](docs/decisions/2026-10-27-cedar-specular-and-fog.md),
    [record](docs/decisions/2026-10-27-cedar-colour-keys.md)).
  - 3DMark 2000's default benchmark completes at 5267, once a DMA ring
    wrap that stalled it was fixed
    ([record](docs/decisions/2026-10-27-cedar-3dmark2000.md)).
  - OpenGL games draw on the card: the Quake 3 demo timedemo runs at 68.8
    fps with every batch in hardware
    ([record](docs/decisions/2026-10-27-cedar-opengl-quake3.md)).
  - Page flips go through the display controller, taken at the vertical
    blank. Without them DirectDraw's emulated flips drew into the visible
    buffer, and the owner saw 3DMark 2000 corrupt every second frame. In
    3DMark 2000, 19,949 flips were handled and none declined
    ([record](docs/decisions/2026-10-27-cedar-page-flips.md)). The owner
    reports the flicker gone.
  - DirectDraw's heap is 128 MiB, not the 16 MiB the VBE reports. With
    16 MiB, Quake 3 at maximum texture detail failed 801 texture
    creations and drew some surfaces without them; at 128 MiB none fail
    ([record](docs/decisions/2026-10-27-cedar-heap-128-mib.md)).
  - Known limit: one texture stage.
  - Known issue: on the build before the larger heap, the owner saw sets
    of trees vanish and reappear in 3DMark 2000's Helicopter test. Not
    yet checked on this release.
- **HD 4600: OpenGL transform and lighting run on the card.** A vertex
  kernel is built per fixed-function state: lights, materials, fog and
  texture matrices. The ICD gains OpenGL lighting (`glLight`,
  `glMaterial`, `glColorMaterial`). Half-Life OpenGL 96.7 fps and Quake 3
  61.0, at par with the CPU path. `V9XGL_TNL=0` turns it off
  ([record](docs/decisions/2026-10-27-haswell-tnl-step4-lighting.md)).
- **HD 4600: DirectX 7's driver interface (DDI 7) is the default** for
  DrawPrimitives2 programs; one listed `=6` or `=5` under
  `[Velocity9x.Direct3DDdi]` keeps the older level. Three faults the
  default runs found are fixed, among them a 3DMark 2001 SE crash in
  V9XHAL ([record](docs/decisions/2026-10-27-haswell-ddi7-default.md)).
- **HD 4600: a Direct3D hardware T&L device is built but not offered.**
  It is slower than the runtime's own transform (3DMark 2000 1558
  against 2322), so programs keep the HAL device
  ([record](docs/decisions/2026-10-27-haswell-tnl-step6-d3d-device.md)).
- The render interface is now version 8: Glide and 3DCIF wrappers must
  ship with this HAL. The HD 4600's reserved memory grows from 128 KB to
  256 KB, and its DirectDraw heap shrinks to match.
- Floppy sets: GLIDE3X.DLL moves to the third disk for ATI, Matrox, S3
  and VBE, and V9XTRACE.EXE for ATI, Matrox, S3 and SiS.
- **Known issue, Rage 128: 3DMark 2000 hung the machine once in two
  runs** on the release build; the second completed. No Rage 128 code
  changed since 0.30.0; not yet reproduced.
- **Known issue, Ironlake: one early frame of 3DMark 2000's first game
  test drew a piece of hillside over the helicopter**, as it did before
  0.28.0; later frames draw correctly.
- Release checks on the HD 4600, the GMA 950 netbook, the Rage 128, the
  HD 5450 and the Ironlake
  ([record](docs/decisions/2026-10-27-0.32.0-release-checks-intel.md),
  [record](docs/decisions/2026-10-27-0.32.0-release-checks-ati-ironlake.md)).

## 0.30.1 - 2026-10-26

- **Intel GMA 3100 (G33/G31, `8086:29C2`) is recognised by the `intel-gma`
  package**, on the GMA 950's Gen3 path unchanged: Direct3D, DirectDraw
  blits and page flips. Built from one DOS survey of a G31 board; nothing
  has run on one
  ([record](docs/decisions/2026-10-26-g33-gma3100-from-a-survey.md)).
  The Q35 and Q33 (`29B2`, `29D2`) share the core and are not recognised.

## 0.30.0 - 2026-10-26

- **GMA 950, GMA 900 and GMA 3150: the CPU writes video memory
  write-combined**, as the Rage 128 has since 0.29.0. On the GMA 950
  netbook: 105 to 2,814 MB/s, solid GDI fills 17 times faster, DIB
  drawing 4 times, texture uploads 7.5 times; Half-Life 37.4 to 40.1 fps
  in Direct3D and 18.8 to 23.4 in OpenGL
  ([record](docs/decisions/2026-10-25-intel-gen3-write-combining.md)).
  `V9X3D OFF` turns it off as before. The Ironlake HD Graphics too: on
  one board 32 to 3,992 MB/s, and 3DMark 2000 from 1246 to 2909
  ([record](docs/decisions/2026-10-25-ironlake-write-combining.md)).
  The HD 4600's BIOS leaves no
  processor memory-type range free, so it stays as it was.
- **HD 4600: indexed Direct3D calls are drawn whole by the card**, which
  also does the back-face culling, instead of being expanded triangle by
  triangle on the CPU. 3DMark 2000 took 72% of its indexed calls this
  way, 1959 to 2032. The HD 4000 runs the same code, untested
  ([record](docs/decisions/2026-10-25-intel-indexed-draws-and-hardware-cull.md)).
- **HD 4600: triangles crossing the screen's edge are drawn by the card
  inside its guard band** instead of being clipped by the CPU first;
  with it 87% of 3DMark 2000's indexed calls go to the card whole
  ([record](docs/decisions/2026-10-25-haswell-guard-band.md)).
- **HD 4600: two Direct3D texture stages in one pass**, as on the Rage
  128: lightmaps and other two-texture effects are drawn by the card
  instead of in two passes by the program. Like the Rage 128, the HD
  4600 now gives every Direct3D program the DrawPrimitives2 interface;
  3DMark 2000 went from 2009 to 2355 with both
  ([record](docs/decisions/2026-10-25-haswell-two-texture-stages.md)).
- **HD 4600: programs on the DrawPrimitives2 interface (DirectX 8, and
  any program set to it) are told the card's guard band**, so Direct3D
  stops clipping their triangles on the CPU before the driver sees them.
  The Rage 128 is not: told of it, 3DMark 2001 SE corrupted its data or
  hung the machine in four runs of four
  ([record](docs/decisions/2026-10-25-rage128-ddi6-guard-band-withdrawn.md)).
- **Known issue, GMA 950: starting a Half-Life multiplayer game with the
  OpenGL renderer can leave the screen stuck or corrupt.** Escape to the
  menu and resume, and it draws correctly. Reported on the netbook, not
  yet reproduced; whether 0.29.0 does the same is not known
  ([issue](docs/issues/2026-10-26-gma950-hl-gl-multiplayer-start-stuck.md)).
- Release checks on the GMA 950 netbook, the HD 4600 and the Rage 128
  ([record](docs/decisions/2026-10-26-0.30.0-release-checks.md)).

## 0.29.0 - 2026-10-25

- **A 3D program that ends no longer leaves the Rage 128's command engine
  running into the next.** A program that ended - Half-Life's Direct3D
  renderer before its OpenGL one, 3DMark 2000 before 3DMark 2001 SE -
  left the card's command engine running into the display mode change
  that followed, and the next program crashed, drew wrongly or hung the
  machine. The driver now finishes all drawing and stops the engine when
  a program's Direct3D or OpenGL context goes, and a page flip no longer
  restarts it. On one Rage Fury Pro: 3DMark 2001 SE twice in a row
  without a hang, and Half-Life in Direct3D then OpenGL, full screen and
  windowed, every game frame checked right
  ([issue](docs/issues/2026-10-25-rage128-32mib-map-corrupts.md)).
  The change is in code every card shares; the GMA 950 netbook also ran
  Half-Life in Direct3D then OpenGL.
- **Known issue, every card: after a program crashes or is killed while
  it has DirectDraw surfaces, the next DirectDraw or Direct3D program
  crashes when it creates its own. Restart Windows before starting
  another.** A program that exits normally is not affected. DirectDraw
  hands the next program the dead program's driver object, then frees it
  under it; ATI's own driver survives the same sequence and this one does
  not, for a reason not yet found. 0.28.0 does the same
  ([issue](docs/issues/2026-10-25-next-program-crashes-after-one-dies-holding-surfaces.md)).
- **The Direct3D probe (V9XD32) checks more of what went wrong this
  release**: triangles in volume through every submit form (T13), the
  program after one that died mid-scene (T14, which fails until the issue
  above is fixed), and memory outside the driver for corruption (T15).
  A fault's dump in `V9XTRACE.INI` now carries the faulting thread's
  registers and stack.
- **Rage 128: the CPU writes the frame buffer write-combined**, as ATI's
  driver does: 49.9 to 241 MB/s, within 1% of ATI's, and DIB drawing,
  blits from system memory and texture uploads with it
  ([record](docs/decisions/2026-10-24-rage128-write-combining.md)). It is
  the first processor memory-type setting this driver makes; `V9X3D OFF`,
  which creates `C:\V9XDIAG\NOWC.TXT`, turns it off. Only the Rage 128
  asks for it.
- **Rage 128: triangles crossing the screen's edge are drawn by the card**
  inside its guard band and cut at the target's edges, instead of being
  clipped by the CPU first.
- **Direct3D's DrawPrimitives2 path is faster on every card**: whole
  indexed lists handed to engines that take them, vertices converted a
  dword at a time, and the code built optimised. On the Rage 128, with
  the parked AGP path, the DirectX 7 and 8 triangle tests gained about a
  third.
- **Indexed triangle strips, fans and line strips sent through
  DrawPrimitives2 are read correctly.** Their start vertex was read as
  the first index, so such a strip failed at the end of the scene or drew
  from the wrong vertices. Found by the Direct3D probe's new culling
  test.
- **Haswell (HD 4600): Tux Racer's sky and its fogged, blended textures
  are drawn** (tester report V9X-YP59WN). OpenGL's `GL_REPLACE` on an RGB
  texture was refused before reaching the chip
  ([issue](docs/issues/2026-10-24-haswell-tux-racer-sky-replace-rgb.md)).
- **Display mode changes no longer stall for about two seconds each on a
  machine with a real serial port**: the driver's serial log waited for
  every byte to be sent.
- **The Rage 128's commands still go to the card through the CPU, and it
  still draws one texture unit.** A faster path that has the card fetch
  commands and vertices from AGP memory, and the card's second texture
  unit with it, were built and measured during this release, then
  parked: with that path 3DMark 2001 SE read its own data files back
  corrupt, and without it two-unit triangles hard-locked the machine.
  The cause of the corruption is not known
  ([issue](docs/issues/2026-10-25-rage128-32mib-map-corrupts.md),
  [two units](docs/decisions/2026-10-24-rage128-two-texture-stages.md)).
  On the Rage Fury Pro 3DMark 2000 scores 1122 (0.28.0: 1105), and
  Half-Life's demo runs at 25 to 35 fps in Direct3D and 19 in OpenGL
  (0.28.0: 34 and 14).
- **The S3, VBE and SiS floppy packages have a third disk**, carrying the
  update checker (`V9XUPD.EXE`), as the ATI and Matrox packages do: the
  shared driver code no longer fits two.

## 0.28.0 - 2026-10-23

- **ATI Rage 128 Pro: Direct3D, OpenGL and Glide in hardware.** Triangles
  are sent to the chip's command engine (the CCE, running Linux's
  MIT-licensed microcode) at 16 and 32 bpp with a 16-bit Z buffer and one
  texture unit, and page flips are done by the chip at the vertical
  blank. On one Rage Fury Pro
  ([Direct3D](docs/decisions/2026-10-23-rage128-direct3d-through-the-cce.md),
  [flips and mipmaps](docs/decisions/2026-10-23-rage128-mip-order-flips-and-a-running-cce.md),
  [OpenGL and Glide](docs/decisions/2026-10-23-rage128-render-interface.md),
  [release checks](docs/decisions/2026-10-23-0.28.0-release-checks-a8u4i5-netbook.md)):
  - every pixel check in the Direct3D probe passes, at 16 and 32 bpp;
  - 3DMark 2000 runs through, scoring 1105 (ATI's own driver: 2404);
  - Half-Life runs its demo at 34 fps in Direct3D and 14 fps in OpenGL
    (ATI's: about 59 and 70), its OpenGL frames watched on the monitor;
  - Diablo II draws through Glide 3 from the title to the town and
    returns to the desktop; the OpenGL, Glide 2 and Glide 3 probes pass.

  What the chip cannot draw exactly (textures the OpenGL driver keeps in
  system memory, for one) is drawn by the CPU into the same frame. GDI is
  still drawn by the CPU, and only 16 of the card's 32 MiB is used. Speed
  is recorded, not yet worked on: every command still goes to the card
  through the CPU.
- **Every package now carries `NOTICES.TXT`**, with the MIT licence of
  the Rage 128 microcode built into `V9XHAL.DLL`.
- **Intel GMA X4500 (G45, `8086:2E22`) and GMA 4500 (Q45, `8086:2E12`):
  a test build, not yet run on either.** The `intel-gma` package now
  binds both and drives them on the GMA X3100's path, with the
  differences their manuals and Linux give: the GTT 2 MiB into the
  register window, and two Direct3D commands in their G4x form. They
  report themselves to Direct3D and OpenGL as "Velocity9x GMA 4500".
  Built from the two surveys attached to issue 3; the first boot on one
  is the first measurement
  ([record](docs/decisions/2026-10-23-g4x-gma4500-from-surveys.md)).

## 0.27.0 - 2026-10-23

- **Opening a DOS window no longer replaces the desktop on the screen with
  a striped text-mode picture.** When Windows creates a DOS window it runs
  the video BIOS's text-mode set inside it, and on Intel graphics that BIOS
  reaches the real display through a port Windows does not intercept. The
  mini-VDD now stops a DOS session that is not full screen from running a
  video mode set at all; the window shows text as before. Measured on the
  GMA 950 netbook and the HD 4600: two DOS windows at once leave the display
  on the desktop and the windows' text correct
  ([decision record](docs/decisions/2026-10-23-a-dos-vm-reprograms-the-gma-through-its-io-bar.md)).
  Every package carries it; other cards were not measured. A DOS program
  that switches to a graphics mode in a window no longer gets that mode.
  Switching a DOS window to full screen still shows text: the skipped mode
  set runs then, at the session's first output. Returning from full screen
  to the desktop still freezes, as before.
- **`intel-gma` binds the HD Graphics 4400 (`8086:041E`)** as an alias
  of the HD 4600: the same Haswell GT2 path. A DOS survey of one such
  desktop shows the HD 4600's BAR layout and VBE framebuffer, with 128 MiB
  of stolen memory. Not run on any machine
  ([decision record](docs/decisions/2026-10-23-haswell-hd4400-041e-alias.md)).
- **`-IoTrace` mini-VDD and `V9XIOTR.EXE`** trap and read out the display
  adapter's own I/O ports as well as the 8514/A file, for the same
  measurement on other chips. `-NoInt10Guard` builds a mini-VDD without the
  guard, for comparison.

## 0.26.1 - 2026-10-23

- **`vbe` package: a framebuffer mapping Windows refuses is retried
  smaller.** On a reporter's HD 3000 laptop the driver stopped at
  `fail-hardware-dpmi-map`: Windows refused to map the package's 16 MB
  framebuffer window, although no mode there needs more than about 4 MB.
  The package now asks again for 8 MB, then for what its largest mode
  needs, and shrinks the DirectDraw memory to match. The other packages
  are unchanged; their mappings cover chip registers and are not shrunk
  ([issue record](docs/issues/2026-10-22-github-13-hd3000-vbe-dpmi-map.md),
  [GitHub issue 13](https://github.com/michaeldale/velocity9x/issues/13)).
  Not tested on any machine: whether the smaller mapping is granted on
  that laptop is unknown.
- **`V9XBOOT.INI` records why a framebuffer mapping failed.** A new
  `DpmiMap=` line gives each size asked for and Windows' error code, or
  `ok`, on every package.

## 0.26.0 - 2026-10-23

- **OpenGL: textures built by `gluBuild2DMipmaps` now draw.** Windows
  98's GLU uploads every mip level it builds as `GL_UNSIGNED_SHORT`, which
  the OpenGL driver refused, so no such texture was ever complete. Tux
  Racer drew its splash and menus as flat colour and white blocks on every
  card, at 16 bpp all along and at 32 bpp since 0.25.0 let it use the
  driver there (before, a 32 bpp desktop gave it Microsoft's software
  OpenGL). Uploads now take `GL_UNSIGNED_SHORT`,
  and `GL_UNPACK_SWAP_BYTES` is honoured. Tux Racer's splash and menu
  match Microsoft's renderer on the HD 4600 and on the software renderer;
  V9XGLP reads as before
  ([issue record](docs/issues/2026-10-23-haswell-tux-racer-untextured-and-quake3-gl-sync.md)).
  A race was not run, and lighting and display lists are still not
  implemented.
- **HD 4600: OpenGL draws no longer wait for the GPU one by one.** Every
  draw outside full-screen exclusive mode waited for the render engine to
  finish it, which only draws onto the visible desktop need; OpenGL never
  uses exclusive mode. Now only draws onto the desktop wait. Quake 3
  `demo001` at 1024x768 x 32: 35.7 to **42.6 fps**, and frames slower
  than 33 ms halved
  ([record](docs/decisions/2026-10-23-haswell-gl-draws-run-on.md)).
  Windowed Direct3D benefits the same way; Half-Life's windowed Direct3D
  was checked by eye. The HD 4000 shares the code and has not run it.
  The GPU's own cost per draw is now the limit (a
  [parked plan](docs/plans/intel-haswell-batch-cost.md)).
- **ATI Rage 128 Pro (`1002:5046`): installs, and DirectDraw fills and
  copies run on its 2D engine.** The ati package now installs on the
  Rage 128 Pro "PF" (Rage Fury Pro / Xpert 2000 Pro), with BIOS modes up
  to 1280x1024 at 8, 16 and 32 bpp
  ([record](docs/decisions/2026-10-22-rage128-ati-baseline-and-tier0.md)).
  - DirectDraw fills and copies, including overlapping copies, are drawn
    by the chip's 2D engine
    ([record](docs/decisions/2026-10-22-rage128-directdraw-on-the-2d-engine.md)).
  - GDI and Direct3D are drawn by the CPU for now.
  - Measured on one card, 32 MiB AGP, of which 16 MiB is used for now.

## 0.25.0 - 2026-10-22

- **OpenGL: `GL_ARB_multitexture`, and Quake 3 draws its lightmaps in one
  pass.** Wherever the driver offered `GL_SGIS_multitexture` (the
  software renderer, the Intel GMA 900/950/3150, GMA X3100, Ironlake,
  HD 4000 and HD 4600, and the ATI Rage Pro), it now offers the ARB
  extension beside it: `glActiveTextureARB`, `glClientActiveTextureARB`,
  the 32 `glMultiTexCoord*ARB` forms, a texture-coordinate array per
  unit, and the ARB queries. Without it, Quake III Arena drew every
  lightmapped surface twice. Quake 3 demo `demo001` at 640x480 x 16:
  - HD 4600: 41.4 to **52.8 fps**
    ([record](docs/decisions/2026-10-22-arb-multitexture-software-engine-and-hd4600.md)).
  - GMA 950: 13.1 to **14.8 fps**
    ([record](docs/decisions/2026-10-22-netbook-arb-multitexture-quake3.md)).

  V9XGLP's new section draws each texture environment through the ARB
  calls, from immediate mode and from both kinds of array draw. On the
  software renderer, the GMA 950 and the HD 4600, every colour equals
  what the SGIS calls draw there, bit for bit.
- **Half-Life now takes the ARB calls** when both extensions are offered,
  where it used SGIS. On the GMA 950 `mwd5` runs 16.2-17.0 fps through
  ARB against 16.0-16.9 through SGIS, the same work drawn
  ([record](docs/decisions/2026-10-22-netbook-hl1-arb-vs-sgis.md)).
  **Quake 2 may switch too** (id's source prefers ARB); it has not been
  run on this version. Nor has the Rage Pro, Gen4 or the HD 4000.
- Unit 1 carries two texture coordinates, s and t, as it did under SGIS.
  A third or fourth coordinate given for it is dropped.

## 0.24.0 - 2026-10-22

- **Intel HD Graphics on Ironlake (Clarkdale, `8086:0042`): new chip.**
  The `intel-gma` package recognises it: the VBE display, DirectDraw fills and
  copies on the render ring, page flips on the plane, and hardware
  Direct3D, OpenGL and Glide on the GMA X3100's engine at 16 and 32 bpp.
  Measured on one Clarkdale desktop.
- **Intel GMA and GMA X3100: a BIOS reporting more video memory than the
  driver maps no longer stops the boot.** A start-up diagnostic read memory
  at the BIOS's figure rather than the 16 MiB the driver maps. Every Gen3
  and Gen4 BIOS measured reports less, so only Ironlake's 128 MiB reached
  it.

- **OpenGL on a 32 bpp desktop.** The OpenGL driver now offers pixel
  formats on a 32 bpp desktop wherever Direct3D draws 32 bpp: the
  software engine, Intel Gen3, Gen4, Haswell and Ivy Bridge, and the
  Millennium II and Mystique. Before, those desktops got Microsoft's
  software OpenGL.
- **HD 4600 and HD 4000: blits now finish before they count as done.**
  The blitter reported each copy finished before its last pixels reached
  memory. Drawing that followed could be overwritten by the end of the
  copy, and Windows could read the frame before. In OpenGL, a front-buffer
  draw made straight after a swap was lost, and at 32 bpp a window read
  back half old.
- **Blits to the visible screen finish before they return while Windows
  may draw there**, on every chip, as draws there already did on the
  Intel parts. Full-screen exclusive programs are unaffected.
- **24-bit depth for OpenGL.** A second pixel format carries a 24-bit Z
  buffer (32-bit on the Millennium II) beside the 16-bit one, at 16 and
  32 bpp. It is measured on the HD 4600, the GMA 950 and the Millennium
  II. Asked for 32 depth bits, as GLQuake asks, Windows' ChoosePixelFormat
  gives the Millennium II its 32-bit format but gave the HD 4600 its
  16-bit one, since the Intel parts' deeper format is 24 bits; a title
  that sets the format itself gets the deeper one.
- **OpenGL: blending by destination alpha now draws.** None of the
  driver's pixel formats has an alpha channel, so OpenGL treats the
  screen's alpha as 1. Blend modes that read it are now drawn that way
  instead of being dropped. In the Quake 3 demo this was a patch of floor
  on the first map drawn without its blend pass (GitHub issue 11),
  measured on the HD 4600.
- **Render interface version 6.** GLIDE2X.DLL, GLIDE3X.DLL and
  ATI3DCIF.DLL from 0.23.0 or earlier no longer work with this driver.
  Replace any copy in a game folder with the one from the package.

## 0.23.0 - 2026-10-21

- **Intel GMA X3100 (GM965, `8086:2A02`): new chip.** The `intel-gma`
  package now recognises the first Gen4 part. On one HP laptop (Core 2 Duo
  T7250) reached through remote help:
  - DirectDraw fills and copies ran on the GMA 950's ring and blitter
    and read back correctly. Gen4 keeps its page table in BAR0 instead
    of a BAR of its own; the driver now finds it there.
  - Hardware Direct3D runs on a new Gen4 engine: its own pixel and setup
    programs and pipeline state. The Direct3D probe passed every check at
    16 and 32 bpp, including texturing, depth and blending. 3DMark 2000's
    default benchmark ran to its score. Draws are queued two deep, so the
    CPU builds one while the GPU runs the last. Mip-mapped textures sample
    every level, with nearest and trilinear filtering between them.
    Colour-keyed textures draw with the key transparent.
  - OpenGL draws on the engine, with hardware textures and two texture
    units (GL_SGIS_multitexture): the OpenGL probe passed every check.
    Z buffers are now placed at a pitch the engine's depth unit accepts;
    an odd window width used to hang it.
  - 16-bit and 24-bit Z buffers, both in the tiled layout the depth unit
    expects, cleared by the 3D engine.
  - Glide runs on the engine: the Glide probe passed all 21 checks, and
    a Glide 3 session opened, drew and closed.
  - Page flips, through Gen4's own plane registers, at the panel's
    refresh, or through the ring when the next buffer sits a multiple of
    128 KiB from the current one.
  - Titles: 3DMark 2000 ran to its score at its default settings and at
    640x480 in 32-bit colour with a 32-bit Z buffer. Quake 2's OpenGL
    renderer ran on the ICD, its lightmaps on the second texture unit
    drawing as the two-pass path does. On the test laptop Quake 2 needs
    `+set s_initsound 0`, or it stops at DirectSound's start.

  Not offered:
  - The alpha test, or a colour key, together with depth writes. That
    combination hung the 3D engine; such a draw falls back to software.
  - Flips through the ring for every frame. Placing the flip chain on
    128 KiB boundaries made 3DMark 2000 show half-drawn frames; most
    flips stay register writes.

- **Intel HD Graphics 4000 (Ivy Bridge, `8086:0162`): new chip.** The
  `intel-gma` package now recognises it. It was tested on one MSI B75MA-P45
  desktop with an i5-3570K, reached through remote help.
  DirectDraw fills and copies run on the blitter ring, the same way as on
  the HD 4600, and read back correctly in 256 colours, 16-bit and
  32-bit colour. Ivy Bridge wakes its graphics core differently from
  Haswell, and the driver now does it the Ivy Bridge way. DirectDraw
  page flips move the display at the monitor's refresh. Ivy Bridge pans
  through a different register from Haswell, so a back buffer that does
  not start on a 4 KiB boundary (800x600 in 16-bit colour) needed its own
  path. Hardware Direct3D runs on the render engine, sharing the HD
  4600's with Ivy Bridge's own state words and the extra pipeline
  flushes Ivy Bridge needs. The Direct3D probe passed every check at 16
  and 32-bit colour and with a 24-bit Z buffer, and 3DMark 2000's
  default benchmark ran to its score. The OpenGL and Glide probes pass
  as on the HD 4600. Before this, the generic VESA package ran it at up
  to 1920x1440.

- **V9XTRACE no longer hangs on a reused snapshot.** Once all eight
  snapshot names were taken, a run that reused one whose section had
  grown past 32 KiB never returned, and the file kept its old contents.
  The reused file is now emptied first.

## 0.22.0 - 2026-10-20

- **Intel GMA 3150 (Pineview, `8086:A011`): new chip.** The `intel-gma`
  package now recognises the Atom N4xx/N5xx netbook GPU with the GMA 950's
  Gen3 engine. On one Lenovo (Atom N455) reached through remote help,
  the following were measured:
  - DirectDraw on the blitter, with page flips;
  - Direct3D on the engine at 16 and 32 bpp with 16-bit depth, passing
    the same probe checks as the GMA 950;
  - the OpenGL probe, including two texture units, and the Glide 2 probe;
  - the panel's native 1024x600, through its video BIOS.

  3DMark 2000 runs at 1024x600x16 with no draw refused (755 3DMarks; its
  default 1024x768x32 needs 16 MB and is refused). Its second PCI function (`A012`) is left
  alone. Desktop parts (`A001`) are not recognised
  ([plan](docs/plans/intel-pineview-gma3150.md),
  [first run](docs/decisions/2026-10-20-pineview-tommo33-gen3-first-run.md),
  [tier-0](docs/decisions/2026-10-20-pineview-tommo33-tier0.md)).
  - Two changes were needed. First, the Gen3 command ring now sits where
    the video-memory heap ends, worked out from what the video BIOS
    reports. Before, it sat at a fixed place that fit only parts
    reporting the GMA 950's figure, and the GMA 3150 reports more. This
    is shared code: every Gen3 chip runs it. It has been measured on the
    GMA 3150 and on a tester's GMA 900, not yet on the GMA 950
    ([GMA 900 record](docs/decisions/2026-10-20-gma900-tommo33-949fc64b.md)).
  - Second, the driver does not write the GMA 950's display watermark
    register on the GMA 3150, whose watermarks are elsewhere.
- **Intel Gen3: the OpenGL renderer string names the chip.** It said "GMA
  950" on every Gen3 part except the GMA 900; the GMA 3150 now reads
  "Velocity9x GMA 3150".

- **Intel HD 4600 (Haswell): video memory beyond 16 MiB.** The
  DirectDraw heap stopped at 16 MiB on every HD 4600. It now runs up to
  the engine's reserve, which the driver places at the top of the stolen
  memory the CPU can write. It reads that top from the chip. On the
  i5-4570 (32 MiB stolen) the heap ends at 30.8 MiB, and 3DMark 2001 SE
  turned away no mipmapped texture for room, where it had turned away
  7,366. A board whose layout the driver does not understand keeps the
  old 16 MiB heap, and `HeapLayout=` in `V9XHW.INI` says why
  ([plan](docs/plans/intel-haswell-heap-beyond-16-mib.md),
  [stolen memory](docs/decisions/2026-10-20-haswell-stolen-layout.md),
  [result](docs/decisions/2026-10-20-haswell-heap-to-31-mib.md)).
- **Intel HD 4600: 32-bit textures.** Direct3D textures can be ARGB8888
  and XRGB8888 as well as 16-bit, so 3DMark 2001 SE now runs with its
  32-bit textures
  ([record](docs/decisions/2026-10-20-haswell-32bit-textures-and-flip-wait.md)).
- **Intel HD 4600: no more half-drawn frames in 3DMark 2001 SE.** A
  frame could be drawn, or cleared, into the buffer the screen was still
  showing, because a flip takes effect only at the next vertical blank.
  Direct3D draws and DirectDraw engine clears now wait for it. In an OBS
  recording of the whole benchmark, no half-drawn frame was seen, against
  20 in 2 seconds of Lobby before. The clear's wait is in code every chip
  shares; it has been measured on the HD 4600 only
  ([record](docs/decisions/2026-10-20-haswell-32bit-textures-and-flip-wait.md),
  [issue](docs/issues/2026-10-20-haswell-3dmark2001se-flicker.md)).

## 0.21.0 - 2026-10-20

- **Intel HD 4600 (Haswell): Direct3D no longer waits for each draw.**
  Every draw used to wait for the GPU to finish it before returning,
  nearly half of each batch's time on the i5-4570. Now one draw is left
  running while the next is built. A draw still waits while GDI may be
  drawing on the screen (outside exclusive mode, or after a flip back to
  GDI). Measured on the i5-4570 with DirectX 7: 3DMark 2000 from 157 to
  112 µs a batch, and Half-Life's mwd5 timedemo from 60.5 fps to 79.3 fps
  ([plan](docs/plans/intel-haswell-pipelined-submission.md),
  [wait split](docs/decisions/2026-10-20-haswell-pipelined-phase0-wait-split.md),
  [first build](docs/decisions/2026-10-20-haswell-pipelined-phase3-deferred-wait.md),
  [the GDI rule](docs/decisions/2026-10-20-haswell-pipelined-gdi-rule.md)).
  - DirectDraw's Flip, Lock and Blt now wait for draws as well as blits.
  - Turning the engine off at Disable waits, bounded, for the last draw
    to finish.
- **Intel HD 4600: draws with both specular and fog are drawn.** Their
  shader did not fit the space the driver gave it, so every such draw
  was refused and left a hole. That was the holes in a tester's
  3DMark 2001 SE run (report V9X-D9VZS6). 3DMark 2001 SE now runs with
  no refused draw
  ([record](docs/decisions/2026-10-20-haswell-kernel-slots-768.md),
  [issue](docs/issues/2026-10-20-haswell-3dmark2001se-artifacts-field.md)).
- **Direct3D 8 games: the texture coordinate set a stage asks for is
  used.** The driver always took a vertex's first coordinate set. When a
  game asked for another one, typically a lightmap pass, textures were
  sampled with the wrong coordinates. In 3DMark 2001 SE this drew the
  Lobby's walls and floors and Dragothic's buildings as a mosaic of
  wrong texels. The fix is in the shared Direct3D core, so it applies to
  every chip's DirectX 8 path. Seen on the HD 4600, and on a tester's
  GMA 900 (915GM), whose Lobby frame draws correctly
  ([issue](docs/issues/2026-10-20-haswell-3dmark2001se-artifacts-field.md),
  [GMA 900 record](docs/decisions/2026-10-20-gma900-tommo33-0.21.0.md)).
- **Intel HD 4600: refused Direct3D batches say why** in V9XTRACE
  snapshots (`M64Policy11` to `M64Policy19`, with the failing texture
  in `MgaTexRefusedLast*`).
- Known limits on the HD 4600, unchanged:
  - Direct3D textures are 16-bit only, so 3DMark 2001 SE marks its result
    as not run at default settings.
  - Video memory is capped at 16 MiB.
  - In 3DMark 2001 SE, one vertex-shader scene is cut by a diagonal edge.

  The first two are in [STATUS.md](docs/STATUS.md)'s open work.
- Known limits on the GMA 900, 950 and other Gen3 chips, found in
  testing for this release:
  - With 8 MiB of stolen memory the Direct3D heap is about 6 MB, so
    3DMark 2001 SE's default 1024x768 at 32-bit colour fails for video
    memory. It runs at 16-bit colour.
  - In 3DMark 2001 SE's Car Chase and Lobby, some Direct3D batches are
    refused for a vertex the draw path does not accept. They are retried
    one draw at a time, so how much geometry is lost is not known
    ([record](docs/decisions/2026-10-20-gma900-tommo33-0.21.0.md)).
- Tested for this release: the HD 4600 (i5-4570), a tester's GMA 900
  (915GM) and the Millennium II, whose probes match 0.20.0
  ([record](docs/decisions/2026-10-20-mga2164w-0.21.0.md)). The other
  families were built and host-tested but not run on hardware.

## 0.20.0 - 2026-10-19

- **Direct3D at 32 bpp, and 24-bit depth buffers.** Until now every
  Direct3D engine drew only at 16 bpp, so a 32 bpp desktop got no
  hardware device and games fell back to Microsoft's software renderer
  ([plan](docs/plans/32bpp-acceleration-and-3d.md)).
  - **Intel GMA 950/900 (Gen3):** Direct3D renders at 32 bpp on the
    engine. Flat colour, Gouraud shading, depth, textures and alpha
    blending match their references on the netbook. A 24-bit depth buffer
    is offered beside the 16-bit one, at 16 and 32 bpp
    ([32 bpp](docs/decisions/2026-10-18-gen3-direct3d-at-32-bpp.md),
    [24-bit depth](docs/decisions/2026-10-18-gen3-24-bit-depth.md),
    [textures and blending](docs/decisions/2026-10-18-gen3-textured-and-blended-at-32-bpp.md)).
  - **Intel HD 4600 (Haswell):** the same, with the 24-bit depth buffer in
    the chip's tiled layout, measured on the i5-4570
    ([32 bpp](docs/decisions/2026-10-18-haswell-direct3d-at-32-bpp.md),
    [24-bit depth](docs/decisions/2026-10-18-haswell-24-bit-depth.md)).
  - **Matrox Millennium II (MGA-2164W):** Direct3D renders at 32 bpp on
    the engine, and a 32-bit depth buffer is offered beside the 16-bit one,
    at 16 and 32 bpp. Measured on A8U4I5. A depth buffer whose size differs
    from the desktop's (16-bit at 32 bpp, or 32-bit at 16 bpp) is cleared
    by the CPU
    ([record](docs/decisions/2026-10-18-mga2164w-direct3d-at-32-bpp.md)).
  - **Software Direct3D** (Direct3D set to software on the settings page)
    renders at 32 bpp, with a 16-bit depth buffer
    ([record](docs/decisions/2026-10-18-software-direct3d-at-32-bpp.md)).
  - The other chips' Direct3D engines still draw at 16 bpp only, as before.
  - **3D WinBench 98** asks for a 16-bit depth buffer even when 32 is
    offered, so its Z accuracy tests still fail as in 0.19.0. It now runs
    at 640x480x32 on the GMA 950's hardware
    ([record](docs/decisions/2026-10-18-3d-winbench-98-z-accuracy-with-z24-offered.md)).
- **OpenGL and Glide draw on the Matrox Millennium II.** Before, every
  OpenGL and Glide triangle was refused on this card and nothing
  appeared. They are now drawn by the CPU into the card's surfaces, as on
  the GMA 950, after the two were measured to agree in one frame. The
  OpenGL and Glide probes pass at 16 bpp. Glide now resends a texture
  the card refuses as a CPU copy, as the OpenGL driver already did. What
  the card draws exactly (untextured or point-sampled triangles, with
  scissor and write masks) it now draws itself. Filtered textures are
  drawn point-sampled, and blending as Direct3D draws it on this card (a
  screen-door pattern), so a surface's passes stay on the card.
  Textures DirectDraw takes back (after Half-Life's Multiplayer menu) are
  made again. OpenGL textures whose alpha is fully on or off, such as
  Half-Life's fences, are converted for the card rather than drawn by the
  CPU, so their holes no longer come out solid
  ([plan](docs/plans/matrox-mga2164w-render-interface.md),
  [engine](docs/decisions/2026-10-18-mga2164w-explicit-draws-on-the-engine.md),
  [fallback](docs/decisions/2026-10-18-mga2164w-software-fallback.md),
  [Glide](docs/decisions/2026-10-18-glide-cpu-copy-retry.md)).
- **Matrox Millennium II: triangles that start on an empty row draw
  right.** The Direct3D setup started a trapezoid at its first row even
  when that row had no pixel, so its depth and colour were extrapolated
  from outside the triangle. That shifted the depth of every pixel after
  it, or refused the whole triangle. It now starts at the first row that
  has a pixel
  ([record](docs/decisions/2026-10-18-mga2164w-direct3d-at-32-bpp.md)).
- **Matrox: the engine's register window is found by the BAR's
  prefetchable bit**, not by a fixed order per chip, so that the Mystique
  and Mystique 220, which order their BARs oppositely, bind with one rule.
  Measured on a Millennium II and the Mystique. The original Millennium
  (MGA-2064W) has run it only in 86Box, where its old order is the
  fallback
  ([record](docs/decisions/2026-10-18-mga-control-bar-from-the-prefetch-bit.md)).
- **Matrox Mystique (PCI 102B:051A) joins the matrox family**, with
  DirectDraw, GDI, Direct3D, OpenGL and Glide on the card's engine.
  Measured on a revision 02 card (an MGA-1064SG, 4 MiB) in A8U4I5
  ([plan](docs/plans/matrox-mystique.md)).
  - Mode setting by the card's BIOS: 14 modes up to 1600x1200 at 16 bpp
    and 1024x768 at 32 bpp, all switching cleanly
    ([record](docs/decisions/2026-10-19-mystique-phase1-cpu-only-enable-ok.md)).
  - The 2D engine draws DirectDraw and GDI fills, copies and text, at
    8, 16 and 32 bpp. Page flips were watched on the monitor
    ([record](docs/decisions/2026-10-19-mystique-drawing-engine.md)).
  - Direct3D on the Millennium II's 3D engine, which this card shares,
    with a 16-bit depth buffer only: the Mystique has no 32-bit one. The
    Direct3D probe matches the Millennium II's results check for check
    ([interface](docs/decisions/2026-10-19-mystique-texture-interface.md),
    [Direct3D](docs/decisions/2026-10-19-mystique-direct3d.md)).
  - OpenGL and Glide probes read as on the Millennium II
    ([record](docs/decisions/2026-10-19-mystique-opengl-glide.md)).
    Half-Life's mwd5 timedemo runs at about 6.5 fps in OpenGL and 9.2 fps
    in Direct3D, nearly all of it on the card; under OpenGL its textures
    outgrow 4 MiB and some frames fall back to the CPU
    ([record](docs/decisions/2026-10-19-mystique-half-life.md)).
  - ARGB4444 textures are not supported here either: the format draws
    garbage, as on the Millennium II.
  - The Mystique 220 (MGA-1164SG), which shares the PCI id, has its
    control and framebuffer BARs the other way round. The driver picks
    them by the prefetchable bit, so it should bind, but no 1164SG has
    run it.
- **DirectDraw fills and copies at 32 bpp on two more engines.**
  - **Intel GMA 950/900:** on the blitter, every pixel matching a CPU
    reference at 8, 16 and 32 bpp
    ([record](docs/decisions/2026-10-18-gen3-blits-at-32-bpp.md)).
  - **S3 Trio64:** done the way S3's own drivers do it. Measured in 86Box
    only; a real Trio64 has not run it yet
    ([record](docs/decisions/2026-10-18-trio64-blits-at-32-bpp-on-86box.md)).
- **Survey: a VBE mode list in RAM is no longer called a TSR.**
  `parse-vga-survey.ps1` said VBE came from "a TSR or a shadow copy"
  whenever the mode list was outside the ROM. Most VBE 2.0+ BIOSes build
  the list in the caller's buffer, so 8 of 10 reports received
  2026-10-17/18 were misread. V9XSURV now records `InfoBlockPointer`, the
  buffer's address, and the parser decides from that, then from the
  INT 10h vector, and otherwise says it cannot tell
  ([spec](docs/specifications/vga-survey.md)).
- **Known limits:**
  - The OpenGL ICD, Glide and 3DCIF still need a 16 bpp mode.
  - No game has been run that asks for a 32-bit depth buffer.
  - Desktop (GDI) drawing on the Trio64 still uses the CPU at 32 bpp.
  - On the Millennium II, Half-Life's Multiplayer menu draws corrupted
    while the game runs in OpenGL; Direct3D is clean
    ([issue](docs/issues/2026-10-19-mga2164w-hl-gl-multiplayer-menu-corrupt.md)).
    Not checked on the Mystique.
  - Some triangles the Matrox setup cannot split are refused and not
    drawn (a few thousand in a Half-Life timedemo).

## 0.19.0 - 2026-10-18

- **Intel HD Graphics 4600 (Haswell, `8086:0412`) joins the `intel-gma`
  family, with DirectDraw, Direct3D, OpenGL and Glide on the chip's own
  engines.** Measured on an i5-4570; other Haswell parts are not
  recognised yet.
  - **DirectDraw:** fills and copies run on the chip's blitter. Every
    pixel matches a CPU reference at 8, 16 and 32 bpp, including across
    mode switches
    ([record](docs/decisions/2026-10-17-haswell-phase-b2-directdraw-on-bcs.md)).
  - **Page flips:** a flip takes effect at the display's blank, so a
    triple-buffered game shows only finished frames. 3DMark 99 runs
    without flicker
    ([record](docs/decisions/2026-10-17-haswell-phase-f3-flips.md)).
  - **Direct3D:** draws run on the render engine at 16 bpp, with 16-bit Z
    buffers and every comparison
    ([record](docs/decisions/2026-10-17-haswell-phase-f2a-direct3d-engine.md),
    [depth](docs/decisions/2026-10-17-haswell-phase-f2b-depth.md)).
    Half-Life's `timedemo mwd5` at 640x480 runs at 59.2 fps, against
    41.3 on the GMA 950
    ([record](docs/decisions/2026-10-18-haswell-batch-cost-uncached-kernel-build.md)).
  - **OpenGL:** the ICD draws on the same engine:
    - textures, the write mask and the scissor;
    - two texture units, so `GL_SGIS_multitexture` is offered and
      lightmaps take one pass;
    - mipmaps.

    Half-Life `-gl` runs full screen at 67.5 fps, against 16.8 on the
    GMA 950 and 61.3 with one texture unit
    ([step 2](docs/decisions/2026-10-18-haswell-render-interface-step2.md),
    [two units](docs/decisions/2026-10-18-haswell-render-interface-step4.md),
    [mipmaps](docs/decisions/2026-10-18-haswell-mipmaps.md)).
  - **Mipmaps:** Direct3D and OpenGL both sample every level of a mip
    chain.
  - **Glide:** the Glide 2 probe passes all its checks on the engine, and
    a Glide 3 session opens and closes. No Glide game has been run on
    this chip
    ([record](docs/decisions/2026-10-18-haswell-glide-3dcif-probes.md)).
  - **Known limits:**
    - 3D runs at 16 bpp only.
    - A program that locks a Z buffer reads the chip's tiled layout, not
      rows.
    - Each batch of triangles costs about 65 µs to submit, which limits
      draw-heavy scenes such as 3DMark 99's Game 2
      ([issue](docs/issues/2026-10-17-haswell-3dmark99-flicker-and-game2.md)).
    - Half-Life refused full-screen OpenGL twice before it ran there.
      This was not investigated.
  - **3DCIF is not supported on this chip in 0.19.0.** Draws that use a
    depth buffer are refused, so the SDK demos draw only partly, and
    Laputa hangs after its first frame
    ([record](docs/decisions/2026-10-18-haswell-glide-3dcif-probes.md)).

- **The GMA 950 is unchanged by the HD 4600 work.** The same `intel-gma`
  package installs on it through Have Disk, and its probes lose no
  check. Half-Life's mwd5 runs at 46.0 fps in Direct3D and 20.8 in
  OpenGL ([record](docs/decisions/2026-10-18-netbook-gma950-0.19.0.md)).
  An emulated Trio64 also installs 0.19.0 over 0.18.5 without losing a
  check ([record](docs/decisions/2026-10-18-86box-trio64-0.19.0-install.md)).

## 0.18.5 - 2026-10-16

- **3DCIF: Assault Rigs and Wipeout draw their textures.** Early 3DCIF
  titles describe a texture in a 68-byte structure without a palette
  field, and the DLL refused every one, so Assault Rigs for 3D Rage drew
  plain white and Wipeout stopped with error boxes (report V9X-AQTFNK).
  Those textures are now accepted. Measured on the Rage XL: menus and
  levels textured, nothing refused
  ([record](docs/decisions/2026-10-16-3dcif-early-tmap-68-bytes.md)).

- **3DCIF draws lines.** Line lists and strips are drawn as two triangles
  a pixel wide, as the Glide wrapper draws them. Assault Rigs draws parts
  of its scenes with lines; 50,097 were skipped in one session on the
  Rage XL, and none are now.

- **3DCIF: keyed and masked textures are no longer refused on the Rage
  Pro class.** With blending off, the chroma key and the alpha mask now
  test the texel's alpha alone, since nothing else reads the alpha.
  They tested texel alpha times vertex alpha, which the Mach64 refuses:
  a tester's Tomb Raider lost 30-65% of its triangles and Formula 1
  over half. Measured on the Rage XL: Formula 1's demo race draws
  textured, with 3% refused (blended, masked draws, a known gap). Tomb
  Raider has not been run here
  ([issue](docs/issues/2026-10-16-3dcif-games-on-a-testers-rage-pro.md)).

- **ATI: every 16 bpp mode runs 5:5:5 under hardware Direct3D.** The
  Rage BIOS gives its 400x300, 512x384, 320x240 and 640x350 modes its
  own numbers, and the driver only knew the 15 bpp twins of the VESA
  modes. Those modes stayed 5:6:5, which ATI titles do not expect:
  Wipeout's 512x384 title backdrop was noise. The twin is now taken from
  the BIOS's own mode list. Measured on the Rage XL: Wipeout's title
  draws correctly
  ([record](docs/decisions/2026-10-16-ati-555-siblings-are-in-the-bios-list.md)).

- **Send report includes `V9XCIF.LOG`**, the log of ATI3DCIF.DLL. A
  report of a 3DCIF title, such as the Cubes demo clearing blue rather
  than grey, needs its line saying whether the desktop runs 5:6:5.

## 0.18.4 - 2026-10-15

- **Fixed: a dot pattern and "bleed through" in 3D on some GMA 900s.**
  Every Direct3D, OpenGL and Glide frame could show a fine regular
  pattern, with the desktop or an earlier frame showing between the
  dots. In each 4x4 block of pixels only six were drawn. The driver
  never set the 3D engine's polygon stipple, so it drew with whatever
  stipple the chip held at power-on; on the reporter's GMA 900 that was
  switched on. Every batch now turns it off, as Mesa and the X.org
  driver do. A test build that switched stipple on reproduced the
  pattern exactly on the GMA 950 netbook, and with the fix Carmageddon
  II and Half-Life draw as before there
  ([issue #7](https://github.com/michaeldale/velocity9x/issues/7)).
  Not yet confirmed on the reporter's GMA 900.

## 0.18.3 - 2026-10-15

- **Fixed: GMA 950 boards that display on pipe A hard-locked at the first
  page flip.** On a 945 with its picture on pipe A and pipe B switched
  off - an embedded board driving only a VGA monitor - any full-screen
  program that page-flips (Carmageddon II's intro video was the report)
  froze the machine at its first flip, and so did "Send report..." after
  a game. The driver and `V9XTRACE` read the
  scanline and frame counters of pipe B by name, and reading those on a
  disabled pipe locks this chip. Both now read only the live pipe.
  Reproduced and verified on the GMA 950 netbook with its display moved
  to pipe A: Carmageddon II ran 1,395 flips and a mid-game `V9XTRACE`
  returned, where every earlier build locked
  ([issue #6](https://github.com/michaeldale/velocity9x/issues/6),
  [record](docs/decisions/2026-10-15-a-disabled-pipes-counters-hang-the-945.md)).
  Laptops on their own panel (pipe B) were not affected. Not yet
  confirmed on the reporter's board.

## 0.18.2 - 2026-10-15

- **Fixed: Carmageddon II's HUD panels drew red in Glide.** The game
  draws them under the Glide 2 colour preset ITRGB_DELTA0, which takes
  its colour from `grConstantColorValue4` and not from the vertices. The
  Glide DLL read the vertices, which the game never fills in. The panels
  now draw as the dark translucent bars the game intends. Measured on
  the GMA 950 netbook
  ([issue #5](https://github.com/michaeldale/velocity9x/issues/5)).
- **Checked: the updater, end to end.** The 86Box Mach64 VT2, on the
  released 0.18.0, took 0.18.1 through Check for updates; all eight
  installed files equal the package by hash.

## 0.18.1 - 2026-10-15

- **New: Direct3D table fog.** Games that fog by distance
  (FOGTABLEMODE) now get fog on the Rage XL and the rest of the Rage Pro
  class, the Rage IIC, the GMA 950 and the SiS 6326. No card here has a
  fog table, so the driver works out the fog at each vertex. Measured on
  the Rage XL and the GMA 950; Thief II's fog uses it. Not on the ViRGE,
  which has no hardware fog.
- **Fixed: fogged see-through surfaces vanished on ATI cards.** The
  Rage chips cannot fog and blend in one pass, and such draws were
  dropped. They are now drawn without the fog. Thief II's lighting
  pass is one of them, and the game drew unlit without it. On the
  Rage Pro class a fogged multiply, such as that lightmap pass, is now
  fogged correctly through the texture unit instead.
- **New: transparent (colour-keyed) textures on the Rage XL and the
  Rage Pro class.** Keyed draws were dropped; they now use the chip's
  own colour compare. Measured with 16-bit textures with and without
  alpha.
- **New: brightness (gamma) on ATI cards.** Games' brightness sliders,
  and DirectDraw's gamma control, now work on the Rage family. Measured
  with Thief II on the Rage XL. Not on the Mach64 VT2/VT3/VT4, which
  have no register window; other families do not offer gamma yet.
- **Known:** in Thief II on the Rage XL a floor can show through the
  floor
  ([issue](docs/issues/2026-10-14-thief2-floor-visible-through-floor-rage-xl.md)).
- **Diagnostics:** `C:\V9XDIAG\V9XESC.INI` lists escapes the driver
  does not answer, and gamma ramps it was given; `V9XTRACE` reports
  table-fog and colour-key counts.

## 0.18.0 - 2026-10-14

0.17.1 was never released; its changes are in this version.

- **New: ATI3DCIF.DLL, ATI's 3D Rage interface (3DCIF).** Games and
  demos written for ATI Rage cards load ATI3DCIF.DLL to draw. ATI's own
  copy talks to ATI's driver and cannot run on Velocity9x. Ours draws
  through the same engine as Direct3D, OpenGL and Glide. Every package
  installs it to SYSTEM, replacing any copy already there.
  - **Measured:** all eight of ATI's SDK 4.1 demos draw and exit
    cleanly (Cubes, ATi-3D, Pixie, Fairy, Laputa, and the Knight DEMO,
    MORPH and VQ) on the Rage IIC, the Rage XL and the Intel GMA 950.
    Stock 3DCIF never supported the Rage XL PCI or the GMA 950.
  - **VQ-compressed textures** are decoded; their codebook is RGB565.
  - **Textures** too large for the engine, or for its free memory, are
    drawn a level smaller.
  - **Not drawn:** on both ATI engines, two keyed, blended sprites a
    frame in Pixie, Fairy and Laputa, which need texel times vertex
    alpha. The GMA 950 draws them.
  - **Not yet:** mipmaps (level 0 only), the Rage Pro's tiled texture
    layout, meshes, TLVERTEX vertices, lines and points.
  - **On the GMA 950:** some flicker, and some demos run too fast.
  - **No game has been run yet,** only the SDK demos. A game that
    carries its own ATI3DCIF.DLL in its folder loads that first; rename
    it.

  [Census](docs/decisions/2026-10-14-3dcif-demo-census.md),
  [VQ](docs/decisions/2026-10-14-3dcif-vq-textures.md),
  [Rage XL](docs/probe/a8u4i5-rage-xl-3dcif-2026-10-14/README.md),
  [GMA 950](docs/probe/netbook-gma950-3dcif-2026-10-14/README.md).

- **ATI cards with hardware Direct3D run 16 bits as 5:5:5**, as ATI's
  own driver does and as titles written for ATI cards assume. That
  covers the Rage IIC and the Rage Pro class: Rage Pro, XL and
  Mobility. Their 16 bpp desktops change layout; `[Velocity9x]
  HighColor=16` in SYSTEM.INI keeps 5:6:5. Both engines' Direct3D draws
  into either layout. Two changes were needed:
  - The mini-VDD now keeps the 15 bpp modes an ATI BIOS reports. They
    were dropped before, so a 555 mode set failed.
  - Both 3D engines draw into 1555 targets as well as 565.

  Textures created without a pixel format, which take the desktop's
  5:5:5, now draw. Glide opens on a 5:5:5 desktop and converts the 565
  frame buffer a game reads and writes. ATI3DCIF.DLL logs once when the
  desktop is 5:6:5, since titles written for ATI then show wrong colours.
  Measured on the Rage IIC and the Rage XL; the Mobility follows by
  design and has not booted it.
  [Desktop](docs/decisions/2026-10-14-rage-iic-555-desktop.md),
  [3D](docs/decisions/2026-10-14-rage-iic-draws-1555-targets.md),
  [textures and Glide](docs/decisions/2026-10-14-rage-iic-555-textures-and-glide.md),
  [Rage XL](docs/decisions/2026-10-14-rage-xl-555-desktop.md).
  Open: the Rage IIC blends one step low into 5:5:5
  ([issue](docs/issues/2026-10-14-rage-iic-blend-one-step-low-at-555.md)).

- **The settings page's 16-bit colour layout choices describe every
  card.** They said what the S3 ViRGE does. Now they read "Automatic
  (the 3D engine's layout)", "5:6:5 - 64 greens; ATI 3DCIF games
  miscolour" and "5:5:5 - S3 ViRGE 3D and ATI 3DCIF games".

- **Send report includes `INTELMM.TXT`** on Intel machines. GitHub
  issue 6 needed the live display pipe it records
  ([issue](docs/issues/2026-10-14-github-6-gma950-embedded-hard-lock-on-3d.md)).
  No report has yet been seen to carry it.

- **The floppies are two disks a family.** Disk 1 holds everything the
  install reads; disk 2 holds the test tools, `V9XDDP.EXE` included,
  which no single disk had room for. Copy both into one folder.

## 0.17.0 - 2026-10-13

0.16.1 was never released; its changes are in this version.

- **A new family: 3dfx VSA-100, the Voodoo4.** The `3dfx` package
  drives the Voodoo4 4500 at 640x480, 800x600 and 1024x768 in 8 and 16
  bpp. Video memory is read from the chip's straps (32 MiB less a page),
  because the BIOS's VBE reports half of it. DirectDraw and GDI fill
  and copy run on the 2D engine (`V9XGDI /accel` PASS at 8 and 16 bpp).
  Measured on a Voodoo4 4500 PCI in A8U4I5, and an AGP 4500 before it.
  A Voodoo5 binds to the same id but is untested; Velocity9x uses one
  chip.
  [Tier-0](docs/decisions/2026-10-11-voodoo4-runs-velocity9x-at-tier-0-and-its-vbe-reports-half-its-memory.md),
  [GDI](docs/decisions/2026-10-11-voodoo4-gdi-fill-and-copy-on-the-engine.md).

- **3dfx's own Glide runs on Velocity9x.** The 3dfx package ships no
  Glide; the card keeps 3dfx's `GLIDE2X.DLL` and `GLIDE3X.DLL`. The
  driver answers the requests 3dfx's Glide sends a display driver before
  it takes the card (QUERYDEVNODE and EXT_HWC), withholds the engine
  from GDI and DirectDraw while Glide holds it, and takes it back after.
  The desktop moves to 15 MiB, above the memory and command FIFO Glide
  uses, and the mode set no longer clears video memory.
  - Diablo II, Rollcage and the Need for Speed II SE demo draw and exit
    cleanly to a working desktop.
  - A Glide game that crashes before closing Glide is untested.
  [Decision](docs/decisions/2026-10-12-glide-games-run-on-3dfx-glide-and-exit-cleanly.md).

- **Hardware Direct3D and OpenGL on the Voodoo4.** The 3D engine draws
  what follows; fog, specular, trilinear, 32-bit colour, the second
  texture unit and hardware flip are refused or not used.
  - Gouraud shading and a 16-bit Z buffer with all eight compares.
  - Alpha blending and the alpha test.
  - 565, 1555 and 4444 textures up to 256 a side, including rectangles
    to 8:1.
  - Mipmaps at Direct3D's nearest level, and bilinear filtering.

  Pixel centres follow each API's rules, measured texel by texel against
  3dfx's driver. Half-Life `timedemo mwd5` at 640x480:

  | Renderer | fps |
  |---|---|
  | Direct3D, Velocity9x | 25.7 |
  | Direct3D, 3dfx's driver | 58.9 (possibly held to a 60 Hz vsync) |
  | OpenGL, Velocity9x | 12.5 |

  Quake 2's `timerefresh` on the demo map: 20.7 fps.
  [Direct3D](docs/decisions/2026-10-12-voodoo4-direct3d-engine-passes-v9xddp-core.md),
  [mipmaps](docs/decisions/2026-10-13-voodoo4-mipmaps-and-direct3d-pixel-centres.md),
  [OpenGL](docs/decisions/2026-10-13-voodoo4-opengl-and-subpixel-correction.md).

- **Direct3D draws on Direct3D's pixel centres on the GMA 950 and 900
  and in software Direct3D.** Direct3D puts a pixel's centre on its whole
  coordinate; these engines sample half a pixel further on, so point-
  sampled textures drawn one texel to a pixel, such as a game's text,
  read the next texel along. Direct3D's vertices now move by half a
  pixel for the engines that sample that way, which each engine
  declares. The software engine's last column and row are no longer
  dropped. Measured texel by texel on the GMA 950 and the Voodoo4. The
  ViRGE samples at Direct3D's own centres and is unchanged, as are the
  Millennium II, SiS 6326, Mach64 and Rage IIC, which have not been
  measured.
  [Decision](docs/decisions/2026-10-13-direct3d-pixel-centres-per-engine.md).

- **Carmageddon II's menus have their backgrounds.** The game paints
  each menu's backdrop straight into the frame buffer, then clears only
  the depth buffer with colour writes masked by `grColorMask`. The Glide
  DLLs ignored that mask, so the clear painted the backdrop black.
  `grColorMask` now masks colour for clears and triangles in both
  `GLIDE2X.DLL` and `GLIDE3X.DLL`, and the depth-only clear stays on the
  3D engine.

- **Drawing to the front buffer of a flip chain works.** The HAL refused
  any primary surface that was not at the start of video memory, but
  flipping moves the front buffer, so with three buffers two flips in
  three left it elsewhere. Glide clears after `grRenderBuffer` selected
  the front buffer were refused; Carmageddon II's startup clears now all
  run.

- **Reports say how a game ended.** When a program first uses the HAL,
  the driver now records how it ends: the exit code and the code address
  that called `ExitProcess` or `TerminateProcess`, any message box's
  caption and text, a fault's address, and whether the process exited or
  only unloaded the driver. Each record also keeps the memory Windows
  reported to the program. A game that installs its own fault handler no
  longer removes the driver's; both run. `V9XTRACE` writes these as the
  `Watch*` keys, and the Glide logs say whether the process was exiting
  when Glide detached. Prompted by Carmageddon II reports that ended with
  nothing recorded
  ([issue](docs/issues/2026-10-10-carmageddon2-exits-after-intro-gma900.md)).

- **Diagnostics.**
  - `V9XMSW /set` keeps its verdict. It exited without flushing its
    results, so a switch could read back as INCOMPLETE.
  - `V9XDDP` and `V9XGLP` gain a texel-phase test: a texture drawn one
    texel to a pixel, recording which texel each pixel took.

## 0.16.0 - 2026-10-11

0.15.1 was never released; its changes are in this version.

- **Hardware Direct3D on the Matrox Millennium II (MGA-2164W).** The
  2164W's 3D engine now draws Direct3D: Gouraud shading, a 16-bit Z
  buffer with all eight compares, perspective-correct 565 and 1555
  textures, decal, modulate and copy. Matrox's public specifications
  omit the texture engine, so every register was measured on A8U4I5's
  card with a new probe (`MGA2D.EXE /tri`, `/depth`, `/tex`) before the
  driver used it. Against Matrox's own driver 4.33c on the same card,
  V9XDDP passes every triangle, texture and depth check Matrox's passes,
  and six it fails, except specular, which is not drawn. Fog, specular,
  4444 textures and filtering are refused rather than drawn wrong. The
  original Millennium (2064W) has no 3D engine and keeps software
  Direct3D. [Decision](docs/decisions/2026-10-10-mga2164w-d3d-engine.md).
- **Half-Life on the Millennium II.** Half-Life's Direct3D renderer
  draws with its HUD, ladders and lighting, and textured walls hold
  still as the view moves. The chip cannot blend, so the HUD's additive
  sprites are drawn with their black keyed out, and the lighting pass is
  drawn at a half-density stipple rather than multiplied in. Matrox's
  own driver draws the HUD in black boxes and the lightmaps over the
  walls' textures. Half-Life `timedemo mwd5` at 640x480: 8.49 fps.
  Where the time goes is written up, and the follow-ups parked, in the
  [performance plan](docs/plans/matrox-mga2164w-performance-parked.md).
- **The Millennium II uses all its memory.** Its VBE BIOS reports 4 MiB
  of A8U4I5's 8. The matrox family now measures the memory itself after
  mapping the aperture, and DirectDraw's heap and the 3D engine's Z
  buffers and textures use all 8 MiB. The Velocity9x page still shows
  the BIOS's 4 MB, an open
  [issue](docs/issues/2026-10-11-settings-page-shows-4mb-on-8mb-millennium-ii.md).
- **Field reports are easier to read.** A repeated trace event is now
  counted on the entry already there, so a teardown of 546 textures no
  longer fills the trace ring by itself. **Send report** now includes
  the Glide logs, and a failed upload records why, which the next report
  carries.
- New diagnostics: V9XTRACE lists which blend modes the Millennium II
  refused and why triangles were declined, and times its draw stages on
  a CPU with a time-stamp counter. The driver, HAL and V9XTRACE of this
  version go together.
- **Glide 3: `GLIDE3X.DLL`.** Games written for Voodoo3-era Glide 3 now
  draw through the same engine as `GLIDE2X.DLL`. Diablo II (shareware
  demo) runs from its title screen to the Rogue Encampment on an ATI
  Rage XL. Rollcage (demo) draws its menus and races on the Rage XL and
  the Intel GMA 950: 4.2 million triangles on the GMA with none refused.
  On the Rage XL about 0.8 % of Diablo II's triangles are refused: these
  are see-through sprites the chip has no blend for.
  [Decision](docs/decisions/2026-10-10-glide3-first-frames.md).
- **Every package installs `GLIDE3X.DLL` to SYSTEM** beside `GLIDE2X.DLL`,
  under the same rule: a newer copy, such as a Voodoo3's own, is kept.
  To make room on the floppies, the DirectDraw probe `V9XDDP.EXE` is now
  in the zip downloads only.
- **Carmageddon II in Glide.** The game now offers its 3DFX (Glide)
  option, and its intro, menus and races draw on the Intel GMA 950. A
  netbook session ran 8.5 minutes into a race. Four entry points it needs
  are written (`grHints`, `grConstantColorValue4`,
  `guColorCombineFunction` and `grTexTextureMemRequired`), and
  `grLfbWriteRegion` now writes pixels instead of only logging them.
  `grTexTextureMemRequired` was the stub behind a menu drawn as a grid
  of dots: it returned 0, so the game put every texture at the same
  address. Pressing Escape in a race quits the game; whether Direct3D
  does the same is not checked.
  [Plan and result](docs/plans/glide-tmu-byte-memory.md).
- **Glide texture memory is held as bytes.** Each draw reads the texture
  memory it names, as a Voodoo's TMU does, so a game that reuses or
  partly overwrites texture memory draws what it wrote. Draws skipped
  for a missing texture went from thousands to none in Carmageddon II.
  The memory is 4 MiB, the size `GLIDE3X.DLL` reports; at 2 MiB, Diablo
  II's town drew without its sprites. NFS II SE races at about 17 fps on
  the netbook, and Diablo II and Rollcage draw as before on the Rage XL.
- **Glide chroma key.** A keyed texture under an alpha combine that takes
  alpha from the vertex or a constant now hides its keyed texels. Before,
  they were drawn, or, on the Rage XL, the whole draw was refused. This
  applies to 565 and paletted textures; formats with their own alpha
  behave as before.

## 0.15.0 - 2026-10-09

- **Matrox Millennium (MGA-2064W).** A `matrox` family boots the 2064W
  at tier-0 through its VBE BIOS, then puts DirectDraw fills and copies
  on the MGA drawing engine. On A8U4I5's physical card V9XDDP completed
  with every fill and overlap cell pixel-correct, 4 of 6 operations on
  the engine (the other two are a surface the engine cannot address) and
  no engine timeouts.
- **GDI on the Millennium's engine.** Solid fills and screen copies,
  overlapping ones included, run on the MGA engine at 8, 16 and 32 bpp.
  The register values come from the same builder DirectDraw uses.
  `V9XGDI /accel` passed at all three depths on the 86Box guest and on
  A8U4I5's card, with 160 fills and 131 copies per run on the engine and
  no timeouts. Nothing was timed, and nobody has looked at the monitor.
  [Decision](docs/decisions/2026-10-09-mga2064w-gdi-on-the-engine.md).
- **Text on the Millennium's engine**, on by default in that family. Each
  string the DIB Engine lays out is expanded onto the screen by one MGA
  ILOAD. `V9XGDI /accel` passed at 8, 16 and 32 bpp on the guest and on
  A8U4I5's card: all 84 text operations per run were drawn on the engine,
  none fell back, and every harness check ran. The harness had been
  skipping its timeout and clip checks at 32 bpp, a depth the S3 engines
  do not draw; it now runs them on the MGA, which does, and the GDI
  record's 32 bpp claim is corrected.
  [Decision](docs/decisions/2026-10-09-mga2064w-text-on-the-engine.md).
- **Page flips on the Millennium.** DirectDraw flips now move the display
  start instead of being declined. The start-address unit comes from the
  mode's own line-length register, because the 1064SG databook and
  FreeBE disagree about it on the 2064W. On A8U4I5's card 20 flips take
  331 ms, paced by the retrace, where they were declined before. The
  86Box guest's scanout shows each flipped page. Nobody has yet watched
  the physical card's monitor during a flip.
  [Decision](docs/decisions/2026-10-09-mga2064w-page-flips.md). The Millennium II (MGA-2164W) joins the same family and the
  separate `matrox-m2` drop-in package is retired; the 2164W has not run
  on this path.
  [Plan](docs/plans/matrox-millennium-family.md).
- The DIB now follows the BIOS's padded row stride on every family, not
  only Gen3. Before this, a mode whose stride was wider than its width
  sheared every row on the 2064W.
- Through a USB HDMI capture the 2064W's desktop looks soft under both
  Velocity9x and Matrox's own driver. This is parked as an open issue
  with a timing probe, `V9XTIME.EXE`.
  [Issue](docs/issues/2026-10-09-mga2064w-capture-looks-soft.md).
- **A redesigned Velocity9x page.** Display Properties now has two
  stock-size tabs. **Velocity9x** shows the adapter (with PCI revision and
  mini-VDD build), the display mode, the acceleration paths and the last
  diagnostics. **Velocity9x Advanced** holds the Direct3D, DDI, vertical
  sync and 16-bit colour selectors and the core and memory clocks.
  Texture filtering, write combining and Run diagnostics are shown greyed
  out until the driver has them. `V9XSET.EXE` uses the same layout.
- The page's video memory line read "Unavailable" on every family but
  S3; it now uses the BIOS's total. Its DirectDraw line claimed a page
  flip for every engine; it now reports the engine's own capability
  bits, which the driver publishes at every Enable. The rows no family
  publishes yet are listed in an
  [issue](docs/issues/2026-10-09-settings-page-data-gaps.md).
- **Send report** on the Velocity9x Advanced tab. It runs `V9XTRACE.EXE`,
  lists the `C:\V9XDIAG` files it would send with their sizes and what
  they contain, takes an optional one-line description, and on **Send**
  uploads them to the update server at michaeldale.com.au. The reply is
  a report code such as `V9X-4F7K2Q` to quote in a GitHub issue, shown
  with a Copy button and included in **Copy report**. Nothing is sent
  without the click. Without a network it says so and points at the web
  form, which works from any computer. One report from the 86Box guest
  reached the server with all six files intact.
- **Check for updates** on the Velocity9x tab. It asks before contacting
  the server, sends only the installed version and card family, and
  offers a newer release with its notes. **Update now** downloads it,
  checks it against the release's signature, keeps the current files and
  settings in `C:\V9XDIAG\UPDATE\BACKUP`, and installs it at the next
  restart. The new INF's files and registry settings are applied the way
  a Device Manager reinstall applies them, and a newer Glide from a 3dfx
  card is kept. After the restart it checks every file and says how the
  update went once the desktop is up. Measured with locally signed test
  releases: three updates on the 86Box ViRGE guest and one on A8U4I5's
  Matrox card, each reaching the desktop unattended with the new build
  running. No update has yet gone through the real server; this release
  is the first that carries one. Installations older than 0.15.0 have
  no updater and update by hand once.
  [Decision](docs/decisions/2026-10-09-updater-cycles-on-the-virge-guest.md).
- **Signed releases.** Each release now carries `SIGNED.TXT`, the size and
  SHA-256 of every family zip under an Ed25519 signature. The updater
  trusts only that file, because plain HTTP can be altered on the way.
  The signature check, SHA-256 and the zip unpacking are written in this
  repository and tested against the standards' own test vectors and every
  past release zip. [Releasing](docs/RELEASING.md).
- The INF now installs `V9XTRACE.EXE` and `V9XUPD.EXE` into the Windows
  system folder, so both buttons work after the install disk is gone. The
  build number moved from the Velocity9x tab to **About**.

- **OpenGL fog.** `glFogf`, `glFogfv`, `glFogi` and `glFogiv` were stubs
  and now work. LINEAR, EXP and EXP2 fog factors are computed per vertex
  from the eye distance and passed to the 3D engine as vertex fog. The
  software engine, the Mach64 and Gen3 draw it, and the fog state can be
  read back with `glGet`. In V9XGLP a red quad under blue fog read
  the same pixels on all three (86Box software guest, Rage XL, GMA 950).
  On an engine with no fog and no software fallback, such as the ViRGE,
  a fogged batch is drawn unfogged and counted as `fog-dropped` in
  `V9XGL.LOG`. Nothing has measured that path yet.
  [Decision](docs/decisions/2026-10-09-icd-fog-and-immediate-forms.md).
- **97 more OpenGL entry points.** These are the integer and double forms of
  `glColor`, `glTexCoord`, `glVertex` and `glNormal`, plus `glRect`,
  `glEdgeFlag` and the colour-index calls. Integer colours and normals
  convert as the vertex arrays already did. The ICD now implements 204
  of OpenGL 1.1's 336 entry points, up from 103. The rest are still stubs
  that set `GL_INVALID_OPERATION`: lighting, display lists, attribute
  stacks, raster position and pixel paths, evaluators, feedback and
  selection, stencil, texgen.
- Half-Life's OpenGL renderer on the GMA 950 drew `mwd5` correctly through
  this ICD with no stub calls (15.8, 17.8 and 17.4 fps). No installed test
  game has been seen calling `glFog`.
- **Attribute stacks and texture queries.** `glPushAttrib`, `glPopAttrib`,
  `glPushClientAttrib` and `glPopClientAttrib` work, as do
  `glGetTexParameter`, `glGetTexLevelParameter` and `glGetTexEnv` (both
  forms each) and `glClearStencil`. These are the stubs Half-Life, Quake 2
  and Serious Sam had been seen calling. The ICD now implements 215 of
  336 entry points.
- **A call census in `V9XGL.LOG`.** At exit the ICD logs how many times
  each implemented entry point was called. On the GMA 950, Half-Life,
  Quake 2, GLQuake and UT99 together used 52 entry points, called no
  stub, and did not reach the attribute stacks in these sessions.
  [Decision](docs/decisions/2026-10-09-icd-call-census-and-attrib-stacks.md).

## 0.14.0 - 2026-10-09

A Glide 2.x `GLIDE2X.DLL` that draws through the render interface, so
a game written for a 3dfx Voodoo runs on a Velocity9x 3D engine. Need
for Speed II SE races on the HP Mini 110 netbook (GMA 950). No other
machine or engine has run it, and no Voodoo was used for comparison.

### Glide

- **`GLIDE2X.DLL`** exports all 130 Glide 2.x entry points. It opens an
  exclusive fullscreen DirectDraw flip chain and draws into it through
  `V9xRenderInterface`, the same path as the OpenGL ICD. It covers
  everything NFS II SE calls: a W-buffer, table fog, ARGB1555, RGB565,
  ARGB4444 and P_8 paletted textures, chroma key, alpha blending, the
  clip window, lines and LFB locks. The game's 50 calls were measured
  with a census build first.
  [Plan](docs/plans/glide-2x-wrapper.md),
  [census](docs/decisions/2026-10-08-nfs2se-glide-census.md).
- The vertex, texture memory, texel format and state mapping are
  host-tested C. A probe, `V9XGLIDP.EXE`, reads back 21 checks
  (clears, flips, depth, textures, palettes, chroma key, blending, fog).
  They read back alike on Gen3 and the software engine.
  [Flip chain](docs/decisions/2026-10-08-glide-phase2-flip-chain.md),
  [textures and fog](docs/decisions/2026-10-08-glide-phase3-textures-fog.md).
- **NFS II SE on the GMA 950**, 640x480: menus and a race with
  everything drawn, nothing refused, at about 18.5 frames a second.
  [Race](docs/decisions/2026-10-09-nfs2se-races-on-glide-gen3.md),
  [frame rate](docs/decisions/2026-10-09-glide-frame-rate-netbook.md).
  - The clip window is applied in geometry, because the hardware
    engines refuse a partial scissor.
  - The clear is drawn as a quad, because the CPU clear took half of
    each frame.
  - The chain has three buffers, because with two the game flickered
    as Final Reality does.
  - The pause dialog draws correctly.
- **Every package with a 3D engine installs `GLIDE2X.DLL` to SYSTEM**
  (all but the Matrox, which has none), except over a newer one: a
  Voodoo 1 or 2 beside the 2D card keeps its own 3dfx Glide. Measured on Windows 98 SE guests: through SetupX, 3dfx 1.00,
  2.56 and 2.61 kept and an older Velocity9x Glide replaced; through a
  full Have Disk install of the S3 package, 3dfx 2.56 kept and an older
  Velocity9x Glide replaced at the restart. Windows 95 was not run.
  `V9XCOPY.BAT` replaces only a `GLIDE2X.DLL` of ours (untested in DOS).
  [Decision](docs/decisions/2026-10-09-glide-packaging-copy-flag.md).
- Known problems:
  - Gamma is not applied.
  - A small flicker remains in the menus.
  - Only Gen3 falls back to the software engine when a draw is refused.
    The Rage, SiS and ViRGE engines have not run Glide.

## 0.13.0 - 2026-10-08

Single-pass multitexture on the ATI Rage Pro class, and an OpenGL ICD
that draws a two-texture batch in passes when no engine takes it whole.
Measured on A8U4I5 (Rage XL PCI) and the HP Mini 110 netbook (GMA 950).
The Gateway's Rage Mobility-M runs the same Mach64 code and was not run.
The Intel GMA 900 (915GM) is recognised, untested on hardware.

### ATI Rage Pro class (Mach64)

- **GL_SGIS_multitexture.** The Rage Pro's second texture (the TEX_CNTL
  composite) is driven as Mesa 7.10's driver drove it, and the engine
  now reports two texture units. Unit 1 MODULATE over unit 0 REPLACE or
  MODULATE draws in one pass, the lightmap case Quake 2 and Half-Life
  use. The coordinates go premultiplied by W under TEX_ST_DIRECT. With
  the engine multiplying them itself, unit 0's mip level came out log2 W
  too coarse under the composite, and Quake 2's walls drew from their
  smallest levels.
  [Decision](docs/decisions/2026-10-08-rage-pro-composite-direct.md).
- Unit 0 loses trilinear under the composite (it takes the blend
  function), and unit 1 samples one level.

| On the Rage XL PCI | 0.12 (one unit) | 0.13 (composite) |
|---|---|---|
| Quake 2 demo1 spawn `timerefresh`, 640x480 window | 15.4 fps | 17.9 fps |
| Half-Life `timedemo mwd5`, OpenGL, 400x300 window | 14.8 fps | 16.0-16.6 fps |
| GLQuake v0.97 `timedemo demo1`, default settings | 21.5 fps | 21.5 fps (no multitexture) |

### OpenGL ICD

- **A two-unit batch no engine takes is drawn in single-unit passes**,
  as the application would have drawn it without the extension: unit 0,
  then unit 1's texture blended to apply its combine (MODULATE, REPLACE,
  DECAL, and BLEND, which takes one pass or two). Without it, on the
  Rage, which has no software fallback, such a batch drew nothing.
  GLQuake and QuakeWorld draw their single-pass lightmaps with unit 1
  GL_BLEND (`gl_texsort 0`). On the Rage XL all 41,772 such batches in
  GLQuake's demo1 drew this way at 21.6 fps, against 21.5 for its default
  path. Declined, as before, when the application blends or an alpha
  test has no depth writes to confine the passes.
  [Decision](docs/decisions/2026-10-08-icd-two-unit-split.md),
  [GLQuake](docs/decisions/2026-10-08-glquake-blend-lightmaps-split.md).
- On the GMA 950 the split never runs: Gen3 draws every two-unit batch
  itself. GLQuake's unit-1 BLEND path runs there at 59.7 fps against 52.8
  for its default path, and Half-Life OpenGL at 640x480 at 17.1-17.6 fps,
  as on 0.12.
  [Decision](docs/decisions/2026-10-08-netbook-multitexture-recheck.md).

### Intel GMA 900 (915GM)

- **The 915GM's GMA 900 (`8086:2592`) is recognised by the intel-gma
  package**, with the GMA 950's Gen3 Direct3D, blits and ring flips.
  From a DOS survey sent with GitHub issue 3; no 915 has run this
  driver. Its BARs, stolen memory, BSM and VBE size match the netbook's.
  Mip chains are placed in the 915's stacked layout rather than the
  945's (Mesa's `is_i945`). The 1024x576 rows are the netbook's; on the
  915GM the BIOS's own modes, to 1024x768, come from the VBE scan.
  `IntelRuntime3D=0` leaves a 2D desktop. OpenGL names it "Velocity9x
  GMA 900".
  [Decision](docs/decisions/2026-10-08-intel-915gm-gma900-support.md).
- The mini-VDD mapped the runtime ring through the netbook's aperture
  address, a constant. It now takes the aperture the driver reads from
  BAR2, and refuses one it cannot trust before writing a register. On
  the 915GM survey the constant was the register BAR. The descriptor
  also withholds the ring when the reported video memory would put the
  DirectDraw heap over it.
- The netbook ran this build for regressions: V9XDDP's checks as on
  2026-09-26 or better, the ring and ring flips up through the new path,
  V9XGLP passing, and Quake 2 at 34.8 fps against 34.5.
- The GMA 4500 surveys from the same issue are recorded against the
  [Gen4 plan](docs/plans/intel-gen4-gen5-bringup.md); nothing changes for
  them.

### Diagnostics

- V9XTRACE reports the Mach64 draw's cost split (`R2Cycles*`, `R2Work`),
  and the render interface's entry timer runs on the Mach64. On the Rage
  XL at 640x480 a draw's time is the chip filling pixels, not the driver.
  [Decision](docs/decisions/2026-10-08-rage-xl-draw-cost.md).
- V9XGLP's `SgisMip` section names the mip level unit 0 samples, with
  unit 1 off and on, in perspective too.

### Known

- REPLACE with the fragment's alpha has no Direct3D op in the core, so
  such draws are refused: on the Rage they draw nothing, on the GMA 950
  they draw in software. GLQuake's `-nomtex +gl_texsort 0` lightmaps are
  the measured case; its default path does not draw this way.
  [Issue](docs/issues/2026-10-08-mach64-replace-fragment-alpha-refused.md).
- Direct3D still sees one texture stage on every engine
  ([plan](docs/plans/d3d-two-stage-multitexture.md)).

## 0.12.2 - 2026-10-07

- **Intel GMA 950: triangles crossing the screen edge are clipped.** The
  Gen3 engine was the one engine the core did not clip for, on the
  reading that its hardware clips inside a 4096 guard band, but its vertex
  builders take only vertices on the target, so a single off-screen vertex
  refused its whole batch. UT99 on the netbook lost 207,032 batches in one
  intro and DM-Morpheus run on 0.12.1 (holes, walls in flat colour); with
  the core clipping, 77, and the scene draws as on the Rage XL, 33 to 35
  fps. Half-Life (DDI 5 and 6) and Quake 2 OpenGL unchanged.
  [Decision](docs/decisions/2026-10-07-gen3-clip-in-core.md).

## 0.12.1 - 2026-10-07

- **DX5 fans and strips are drawn.** The single-primitive entry point took
  triangle lists only, and the batched one refused strips and stopped the
  whole call at any record it did not take, so the triangles after it were
  lost as well. Deksor's Rage Mobility-M traces for GitHub issue 2 (0.11.0)
  showed UT99 sending all 25,629 of its DrawOnePrimitive calls as fans,
  every one refused: the dropped polygons the issue reported. A fan and
  strip read-back on the 0.12.0 code drew 1600 of 1600 pixels for a small
  fan and 0 for a small strip, a 98-vertex fan and a 98-vertex strip; with
  the fix all four draw 1600 on the Rage XL (DirectX 9.0c) and the ViRGE/DX
  (DirectX 6.1). Lines and points on the DX5 path are skipped on their own
  instead of ending the call. Half-Life unchanged (Rage XL 18.4 fps).
  UT99 (Direct3D, A8U4I5 Rage XL): 8,122 DrawOnePrimitive calls and 1.39M
  DrawPrimitives records over an intro and DM-Morpheus run, none refused,
  14 to 17 fps average in the match.
- **OpenGL survives a display mode change.** UT99's OpenGL renderer
  started windowed on the 800x600 desktop and switched to 640x480
  fullscreen (the same path as changing the video driver in its
  preferences) died on its first frame with `Assertion failed:
  SwapBuffers( hDC )`. The ICD's primary surface had been made in the old
  mode, `Restore` fails there (`DDERR_WRONGMODE`), and the present gave
  up. The primary is now made again when it cannot be restored; the same
  switch on A8U4I5 logs `primary restore hr=8876024B, made again` and UT
  keeps rendering at 640x480.
- **OpenGL windows larger than the screen.** The back and depth buffers
  are held to the screen size. UT99 windowed on a 640x480 desktop asked for
  644x465, the video-memory surface was refused (`DDERR_INVALIDPARAMS`),
  no context was made and UT asserted in `wglMakeCurrent`; it now renders.

## 0.12.0 - 2026-10-07

The Direct3D 8 release. Direct3D 8 runs on the hardware through
the DirectX 6 driver interface (DDI 6), measured on A8U4I5 (Rage XL PCI)
and the HP Mini 110 netbook (GMA 950), with the S3 ViRGE/DX checked in
86Box. GitHub issue 2's `GetDeviceCaps` `0x8876086A` no longer happens on
either physical machine. Families not named were not run.

### Direct3D 8 (DDI 6)

- DrawPrimitives2, Clear2 and the DX6 caps, behind the new **DDI 6**
  selector (Automatic, Never, Always; `[Velocity9x] Direct3DDdi`, and
  `[Velocity9x.Direct3DDdi]` per program). Automatic, the default, gives
  DDI 6 to programs that load Direct3D 8 and DDI 5 to the rest.
- Flexible vertex formats are converted, so Direct3D 8's audit no longer
  refuses the device (it rejected `FVFCaps` zero).
- Points and lines are drawn at DDI 6, one pixel wide, and line caps are
  published to DDI 6 programs.
- Clear2 clears depth and colour on the engine; on the CPU the depth clear
  cost the Rage XL a third of each Half-Life frame at DDI 6.
- Non-square textures are offered on the Mach64 and GMA 950
  (`SQUAREONLY` dropped): Direct3D 8 refused every non-square texture
  before, which stopped 3DMark 2001 SE and garbled its HUD.

| At 640x480 | Rage XL PCI | GMA 950 |
|---|---|---|
| 3DMark 2001 SE | 111 3DMarks | 244 3DMarks |
| Half-Life `mwd5`, Direct3D (DDI 5) | 18.6 fps | 41.0 fps |

Diagnostic: `[Velocity9x] Dp2Capture=1` records the next DDI 6 program's
DrawPrimitives2 calls to `C:\V9XDIAG\V9XDP2R.BIN`
(`tools/diag/dp2ring.py`).

Limits: Direct3D 8 is offered 16-bit colour only (16-bit display modes,
R5G6B5, A1R5G5B5 and A4R4G4B4 textures, D16, no stencil); Direct3D 9
needs a DDI 7 driver and is not available. 3DMark 2001 SE's game tests
run at 1 to 5 fps on both machines; why is not measured yet.

On the ViRGE/DX (86Box, DirectX 6.1) the DDI 5 probe results are
identical to the 0.11.0-era driver, and with DDI 6 forced for one program
lines, points and the engine colour clear read back exact on the S3D. On
the Rage IIC (A8U4I5, 0.12.0 build) Half-Life `mwd5` runs 5.47 / 5.55 /
5.54 fps (0.10.0: 5.57) and Quake 2's OpenGL timedemo 4.5 / 4.6 fps
(4.4), pictures correct; Direct3D 8 gets the HAL there and DDI 6 lines,
points and the colour clear read back exact. Not run at DDI 6: the SiS
and software families.

### OpenGL

- GL_SGIS_multitexture: a second texture unit through the render
  interface, combined on the CPU by the software engine and in one
  fragment program on the GMA 950. Correct on the netbook (V9XGLP's seven
  cases in tolerance; Half-Life `-gl` uses it).
- Texture copies refill only the rectangles `glTexSubImage2D` changed:
  Quake 2 `timerefresh` 21.0 to 35.3 fps with multitexture on the GMA 950.
- Texture state (bind, parameters, environment) no longer draws the held
  batch: Half-Life `-gl` 427 to 48 draws a frame, 17.6 fps with or
  without multitexture.
- `glPolygonOffset` is implemented; Half-Life's decals called a stub.

### Diagnostics

- A `V9XTRACE` snapshot names the driver builds, the boot, the card and
  the programs that used Direct3D or OpenGL, so two snapshots can be
  matched.

## 0.11.0 - 2026-10-05

The SiS 6326 release. A sixth family, `sis`, runs the SiS 6326
(`1039:6326`): modes through the BIOS, DirectDraw on its 2D engine, and
Direct3D and OpenGL on its 3D engine. The S3 Trio3D (`5333:8904`) joins
the s3 family. 0.10.1 was never published, so its changes, the Rage XL
and fog release, are part of this one and listed after the SiS sections.

Measured on A8U4I5 (SiS 6326 card 2, rev 0Bh, 4 MB AGP; earlier a Rage XL
PCI and a Trio3D) and the HP Mini 110 netbook (GMA 950). Changes in
shared code reach every chip of the same design, per the rule recorded
with the Rage Pro flip below. Families not named were not run.

| On A8U4I5 at 640x480, SiS 6326 | Velocity9x 0.11.0 |
|---|---|
| Half-Life `mwd5` timedemo, Direct3D | 8.6 fps |
| Half-Life `mwd5` timedemo, OpenGL | 6.5 fps |
| Quake 2 demo `timerefresh`, OpenGL | 7.8 fps |
| 3DMark 99 Max (800x600) | 274 3DMarks |
| Final Reality | 3.51 Reality marks |

| On A8U4I5 at 640x480, Rage XL PCI | Velocity9x 0.10.1 |
|---|---|
| Half-Life `mwd5` timedemo, Direct3D | 18.1 fps |
| Quake 2 demo timedemo, OpenGL | 11.6 fps |
| 3DMark 99 Max | 1225 3DMarks |

Recorded, not chased
([SiS evidence](docs/probe/a8u4i5-sis6326-opengl-2026-10-05/README.md),
[Rage XL record](docs/decisions/2026-10-03-rage-xl-pci-benchmarks-a8u4i5.md)).

### SiS 6326 (new family)

- **Tier-0 first:** the BIOS sets 22 modes at 8 and 16 bpp, enable-ok on
  the first boot, GDI and mode switching pass
  ([record](docs/decisions/2026-10-05-sis6326-first-velocity9x-bind.md)).
  The datasheet was reconciled against Mesa and Xorg first
  ([register reference](docs/specifications/sis6326-registers.md)).
- **DirectDraw on the 2D engine:** fill and copies, each encoding
  measured byte-exact by a write probe before the driver used it; every
  V9XDDP blit lands on the engine
  ([record](docs/decisions/2026-10-05-sis6326-engine-under-directdraw.md)).
  **Page flips** program the start address
  ([record](docs/decisions/2026-10-05-sis6326-page-flips.md)).
- **Direct3D on the 3D engine.** It was probed in phases before any
  driver code:
  - the first triangle;
  - shading and Z16;
  - textures, whose pitch field is a small float;
  - vertex fog and specular;
  - the colour blend factors.

  V9XDDP fails no check SiS's own driver passes on the same card, and
  passes three it fails
  ([records](docs/plans/sis-6326-hardware-3d.md)). Three engine traps,
  each measured:
  - **an untextured batch before a textured one stalls the engine**, so
    every draw is textured
    ([record](docs/decisions/2026-10-05-sis6326-d3d-engine.md));
  - **the Z test compares 15 bits**, so depth fills are halved
    ([record](docs/decisions/2026-10-05-sis6326-z-compares-15-bits.md));
  - **TEND must follow every triangle.** Without it, Final Reality's
    first Z-tested batch hung the engine
    ([record](docs/decisions/2026-10-05-sis6326-tend-after-each-triangle.md)).

  A stalled engine is quarantined and logged, and the machine stays up.
- **Half-Life's 2x modulate** (DESTCOLOR/SRCCOLOR) drawn, and a mip
  filter set for magnification folded to its in-level half: Half-Life,
  Final Reality and 3DMark 99 run with no refused batch
  ([blend record](docs/decisions/2026-10-05-sis6326-colour-blend-factors.md),
  [filter record](docs/decisions/2026-10-05-sis6326-mag-filter-fold.md)).
- **OpenGL on the 3D engine.** Changes:
  - render-interface draws taken;
  - the scissor in the clip registers, measured;
  - VRAM textures for the ICD;
  - the ICD's depth clears halved like Direct3D's.

  V9XGLP passes; Half-Life's OpenGL renderer went from 0.8 fps on the CPU
  to 6.5 fps
  ([record](docs/decisions/2026-10-05-sis6326-opengl.md)).
- **GDI is still drawn by the CPU.**

### S3 Trio3D (`5333:8904`)

- **Bound to the ViRGE path** as a `virge-dx` alias with the Trio3D/2X's
  engine descriptor. It boots, passes GDI acceleration, and draws
  hardware Direct3D
  ([record](docs/decisions/2026-10-04-trio3d-8904-on-the-virge-path.md)).
- **The S3 BIOS's own mode list is merged,** adding 320x240, 400x300 and
  512x384 at 16 bpp. The 2 MiB board's memory was measured by a VRAM
  walk.
- **Half-Life refuses Direct3D on the 2 MiB board.** Parked as an issue.

### Shared core: DirectDraw modes and the render interface

- **DirectDraw modes publish the default refresh (0), not 60.** At 60,
  DirectDraw dropped every mode below 640x480 from its list and refused
  to set it. Measured on the SiS 6326, applied to every family.
- **The render interface's describe** names the SiS engine (ABI engine
  6), and its depth clear follows the engine's depth-fill rule.

### ATI Rage Pro class (Rage XL measured)

- **Bound and running on a Rage XL PCI** through the Mach64 engine path,
  with every V9XDDP triangle, texture, fog and mip check passing
  ([probe](docs/probe/a8u4i5-rage-xl-pci-2026-10-03/README.md)).
- **Page flips** through `CRTC_OFF_PITCH` in the vertical blank, the Rage
  IIC's flip unchanged. Before, every flip on this class was declined and
  full-screen programs flickered. Watched on the monitor; now declared
  for the whole Rage Pro class through its shared hook
  ([record](docs/decisions/2026-10-04-rage-xl-page-flips.md)).
- **Half-Life's HUD drawn**: an alpha test that passes for every alpha
  from the batch's least vertex alpha up is dropped rather than refused,
  which took about 15,000 refusals a run to none
  ([record](docs/decisions/2026-10-04-mach64-alpha-test-that-cannot-discard.md)).
- **4x4 and 2x2 textures**, measured; 357 Half-Life draws a run were
  refused for a 4x4
  ([record](docs/decisions/2026-10-04-rage-xl-small-textures-sync-version-and-oversize.md)).

### ATI Rage IIC

- **The alpha test on ARGB4444**, through texels whose alpha LSB holds
  the test's answer, and on RGB565 where the vertex alpha cannot fail
  it. Blended textured sprites with Z off stay refused: drawn, they
  hard-locked the machine four times
  ([record](docs/decisions/2026-10-03-rage-iic-alpha-test.md)).
- **MASKZ advertised**, being true; it was not why ATI's driver draws a
  Z-off pass that ours does not
  ([record](docs/decisions/2026-10-03-rage-iic-ati-driver-sampled-texture-cache.md)).

### Intel GMA 950

- **Vertex fog**, in the fragment program as Mesa's i915 does it, now
  advertised. Without it 3DMark 99 drew Game 1's fog as a second
  untextured pass, 19,696 batches a run, now about 300
  ([record](docs/decisions/2026-10-04-gen3-vertex-fog.md),
  [the finding](docs/decisions/2026-10-04-netbook-3dmark-untextured-draws-are-a-fog-pass.md)).
- **The settings page reports DirectDraw acceleration**: the chip
  published no DirectDraw word, so the page said software emulation
  while blits have run on the Gen3 blitter since 0.8.1.

### Shared core (all engines)

- **4,096 texture handles instead of 256.** 3DMark 99's Game 2 keeps
  about 2,700 alive; past 256 TextureCreate failed silently and the
  lightmap passes drew black. A full table is now counted
  ([record](docs/decisions/2026-10-04-texture-handle-table-full.md)).
- **A VSync setting** on the settings page: Game decides (the default),
  Always on, Always off. It applies at the next DirectDraw program with
  no restart. Off took 20 flips from 332 ms to 0 on the Rage XL, and from
  324 ms to 4 on the netbook once an unsynced Intel flip writes the plane
  base instead of the ring
  ([record](docs/decisions/2026-10-04-vsync-setting.md)).
- **OpenGL textures over a device's size limit** are fitted from the
  chain's smaller levels or a box-filtered copy, not dropped
  (host-tested; no hardware run has bound one).
- **The settings page's Direct3D and DirectDraw rows.** The Direct3D
  line read the colour layout's value and always said "Not advertised";
  the ATI DirectDraw words had no sentence.
- **The mode-list sync** picks the display instance present this boot
  when a swapped card left a second one marked.
- **DxDiag shows the driver version**: Win16 version resources are now
  laid out by the build, which fails if Windows cannot read them.

### Diagnostics

- V9XTRACE gains `D3dTextureTableFull`, `FlipVSyncOverridden`, a census
  of untextured batches (`NoHandle*`: blend, varying coordinates, white,
  last state and colour), and per-reason counts for the Mach64 passive
  check and the Rage IIC's alpha test (shared ABI 2026100409; DRV, HAL
  and V9XTRACE deploy together).
- The SiS 3D engine:
  - counts its refusals by reason in the same counters: `M64PolicyNN` for
    Direct3D, `M64AcceptPolicyNN` for the render interface;
  - on a stall, writes the stalled batch, every triangle of it, its
    texture and its Z buffer to `C:\V9XDIAG` (`V9XSIS3D.TXT`,
    `V9XSIS3T.BIN`, `V9XSIS3Z.BIN`).
- SIS3D, the 3D write probe, replays such a log from a file
  (`/phase6 /file`).

Still open:
- the Rage IIC's blended Z-off sprites hard-lock it and stay refused;
- texel-times-vertex alpha is refused on the Rage IIC;
- Image Quality's Game 1 capture is washed white on the Rage XL, not
  looked at;
- Intel table fog and specular colour are not drawn;
- the GMA 950's fog was seen only in 128x72 captures;
- the SiS 6326 has no software fallback for the draws it refuses;
- the SiS 6326's GDI is not accelerated;
- why the SiS 6326 needs TEND is not established;
- the Trio3D's Half-Life refusal is parked.

## 0.10.0 - 2026-10-03

The Rage IIC release: hardware Direct3D and the first OpenGL this card has
had, on the ATI 3D Rage IIC AGP (`1002:4757`, 4 MB), a chip with no setup
engine, so every triangle is set up on the CPU into the trapezoids its
engine draws. Measured on one physical machine, A8U4I5 (Pentium III
1 GHz, 440BX, Windows 98 SE); the plan and its phases are
[here](docs/plans/ati-rage-iic-hardware-3d.md). Other families carry only
the shared-core changes marked below, untested on their hardware.

| On A8U4I5 at 640x480 | Velocity9x 0.10.0 | ATI 4.11.2474 / 2611 |
|---|---|---|
| Half-Life `mwd5` timedemo, Direct3D | 5.57 fps | 6.63 fps |
| Quake 2 demo timedemo, OpenGL | 4.4 fps | does not start (`GLimp_InitGL failed`) |
| Half-Life, OpenGL | not run | refused |
| Final Reality, 3DMark 99 | render correctly (watched on the monitor) | 3.81 Reality Marks; 484 3DMarks |

Recorded, not chased; ATI's figures are the
[native baseline](docs/decisions/2026-10-02-rage-iic-native-baseline-a8u4i5.md),
re-measured under ATI's driver on 2026-10-03.

### ATI Rage IIC (new)

- **Bound and verified at tier-0**, then the 2D engine for DirectDraw
  fill and copy, from a known engine state
  ([survey](docs/decisions/2026-10-02-rage-iic-register-survey.md),
  [first boot](docs/decisions/2026-10-02-rage-iic-first-velocity9x-bind.md)).
- **The trapezoid engine, measured to the pixel** before anything was
  built on it: rows, spans and the edge walk, Gouraud and Z16, texture
  coordinates, bilinear filtering, formats, blend modes and fog, each
  scene exact on the card
  ([edge model](docs/decisions/2026-10-02-rage-iic-trapezoid-edge-model.md),
  [triangles](docs/decisions/2026-10-02-rage-iic-triangles-and-gouraud.md),
  [texturing](docs/decisions/2026-10-02-rage-iic-texture-addressing.md),
  [filtering and blending](docs/decisions/2026-10-02-rage-iic-filtering-formats-blending-fog.md)).
- **Direct3D**: CPU triangle setup behind the shared engine ops, with
  perspective as a quadratic fitted per triangle and split where it would
  stray by half a texel; RGB565, ARGB1555 and ARGB4444 textures, each edge
  a power of two from 8 to 256; nearest and bilinear filtering, mip-mapping
  (MIPNEAREST, MIPLINEAR, LINEARMIPNEAREST); modulate, decal and copy; a
  16-bit Z buffer with every comparison; the blend factors the engine
  measured; fog; alpha test on 1555's alpha bit. Final Reality and 3DMark
  99 render correctly
  ([record](docs/decisions/2026-10-02-rage-iic-direct3d-first-runs.md)).
- **Page flips** through `CRTC_OFF_PITCH`, written in the vertical blank;
  before, every flip was declined and full-screen applications drew
  unseen ([record](docs/decisions/2026-10-03-rage-iic-scanout-start.md)).
- **OpenGL** through `V9XGL.DLL` on the same engine: Quake 2 draws
  textured and lit ([record](docs/decisions/2026-10-03-rage-iic-opengl-first-runs.md)).
- **Triangle setup halved**, ~41 k to ~20 k CPU cycles a piece: a closed-form
  bound on the fit's error settles most split decisions without sampling,
  the sampling itself by forward differences, and one fit per piece
  ([record](docs/decisions/2026-10-03-rage-iic-setup-cost.md)).
- **The texture cache on.** Phase 4 measured with it off and the setting
  stayed; on, bilinear with Z costs 11.0 engine clocks a pixel instead of
  17.1, it never returned a stale texel, and ATI's driver runs with it on.
  Half-Life 4.29 to 5.57 fps, Quake 2 3.6 to 4.4
  ([record](docs/decisions/2026-10-03-rage-iic-ati-driver-sampled-texture-cache.md)).
- **Mip-mapping**: the engine picks its level per pixel from its own
  increments; chains are placed a level to a block, which the 4 MB card
  needs under Direct3D's texture management. Correct pictures; no
  measurable speed in either demo
  ([record](docs/decisions/2026-10-03-rage-iic-mip-mapping.md)).

- **The rest of the Rage II and Rage Pro lines bound**, at Michael's
  request, from ATI's own driver list: the Rage II class (Rage II, II+, the
  other Rage IIC ids, LT, LT-G) on the Rage IIC's path, the Rage Pro class
  (Rage Pro, LT Pro, XL, XC, the other Mobility parts) on the Mobility-M's
  Mach64 engine path, and the Mach64 VT3/VT4 on the VT2's tier-0 path - 29
  ids, each "not validated" in the INF; none has run anywhere. The engine is
  driven only once `CONFIG_CHIP_ID` names the class its path expects.

### Shared core (all engines)

- **The render interface's draw saves the FPU** as the Direct3D entries
  do. The OpenGL ICD's draws ran under the application's control word -
  Quake 2's 24-bit precision - and on the Rage IIC 68,270 of its pieces
  failed setup that the same inputs pass at full precision.
- **DirectDraw is no longer emulated on chips without Direct3D.** Narrowing
  the surface callbacks for such a family dropped `SETCOLORKEY` while its
  pointer stood, so `SetInfo` failed and the runtime ran with no heap, on
  every such chip since 0.7.0 (bisected on the Rage IIC at tier-0).

### Diagnostics

- V9XTRACE gains the Rage IIC's skipped pieces by stage, its draw cost by
  part (prepare, split, build, emit), the pixels, trapezoids, register
  writes and FIFO reads behind it, and its texture placement outcomes
  (shared ABI 2026100304; DRV, HAL and V9XTRACE deploy together).
- `ATIRX` (development tool, not packaged) gains read-only clock and
  register sampling (`/pll`, `/sample`, which also ran under ATI's own
  driver) and fill, mip and texture-cache scenes.

Still open: ATI's driver is 16% ahead in Half-Life, and draws a large
textured pass with Z disabled that ours does not (it advertises MASKZ;
we do not); ARGB4444 alpha test and texel-times-vertex alpha are refused
and not drawn (10,371 of Half-Life's batches in a session, 2,807 of
Quake 2's 32,071); a few thousand pieces a demo fail the texture fit,
unanalysed; A8U4I5 has three times dropped off the network while idle with
Windows still running
([issue](docs/issues/2026-10-03-a8u4i5-drops-off-network-when-idle.md)).

## 0.9.2 - 2026-10-02

The submission release: on the netbook (Intel GMA 950) the CPU no longer
waits for the GPU after every batch, and the OpenGL driver's per-vertex
cost is down by a quarter. Found running Final Reality,
Half-Life, Quake 2, Serious Sam and 3DMark 99 on the netbook and the
Gateway (Rage Mobility-M), with the instruments that found them. Each item
names the machine it was measured on; other families carry the shared-core
changes untested.

3DMark 99 Max at 640x480, 16-bit, triple buffering, all tests: the netbook
1253 3DMarks (852 on 2026-09-30, 717 on 2026-09-25), the Gateway 604 (589
and 643 in 0.9.1's runs); per-test results in the
[record](docs/decisions/2026-10-02-3dmark99-640-both-machines.md). Recorded,
not attributed among the changes below.

### Shared core (all engines)

- **Final Reality no longer dies on its first draws.** Three 6 KB draw
  buffers lived on the calling application's stack; Final Reality's render
  thread arrives with 16 KB committed and was killed silently on the first
  push past it. The buffers are file-scope, and the HAL build now fails on
  any function frame over 2 KB. Full Final Reality runs complete on both
  machines ([issue](docs/issues/2026-09-30-final-reality-robots-faults-inside-drawprimitives-on-the-netbook.md),
  [record](docs/decisions/2026-10-01-final-reality-full-runs-netbook-and-gateway.md)).
- **An undefined texture address is taken as CLAMP.** Half-Life's
  Direct3D renderer sets TEXTUREADDRESSU/V to 0 for its sky on the
  Mach64; every engine refused it and a refused batch is not drawn, so the
  sky showed old frames. Fixed on the Gateway
  ([record](docs/decisions/2026-10-01-hl1-d3d-sky-was-texture-address-zero.md)).
- **List calls merge the batches culling and clipping split**, within one
  call. Measured to change nothing in Quake 2 or Half-Life on the netbook,
  whose batches are small DrawPrimitives records instead.

### Intel GMA 950

- **A flip completes at the first frame tick**, not the second: Final
  Reality's fill rate 8.18 to 16.68 Mpixels/s and its 3D score 2.19 to
  2.71 on the netbook. The fill test had been waiting for the display,
  not drawing ([record](docs/decisions/2026-10-01-intel-flip-completes-at-one-tick.md)).
- **The CPU no longer waits for the GPU after every batch.** Asynchronous
  submission is the default. Its 2026-09-29 corruption was draws refused
  whenever a busy ring's head sat on a dword rather than a qword; with that
  fixed, Half-Life's Direct3D timedemo went from 29.06 to 42.42 fps on the
  netbook, and Half-Life and 3DMark 99 were correct. `V9X3D SYNC` turns it
  off ([record](docs/decisions/2026-10-01-intel-async-corruption-was-the-dword-head.md)).
- **Textures to 1024 texels**, from 256: every size from 256 to 1024 and
  full 512 and 1024 chains read back exactly by the V9XTSHP probe. Serious
  Sam's 512 textures had all been drawn by the CPU; its demo on the
  netbook 1.81 to 2.73 fps
  ([record](docs/decisions/2026-10-02-serious-sam-netbook-profile.md)).

### ATI Mach64 (Rage Mobility-M)

- **MODULATEALPHA** is drawn as MODULATE wherever the alpha it would
  differ in is not read: Half-Life's refusals 74% to 1.7%
  ([record](docs/decisions/2026-10-01-mach64-modulatealpha-where-it-cannot-show.md)).
- **Rectangular textures**, each edge a power of two from 8 to 256, with
  mip chains; the row pitch is the width, measured exact by a new probe
  (V9XTSHP). Half-Life's OpenGL texture churn on the 4 MB card halved; the
  frame rate did not move ([record](docs/decisions/2026-10-01-mach64-rectangular-textures.md)).

### OpenGL (all engines)

- **Lower per-call CPU cost in the ICD:** RDTSC instead of
  QueryPerformanceCounter (the PIT) around each draw, a texture lookup
  hint, and per-primitive viewport and colour caches. Half-Life OpenGL on
  the netbook 10.75 to 14.75 fps
  ([record](docs/decisions/2026-10-01-hl1-opengl-icd-cpu-costs.md)).
- **A cheaper vertex path**, with output held byte-identical by a hashed
  host test: the clipper skips planes a polygon is wholly inside and keeps
  each plane's distances, the inside test is written out, and the vertex
  history is a ring instead of copies. Quake 2's `glVertex*` 2.47 to 1.86
  us a vertex on the netbook; and the environment colour packed when set
  rather than per polygon, and glBegin's setup kept while viewport,
  scissor and depth range are unchanged. Quake 2's timedemo 18.4-19.1 to
  21.3-21.9 fps with the profiling timers on
  ([record](docs/decisions/2026-10-01-gl-vertex-path-profile-quake2-netbook.md)).

### Diagnostics

- V9XTRACE gains flip-wait and frame-interval timers, Mach64 refusals by
  reason, the Gen3 submission's make-up and repeated state, the render
  interface's draw time, the texture-address values applications set, and
  the Gen3 ring plans refused as invalid (shared ABI 2026100106; DRV, VXD, HAL, SETP, ICD and V9XTRACE deploy
  together). The first use is a profile of the netbook's draw submission:
  about two thirds of it waits for the GPU
  ([record](docs/decisions/2026-10-01-hal-submission-profile-on-the-netbook.md)).

Still open: refused Direct3D batches on the Mach64 are dropped rather
than drawn on the CPU; Gen3 still refuses a vertex whose Z is a rounding
step outside [0, 1] (about 0.1% of 3DMark's batches); the Gateway
occasionally hard-locks during Direct3D, unexplained; Serious Sam on the
netbook is limited by video memory, and write-combining and textures in
system memory are planned and parked
([note](docs/plans/netbook-performance-parked.md)).

## 0.9.1 - 2026-09-29

The Rage Mobility release: hardware Direct3D and OpenGL on the ATI Rage
Mobility-M (Mach64LM), measured on one Gateway Solo 2150 laptop. Other
families carry only the shared-core and ICD changes marked below, which
have not been re-measured on their hardware.

### ATI Mach64 (Rage Mobility-M)

- **A Direct3D engine** for the Mach64 3D unit, behind a draw-acceptance
  policy that refuses every state without a passing hardware scene
  ([plan](docs/plans/ati-rage-mobility-hardware-3d.md)). Each state and
  setup word was measured on the Gateway first: fills, Gouraud triangles,
  Z16 test and write, the 36 blend factor pairs, alpha test, fog,
  scissor, texture environments and TEX_CACHE_FLUSH.
- **Textures** from 8 to 256 texels, square, in RGB565, ARGB1555 and
  ARGB4444: DECAL, DECALALPHA, MODULATE, wrap and clamp, nearest and
  bilinear; mip chains with level selection, nearest or bilinear within
  the level (MIPNEAREST, MIPLINEAR), and trilinear (LINEARMIPLINEAR);
  specular; fog over a texture. The HAL places
  textures itself, because DirectDraw's pitch for them is 4096 bytes.
- **Perspective:** the engine multiplies S and T by W itself under
  `TEX_ST_MULT_W`; wrapped coordinates are rebased per triangle, because
  its range ends between u of 1000 and 10000. The rebase centres each
  triangle's coordinates, because the engine's mip level under
  perspective errs by the coordinate itself; the tunnel's walls were 1
  to 1.5 levels too coarse.
- **Every engine fill clears the 3D state first**; a fill carrying the
  previous draw's Z and alpha-test state hard-locked the Gateway
  ([issue](docs/issues/2026-09-28-mach64-hal-first-draw-hard-hang.md)).
- **3DMark 99 Max** completes all 26 tests at 640x480x16 with no
  refusals from 3DMark; a triangle with NaN coordinates or a W not above
  zero is skipped alone, not its batch
  ([record](docs/probe/ati-rage-mobility-m-3dmark99-2026-09-29/README.md)).
- **OpenGL on the Mach64:** Quake 2 runs with hardware textures on the
  Rage Mobility-M, at about 8 fps at 640x480 fullscreen (the stock ATI
  driver: 22). Textures pack on 64 bytes; DirectDraw Blt uses the engine's
  screen copy; MIPLINEAR and LINEARMIPNEAREST are read the DDK's way.
- **Vertex registers are reused within a batch**: a fan's next triangle
  writes only its new vertex. Pixel-exact on the Gateway, and no faster:
  the register writes were not the limit
  ([record](docs/decisions/2026-09-29-mach64-vertex-register-reuse-physical.md)).

### OpenGL (all engines)

- Render interface ABI 3: describe states the smallest surface texture,
  and names the Mach64. The ICD squares textures for an engine that
  samples only squares, drops alpha tests that cannot discard, takes
  unclipped fan triangles without re-clipping, and logs frames and time
  per report. Measured on the Gateway only; on the ViRGE the square copies
  now apply to its non-square textures, untested there.

### Packaging

- **Version resources:** every shipped DLL, EXE and display driver
  carries a VERSIONINFO (Explorer's Properties > Version), its numbers from
  `build.h` and the build id in FileVersion. The two VxDs do not yet: the
  DDK's ADRC2VXD is a 16-bit tool.

### Survey and BIOS

- Every INT 10h call goes through one routine; VBE 4F11h had been writing
  to DS:0000.
- The ROM is summed over both lengths when the header and PCIR disagree,
  and the PCIR class code and CPUID model are read where they are.

Still open on the Mach64: mip level boundaries a third of a level
coarser than Direct3D's (the engine's own, with no working bias), an
occasional lock after a cold boot, LINEARMIPNEAREST, fog with blend, no
CPU fallback for refused draws (Quake 2's particles), and Quake 2 at a
third of the stock driver's frame rate.

## 0.9.0 - 2026-09-27

The OpenGL release. Velocity9x now has an OpenGL 1.1 installable client
driver, V9XGL.DLL, loaded by Windows' own OPENGL32.DLL and drawing
through the same render core as Direct3D. Quake 2 runs on the Intel
GMA 950 with hardware textures and on the software engine, Serious Sam on
the GMA 950, and the ViRGE draws what its S3D can express. Measured on the netbook
(945GSE), A8U4I5 (physical ViRGE/DX) and the 86Box guests.

**Packaging:** every family's package carries V9XGL.DLL, and its INF
copies it and registers it under
`HKLM\Software\Microsoft\Windows\CurrentVersion\OpenGLDrivers`
(`Velocity9x` = `v9xgl.dll`), so an install through Display Properties
sets up OpenGL too. With the ICD the families no longer fit one floppy
together, so the transfer disk is now one disk per family,
`build\floppy\<family>`, each about 810 KB
([issue](docs/issues/2026-09-26-floppy-over-capacity-with-opengl-icd.md)).

### OpenGL

- **The ICD** answers OPENGL32's contract: the display driver's
  OPENGL_GETINFO escape, the `Drv*` exports and a 336-slot dispatch table
  generated from one manifest. It offers a double-buffered 16-bit colour,
  16-bit depth format on 16 bpp desktops the engine can draw into (565 or
  555; 555 only on the ViRGE), and OPENGL32's generic formats otherwise
  ([record](docs/decisions/2026-09-26-phase3-icd-clears-and-presents-through-opengl32.md)).
- **Implemented:** the matrix stacks, immediate mode, vertex arrays with
  all fourteen interleaved layouts, clipping in clip space (the scissor
  box included, as geometry), texture objects and images with the table
  3.18 environments, state queries, glReadPixels for the colour formats,
  front-buffer drawing, and GL_NONE. Every pure module is host-tested; the
  remaining entry points set GL_INVALID_OPERATION and are listed in the
  [requirements inventory](docs/plans/opengl-1.1-requirements.md).
- **Quake 2 on the GMA 950:** 1.2 fps with every texture drawn by the CPU,
  11 with square textures sampled by Gen3, 22 with non-square ones, 28
  with triangles held across glEnd (`timerefresh` at demo1's spawn point;
  [record](docs/decisions/2026-09-26-phase5-quake2-gen3-hardware-textures.md)).
  Fullscreen and `vid_restart` work.
- **Serious Sam** on the GMA 950: its letterbox scissor, 1x1 textures and
  the part's 5 MB of free video memory no longer send it to the CPU -
  1.78 million triangles on Gen3 in a demo session, none refused
  ([record](docs/decisions/2026-09-26-phase5-serious-sam-on-gen3.md)).
- **The ViRGE** samples OpenGL textures where the S3D can express them
  exactly: square 1555 and 4444 maps (RGB images converted at upload).
  Non-square textures, textures under 4 texels and blends other than
  source alpha over its inverse are refused, not drawn wrong; the Quake 3
  demo's menu model draws, its text does not
  ([record](docs/decisions/2026-09-26-phase5-virge-hardware-textures-for-opengl.md)).
- **Logging** for bring-up: the ICD writes `C:\V9XDIAG\V9XGL.LOG`, with
  per-path batch and texture counters every ten seconds and each state an
  engine refuses.

### Render core and HAL (all engines)

- **A neutral render core** (`src/display32/r3d/`): the clipper, list
  builder and cull decision moved out of the Direct3D front end, and every
  engine draws from a neutral description. The V9XDDP probes and 3DMark 99
  measured the same before and after on the ViRGE, the software engine
  and the netbook.
- **Render interface v2**, exported by V9XHAL.DLL: versioned, stateless,
  validated before anything is read or emitted, taking the Win16 mutex
  itself. Describe states each engine's hardware texture limits.
- **Draining is three-state** (done, busy, abandoned): a Gen3 drain that
  times out is reported instead of treated as finished, and DestroySurface
  no longer leaks a Gen3 block after a slow drain.
- **A refused draw falls back to the software engine** on Gen3, after a
  drain; not on the ViRGE, where the shared 555 frame is unmeasured.

### CPU rasterizer

Non-square textures, texel alpha and the alpha test, the whole blend
factor set, a scissor and colour mask, perspective-correct texture
coordinates, mip chains and post-texture fog - for the render interface.
Direct3D on the software engine keeps the caps it advertised.

### Gen3 (GMA 950)

- Textures that are non-square or down to one texel are placed, bound
  and sampled. The Direct3D caps still say square and at least 8, so
  Direct3D applications are offered nothing new.
- 3DMark 99 after the render-core move: 669 at 1024x576 (643 in 0.8.1),
  the difference unattributed.

Still open: the ViRGE's missing blends
and non-square textures; a Gen3 and CPU-fallback disagreement in one
Quake 2 frame ([issue](docs/issues/2026-09-26-software-engine-quake2-sky.md));
and video memory, which Serious Sam's textures outgrow on the netbook.

## 0.8.1 - 2026-09-25

An Intel GMA 950 release. Everything here was measured on the netbook
(945GSE, MICHAEL-NETBOOK); the S3 and other families carry no functional
change beyond the shared Direct3D core items marked below.

- **3DMark 99 renders on the Intel**, and fast enough to score: 717 at
  640x480 once mip chains are laid out by the HAL
  ([record](docs/decisions/2026-09-25-mip-trees-on-gen3.md)), and 244 to
  643 at 1024x576 across a padded Z pitch, a 2112-byte scanout stride,
  flip buffers at the display pitch and textures placed at their own pitch
  ([record](docs/decisions/2026-09-25-placing-plain-textures-on-gen3.md)).
- **3D WinBench 98's quality suite** runs to the end on the Intel:
  WRAPU/WRAPV wrap the short way, and Decal, Mirror, Add and Modulate
  blending pass. Back faces are culled in the Direct3D core, which is
  shared by every engine
  ([record](docs/decisions/2026-09-25-back-face-culling-in-the-d3d-core.md)).
- **DirectDraw blits run on the Gen3 blitter.** Half-Life's per-frame
  present went from about 33 ms on the CPU to 0.6 ms; fills from 6 ms to
  0.3 ms ([record](docs/decisions/2026-09-25-gen3-engine-blits-half-life.md)).
- **The application's alpha test is drawn**, so Half-Life's see-through
  fences are see-through instead of black
  ([record](docs/decisions/2026-09-25-gen3-runtime-alpha-test.md)).
- NaN is detected from the bits in the Direct3D core (every engine),
  because Watcom's float compares never see one.
- **Installing:** the intel-gma package is for `8086:27AE` only. Its mode
  list is the video BIOS's: 640x480 and 1024x576 at 8 and 16 bpp. The
  panel has 576 lines, so there is no 800x600.

Still open: the Gen3 heap may fragment under repeated benchmarks
(`docs/issues/`), 4% of Half-Life's draws are untextured for a non-square
texture, and the CPU still waits on the GPU after every batch
([plan](docs/plans/intel-gen3-async-submission.md)).

## 0.8.0 - 2026-09-23

The first packaged release since 0.7.1. The version number was set on
2026-09-17, when the Intel GMA 950 first ran Final Reality textured; that
bring-up is the last subsection below. Everything after it falls into three
groups:
- Direct3D core fixes shared by every engine, found by running 3DMark 99 and
  Final Reality against S3's own driver on the emulated ViRGE/DX.
- Perspective texturing and edge clipping on the S3D, measured on a physical
  Trio3D/2X (A8U4I5).
- Presentation and depth work on the Intel GMA 950, measured on the netbook.

Two problems stay open: the intermittent Final Reality flicker on both
cards, and 3DMark 99 drawing nothing on the Intel. See **Still open** below.

### Direct3D core (all engines)

- **DrawPrimitives state changes are applied.** `V9xD3dDrawPrimitives`
  stepped over the state pairs interleaved in its data, so 3DMark 99 ran a
  whole benchmark without ever setting a filter, and state blocks longer
  than 64 were discarded outright
  ([record](docs/decisions/2026-09-20-the-state-changes-were-being-stepped-over.md)).
- **DirectDraw is told `GetDriverInfo` exists, and extended caps are
  answered.** `DDHALINFO_GETDRIVERINFOSET` was never set, so the runtime
  never called the entry point the driver published. With it set, the
  runtime asks for twelve GUIDs; `GUID_D3DExtendedCaps` is now answered with
  each engine's own texture limits instead of limits the runtime invented
  ([record](docs/decisions/2026-09-20-the-runtime-asks-for-twelve-guids-and-now-gets-extended-caps.md)).
- **Indexed primitives, strips, fans and long lists are drawn.**
  - DrawOneIndexedPrimitive was advertised and stubbed; it now draws lists
    and strips
    ([record](docs/decisions/2026-09-20-the-indexed-path-was-advertised-and-stubbed.md)).
  - The single-primitive path takes a list of any length.
  - DrawPrimitives takes triangle fans. Fans were every test Final Reality
    runs, so it went from a black screen to a rendered scene
    ([record](docs/decisions/2026-09-20-final-reality-renders-a-scene-triangle-fans-were-the-whole-benchmark.md)).
- **A refused triangle no longer aborts the frame, and an unsupported shape
  is declined rather than failed.** Final Reality quit on
  `DDERR_INVALIDPARAMS` from shapes the driver should have handed back to
  the runtime
  ([record](docs/decisions/2026-09-20-a-refused-triangle-was-aborting-the-frame.md)).
- **The DX5 draw paths clip.** DrawOnePrimitive, DrawPrimitives and
  DrawOneIndexedPrimitive passed unclipped vertices, and the S3D declines any
  triangle with a vertex off the screen. So every full-screen quad was
  dropped: 3DMark 99's fill-rate test drew black and its filtering tunnel
  lost its walls. One run declined 66,990 triangles; after the fix, none.
  - The clipper now cuts at the viewport edge, 640 rather than 639, and
    lets the hardware clip rectangle discard the last pixel.
  - It interpolates texture coordinates perspective-correctly.
  - Gen3 is left on its measured unclipped path
  ([record](docs/decisions/2026-09-23-the-dx5-draw-paths-never-clipped.md)).
- **Flat shading is honoured in the core**, by copying the provoking
  vertex's colour, instead of being claimed and ignored.
- **Alpha-test render states are recorded and counted**, so a capture shows
  whether an application asks. None of the engines draws an alpha test.
  3DMark 99 asks for none, even with alpha-compare caps published
  ([record](docs/decisions/2026-09-23-the-tunnel-texture-has-no-checker.md)).

### S3 ViRGE/DX and Trio3D/2X

- **Perspective-correct texturing.** The device published
  `D3DPTEXTURECAPS_PERSPECTIVE` but drew every texture affine. Triangles
  whose rhw values differ now use the perspective command types and W
  registers, with S3's DDK encoding, checked against 86Box. Their mip level
  is computed at each vertex and interpolated across the triangle.
  Equal-rhw triangles, which covers every probe rung, keep the old encoding
  bit for bit.
  - On the Trio3D: the tunnel walls converge on the vanishing point, and
    texture-rendering tiles and fill-rate lettering are sharper.
  - 3DMark's fill-rate figures fall from 73.6 to 9.2 Mtexels/s (single) and
    from 73.5 to 34.2 (multi). The old figures timed frames in which nothing
    was drawn
    ([record](docs/decisions/2026-09-23-perspective-texturing-on-the-s3d.md)).
- **Flip timing.**
  - The start address is written at the blank-to-active edge.
  - A flip completes when the retrace ends, not when it begins.
  - Direct3D draws wait while a flip is pending, and a batch whose wait
    runs out is refused rather than drawn into the visible buffer.
  - On a part with no 3D-done bit, the engine-idle bit is confirmed over
    consecutive reads, because it was measured settling falsely
    ([record](docs/decisions/2026-09-19-the-virge-idle-bit-lies-and-it-is-still-not-the-flicker.md)).
  - None of this fixed the flicker; see **Still open**.
- **Measured, and not a driver fault:**
  - 3DMark 99's filtering tunnel has no checkerboard on this card. The
    texture in video memory is a smooth gradient: 65,536 texels, no edges.
    3DMark does not send the checker, most likely because it comes from a
    multiplicative blend the S3D lacks.
  - Fill rate is dimmer than on other cards, for want of additive blending.

### Intel GMA 950 (945GSE)

- **Runtime Direct3D and the flip are on by default.** The arm-file keys
  are now off switches
  ([decision](docs/decisions/2026-09-18-intel-runtime-3d-and-flip-on-by-default.md)).
  Of the bring-up items that were open and gated off, the flip is now on,
  and the depth test is resolved below.
- **The depth comparison the application asks for is emitted, not LESS
  alone.** 85% of a 3DMark 99 run had been drawn with no depth test
  ([intel98](docs/decisions/2026-09-20-intel98-eighty-five-per-cent-of-the-run-had-no-depth-test.md),
  [intel99](docs/decisions/2026-09-20-intel99-the-depth-fix-works-and-changes-nothing-visible.md)).
  The fix works, and the picture is unchanged.
- **Blending** is enabled for the one factor pair measured on silicon,
  SRCALPHA/INVSRCALPHA. MODULATE takes its own alpha. ALPHAFLATBLEND is
  withdrawn, because nothing here gives a flat triangle one alpha.
- **The Gen3 flip, rebuilt against i915.**
  - The pending bits were wrong, and every flip was declared done at once
    ([audit](docs/decisions/2026-09-18-intel-gen3-page-flip-audit.md)).
  - The flip is issued through the ring.
  - The plane base is written in active video, since it latches at the start
    of the blank
    ([record](docs/decisions/2026-09-18-intel-plane-base-latches-at-vblank-start.md)).
  - A flip completes on a frame-counter tick.
  - Direct3D draws hold until the pending flip is taken.
- **Batches complete through a status-page breadcrumb**, the way i915 does
  on gen3. Each batch now flushes the render cache first and invalidates the
  texture cache
  ([record](docs/decisions/2026-09-19-intel86-the-completion-channel-works-and-the-flicker-is-not-unfinished-drawing.md)).
- **The display watermark is programmed**, with its depth taken from
  DSPCNTR. The BIOS never reprograms it. The pipe still underruns with it
  correct
  ([record](docs/decisions/2026-09-20-intel96-the-watermark-is-programmed-correctly-and-the-pipe-still-underruns.md)).

### Still open

- **The Final Reality flicker, on both cards.** One frame in eight or nine
  shows only the clear and the sky band. Five mechanisms have been measured
  and closed: premature completion, buffer ownership, draws racing a flip,
  unfinished drawing, and a leaking flip window. The cause is not known
  ([state of play](docs/issues/2026-09-19-the-flicker-state-of-play.md)).
- **3DMark 99 draws nothing on the Intel.** The draws are aimed at the three
  presented buffers and the back buffer still reads black
  ([intel102](docs/decisions/2026-09-20-intel102-the-draws-are-aimed-correctly-and-still-nothing-lands.md),
  [plan](docs/plans/intel-3dmark99-missing-textures.md)).
- **Final Reality renders green speckle on the emulated ViRGE**
  ([issue](docs/issues/2026-09-20-final-reality-renders-green-speckle-on-the-virge.md)).
- **The Trio3D's two blend states.** Every run this week was in the bad one
  (`TexMatrixOk=90`). The last register that seemed to track the state,
  Input Status 0 bit 4, stopped tracking it on boot 104.

### Diagnostics and research

- **Measurement tooling.** A present trace and a submission-count rule,
  host-tested, record which batches actually reached the hardware. The
  capture adds a draw-target census, back-buffer and retired-buffer
  readbacks, uptime and client stamps, and a trace file that rolls over, so
  two games in one boot can be told apart.
- **Documents only:** a Gen3 document inventory, an OpRegion review against
  the 945
  ([record](docs/decisions/2026-09-22-the-945-has-the-opregion-registers-the-spec-does-not-name-it.md)),
  a GMA 950 2D plan and a Voodoo3 engine plan.
- **The survey reads a linear window above 16 MB.** INT 15h AH=87h builds a
  24-bit descriptor base, so the aperture step could never reach where VLB
  windows are actually placed - the Trio64V+ VLB report submitted to the
  Vogons thread on 2026-08-28 put the window at `62000000h` and came back
  `skipped`. `V9XSURV` now reads through a read-only unreal-mode excursion
  above the ceiling and keeps the BIOS service below it, naming in the report
  which produced the bytes, and refusing outright without a confirmed 386 in
  real mode. It proves the flat read against the BIOS ROM first, because
  otherwise a dead window and a flat read that never worked are the same
  report. Measured in 86Box on a ViRGE/DX at `E0000000h`
  ([evidence](docs/decisions/2026-09-22-survey-flat-read-86box.md)).
- **The survey's safety contract was relaxed, narrowly and on purpose.**
  `lgdt` and a write to `cr0` were banned outright; they are now permitted for
  that one sequence, and in exchange the build gate pins the `cli`, the
  clearing of PE, the reset of FS and the self-test comparison, newly refuses a
  store through the flat segment, and keeps `lidt`, CR1-4 and the debug
  registers banned. Eighteen gate mutations are rejected where fifteen were.
- **`parse-vga-survey.ps1` no longer blames a memory manager for a flat read.**
  Its virtual-8086 caveat named INT 15h AH=87h unconditionally, which would
  have discredited reports produced by a path that refuses to run in V86 at
  all. It is method-aware, and warns when a flat read's self-test did not pass.
- **The ViRGE's VL defect is named, and it is not the MMIO window.** mkarcher
  answered this project's question in the thread: the fault needs framebuffer
  access and certain MMIO regions to be *mixed*, the damage is silent
  configuration corruption that locks the bus later, and the exact pattern is
  under NDA. That retires the DOS-box mode-transition theory, rejects the
  B-window and any ViRGE/DX substitution, and puts the configuration the VLB
  plan had chosen inside the susceptible set - the mixing he describes is this
  driver's own architecture
  ([decision](docs/decisions/2026-09-22-virge-vl-mmio-framebuffer-mixing.md),
  [revised plan](docs/plans/virge-vlb-old-mmio.md)).

### Intel GMA 950 bring-up (2026-09-17)

Hardware Direct3D on the Intel GMA 950 (945GSE), the first engine outside
S3, as it stood when the version was set. The flip and the depth comparison
were open then; both are covered in the Intel subsection above. Run
nowhere but `MICHAEL-NETBOOK` (captures `C:\temp\intel52` through
`intel60`).

- **A 32-bit ring submission path for the Gen3.** The HAL builds each
  batch from the application's geometry, runs it through the same decoder
  allowlist the armed diagnostics use, writes the ring and waits for the
  head. Runtime 3D is permitted per machine by `V9X3D ON` writing
  `IntelRuntime3D=1`, and refused by default
  ([amendment](docs/decisions/2026-09-15-intel-phase5-errata-gate.md),
  [first application draw](docs/decisions/2026-09-16-intel-gen3-first-application-draw.md)).
- **Textures, depth and modulate on the runtime path**, each measured on
  the armed scenes first: RGB565 sampling, a 16-bit Z buffer with LESS and
  optional writes, and texel-times-vertex-colour through a constant
  fragment program
  ([audit](docs/decisions/2026-09-16-intel-gen3-modulate-and-depth-audit.md),
  [measured](docs/decisions/2026-09-16-intel-gen3-depth-test-and-modulate.md)).
- **Final Reality black screen: three faults, one record.** The texture
  table dereferenced a released surface wrapper on teardown (resolved once
  at creation now); an 11,644-byte stack frame in the draw path, in a DLL
  built without stack probes, stopped the first RenderPrimitive of every
  boot from returning (arrays moved to file scope); and the game's
  textures were ARGB4444 against a driver offering RGB565 alone, then
  placed in system memory because the device caps never said the engine
  textures from video memory. ARGB1555 and ARGB4444 are built, decoded
  and published; `TEXTUREVIDEOMEMORY` is claimed. The game runs textured
  ([record](docs/issues/2026-09-16-final-reality-renders-black-and-the-hal-faults.md)).
- **The Gouraud scene** replaces the alpha-test scene in the armed table:
  one triangle, a primary at each corner, interior probes that must not
  read the fill
  ([flat shading issue](docs/issues/2026-09-17-flat-shading-is-claimed-and-the-provoking-vertex-is-not-programmed.md),
  [fill rule](docs/decisions/2026-09-17-intel-gen3-fill-rule-documented-by-intel.md)).
- **The probe rolls its results over** at 24,000 bytes; KRNL386 copies the
  whole file through one segment on every write and faulted at 34,020
  ([issue](docs/issues/2026-09-17-the-probe-kills-itself-writing-its-own-results.md)).
- **Open, and gated off.** The Intel flip path is in the binary behind
  `IntelFlip=1` (`V9X3D FLIP`) and has never written the plane base on
  silicon; a read-only scanline watch runs first. The depth test is skipped
  on draws asking for a comparison other than LESS. Both are in the record
  above.

## 0.7.1 - 2026-09-11

Bug fixes for the software Direct3D engine. The main one was found by running
Final Reality rather than the probe: it drew the Robots scene with no textures
at all through this driver, and fully textured through Microsoft's software
rasterizer, on the same guest in the same boot. Every call returned success.
The rest of the release is that fix, a related blending fix, and a
measurement of an option added here.

- **Textures created without an explicit pixel format were never sampled.**
  When `DDRAWISURF_HASPIXELFORMAT` is clear, the surface uses the primary's
  format. That is why `ddpfSurface` must not be read without the flag, but it
  is not a reason to refuse the surface. Both texture classifiers refused it
  anyway, so a texture created the ordinary way - letting the runtime pick
  the format - was silently never sampled. Final Reality's Robots scene
  refused 39,793 of them and drew the whole scene in untextured Gouraud.
  `v9x_d3d_target_layout` has handled the same flag correctly for the render
  target since 2026-09-02, falling back to `vmiData.ddpfDisplay`; the texture
  functions never got that fallback, and they have it now in both engines.
  After the fix the same scene runs textured, with every refusal counter at
  zero across 466 textures and 8,753 primitive calls
  ([record](docs/decisions/2026-09-11-a-texture-with-no-pixel-format-is-in-the-displays-format.md),
  [issue](docs/issues/2026-09-11-every-final-reality-texture-is-refused-for-having-no-pixel-format.md)).
  The hardware path is changed too. Its comment claimed the refusal was
  correct because the display is 5:6:5, which is wrong on the 5:5:5 desktop
  this driver selects for hardware Direct3D. That change has not been run on
  a ViRGE.

- **The software engine now supports DESTCOLOR blending.** It is implemented
  as a source factor and advertised, so `dwSrcBlendCaps` reads
  `ONE | SRCALPHA | DESTCOLOR`. The four factors it had were copied from
  S3's own ViRGE driver, which describes the S3D unit rather than a CPU
  rasterizer; DESTCOLOR costs this engine one multiply per channel, on pixels
  that are already being blended. It uses the exact divide rather than a
  shift, because a lightmap that lights nothing multiplies by white, and an
  approximate divide would darken the frame by one level everywhere the pass
  touched. It is advertised as well as implemented because applications check
  the caps before attempting the pass. Tested on the Trio64 guest with a new
  probe cell that can tell a multiply from a skip - green over magenta, which
  share no channel - and there is no measurable cost: the benchmark's alpha
  rung is identical in RAM and VRAM
  ([record](docs/decisions/2026-09-11-the-lightmap-pass-now-draws.md)). The
  hardware engine keeps its four factors and its own `describe_caps`.

- **`D3DSoftSysMem` makes no difference to Final Reality.** The option is new
  in this release - the entry below adds it - and it was added on the
  assumption that texel reads across the aperture are the main cost in a
  textured draw, without timing it. A new test guest confirmed that
  assumption: aperture reads do not get faster with a faster CPU, and a 2.7x
  faster CPU gives only 1.4x on a video-memory target. The option still makes
  no difference, because DirectDraw never puts Final Reality's textures in
  system memory, and advertising `D3DDEVCAPS_TEXTURESYSTEMMEMORY` does not
  change that. The run with the option **off** shows it: system-memory
  textures are refused and counted when it is off, and a full run of the
  scene created 349 textures with every refusal counter at zero
  ([record](docs/decisions/2026-09-11-d3dsoftsysmem-buys-final-reality-nothing.md)).
  No code changed. The 2026-09-10 record is amended so it no longer implies
  an unmeasured speed-up. The option stays off by default, and still works
  for an application that asks for system-memory textures itself.

- **Two new probe cells.** `BlendMultiply` draws green over magenta, so a
  correct multiply, a skipped draw and an opaque draw each produce a
  different colour. The older `BlendModulate` cell draws white, and white
  multiplied by anything is that thing, so it cannot tell a multiply from a
  skip. `DisplayFmtTex*` creates a texture without specifying a format - the
  case real applications hit, which no cell covered - and reports what
  DirectDraw chose for it. **That cell has no pass/fail key.** With the fix
  in place, and Final Reality rendering the same kind of texture correctly,
  its own draw still writes nothing. A pass/fail key would report a failure
  the driver does not have, so the cell reports its readings and nothing else
  until that is explained.

- **New test guest for benchmarking the software rasterizer.**
  `Win98SE-Fast-D3D` on agent port 9878: ASUS CUBX 440BX, Celeron Mendocino
  533 - the fastest CPU in this 86Box build, whose binary has no Pentium III
  family at all - 256 MiB, and a Voodoo3 3500 AGP driven through the `vbe`
  package. Against the Pentium MMX 200 guest the rasterizer runs 3.6x to 5.0x
  faster on a RAM target and 1.4x to 1.8x on a video-memory one, with all 24
  pixel and depth hashes identical. Swapping the ViRGE/DX for the Voodoo3 on
  the same CPU isolates the bus: AGP reads are 2.09x quicker and writes 0.61x,
  so textured and depth-tested scenes gain 1.5x to 1.8x while untextured
  fills get slower ([guest](docs/vm-environment.md)). Also recorded there:
  build 9001 does have `trio3d2x_agp`, so the `8A13` alias's note that no
  emulator profile exists for it is out of date.

- **The software engine skips blend factor pairs it cannot express, instead
  of drawing them opaque.** `DESTCOLOR` over `ZERO` is the multiplicative
  pass a lightmap uses. The destination is what the frame has already drawn,
  so a correct multiply by white leaves it unchanged, and drawing the pass
  opaque paints white over the scene. That is what produced 3DMark 99's
  saw-toothed panels on the hardware path, which has skipped and counted
  these pairs ever since. The software engine deliberately did the opposite,
  on the argument that refusing would report failure for a legal draw; but
  skipping the triangles is not refusing, and the HRESULT stays zero either
  way. The probe's `BlendModulate` cell read 992 on the emulated ViRGE and
  65535 here, and now reads 992 on both, with `D3dBlendSkipped=1` and
  `D3dBlendLastPair=0x00090001` naming the pair
  ([record](docs/decisions/2026-09-11-the-software-engine-drew-an-inexpressible-blend.md)).
  Superseded the same day for this pair, which is now implemented rather than
  skipped - see the DESTCOLOR entry above. The skip and its counter remain,
  and still cover every factor pair outside the five.

- **The software engine can sample textures in system memory, with
  `[Velocity9x] D3DSoftSysMem=1`.** It used to refuse any
  `DDSCAPS_SYSTEMMEMORY` texture, because it reaches textures through the
  framebuffer aperture - which meant every textured pixel read its texels
  across the PCI bus, the cost the scalar plan identifies as probably
  dominant. The setting publishes `D3DDEVCAPS_TEXTURESYSTEMMEMORY` beside the
  video-memory cap and gives the engine a second addressing path: an offset
  into the aperture as before, or the surface's own linear address. Off by
  default, because that second path can only bounds-check a surface against
  its own extent, where the first checks it against the aperture. Tested
  through the installed driver on the Trio64 guest: the test pixel is white
  when refused and green when allowed
  ([record](docs/decisions/2026-09-10-software-d3d-system-memory-textures.md)).
  It went in with no speed claim through the driver, because the benchmark
  that measured the RAM-versus-VRAM gap never loads the HAL. That timing was
  taken before this release shipped and came out at zero for Final Reality,
  for a reason the option cannot fix - see the entry above.

- **The software engine now counts its texture refusals**, in the diagnostics
  the ViRGE path has used since 3DMark 99. It used to refuse silently, and a
  refused texture draws as untextured Gouraud in the vertex colour, which
  looks exactly like a texture full of that colour. The counters immediately
  identified a capability bit that was being erased within one boot.

- **`engine_caps` is written in two places, and the second erased the new
  capability bit.** `v9x_dd_refresh_framebuffer` runs on every DirectDraw
  session setup and rewrites the word from scratch, so the new system-memory
  permission - added to `v9x_dd_stamp_engine_caps` alone - never reached the
  engine. `V9XHW.INI` reported it as allowed, because that reads the setting
  rather than the word. Both sites set it now.

- **`fail-hardware-aperture` covered four different failures, two of which
  set no stage code.** A failed DPMI selector allocation, and a live selector
  whose aperture has moved, both returned from `V9XMAPAPERTURE` without
  touching the stage code, so they inherited the aperture read's 3 and were
  reported as that. The helper's own header says it owns codes 4 to 7, but
  two of its exits set nothing. The allocation failure now sets 4, the moved
  aperture sets a new 11, and the PCI BAR read numbers its own four refusals:
  12 index, 13 the configuration read, 14 an I/O-flagged BAR, 15 out of range
  or misaligned, with 3 restored on success so that a later failure cannot be
  blamed on a read that worked. Any earlier investigation that trusted that
  stage name could have been looking at any of four faults.

- **Diagnostics written during a failing Enable never reach the disk.**
  Measured three times on a Millennium guest - the aperture value, a pre-call
  marker, and both again with an explicit profile flush - while the coarse
  stage, written later from `ddi.c`, lands every time. The serial trace is no
  alternative there: that guest's COM1 reads 0xFF from the driver's port
  check through both the File and named-pipe devices. So the stage code is
  the only way to get information out of that window, and `v9x_write_ini_key`
  now flushes anyway
  ([record](docs/decisions/2026-09-10-the-2064w-in-a-guest.md)).

- **Windows 98 has an inbox driver for the MGA-2064W**, and it is the one
  this family replaces: `DXMGA.INF` binds `PCI\VEN_102B&DEV_0519` to
  `MGAPDX64.DRV` with its own `mgapdx64.vxd` mini-VDD. So the guarded
  candidate's install route exists on a stock machine with no vendor
  download, and the accepted mixed-pair boundary is reachable. Observed in an
  86Box Millennium guest, where the candidate loads, refuses, and leaves
  Windows to fall back to VGA without corruption - the designed behaviour,
  seen on this chip for the first time. It is not a working driver on that
  card yet, and the refusal is not localised.

- **The Matrox candidate now covers a second chip: the original Millennium,
  MGA-2064W (`102B:0519`).** Its own BIOS, executed on an emulated CPU with
  I/O passed through to the card, advertises `0101h`, `0111h`, `0114h` and
  `0117h` with a linear framebuffer at `FD000000h` - this card's BAR1 base,
  which confirms the BAR inversion the chip was suspected of and settles
  whether the family's VBE path can reach it. `V9X_HW16_DEVICE` gains a
  per-chip `framebuffer_bar` (appended last and zero, so every other family
  reads BAR0 exactly as before), `V9XPCIREADBAR0` becomes `V9XPCIREADBAR` and
  computes its configuration offset from the index, and the policy backend
  takes both Millennium ids. The manifest lists three modes rather than
  four: this BIOS pads `0114h` to 1920 bytes per scan line where the driver's
  table asks for 1600, so that mode is not listed until someone has set it.
  `VideoMemoryBytes` is a 2 MiB floor, because the BIOS's 8 MiB figure is its
  own BAR window and the aperture probe refused to call anything installed
  memory
  ([record](docs/decisions/2026-09-10-the-2064w-is-drivable-by-the-vbe-path.md)).
  Guarded candidate only: no mode has been set on this card by anything, and
  its framebuffer aperture accepted only 2-byte accesses in the mode it was
  measured in.

  **Corrected 2026-09-11, after this release shipped.** The last two
  sentences are wrong and the memory reasoning with them. The aperture is
  gated by CRTCEXT3 bit 7, which the firmware leaves clear; with that one bit
  set it round-trips 32-bit accesses, and the card measures 8 MiB by an alias
  probe that never touches the BIOS. The kit has since set `0117h` and
  restored it. The manifest is unchanged - 8 MiB is this card, and the part
  shipped in several memory sizes
  ([record](docs/decisions/2026-09-11-the-2064w-aperture-opens-with-mgamode.md)).

- **The DirectDraw probe's chain rung works; the faults it reported were its
  own.** It clears its Z surface through `DDBLT_DEPTHFILL` before attaching
  it and gives the wall and the sprite two different depths, so the depth
  test is exercised rather than degenerated by `sz = 0` everywhere. It also
  re-fetches its texture handles after a target switch, because the runtime
  retires them when it destroys the context to perform one, and re-creates
  them on the next `GetHandle`. With both, `ChainWallRaw` reads its texture's
  green and `Chain_x12..x48` read `930 806 682 620 464 341 217`, matching
  `Solo_x12..x48`: a depth-tested, alpha-blended, textured draw onto the
  primary chain's back buffer, drawn correctly. The suspicion that the driver
  was losing every texture at a switch was
  [filed and refuted the same day](docs/issues/2026-09-10-a-target-switch-loses-every-texture.md):
  a build that kept the records past `ContextDestroy` changed nothing, and
  `ChainTexDestroys=2` on it showed the runtime retiring the handles itself.
  The DDK's (handle, context) pairing stands.

- **The rasterizer changes are tested through the installed driver, not only
  through the benchmark.** The Trio64 guest has no S3D engine, so under
  `Direct3D=2` - `Direct3DMode=software` - every Direct3D draw goes through
  the CPU rasterizer. The DirectDraw probe on that guest reports zero
  differences across 1117 keys between the preceding HAL and the one carrying
  both rasterizer commits, `Result=COMPLETE` on both, with the four
  texel-alpha and mip rungs reading 0 in each as they have since 2026-09-07
  ([artefacts](docs/probe/software-d3d-2026-09-10-sampler/README.md)). The
  benchmark links the rasterizer directly and never loads the driver, so this
  is the run that shows the engine's own vertex conversion and caps still
  agree with it.

- **Destroying a surface now clears its texture records.**
  `V9xHalDestroySurface` forgets texture records by surface, alongside the
  colour-key equivalent it already called. Handles are retired with their
  context rather than with their surface, so an application that released a
  texture's surface without a `TextureDestroy` left the sampler a freed
  `lpLcl` to read. Found while investigating the entry above, and reachable
  before it.

- **Two reported Direct3D defects were both an uncleared depth buffer in the
  probe.** `IDirect3DDevice2::SetRenderTarget` never reaches
  `V9xD3dSetRenderTarget` on this runtime - measured, `ChainSetTargetCalls=0`
  - because the runtime destroys the context and creates another one on the
  new surface, after which the engine is pointed exactly at the back buffer
  (614400, pitch 1280, the offset the `Solo_*` rung's pixels land on). The
  black back buffer was the probe's own doing: it attaches a Z surface,
  nothing clears it, and every vertex carries `sz = 0`, which loses
  `D3DCMP_LESS` against a stored zero. A two-by-two over depth and the
  viewport identified depth as the cause, and with depth off the same blend
  produced the alpha ramp the chain was said to be unable to draw. Both
  [SetRenderTarget](docs/issues/2026-09-05-setrendertarget-is-accepted-and-ignored.md)
  and the [primary-chain blend](docs/decisions/2026-09-05-a-blend-onto-the-primary-chain-draws-nothing.md)
  are withdrawn
  ([record](docs/decisions/2026-09-10-the-render-target-switch-and-the-uncleared-depth-buffer.md)).
  No driver behaviour changed: the escape that serves the probe's counters
  gained six fields, of which the SetRenderTarget call count comes from the
  trace ring, because two more DWORDs in the diagnostics block took the
  shared block past the 4096 bytes the 16-bit side allocates.

- **The software sampler does its per-draw setup once per triangle instead of
  per pixel, and its bilinear weights now take one multiply.** The texture
  size, wrap mask, bilinear bias and format resolve once per triangle into a
  sampler object; a bilinear pixel's four texel decodes are inline rather
  than four calls with four format tests, and two of its four pitch
  multiplies are gone. All three texel formats share one decode path, because
  each is a field of w bits replicated to eight. Texture coordinates reach
  the sampler in texel units, scaled by a shift, and a WRAP coordinate is
  folded into the first repeat unconditionally. Measured against the commit
  below, on the Trio64 guest in RAM: bilinear 1.28x, depth-tested 1.25x,
  alpha-blended 1.19x, point-sampled 1.19x, untextured scenes unchanged.
  Cumulative on one boot against `c4988fe`: point 1.75x, bilinear 1.53x,
  depth 1.48x, alpha 1.41x, and about half of each in emulated video memory.
  Hashes and the host table unchanged, plus a new host test for bilinear
  ARGB4444, which the corpus did not cover
  ([record](docs/decisions/2026-09-10-rasterizer-texel-units-and-bilinear.md)).
  Two of the plan's proposals were declined on evidence: the nested lerp is
  not pixel-identical in its cheap form and costs more in its exact one, and
  packed two-channel arithmetic does not fit 32 bits at these weights.

- **The software rasterizer's inner loop drops three divides, two clamps and
  two per-pixel dispatches.** `(texel * channel + 127) / 255` becomes a
  multiply and a shift, exact for every value the modulate arm can form and
  asserted against that bound. The colour clamp happens once after the
  interpolator, instead of before modulate, before the blend and inside the
  packer. The depth comparison is a three-bit relation mask resolved per span
  - D3DCMP's own numbering, minus one - and the pixel format resolves to a
  pack and unpack pointer per span. Measured in the existing 86Box guests
  against `c4988fe`: point-sampled modulate 1.45x, bilinear 1.19x,
  depth-tested 1.18x, alpha-blended 1.17x, Gouraud 1.14x in RAM, each smaller
  on the VRAM target, with the host pixel table and all eighteen guest
  colour/Z hashes unchanged
  ([record](docs/decisions/2026-09-10-rasterizer-scalar-fixes.md)). The first
  attempt wrote the clamp and the divide as `static` helpers and was
  **slower** on every untextured scene: nothing in this build inlines - the
  HAL passes no `-o` option - so each helper became a call per pixel. Both
  ship as macros, and that cost is now recorded for the rest of the plan. No
  physical timing: BARRY has not answered since 2026-09-06.

- **Host builds work under Windows PowerShell 5.1 and PowerShell 7.** Shared
  setup preserves the compiler argument quoting; both compilers now use one
  portable source list, including the idle-wait tests. MSVC explicitly skips
  the Watcom-only x87 depth-conversion group, which Watcom still runs.

- **Current support and roadmap status** lives in [docs/STATUS.md](docs/STATUS.md),
  separating release defaults, opt-in work, recorded hardware coverage and
  pending validation. README and active plans now point to the current evidence.

Two faults found on physical Trio64 silicon, on both boards, 2026-09-06. They
arrived tangled and turned out to be separate:

- **A windowed DOS box drops the Trio64 out of enhanced mode.** The DOS VM's
  video BIOS writes 02H to ADVFUNC_CNTL, which the system VDD does not trap.
  The "doubled desktop" is the same DRAM seen as VGA planes, and a text
  command caught mid-transfer never completes. Measured with a new V86 port
  trace in the mini-VDD (`-IoTrace`, `V9XIOTR`); a mini-VDD that swallows
  that one write fixed it six times out of six
  ([issue](docs/issues/2026-09-06-dos-box-doubles-the-desktop-on-physical-trio64.md)).
  **Fixed: the mini-VDD now traps `4AE8H` in every build** and swallows a V86
  VM's write while passing the System VM and all reads through
  (`-NoShieldAdvFunc` for the A/B; `-ShieldAdvFunc` is gone). Measured
  harmless on a physical ViRGE/DX - whose BIOS, the trace shows, never
  touches the 8514/A ports - and on the 86Box Trio64 guest. Its first boot on
  a physical Trio64 is still owed
  ([record](docs/decisions/2026-09-06-advfunc-shield-ships.md)).

- **A8U4I5 with the PCI Trio64 hard-locks on framebuffer read-after-write
  under any driver**, Microsoft's included. Not a Velocity9x defect; the
  board's PCI configuration is the open variable
  ([issue](docs/issues/2026-09-06-a8u4i5-trio64-hard-locks-on-framebuffer-readback.md)).

Instruments from the same day, all kept: `V9XGDI /accel` bisection switches
(`/kinds`, `/ops`, `/nocompare`, `/noescape`) and a per-operation progress key;
`V9XTC32` register capture and `pump` arms; `GdiAccelSync`; `V9X_GDITEXTPROBE`
and `V9XGDI /textprobe`, built for BARRY and not yet run.

Added: **GDI acceleration build `gdi-accel-005` - text on the Trio64**,
compiled in and **off by default** (`GdiAccelText=0`)
([record](docs/decisions/2026-09-06-gdi-accel-005-text.md)). Ordinal 14 is a C
dispatcher now: a plain screen `ExtTextOut` goes through `DIB_ExtTextOutExt`
with two driver callbacks, and the DIB Engine's realized string bitmap is
expanded by the engine as a CPU-data rectangle fill through `PIX_TRANS`, mix
selected per pixel, clipped by the scissors. A callback that cannot draw flags
the string, and the dispatcher has the DIB Engine redraw it in software, so
text is never lost to the engine path. The ViRGE takes the same callbacks with
a `MONOSRCBLT` primitive, **verified on a physical ViRGE/DX** (A8U4I5,
`/accel` PASS, 84 of 84 strings by the engine, none fallen back) after a first
build that swapped the colours: the swap build 004's monochrome upload does is
GDI's mono-BitBlt convention, not the chip's, and a string bitmap must not be
swapped. The 86Box ViRGE mode matrix then passed 11/11 with text on. The
`/accel` harness draws text - opaque, transparent and clipped - and asserts
that bitmaps fire, that nothing falls back, and that ordinal 14 is reached on
every family. `V9X_GDI_STATS` grows eight text counters, to 220 bytes, and a
`V9X_GDITEXTDUMP` escape with a `V9XGDI /textdump` mode returns what the DIB
Engine handed the callback. **Verified on the 86Box Trio64 guest**, where the
first build drew half of every string: the command word lacked the 8514/A
plane-mode bit that declares CPU data as one bit per pixel, and the fix is
`53B3H` for `53B1H`. The Trio64 mode matrix then passed 11/11 with every 8-
and 16-bpp string expanded by the engine, and CrystalMark Retro's Text score
doubled on that guest, 2 to 4, with the other 2D scores unmoved
([record](docs/decisions/2026-09-06-crystalmark-86box-trio64-text.md)).
**Not yet run on a card**: the FIFO pacing is recorded as a hypothesis only
BARRY can answer, and the default stays off until it has.

## 0.7.0 - 2026-09-05

Two things in one release: the S3 Trio3D/2X on the hardware path, and
software Direct3D for every chip that has no 3D engine. The second was cut
as 0.7.0 on 2026-09-02 and never published beyond the private remote; the
three days of Trio3D work that followed are folded in here rather than
numbered separately, so this is the first 0.7.0 anyone downloads.

**The S3 Trio3D/2X works on the hardware path, on real silicon.** The part is
bound to the ViRGE/DX's engine and gets hardware Direct3D; Final Reality
completes at 3.21 overall and 3DMark 99 completes for the first time - 335
marks on its first clean run, and 313 against 475 in a same-boot comparison of
800x600 with 640x480. Six engine defects were found by that card and fixed, two
capabilities became chip-conditional, the DirectDraw probe grew from a checklist
into an instrument, and one of this release's own findings was measured,
published and then retracted.

### Three differences from the ViRGE

`5333:8A13` is an S3D part despite the Trio name, so it runs the ViRGE's hooks
and its register file. Three differences turned up under measurement, and none
of them were in 86Box's model - that emulator has no chip-conditional code in
its S3D unit at all, which is why every one of these needed the card.

- **The Trio3D's 3D stride register needs the texture pitch, not the screen
  pitch.** The ViRGE/DX derives texel addresses from the command word's size
  field and never consults it; the Trio3D's texture unit does. With the screen
  pitch there, 64-texel textures survived and 128- and 256-texel ones read as
  scrambled noise - which is why Final Reality, whose textures are all 64
  across, drew correctly on this card while 3DMark 99 drew every texture as
  static.
- **The Trio3D never sets SUBSYS_STAT bit 1**, the 3D-done bit the idle wait
  had been requiring since the emulator needed it. All 117 matrix cells and both
  render targets wrote a `_Dmiss` delta.
- **Two-pass trilinear filtering does not work on this part.** That is how
  trilinear was synthesised, and here every step came out carrying the channel
  neither of its two mip levels has.

### Six defects the hardware path had

Found on the card or on the emulated ViRGE and fixed:

- a texture bounded by a full mip chain it may not have, refusing surfaces near
  the top of VRAM for room they never used;
- the S3D wrap bit taken from `WRAPU`/`WRAPV` rather than the texture address
  mode, which drew Final Reality's tiled walls as black wedges;
- a flip reported complete before the CRTC had latched it, which is what made
  Final Reality flicker;
- the render target's address read once rather than per draw, so a flipping
  chain rendered into the page on the monitor from the second frame on;
- the mip-level gradients `TdDdX`/`TdDdY` never written, leaving the level
  index to drift with whatever the registers last held;
- blend pairs the S3D cannot express drawn opaque rather than skipped, which
  set 3DMark's lightmap pass fighting its own base pass for depth.

### 5:5:5 desktop support

The S3D writes ZRGB1555 and can write nothing else, so a 5:6:5 desktop
guarantees a mismatch on every 3D pixel. Three places had to agree - the mode
table, the DirectDraw pixel format and GDI - and the third was found last.
16-bit now resolves to 5:5:5 automatically under hardware Direct3D and is
offered on the settings page. Eight colour keys flipped on silicon and nine on
the emulator.

### Two chip-conditional capabilities

Both are negatives, both measured, and both leave the ViRGE/DX byte-identical
in the probe as the control:

- `V9X_DD_ENGINE_CAP_S3D_TWO_PASS` - trilinear degrades to bilinear on the
  level the chip selected rather than emitting a second pass whose result is
  wrong.
- `V9X_DD_ENGINE_CAP_S3D_UNLIT_ALPHA` - a blended `UNLIT` draw is expressed as
  `LIT` with `MODULATE` and a forced flat-white Gouraud colour, which is the
  same fragment through the pairing this card gets right. In a 3DMark run the
  whole population moved: 25,439 such draws before, zero after, at 472 marks
  against 475.

### The idle wait adapts to the part

`src/common/donewait.c` decides, in host-tested arithmetic, whether to keep
spinning for a 3D-done bit. One sighting retires the question for good; only 64
consecutive misses with nothing ever seen decide against a part. On A8U4I5 the
matrix block halves, 840 ms to 435 ms, with no pixel changed, and one 3DMark run
skips 483,491 full spins. On the emulator the rule never fires.

### The probe now sweeps ranges instead of sampling points

`V9XDDP.EXE` now walks spaces rather than sampling points: a 117-cell texture
matrix over size, format, layout and filter with the driver's own counters
beside every cell; an alpha transfer curve over three rotated operand pairs; a
forced-encoding sweep that puts all four encodings of the command word's alpha
field through one draw; a four-level mip ladder that says which level was read;
a sprite rung crossing depth, filter and shade mode; an alpha ramp interpolated
across one triangle over a textured destination; a census of every distinct S3D
command word a run used; and stage markers that survive the process dying.

`docs/probe/README.md` records what three of them taught: **an `*Ok` key that
tests the ends of a range is a regression check, not a measurement.** The
matrix's alpha cells drew over black, where "kept the destination" and "wrote an
opaque black box" are the same reading. `AlphaCurveOk` tested A=0, A=15 and
monotonicity, and passed a part whose every interior step was wrong. In both
cases the raw values were correct and present, and only the verdict was weak.

### Two findings retracted

Two decision documents of 2026-09-04 concluded that the Trio3D/2X performs no
alpha blend under any encoding of the command word's alpha field. **That is
wrong**, and both now carry a banner saying so. A controlled A/B - one variable,
two boots, the trilinear two-pass restored and nothing else touched - showed the
two-pass was not the cause. The correction that followed, that a power cycle
clears the state and a warm restart does not, was also wrong and is also
retracted in place: a deliberate power cycle left the card in the bad state,
and an A/B of the driver against the pre-diagnostics pair left the driver out
of it too.

What stands is that **the card has two states, and blending is correct in one
and wrong in the other.** `TexMatrixOk` reads 108 of 117 in the good state
and 90 in the bad one, with only the alpha cells and the sprite rung moving;
mip selection and every unblended cell are the same in both. The trigger is
not known. All three transitions on record coincide with the machine going
away and coming back, once with nothing executing. A VGA survey was taken in
the bad state and in the good state on two boots each side of a warm restart:
nothing it reaches distinguishes the states - the two bytes that differed
between the first pair differ again between two good boots - and it does not
reach the S3D engine, where a blend fault would live
(`docs/decisions/2026-09-05-a-register-capture-of-both-trio3d-blend-states.md`).

Every Trio3D alpha measurement this project took before 2026-09-04 was made in
the bad state, and a Trio3D result is only meaningful beside its `TexMatrixOk`.
The documents stay where they are, because a wrong decision is still evidence
about how it was reached.

### 4 MiB limits the usable resolution

At 800x600x16 with a triple frame buffer and a 16-bit depth buffer, 3DMark 99's
own page reports 3,750 KB of 4,096 KB consumed before a single texture. Under
that pressure DirectDraw cannot lay mip chains out contiguously, the engine's
contiguity guard correctly falls back to a plain filter, and the card is barely
mipmapping at all - 2,861 mip-filtered draws against 418,390 at 640x480. That
is what the race scene's chevron-noise ground was, and it was never a sampler
defect. **640x480 is the resolution for a 4 MiB Trio3D**, and any number taken
at 800x600 on this card was taken with mipmapping mostly disabled.

### Not established

- **3DMark 99's sprites still draw in opaque black rectangles.** Four rungs
  built to reproduce that have failed; each found a real defect and none of them
  was this one.
- **`SetRenderTarget` is accepted and ignored** on the emulated ViRGE/DX: it
  returns success and the driver keeps drawing on the previous target. Filed,
  unfixed, and not chip-specific.
- **A blended draw onto the primary chain's back buffer writes nothing**, while
  an opaque draw onto the same surface through the same registers writes
  correctly. The destination base, pitch, size and stride register were all
  measured correct. On silicon it has run only in the bad blend state, where a
  blend that draws nothing cannot be told from the blend fault.
- The partial-alpha fault on the Trio3D has an exact shape - destination term
  exact, source channel saturated, destination value duplicated into whichever
  channel neither operand uses - and no explanation.

### Software Direct3D on cards with no 3D engine

`Direct3D=2` on the Velocity9x page serves Direct3D from a CPU rasterizer on any
supported chip - depth-tested, textured, Gouraud-shaded triangles on a Trio64
and an ATI Mach64 VT2, neither of which has a 3D engine, and the second of
which has no 2D engine this driver drives either. It is slow, its capabilities
advertise exactly what it renders and nothing more, and **it has never been
timed on a period machine.**

### The rasterizer

`src\display32\d3d\d3d_raster.c` is a leaf translation unit: it includes nothing
but `velocity9x\types.h`, holds no state, touches no register, and takes its
render target as a pointer, a pitch and an extent. The host suite
(`tests\host\test_d3d_raster.c`) holds it to properties rather than to a
picture, because a rasterizer can look right long before it is right - two
triangles sharing an edge cover it exactly once, nothing is written outside the
target, a flat-coloured triangle is exactly one colour, the same triangle in all
six vertex orders draws identical pixels, and a refused triangle draws nothing.

Three numbers in it are decisions rather than mechanics, and each one is an
overflow bound:

- **Integer arithmetic only, with 28.4 screen coordinates.** The float-to-fixed
  conversion stays in the engine, where the `#pragma aux` fistp lives, so the
  arithmetic compiles under both host passes.
- **The render target is capped at 2048 pixels.** Every interpolation product is
  bounded by coordinate squared; 32752 squared is 1,072,693,504 and fits, 4096
  pixels would not, and the failure would be wrong spans on large modes only,
  with nothing reported. `d3d_soft.c` asserts its own limit against it at
  compile time.
- **Only one texture repeat, so the sampler clamps and the caps publish CLAMP
  but not WRAP.** The edge interpolator's denominator is at most 32752, so
  anything it carries must stay under 65566; depth already sits at 65535 against
  that bound.

Coverage is pixel centres with half-open intervals in both axes. Depth is
16-bit with all eight comparison functions and a write mask, numbered as
`D3DCMP_*` numbers them so the engine passes the render state through
untranslated - and asserts that equality at compile time, because the ViRGE
needs a real table there and using the wrong order draws a scene inside out
rather than one that is missing.

### Capabilities that match the engine

Published: RGB, float TL vertices, execute buffers from system memory, texturing
from device memory, 16-bit target and Z, all eight comparison functions, flat
and Gouraud RGB, specular Gouraud, subpixel, NEAREST and LINEAR, DECAL and
MODULATE, POW2 and SQUAREONLY, CLAMP.

Withheld, each with its reason in the file: WRAP, the four mip filters, texture
alpha and every alpha blend cap, PERSPECTIVE, COPY, and the fog caps - fog
works, but on one probe rung, and it goes in when there is a ladder behind it.

### The mode selector now offers Software

The Display Properties selector offered Hardware and Disabled, and greyed itself
out entirely on any chip without an S3D unit - which is every chip the software
mode exists for. **The mode worked; only the page could not reach it.**

It now offers Software everywhere, and Hardware only where there is hardware
Direct3D to select: a ViRGE sees three entries, a Trio64, ATI or VESA card sees
Software and Disabled. A card on the default shows what it is actually doing -
"Not advertised on this chip" - and carries the loaded value, so opening the
page and pressing OK still writes nothing.

### The probe was checking against the wrong pixel format

Every "did it draw the right colour" verdict compared against a ZRGB1555
literal, against an RGB565 render target. Those constants were written to match
what the ViRGE's triangle engine writes rather than what the surface declares,
and with a second engine present they reported a correct engine as failing -
three keys at once, each needing to be read back out of its raw value by hand.

The probe now reads the target's `ddpfPixelFormat` and derives its expectations,
comparing channels as 0..255 where a range is wanted, and records what it used.
Six Trio64 keys went from 0 to 1 with no driver change, specular Gouraud among
them - the core folds specular into the vertex colour, so the software engine
had it without a line written for it.

**Six ViRGE keys went the other way, and that one is a real defect rather than
a probe fault.** Every ViRGE key whose expected colour is blue still passes,
blue being `0x001F` in both formats and the one colour they agree on; every key
carrying red, green or white fails. The S3D unit writes ZRGB1555 into a surface
described as RGB565, which README has recorded as an unresolved mismatch since
the first Direct3D work and which is now measured from outside instead of noted
in a comment. 86Box cannot settle whether the chip has a destination-format
control its model omits, because the emulator is the model. The physical ViRGE
can.

### Found by measuring

- **Both engines lose the last row and column** of a full-target triangle. The
  chip-neutral clipper cuts to `extent - 1` - the last row's top edge, not its
  bottom - so under a pixel-centre coverage rule that row is never covered. On a
  full-screen target it is a one-pixel dark line down the right and along the
  bottom. Filed, not fixed: widening it changes what every engine receives and
  moves the rasterizer's overflow bound with it. A host test pins the count at
  2047 rows of 2048 so it cannot change silently.

### Measured

`Win98SE-Trio64` (S3 Trio32/64, 800x600x16) and `Win98SE-Mach64VT2` (ATI Mach64
VT2, 1024x768x16, `Acceleration=none`), with `Win86SE` (ViRGE/DX) as the
hardware control on the same binaries. Both software-mode guests report
`Result=COMPLETE` with `TexFormatCount=2` and every functional key passing:
flat and subpixel triangles, triangle shape, all four depth-compare rungs, the
write mask, specular, fog, both texture formats and a context cycle. Published
caps identical on both.

**Ironfield 1.2**, 279 frames at 16 FPS, 640x480, Video + BltFast on the Trio64
in software mode - matching that machine's own benchmark history of 16 FPS and
274-280 frames on every run since 2026-08-14. The software Direct3D mode costs
the DirectDraw path nothing.

### Not established

No performance measurement of the rasterizer exists at all. Every run above is a
64x64 render target on an emulated guest; the plan's first work-order item - the
VRAM versus system-memory write cost on BARRY - has still never been run, and no
period machine has drawn a triangle through this. No VBE guest ran either: that
image is in a broken display configuration and reviving it is its own task, so
the VBE claim rests on the ATI run plus a code chain rather than on the card.

### The download page understates what was tested (software-mode packages)

Every package's `MANIFEST.TXT` still carries the hardcoded
`Status: HOST-AUDITED; GUEST ACTIVATION NOT YET TESTED`, and the release index's
`Tested` column reads it back, so the 0.7.0 download page says that of the `s3`
and `ati` zips as well - both of which were installed, activated and probed on
guests for this release. The error is in the safe direction and it is filed:
[`docs/issues/2026-08-30-package-status-string-is-hardcoded.md`](docs/issues/2026-08-30-package-status-string-is-hardcoded.md).

It is not fixed here for the reason that issue gives - changing what goes inside
the published artifacts on the run that publishes them is how a release ends up
not being the thing that was audited - and because what each family should support
is a statement about its testing history rather than a mechanism. The section
above is the accurate record for this release.

## 0.6.5 - 2026-08-30

**A Direct3D selector, a depth-clear path, and the measurements behind both.**
Direct3D can now be turned off from Display Properties, and depth-buffer clears
go through the blitter instead of a CPU pass over the aperture. Both are backed
by guest runs rather than by code reading — and the depth-clear measurement did
not come out the way the plan predicted, which is recorded below rather than
smoothed over: it is a trade-off that leaves Final Reality's composite score
unchanged, not the improvement it was argued to be. It is kept because S3's own
ViRGE driver in the Windows 98 DDK serves the same call, and because every bias
in the environment it was measured in favours the arm it lost to.
**`DDBLT_DEPTHFILL` is implemented, and a controlled A/B shows it is a
trade-off rather than a win.** Nothing in `src/` handled it and `DDCAPS_BLTDEPTHFILL` was
not advertised, so DirectDraw locked the Z buffer and wrote every word itself.
That clear is now one blit.

Final Reality on `Win86SE`, same guest and session, the only difference being
which `V9XHAL.DLL` was installed - the control built by checking the five HAL
sources out at the parent commit, so it is this branch minus the depth fill:

| Test | No depth fill | With depth fill | Change |
|---|---|---|---|
| 25 pixel | 23.42 Kpolys/s | 23.35 | -0.3% |
| Robots | 9.41 images/s | 11.54 | **+22.6%** |
| Fill rate | 67.66 Mpixels/s | 42.09 | **-37.8%** |
| City scene | 11.38 images/s | 15.50 | **+36.2%** |
| **3D performance** | **1.97 marks** | **1.96** | flat |

The control reproduces the previously recorded run to within 1% on every test,
which is what makes this a measurement rather than two sessions compared; the
depth-fill column was run twice.

**This refutes two of our own claims.** The Final Reality plan said the
28.54 to 23.62 Kpolys/s drop was the cost of depth work "and partly of
DirectDraw clearing the depth buffer on the CPU every frame", separable only by
implementing the fill and re-running. They are separated now and **25 pixel does
not move** - essentially none of that 17% was the clear. And the argument for
the change was that one blit per frame must beat one CPU pass per frame. For
two scenes it does, by a lot; for the fill-rate test it loses by a lot. A
plausible mechanism is that the clear now waits on engine FIFO slots and
serialises against queued S3D work where the CPU pass touched no engine at all,
but that is a hypothesis and nothing here measures it. This is the failure mode
the hybrid-3D plan's own "honest reading of where the wins are" warns about.

**A third arm rules out the obvious fix.** Routing the clear through the
driver's own `v9x_cpu_fill` - keeping the single callback, skipping the
blitter - tests whether the gains came from avoiding DirectDraw's Lock/Unlock
round trip rather than from the engine. They did not: Robots falls to 9.29 and
City scene to 11.13, both slightly *below* the control, and the composite is
**1.92, the worst of the three arms**. A driver-side CPU clear is worse than
not implementing the path at all. The gains are the engine's, the fill-rate
cost is the engine's, and the two cannot be separated by choosing a different
fill path. 25 pixel reads 23.4 in all three arms, which is a third independent
confirmation that the clear was never part of that figure.

**The fill-rate figure may not be about this chip at all.** Published
per-cycle rates for the family put a 55 MHz ViRGE 325 at 44 Mpixels/s on
non-textured polygons with no Z buffer, 23 with Z, and single figures for
perspective-correct textured pixels, the DX improving only the textured path.
Both the control's 67.74 and the depth fill's 42.09 sit above that
non-textured, Z-disabled ceiling. Not a like-for-like comparison - Final
Reality's `Fill rate` is its own composite and the source is a secondary one -
but the order of magnitude says 86Box is not reproducing this part's fill
throughput, and a 38% swing in a figure the silicon could not produce is not a
performance result about the silicon.

**It is kept, for reasons other than this benchmark.** S3's own ViRGE driver
in the Windows 98 DDK advertises `DDCAPS_BLTDEPTHFILL` and handles
`DDBLT_DEPTHFILL` in the same branch as its colour fill, from `dwFillDepth`,
which is the design this driver reached independently - so serving it is what
the vendor's driver for this exact chip does. And every bias in the environment
these numbers come from favours the arm that won: 86Box's framebuffer is host
RAM, so the CPU clear never pays the uncached-aperture cost the MTRR work
identifies as dominant on real targets, and its shared 2D/3D command FIFO runs
on a host thread woken by status reads, which is a scheduling artefact with no
silicon analogue. On silicon the CPU arm gets worse and the engine arm's
advantage grows. No physical ViRGE is recorded on this project, so that cannot
be checked.

**Two claims from other people's ViRGE drivers are recorded as issues rather
than acted on.** XFree86's S3V documentation states that "32bpp is limited to a
width of < 1024 pixels. (1024x768 is not possible, even if you have the memory.)
This is a hardware limit of ViRGE chips" - and this driver ships 1024x768x32 on
both S3 chips. Four guest runs and a host-side `PrintWindow` capture say the
mode is clean, which is good evidence against a driver fault and none at all
against a silicon limit 86Box need not model; this driver also sets modes
through the VBE BIOS rather than programming the CRTC as XFree86 does, so the
limit could be real and not reached this way. No physical ViRGE exists here to
settle it. The same page describes how XFree86 accelerates 32 bpp despite the
chip having no 32-bpp engine support - run the engine in 16-bpp mode over the
same rectangle at double width - which is a shipped-driver route to lifting
this driver's "no acceleration above 16 bpp" limitation, and is now recorded as
such. Both in `docs/issues/2026-08-30-virge-1024x768x32-xfree86-limit.md`.

The XFree86 and X.org `fifo_aggressive` / `fifo_moderate` /
`fifo_conservative` options are **not** about the engine command FIFO this
driver waits on - they set the threshold at which the *pixel* FIFO takes over
the internal memory bus to refill scanout. Worth stating because the names
invite the confusion.

**One thing S3's driver does that this one does not**, found in the same
reading: it prefixes every blit with a dummy 1x1 screen-to-screen blit, "in
case we were called right after a 3D command". A depth clear is exactly that
case. Nothing has gone wrong here, but that is one emulated chip and 86Box need
not model an erratum the vendor handled in software. Filed as
`docs/issues/2026-08-30-virge-2d-after-3d-dummy-blit.md` rather than copied,
because seven FIFO slots on every blit is a real cost and one comment is not
evidence the fault exists on silicon.

No engine code changed. A depth clear is a solid fill of a 16-bit surface, and
`v9x_virge_fill` was already parameterised on the destination offset, that
surface's own pitch and the bytes per pixel, taking its value from
`bltFX.dwFillColor` - a union member sharing its DWORD with `dwFillDepth`. The
new `v9x_depthfill_body` validates the request and hands the existing fill a
different offset and width. It requires `DDSCAPS_ZBUFFER` and refuses system
memory, does not consult the screen depth (a Z surface is 16-bit whatever the
desktop is), and gets the depth width from
`v9x_d3d_depth_bytes_per_pixel()` rather than writing a literal 2 in a
chip-neutral file - which is the mistake the comment on `depth_bits_per_pixel`
already records having made once. Zero from that call means the chip has no D3D
engine, so the fill declines everywhere but the ViRGE.

**`DDBLT_DEPTHFILL` is `0x02000000`, not `0x00002000`.** Its neighbours in the
flag list suggest the latter and that is what writing it from memory produces;
the `DDBLT_` flags are not densely packed. Both it and
`DDCAPS_BLTDEPTHFILL` (`0x10000000`) were read out of the Win98 DDK's
`DDRAW.H` before either was used. A wrong flag would have made the driver
decline every depth fill while advertising a capability it never received a
request for, and the symptom would have been "no change" rather than anything
resembling a bug.

**The fill is pixel-verified on `Win86SE`.** The probe gained a depth-fill test
that fills a 64x64 video-memory Z surface twice and reads the words back:
`ZDepthFillRaw=4660` (0x1234), then `ZDepthFill2Raw=43981` and
`ZDepthFillCornerRaw=43981` (0xABCD at both the origin and 63,63),
`ZDepthFillOk=1`. Two values because freshly allocated video memory holds
whatever the last owner left and a single-value test passes by accident; two
positions because a rectangle blit with the wrong pitch writes the first row
and nothing else.

**That test proves less than it appears to, and that was measured rather
than assumed.** A HAL built without any of this work - no depth-fill
body, no cap - passes it identically: DirectDraw emulates `DDBLT_DEPTHFILL`
when the driver declines and returns `S_OK` either way. So the test establishes
that the fill is *correct*, not that the driver *performed* it. A path that
returned `DDHAL_DRIVER_NOTHANDLED` on every call would pass unchanged. The
discriminator is counting `Blt` callbacks across the two builds, and that has
now been done.

**The driver does perform the fill, and it goes to the blitter.** The probe issues exactly two
depth fills; the control build reports `CountBlt=7` / `CountBltEngine=7` and
the depth-fill build `CountBlt=9` / `CountBltEngine=9`. So without the cap
DirectDraw never dispatches the call to the driver at all - the control is a
true "driver does nothing" arm - and with it, both fills reach the engine
rather than falling through to the CPU fallback, since that counter only rises
where `ops->fill` returned `V9X_BLT_DONE`. With `EngineFifoTimeouts`,
`EngineIdleTimeouts` and `EngineResets` all zero, the fill-rate cost is not
timeouts or recovery: it is the ordinary price of reserving FIFO slots and
writing seven registers per clear, where the CPU pass it replaced touched no
engine state at all.

The new cap goes into the word DriverInit publishes for the whole binary, so it
is a regression risk on the three families that cannot serve it. Checked on
`Win98SE-Trio64` rather than reasoned about: the 16-bit clamp reassigns
`dwCaps` and drops the bit with the rest, `D3DHalFound=0` and
`D3DDeviceCount=3` as before, and DirectDraw stayed fully working through fill,
copy, all four overlap cases and `RestoreHr`.


**A SYSTEM.INI key now decides whether the driver advertises Direct3D at all.**
`[Velocity9x] Direct3D=1` clears `V9X_DD_ENGINE_CAP_D3D` before the engine
descriptor is stamped into the DirectDraw shared block, and the clamp in
`V9xDdCreateDriverObject` - which has nulled `GetDriverInfo` and both `lpD3D*`
pointers for a family without that capability since the Trio64 shipped - does
the rest unchanged. No 32-bit code was touched and the shared-block ABI did not
move.

**Measured on `Win86SE`**, nine probe runs across seven boots
(`docs\decisions\2026-08-30-d3d-mode-disabled-gate.md`). On a fresh boot with
the key set: `D3DHalFound=0`, `TexFormatCount=0`, `D3DDeviceCount=3` - Ramp,
RGB and MMX, with no `Direct3D HAL` entry offered at all - while DirectDraw
stays fully working, overlap cases and `RestoreHr` included. Setting the key
back to 0, after three reboots on 1 and 2, reproduced the baseline ladder with
**no differing `D3D*` or `Tex*` key**, texture handles included.

This is mode 1 of the four in
`docs\plans\s3-trio64-voodoo2-hybrid-3d.md`, done first because it is the only
one that exercises the whole settings-to-published-caps chain with a back end
that already works. The key takes the plan's own mode numbers, with 0 for the
chip's own engine: 0 hardware (the default, and what an absent key means), 1
disabled, 2 software, 3 hybrid, 4 offload. The last three are recognised and
not implemented, and resolve to advertising nothing rather than silently
falling back to hardware - a mode selector that answered "software" with the
chip's own engine would be the same defect as advertising a capability that is
not implemented, which this driver has already shipped once.

The decision is `src\common\d3dmode.c`: pure arithmetic, no OS, no DirectDraw
header, host-tested over the whole 16-bit request space against both values of
"does this chip claim D3D". The property that test exists for is that no
setting can make a card without a 3D engine advertise one. `dd16.c` reads the
key at Enable, in the same section and by the same call as the `GdiAccel` keys,
and `check-tree.ps1` now asserts the two readers agree on the file and the
section and that the header still spells the mode numbers the plan does.

**Two of that plan's open questions were closed by reading the tree**, and the
plan records both with citations. `V9X_DD_ENGINE_VALID` is set only for a chip
with a `fill_engine_descriptor` hook, which the VBE, both ATI and the Matrox
devices do not have - so a software engine selected on `engine_type` could
never resolve on any of the families it is meant for, and the selector will
have to test the mode first. And the shared block is allocated and stamped on
the `DDGET32BITDRIVERNAME` escape, before DriverInit, so there is already a
place to put a mode where the 32-bit side can see it at publish time.

**A mode change only takes effect after a restart.** A
re-enable does move the driver - `Direct3DMode=` republishes and
`TexFormatCount` drops to 0 - but DDRAW keeps offering the `Direct3D HAL`
device it enumerated from the previous session, and every attempt to use it
then fails with `E_NOINTERFACE`. That is worse for an application than either
end state: it selects a hardware device and dies instead of falling back to
`RGB Emulation`. Only a fresh boot removes the entry, so that is what the
settings page will say.

**The Display Properties page now sets it.** The Direct3D row became a combo
box - replacing the value label in place, because the page's height budget has
no room for a new row and the 640x480 case is the binding one. It reports the
resolved state from a new `Direct3DMode=` key in `V9XHW.INI`, kept separate
from the chip module's existing `Direct3D=` because it has to tell "this card
has none" apart from "you turned it off".

The list holds only the modes this build implements. Offering "Software"
before it renders a pixel would be the same defect as publishing a Direct3D
capability the engine does not serve, in a different surface. `Apply` stays
greyed until the selection differs from the file, so opening the page and
pressing `OK` writes nothing - including on a machine whose key somebody set by
hand to a value this build does not know, which gets its own list entry rather
than being silently replaced by the default. On a chip with no 3D engine the
control shows the card's answer and is disabled, since no value could change
anything.

Driven on the guest at both 1024x768x16 and 640x480x16: select Disabled,
Apply, reboot, `D3DHalFound=0` / `D3DDeviceCount=3` / `TexFormatCount=0`;
select Hardware, Apply, reboot, back to `1` / `4` / `2` with no functional key
differing from the baseline. The page fits at 640x480 with OK/Cancel/Apply on
screen, and the dialog is 211 dialog units before and after.

**The no-3D path was run on `Win98SE-Trio64` and `Win98SE-Mach64VT2`**, the
second having no engine descriptor at all, so `engine.flags` never gets
`V9X_DD_ENGINE_VALID`. Absent, `0` and `1` all report `none` - a setting cannot
change what the card cannot do - while `2` reports `mode-unimplemented`,
because the unwritten modes exist for exactly that card and answering them with
the card's answer would be the wrong report the day one of them lands. The
control is greyed on all four, `Stage=enable-ok` throughout, and DirectDraw
stays fully working through fill, copy, overlap and `RestoreHr`. That leaves
`vbe` as the only family not booted with this change; it takes the identical
code path to `ati` and differs only in which chip module is linked.

Those runs also shortened the `mode-unimplemented` wording, which was longer
than the 166-dialog-unit selector and rendered as "...none adver" on the guest.
Nothing but looking at a guest would have caught it - the string fits every
buffer it passes through.

**A fourth probe hygiene rule: one `V9XDDP.EXE` run per boot.** A second run in
the same boot reported `ExitCode=0` and `Result=COMPLETE` and three false
failures - `D3DZWriteMaskOk`, `D3DDepthFogOk` and `D3DVertexAlphaBlendOk` all
went 1 to 0 against a run that had just passed. Rebooting and running once more
restored every key. The three existing rules - delete the result, check the
exit code, check `Build=` - all pass on that bad run, so none of them catches
it.

**Hardware Z-buffering works on the ViRGE. One expression was stopping
it.** The driver had advertised depth testing since the first Direct3D
work - `D3DPRASTERCAPS_ZTEST`, all eight compare functions, `DDBD_16`, and a
fully validated attached depth surface - and then written `Z_BASE = 0`, set no
depth bits in the command word and never read `context->zbuffer`. That was
implemented earlier on this branch and could not be shown to work on any guest.
It now does: both probe designs pass on `Win86SE` with `D3DZCompareOk=1` and
`D3DZWriteMaskOk=1`, and Final Reality renders its Robots and City scenes
through it.

The emit reserved `z_active ? 18 : 15` FIFO slots. Eighteen is the right count -
fifteen writes from `COMMAND` through `Y01_Y12` plus the depth triple - but
`SUBSYS_STAT` carries the free-slot count in five bits at 12:8, and 86Box's
model sets bit 12 on both arms of that read, so the count it reports is always
exactly 16. Fifteen is satisfiable and eighteen never is. Every depth-enabled
draw spun out the full FIFO spin limit, counted a timeout, reset the engine
through CR66 bit 1 and abandoned the triangle - while `SetRenderState`,
`BeginScene`, `DrawPrimitive` and `EndScene` all returned `S_OK`. Measured
before the fix: seven FIFO timeouts and seven engine resets for the seven rungs
of the two depth ladders, against zero on the same run's depth-off draws.
Sixteen is also the S3D FIFO's own depth in that model, so a reservation larger
than the FIFO holds was not going to work on the chip either. The fix takes the
eighteen in two bites, in both the main emit and the trilinear second pass,
leaving the depth-off reservation and its stall behaviour untouched.

**Three hypotheses were disproved on the guest**, all of them from the handoff written
the day before, and all of them plausible readings of the same symptom -
`S_OK` everywhere, no pixels, driver counters that did not move. The runtime
*does* hand the driver a depth surface, once, in `lpDDSZ` at context creation,
and the driver accepts it: `D3dDepthOffered=1`, `D3dDepthAccepted=1`, caps
`0x10024000`, above the visible page. `CreateDevice` *does* create a context -
`D3dContextCreates` is 3, not the 2 recorded, which had been read off a run of
a different probe design. And the device it returns *is* the HAL:
`IDirect3DDevice2::GetCaps` fills the hardware half for both devices. The one
finding that survives is the negative one, that `SetRenderTarget` never reaches
`V9xD3dSetRenderTarget` - but the conclusion drawn from it does not, because
the runtime binds the depth surface on that path by creating a new context
instead.

Instruments added, because each of those wrong readings was cheap to make and
expensive to undo: `d3d_diagnostics` gains `depth_offered`, `depth_accepted`,
`depth_reject`, `depth_caps`, `depth_offset` and `depth_pitch`, with every arm
of the depth validation recording its own reason, so "the runtime never passed
a depth surface" and "the driver refused the one it passed" stop looking alike;
the probe reports which device `CreateDevice` actually returned rather than the
GUID it asked for; and the private-target-and-device probe design is restored
behind `/zprivate` with its own key prefix, mutually exclusive with the
working-device design so the cumulative counters belong to one of them.
`V9X_DD_TRACE_ID_COUNT` goes 50 to 51 in the same ABI bump (`2026083001`):
`v9x_trace_count` indexes `counters[]` with the trace id and the highest id is
50, so `D3dPrimitiveReject` was silently never counted.

**Final Reality's Robots and City scenes ran for the first time.** All four 3D
tests at five repeats, 14.5 minutes, 1024x768x16:

| Test | Raw speed | R marks |
|---|---|---|
| 25 pixel | 23.62 Kpolys/s | 0.76 |
| Robots | 9.45 images/s | 2.45 |
| Fill rate | 67.74 Mpixels/s | 14.66 |
| City scene | 11.46 images/s | 2.84 |
| 3D performance | | 1.97 Reality marks |

Zero FIFO timeouts, idle timeouts, engine resets and context rejects across
2,697,602 primitive calls, with 8 context creates against 8 destroys. FR
attached a depth surface five times and the driver accepted all five, at a
pitch of 1280 - 640 x 2, matching FR's fullscreen 640x480 - above the front and
back buffers. That is what says the reservation fix holds under real load
rather than only on a seven-rung ladder.

25 pixel fell 28.54 -> 23.62 Kpolys/s, and the plan predicted it: the 28.54 was
measured while the driver advertised depth and did none, so those triangles
paid for no depth registers, reads or writes. How much of the 17% is the
still-absent `DDBLT_DEPTHFILL` (DirectDraw clears depth on the CPU every frame)
and how much is the depth work itself is not separated by this run.

Two things in FR's results screen mislead, and both are now written down:
`Save results to file` does not save your run - it writes the database entry
currently selected, which with `Compare to: <none>` is FR's built-in
`Baseline system (Pentium 150 MHz + S3 Virge/VX)` reference, whose numbers are
plausible enough to be mistaken for a measurement. And `Visual appearance` read
exactly `74.07 %` both before and after hardware depth started working, as does
that same ViRGE reference entry; the consistent reading is that it is derived
from the advertised capability set rather than from rendered pixels. Not
proven, and flagged as not proven - the plan had been treating it as a
correctness indicator.

The procedure for driving Final Reality, whose absence blocked this step for
two weeks, is now `docs/specifications/final-reality-101-runbook.md`.

Filed rather than fixed: `V9XTRACE.EXE` faults in KRNL386 once DirectDraw has
run on the boot, hanging or dying in the profile-write path. It costs the exit
code and sometimes the counter and ring tail; the scalar counters are written
first, and every value quoted here came from a file a faulting run had already
produced. Whether it predates this work is not established.

Still open, and stated as open: **depth gradients are exercised and
unverified.** Both probe ladders hold `sz` constant, so `dZdX`/`dZdY` are
written but never checked against a slope, and 86Box doubles a triangle's start
depth but not its per-pixel X gradient, so a sloped pixel test on that guest
would measure the emulator. Final Reality did drive them across sloped scenes
for 2.7 million primitives without a fault, but "it did not fault" is not "it
computed the right depth". Closing it needs a 86Box fix or a second ViRGE
target.

**The Direct3D block is split into a chip-neutral core and one engine, with
no change the probe can see.** Roadmap Track B, executed ahead of its scheduled slot -
the plan puts it immediately before the 3dfx D3D phase precisely so the
abstraction is drawn around two engines rather than one, and that caveat still
stands.

`d3d_virge.c` was 1,733 lines carrying both halves. It is now `d3d_core.c`
(context pool, texture handle table, render state, software clipper, all
sixteen DDHAL entry points), `d3d_virge.c` (the S3D triangle emitter, the
sampler's format test, the device caps) and `d3d_internal.h` (the boundary).
All 63 MMIO writes are in the engine; the core names no chip's register
vocabulary. Every moved body is byte-identical - the split was done by a script
copying verified line ranges, not by retyping.

The vtable draws at `draw_triangles(context, vertices, count)` and never at
register level, which is the one rule fixed hardest: the ViRGE is immediate-mode
and would take either, but every plausible next engine is a command-stream
engine that needs a run of work to build one packet from. All three call sites
mapped onto it without contortion.

The part the roadmap did not anticipate: most of what was chip-specific here is
*numbers*, not code - target depth, pitch ceiling and alignment, dimension and
texture-size caps, the coordinate guard band - all literals sitting inside
otherwise chip-neutral routines. They became a `V9X_D3D_ENGINE_LIMITS` struct
rather than five more function pointers, on the grounds that a second engine
changes the values and nothing about their use.

**The first attempt broke Direct3D and the gate said it had not**, which is
the part worth recording. Selecting the engine inside `v9x_d3d_publish` looked
right - it is the selector the draw path uses - but DriverInit runs before the
16-bit side fills the engine descriptor, so it resolved null, published
nothing, and DDRAW enumerated no hardware Direct3D device at all. The first
gate run missed it because the 2026-08-13 handoff's probe path is stale: the
result moved to `C:\V9XDIAG\V9XDD.INI`, and fetching the old path returned an
untouched file from an old build, so "byte-identical" was two reads of the same
stale bytes. The `Build=` stamp is what exposed it. The gate is now run by
deleting the result first, checking the exit code, and requiring the `Build=`
key to match.

Caps publication cannot be chip-selected at DriverInit, so it publishes the one
D3D engine the binary carries - exactly the pre-split behaviour, with the
16-bit clamp remaining the capability authority. `v9x_d3d_engine()` survives as
the draw-time selector, where the descriptor is valid and every entry point
declines for a chip with no engine; that second gate is real, it just cannot
also be the publish-time one. A second D3D engine has to fix publish-time
selection on the 16-bit side, by stamping `engine_type` before DriverInit.

Measured on the corrected gate, against a pre-split baseline built from a clean
worktree: every functional key identical, rendered pixels included
(`D3DTrianglePixelRaw=31744`, `D3DBaseTextureRaw=992`, `D3DMipmapLevelRaw=31`,
`D3DTrilinearRaw=495`, `Tex4444Raw=992`). What differs is the build stamp, six
kernel heap addresses, two texture handles, a HAL code pointer, a vblank
sampling race and three millisecond timings. On `Win98SE-Mach64VT2`:
`Stage=enable-ok`, `D3DHalFound=0`, `TexFormatCount=0`, and DirectDraw fully
working. `check-tree.ps1` holds the core/engine boundary in both directions
rather than leaving it to review.

**Two S3 chips were supported all along and nobody had checked.** Reading the
PCI Data Structure out of all 41 S3 option ROMs in the local 86Box tree showed
that the Trio64V+ 86C765 and the Trio32 86C732 both publish `5333:8811` - the
id the `trio64` chip has bound since the family merge. An 86Box Trio32 guest
then confirmed it end to end: the driver enables, CR36 decodes the card's
2 MiB, and eight of the nine declared modes that fit pass with GDI
acceleration. Neither part needed a line of code.

The same survey corrected two labels the field-report tool had been printing
from documentation - 86C765 is at `8811`, not `8814`, and `8814` is the 86C767
Trio64UV+.

Added, off the back of it, a **device-id alias** to the family manifest: a PCI
id a chip's own code drives unchanged, bound so it installs but deliberately
not a chip. Chips must carry a VM target and are covered by the mode matrix;
an alias has run nowhere and the schema keeps that distinction rather than
leaving it to prose. Five are declared on the Trio64 - `8810`, `8812`, `8813`,
`8814` and `8901` (Trio64V2/DX, the one of the five confirmed as an id here) -
and each produces its own INF model line, its own backend-registry row and its
own 16-bit device entry, with the diagnostics naming the part the machine has
rather than the sibling driving it.

Three checks came with it, because aliases multiply the ways the manifest and
the driver can disagree: `check-tree.ps1` holds the manifest's id count against
`V9X_PCI_ID_LIMIT` (raised 8 -> 16, since the array truncates silently),
`test_hw16_modes.c` asserts every family's device list has one entry per
manifest id, and `test_family_matrix.c` asserts every alias resolves to its own
chip's backend rather than merely to some backend.

Found on the way, and **not** fixed: the Trio32's BIOS has no VBE `0115h`, so
that card is offered 800x600x32 and refuses it at 4F02h. It is not a
regression - the Trio32 has inherited the Trio64's mode list since the merge -
and it is the second ROM to show the failure the shared mode table's own
comment predicts. Filed as
`docs/issues/2026-08-29-trio32-lacks-vbe-0115.md`.

Deliberately not added: the Vision864/868/964/968 and 86C928 ids, all measured
and none recognised. Those are external-RAMDAC boards whose CR36 encoding differs
from the Trio line, so binding them would be a guess, not the same design.

## 0.6.1 - 2026-08-28

**A third party ran 0.6.0 on hardware nobody here owns.** An Acer NAV50 - Intel Pineview, a class of chip this
project had never seen - produced four defects and one measurement. The
defects: the hardware survey was pointing the video BIOS at its own null
pointer zone and corrupting the machine it promised not to touch; a
full-screen DOS box came back with a corrupt band and froze the machine; the
driver installed itself twice, onto both of the IGD's display-class functions;
and the settings page was reporting a hardcoded lie about which mini-VDD
callbacks it installs. The measurement is that this video BIOS lists
thirty-six modes and will describe only six of them, which is why the panel's
native 1024x600 is out of reach for Velocity9x, SoftGPU and Bear Windows VBEMP
alike - and the reason for the opt-in mode sweep that tries setting what it
will not describe.

Three of those four are addressed below. **The full-screen DOS box is not.**
A stride re-assert was written for it and is in this build, but nothing has
shown it stops the freeze, so 0.6.1 makes no claim about that defect and
[the issue](docs/issues/2026-08-28-fullscreen-dos-scanout.md) stays open.

None of the fixes has run on hardware yet. The version number exists so that
the reports that come back can be attributed to the right driver.

### Added

- **The Acer NAV50's video BIOS lists thirty-six modes and describes six, and
  the driver now says so.** A third-party Pineview netbook cannot reach its
  panel's native 1024x600 under Velocity9x, SoftGPU or Bear Windows VBEMP
  alike. Three independent measurements agree - a survey from a Windows Me DOS
  box, the driver's own boot-time scan, and a survey from real DOS whose mode
  rows `diff` byte-identical to the first - that this BIOS answers `4F01h`
  with the mode-supported bit clear for thirty of the modes in its own
  `VideoModePtr` list, including all eighteen Intel OEM numbers. The panel's
  EDID is read correctly and the settings page reports
  `EDID recommendation: 1024x600 reason=edid-unpublished`, which is the
  diagnostic working: the driver knows what the panel wants and has nothing to
  offer for it ([decision](docs/decisions/2026-08-28-pineview-vbe-mode-list.md)).

- **An opt-in mode sweep that sets a mode the BIOS will not describe, then
  asks again.** VBE lets a BIOS refuse to describe a mode that is in its table
  but not available in the current hardware configuration, and some will
  describe it once it is the active one. `V9xMini_Vbe_Sweep` tries that inside
  the existing `Device_Init` collection for every listed mode the query pass
  could not describe, capturing the entry mode with `4F03h` first and putting
  it back at the end; a record that comes back usable enters the same cache as
  any other and the host-tested admit rules judge it on content. It is
  **off by default** - `4F02h` runs the real BIOS with no timeout and can hang
  a boot - and is assembled in only by `build-minivdd-skeleton.ps1 -ModeSweep`
  or `build-active-package.ps1 -ModeSweep`, with the image audit refusing a
  build whose symbol presence disagrees with the switch.

- **The full EDID detailed timing, and the VBE 3.0 CRTC block built from it.**
  `v9x_edid_parse_timing` reads the blanking and sync figures the mode table
  never needed, recording sync polarity only where the descriptor says digital
  separate - on an analog composite descriptor those bits mean serration and
  sync-on-green. `v9x_vbe_crtc_build` turns one into a CRTCInfoBlock, written
  as bytes at specification offsets because it crosses into the BIOS and both
  memory models share the header. Host-tested against the NAV50 panel's real
  EDID. This does **not** reach an unlisted resolution: the block carries no
  active width or height, so bit 11 of `4F02h` buys a refresh rate at a
  geometry the BIOS already has. It is kept for that, and for driving a panel
  at its own pixel clock if a mode number for it ever turns up.


- **The framebuffer aperture's memory type is now measured, and a
  write-combining range planned for it — but not written.** Tier-0 draws with
  the CPU into a framebuffer that is uncached wherever the BIOS leaves the PCI
  hole at the MTRR default type, and one variable-range MTRR set to WC is the
  standard fix. It is also global CPU state that corrupts unrelated memory
  when it is wrong, so this ships as Stage A: the mini-VDD reads `MTRRCAP`,
  `DEF_TYPE` and the variable pairs at `Device_Init` and reports them through
  two new API functions, host-tested policy in `src\common\mtrr.c` decides
  from them, and `enable16.c` writes the decision and the raw pairs to the
  boot INI as `Mtrr=` and `Mtrr0`..`Mtrr7`. Nothing writes an MTRR, and
  `check-tree.ps1` asserts the mini-VDD contains no `WRMSR` so that cannot
  change unnoticed. The rule the policy rests on — MTRRs enabled, default type
  uncached, no valid range over the aperture — is reasoning until the `Mtrr=`
  lines from real machines say otherwise, which is what Stage A exists to
  find out ([decision](docs/decisions/2026-08-28-mtrr-stage-a-inspect-only.md),
  plan item D1 of `docs/plans/tier0-quality.md`).

- **The intel-gma Phase 0 evidence and survey tooling, salvaged to main.**
  The Gen3 hardware audit, the measured DOS and Windows Phase 0 evidence, the
  bring-up runbook, the query-only DOS survey (`tools\diag\intel_survey_dos.c`
  + `scripts\build-intel-survey.ps1`) and the Windows capture script now live
  on main with provenance notes; the never-merged family scaffolding is
  archived at tag `archive/intel-gma-tier0` and the branch deleted. The
  branch's build-time mini-VDD mode cache was judged superseded by the
  dynamic-VBE runtime mode walk and not ported. Roadmap Track A4.

### Fixed

- **The survey no longer points the video BIOS at its own null pointer zone.**
  `V9XSURV.EXE` exited with the Open Watcom runtime's
  `*** NULL assignment detected` and froze on an Acer NAV50, on two separate
  Windows installs. `vbe_call` set `ES:DI` only when the caller supplied a
  buffer; `segread` returns the caller's `ES`, which in the small model is
  `DS`, and the register block is zeroed - so the two bufferless calls
  (`4F03h`, and `4F15h` BL=00h) handed the BIOS `DS:0000`. Neither is
  documented to write there and this one evidently does. `ES:DI` is now always
  a named scratch buffer. The safety gate gains its first *required* rules to
  go with its banned ones, and the self-test a `Remove` mutation shape to
  exercise them, because a rule about an omission cannot be tested by
  appending ([issue](docs/issues/2026-08-28-survey-null-assignment.md)).

- **The settings page no longer claims the mini-VDD installs nothing.**
  `Mini-VDD callbacks: master VDD defaults` was a string literal, wrong since
  the monitor-power callbacks landed, and it was read as evidence of what the
  mini-VDD hooked. It now names the set the build gate asserts.

### Changed

- **Built packages are committed to the repository under `releases/<version>`
  instead of living only in the git-ignored `build/`.** Four family zips and
  the DOS hardware survey, a `SHA256SUMS.txt` over the zips, and a generated
  index saying which zip matches which PCI id. `scripts\build-release.ps1`
  assembles the folder from what the package builders already produced: it
  compiles nothing, reads the version and build id back out of
  `build\packages.json`, refuses a version that disagrees with
  `include\velocity9x\build.h`, and refuses a build id from a dirty tree, so a
  published folder is attributable to one commit. The card-owner-facing
  wording is generated from each package's own `MANIFEST.TXT`, including the
  not-yet-tested-on-a-guest status line, so it cannot drift a version behind.
  The survey download link in `README.md` pointed at a `survey-v1` GitHub
  release tag and now points at the in-repo folder.

- **The generic VBE package binds by PCI class code instead of only by
  Have Disk.** The id-less model line now carries `PCI\CC_0300` as a
  *compatible* id, so Windows selects the driver where no vendor driver claims
  the device - a compatible id ranks below every hardware-id match, which
  makes this the fallback rather than the default. It also matches class 0300
  only, so the second display-class function a Pineview IGD presents at
  `038000` no longer receives a forced copy of the driver: the duplicate
  Device Manager entry on the NAV50, and the frozen Settings tab that came
  with it, have one cause and one fix. Reported by CentaurHauls.

- **The backend registry's PCI dispatch is generated from the family
  manifests.** `src\common\backend_registry.c` was a hand-written if-chain
  restating PCI ids the manifests already declare — the file every new family
  had to edit to exist. Each manifest now carries a `Backend` section (getter,
  header, host-testable sources), `scripts\update-backend-registry.ps1` emits
  the checked-in `src\common\backend_registry_table.inc` from it, and
  `check-tree.ps1` regenerates and compares so the table cannot silently
  drift from the manifests. The allowlist semantics are byte-for-byte the
  same six ids as before; tier-0 still refuses unlisted hardware.
- **The host builds derive their chipset source list from the manifests.**
  `build-host.ps1` and `build-host-msvc.ps1` compile the union of every
  family's `Backend.Sources` instead of hand-listing the policy backends —
  the section of the two lists that had already drifted apart once. With the
  family-manifest paths also dropped from `check-tree.ps1`'s required-file
  list (manifests are glob-discovered and schema-validated), adding a family
  now touches no script: manifest, evidence, regenerated table. Track A2/A3
  of `docs\plans\family-structure-and-next-d3d-roadmap.md`.

## Earlier releases

0.6.0 (2026-08-27) back to 0.1 (2026-08-08) are in
[docs/changelog/0.1-to-0.6.0.md](docs/changelog/0.1-to-0.6.0.md).
