# Velocity9x

A from-scratch display driver for Windows 98 with **hardware 3D on period
cards**. One driver package per chip family gives the card:
- DirectDraw on its 2D engine;
- a Direct3D HAL on its 3D engine;
- an OpenGL 1.1 driver;
- Glide 2 and Glide 3 for games written for 3dfx cards;
- ATI's 3DCIF for games written for ATI Rage cards.

All of them draw through one shared render core. It runs these with
hardware 3D:
- **Intel:** GMA 900, GMA 950, GMA 3150, GMA X3100, HD Graphics
  (Ironlake), HD 2500, HD 3000, HD 4000 and HD 4600;
- **AMD and ATI:** Radeon 9250, X600, HD 2400 Pro, HD 2600 XT, Mobility HD 4200, Mobility HD 4570, HD 4670, HD 5450, HD 5770, HD 6250, HD 7470, HD 7570, HD 7660D,
  Oland XT, R3E (Mullins), R7E (Carrizo), Ryzen 5000 graphics (Cezanne), X1200 and X1300; Rage 128 Pro, Rage Pro, Rage XL, Rage Mobility and
  Rage IIC;
- **others:** S3 ViRGE and Trio3D, Matrox Millennium II and Mystique, SiS
  6326, NVIDIA RIVA 128ZX, GeForce FX 5200, GeForce 9500 GT and GeForce
  210, GeForce RTX 3080
  ([needs firmware files](#geforce-rtx-3080-nvidias-firmware-files)), and 3dfx
  Voodoo4;
- **virtual machines:** VMware Workstation, on the host's graphics card.

The S3 Trio32/64 and the Matrox Millennium get 2D acceleration, and other
cards run through their VESA video BIOS. The Intel GMA 4500 and GMA X4500
were built from their surveys and run, by one reporter's account, on
0.28.0; the GMA 4500MHD likewise on 0.35.0, and from 0.44.0 on a tester's
machine through remote help. The GMA 3100 has run the probes on one
owner's G31, and the GMA X4500 and Radeon HD 7570 have run games on 1.1.0
by their owners' reports; the Radeon HD 5570 is recognised, built from a
survey.

It is written against the Windows 98 DDI, DIB Engine, DirectDraw HAL,
Direct3D HAL and OpenGL ICD contracts. Most of the hardware programming
follows the open-source Linux, X.Org and Mesa drivers, and a few parts
are carried from them; [Acknowledgements](#acknowledgements) lists them.

![Quake 2 on the Intel GMA 950 through Velocity9x's OpenGL driver, at the
first map's start](docs/images/quake2-gma950-opengl-2026-09-26.png)

*Quake 2 through Velocity9x's OpenGL driver on an Intel GMA 950 (HP Mini
110 netbook, Atom N280), 28 fps at the first map's start.*

## Current version: 1.15.0

[Download](releases/1.15.0/README.md) ·
[Changelog](CHANGELOG.md) ·
[What is verified and what is open](docs/STATUS.md). Installed copies from
0.15.0 on update through **Check for updates** on the Velocity9x tab.

New in 1.15.0:
- **GeForce GT 630: 3D on the card**, in Direct3D 7 to 9, OpenGL and Glide, with
  pixel and vertex shaders 2.0, at the card's rated clock. 3DMark 2001 SE gives 5651
  on the one owner's card; no DirectX 9 game has been tried
  ([record](docs/decisions/2026-12-31-gf108-clocks-filters-and-1440x900.md)).
- **GeForce RTX 3080: OpenGL and Glide on the card, and more DirectX 9 games right**:
  Half-Life 2's episodes, F.E.A.R. and Hitman: Blood Money, the last still slow. Games
  get up to 256 MiB for textures. It still needs
  [NVIDIA's firmware files](#geforce-rtx-3080-nvidias-firmware-files)
  ([record](docs/decisions/2026-12-31-ga102-opengl-and-glide.md)).
- **Radeon HD 5000 to HD 8000, the HP t630 and Ryzen 5000 graphics: the chip draws the
  mouse pointer**, so games no longer wipe it out or leave copies of it, and brightness
  sliders work, but not on the Ryzen
  ([pointer](docs/decisions/2027-01-01-dce-hardware-cursor.md),
  [brightness](docs/issues/2026-12-31-no-gamma-ramp-on-most-cards.md)).
- **Old games in 256 colours on the HP t630 and Ryzen 5000 graphics**, whose BIOS has no
  such modes, and small 16-bit sizes such as 400x300 on those and the HD 5000 to HD 8000.
  Anno 1602 plays on a Ryzen, by its owner
  ([256 colours](docs/issues/2026-12-31-no-256-colours-on-newer-radeons.md),
  [small sizes](docs/issues/2027-01-01-assault-rigs-needs-400x300.md)).
- **Games that crashed or quit:** GTA San Andreas at the desktop's resolution, Need for
  Speed Porsche in races, both confirmed by the owner of a Ryzen; Formula 1 and Assault
  Rigs for ATI's 3DCIF, the second with wrong colours in its logo and its Escape menu.
- **HD 4600 and other PCs of its kind: DirectX 8 and 9 textures load 40 to 200 times
  faster** in test programs, and AquaMark 3 goes from 26 to 29 frames a second
  ([textures](docs/issues/2027-01-01-hd4600-dx9-dynamic-texture-writes-slow.md),
  [AquaMark 3](docs/issues/2027-01-01-aquamark3-terrain-destroy-scans.md)).
- **HD 2000 to HD 4600: brightness sliders work**, but not on the laptop HD 4600, and
  800x600 no longer flashes with vsync on, by one HD 4000's owner.
- **Radeon X1200: 3DMark 2001 SE from 543 to 740**, with two textures in a pass and a
  24-bit depth buffer ([record](docs/decisions/2027-01-01-x1200-two-stages-z24.md)).
- **GeForce 210, 9500 GT, 9800 GT and GTS 250:** no black strip at the bottom of
  full-screen games, and on the last three no stripes in Quake III, by a GTS 250's owner.
- **Radeon HD 5000 to HD 7000 on a 4K monitor:** 1920x1080 fills the screen, and the
  larger sizes reach PCs with AMD processors up to the FX.
- **Not yet run on the card it is for:** the laptop HD Graphics of the Ivy Bridge GT1
  (`8086:0156`).

New in 1.14.0:
- **Radeon HD 5000 to HD 7000 (not GCN or Trinity): DirectX 9 with pixel shader
  3.0**, a stencil buffer, and vertices worked out by the card. On an HD 5450
  3DMark03 completes at 1694 and the Far Cry demo's level opens at about 31
  frames a second
  ([vertices](docs/decisions/2026-12-29-terascale-vertex-shaders.md),
  [speed](docs/decisions/2026-12-30-hd5450-far-cry-frame-time.md)).
- **HD 2500 and HD 4000: much faster Direct3D, and DirectX 9 with shader model
  3.0**, by sdz (GitHub PR 97). 3DMark 2001 SE went from 7744 to 25827 on
  sdz's HD 4000 with vsync off. The HD 2500 takes the same path
  and passes our tests but for two float copies; no game was run on it. On
  the laptop HD 4000 one owner reports 3DMark 2001 SE at 20294, but a
  flashing DirectX 9 test cube, and Need for Speed Most Wanted losing
  textures and freezing the PC on leaving
  ([issue](docs/issues/2026-12-31-github-102-x230-hd4000-dx9.md)).
- **GeForce RTX 3080: DirectX 8 and 9 with pixel shaders up to 3.0**, and
  vertices worked out by the card. 3DMark 2001 SE scores 13108, and Half-Life 2
  and Portal run, and Half-Life 2: Episode Two shows its level. It needs
  twelve firmware files from NVIDIA that we don't ship:
  [where to get them](#geforce-rtx-3080-nvidias-firmware-files)
  ([record](docs/decisions/2026-12-30-ga102-directx-7-and-8-vertices-on-the-chip.md)).
- **GMA 900 to 3150: more of DirectX 9**, volume textures among it. 3DMark03 now
  completes on a GMA 950 with its textures and bump maps right
  ([record](docs/decisions/2026-12-29-gen3-has-three-u-registers.md)).
- **3D drawn on the CPU looks closer to a graphics card's and uses every core**
  [VelocityCore](https://github.com/michaeldale/velocitycore) offers. On an
  i5-4570 Half-Life in a small window went from 30 to 65 frames a second.
  VelocityCore is a separate download: see
  [what it speeds up and how to check it](#velocitycore-more-cpu-cores-for-3d).
- **2D games with transparent sprites, and scrolling, are much faster**, in every
  package.
- **The Windows pointer over full-screen games** no longer sits in a square of old
  picture, or blinks out, in our tests. The owner of the Ryzen that showed it
  still sees some flicker and black squares
  ([record](docs/issues/2026-12-30-pointer-over-flipped-pages-square-and-missing.md)).
- **GeForce 9500 GT:** window moves in 32-bit colour on the card, and the board's own
  full speed on more boards. Its brightness control does not reach the monitor and is
  taken out again after 1.14.0
  ([record](docs/issues/2026-12-03-github-39-nvidia-no-gamma-ramp.md)).
- **New cards:** the Mobility Radeon HD 4570, and the laptop HD Graphics 3000,
  which runs on one owner's HP. **Not yet run on the card it is for:** the GeForce
  GTS 250, 1366x768 on that laptop, and 1600x1200 and 1920x1080 on a 4K
  monitor with an HD 5000 to HD 7000 card.

New in 1.13.1, fixes only:
- **HD 2500 to HD 4600 class on a 4K monitor: 1600x1200 is offered again and
  1024x768 is no longer stretched**, both lost since 1.12.0. Not yet run on a
  PC that had the fault
  ([record](docs/decisions/2026-12-29-hd4000-sizes-over-165-mhz.md)).
- **HD 4600 class: transparent textures stay right after a DirectX 8 or 9
  program has run**, by sdz (GitHub PR 98)
  ([record](docs/issues/2026-12-28-hd4600-colour-key-after-ddi8.md)).
- **`ati`, `nvidia` and `vbe` packages: moving the mouse over a full-screen
  program no longer brings back old pieces of picture.** Seen and fixed on an
  HD 7570
  ([record](docs/issues/2026-12-09-fs98-flip-cursor-trail.md)).

New in 1.13.0:
- **HD 4600: hardware transform and lighting, vertex shaders up to 3.0, and
  much faster Direct3D**, by sdz (GitHub PR 93). 3DMark 2001 SE scores 5954
  on an i5-4570, 4331 before
  ([record](docs/decisions/2026-12-28-pr93-haswell-on-the-4570.md)). The
  same graphics play sound over HDMI, by steam-roku (GitHub PR 90), with a
  separate audio driver.
- **Radeon HD 5000 to HD 7000 (not GCN or Trinity): DirectX 8 pixel shaders**,
  cube maps, DXT textures and 24-bit depth. Run on an HD 5450
  ([record](docs/decisions/2026-12-28-terascale-ps11-step8-real-programs.md))
  and an HD 7570
  ([record](docs/decisions/2026-12-28-terascale-ps11-hd7570.md)).
- **Radeon X1200: hardware drawing on PCs where it was refused**, faster
  writes to video memory, and the stripes and 256-colour garbage an HP
  t5730's owner saw are gone (GitHub issue 94)
  ([record](docs/issues/2026-12-28-github-94-t5730-x1200-no-engine.md)).
- **Every card: with vsync on, a draw no longer changes the picture still on
  the screen.** On an X1300 this fixes the band across the top of Final
  Reality and System Shock 2, by its owner's report (GitHub issue 43)
  ([record](docs/issues/2026-12-06-github-43-x1300-stale-band-at-top.md)).
- **Every card with Direct3D: a game that streams many textures no longer
  loses them.** The likely cause of GTA San Andreas's black buildings on a
  Cezanne, not yet confirmed there
  ([record](docs/issues/2026-12-28-cezanne-gta-sa-buildings-black.md)).
- **GeForce RTX 3080 and GT 630: early support**, one owner's card each. The
  RTX 3080 has fast 2D and page flips, and Direct3D 7, from 1.15.0 OpenGL and Glide too, only with
  [firmware files from NVIDIA](#geforce-rtx-3080-nvidias-firmware-files) that you fetch yourself; the GT 630 has fast 2D, and Direct3D 7 and 8, OpenGL and Glide from 1.15.0
  ([RTX 3080](docs/decisions/2026-12-28-ga102-direct3d-7.md),
  [GT 630](docs/decisions/2026-12-31-gf108-opengl-glide-and-vertices.md)).
- **Not yet run on the card it is for:** the Radeon HD 6250 (AMD C-50), now
  recognised (GitHub issue 95).

New in 1.12.0:
- **Radeon R3E, and the Radeon R3 in the AMD A4-6210 (new, `1002:9850`):
  DirectX 9 with pixel shader 3.0**, the vertices processed on the GPU, and
  128 MiB of video memory instead of 16. 3DMark03 completes at 1742 on the R3E
  and completes on the A4-6210, by its owner's report (GitHub issue 86)
  ([record](docs/decisions/2026-12-26-mullins-hardware-vertices.md)).
- **Radeon R7 240 and R7 250: hardware vertex processing for DirectX 9**, with
  vertex shader 2.0. 3DMark03 completes at 3170 on an R7 250, 1104 before
  ([record](docs/decisions/2026-12-24-oland-hardware-vertex-processing.md)).
- **GCN Radeons: AquaMark 3 is drawn right**, where most of each scene was
  missing, and DirectX 9 draws cost the processor less: 12445 on an HP t630
  ([record](docs/decisions/2026-12-26-gcn-vertex-constant-rows.md)). At
  800x600 the left 32 pixels of 3D scenes are right.
- **Radeon HD 2000 and later: OpenGL no longer hangs at 1600x1200.** Fixed on
  the HP t630 and the R3E; full-screen OpenGL at that size has not been run
  with the fix, nor have the HD 2000 to HD 4000 cards (GitHub issue 86)
  ([issue](docs/issues/2026-12-24-github-86-9850-3dmark2001-800x600-flicker.md)).
- **Unreal Tournament runs in 3dfx mode**, on every package with Glide; played
  on a GMA 950 and on a Cezanne
  ([record](docs/decisions/2026-12-23-unreal-tournament-glide.md)).
- **Desktop GMA 950 (945G): a steady picture at 640x480**, confirmed by an
  owner (GitHub issue 84)
  ([issue](docs/issues/2026-12-24-github-84-945g-640x480-unsteady.md)).
- **Not yet run on the cards they are for:** larger sizes on 2560x1440 DVI
  monitors with Ivy Bridge and Haswell (GitHub issue 81), a smaller texture
  memory on GMA 900 laptops that refuse 32 MiB (issue 83), whole frames with
  vsync "Always off" on the GeForce 210 and 9500 GT (issue 39), and the
  GeForce 9800 GT, now recognised.

New in 1.11.0:
- **Carrizo and Cezanne: hardware vertex processing for DirectX 9**, with
  vertex shader 2.0. 3DMark03 completes at 2691 on an HP t630, 287 on 1.10.0
  ([record](docs/decisions/2026-12-22-gcn-resident-vb-drawn-in-place.md)).
- **Cezanne: GTA San Andreas's white band is gone, and its characters and
  shadows draw right**, confirmed by the owner. Textured Glide draws are no
  longer black
  ([issue](docs/issues/2026-12-19-cezanne-gta-sa-quits-before-menu.md)).
- **HD 4600: DirectX 9 shader draws read the program's vertices in place**
  instead of rebuilding them on the CPU
  ([record](docs/decisions/2026-12-22-haswell-dx9-vertices-in-place-measured.md)).
- **GMA 900 to 3150: triangles drawn from a vertex buffer**, less work for the
  CPU ([record](docs/decisions/2026-12-22-gen3-vertex-buffer-draws-on-the-netbook.md)).
  The GMA 900 and 950 also keep their extra texture memory after a warm
  restart ([issue](docs/issues/2026-12-22-gma900-pool-refused-after-warm-restart.md)).
- **Every card: flat-shaded Direct3D triangles have the right colour, and
  triangles reaching far off the screen are cut instead of left out** (the
  Rage 128 still leaves them out)
  ([record](docs/decisions/2026-12-23-flat-shading-takes-the-right-vertex.md)).
- **MS-DOS:** a DOS window switched to full screen shows its text at once, and
  on VMware Restart in MS-DOS mode shows DOS (GitHub issue 40)
  ([record](docs/issues/2026-12-15-vm-dos-box-text-without-glyphs.md)).
- **Low-power Haswell Celerons (`8086:0A0E`) install**, not yet run.

New in 1.10.0:
- **Ryzen 5000 graphics (Cezanne): Direct3D up to DirectX 9 with pixel shader
  3.0**, a DirectDraw overlay, and 800x600 and 1600x1200 at 16-bit colour
  without shearing. GTA San Andreas plays, with a white band below the
  horizon still open; Glide's textured draws come out black (see the known
  issues) ([record](docs/decisions/2026-12-19-cezanne-dx9-device-first-run.md)).
- **Radeon R7E (Carrizo): DirectX 9 with pixel shader 3.0.** 3DMark03
  completes (287) and 3DMark 2001 SE runs every test (2083) on an HP t630
  ([record](docs/decisions/2026-12-20-carrizo-3dmark03.md)).
- **Intel 915G/GV: Direct3D games at 640x480 no longer shift sideways or go
  blank**, confirmed with Unreal Tournament and Might and Magic 8 (GitHub
  issue 56)
  ([issue](docs/issues/2026-12-17-github-56-915gv-640x480-shifted-and-blank.md)).
- **Intel GMA 3150: the panel's own size and the extra texture memory** on an
  Acer NAV50, confirmed by its owner (GitHub issue 73)
  ([issue](docs/issues/2026-12-17-gma3150-texture-pool-refused-junk-gtt.md)).
- **DirectX 9 on every card with pixel shaders:** MULTIPLYADD, per-vertex fog,
  StretchRect and 16,384 live surfaces, from GTA San Andreas; measured on the
  Cezanne only. Pixel shader 2.0 and 3.0 draws are faster: 3DMark03 790 to
  826 on the HD 4600.

New in 1.9.0:
- **VMware: hardware 3D through the host's graphics card**, with Direct3D up
  to DirectX 9 and pixel shader 3.0, OpenGL and Glide. 3DMark03 completes
  and the Aliens vs. Predator 2 demo plays. It needs "Accelerate 3D
  graphics" on in the virtual machine's display settings
  ([plan](docs/plans/vm-family.md)).
- **Direct3D 8 and 9 games no longer lose their textures, or crash, when
  another program opened DirectDraw first**, such as an HTML desktop. Found
  by sdz (GitHub PR 70)
  ([issue](docs/issues/2026-12-17-ddi8-over-a-ddi6-object-untextured.md)).
- **Intel PCs with 512 MB of RAM or less get the extra texture memory**, so
  3DMark 2001 SE draws right on a 512 MB GMA 950 laptop
  ([record](docs/issues/2026-12-17-gen3-texture-pool-refused-at-512-mib.md)).
- **More Intel chips:** the desktop GMA 900 (915G and 915GV) and the GMA 950
  in 945GM laptops, each run by one owner, and laptop panels whose size only
  the BIOS knows, such as a Fujitsu P1620's 1280x768
  ([record](docs/decisions/2026-12-17-panel-timing-from-the-vbt.md)).
- **HD 2500 and HD 4000: window moves and icons on the blitter**, and core and
  memory clocks shown. Contributed by sdz (GitHub PRs 71 and 72)
  ([record](docs/decisions/2026-12-17-github-prs-70-71-72-ivy-bridge.md)).
- **Radeon HD 4670, `ati` package:** DirectDraw, Direct3D, OpenGL and Glide on
  one tester's card, one draw at a time for now
  ([record](docs/decisions/2026-12-16-rv730-hd4670-direct3d.md)).
- **OpenGL: 720p and 1080p video plays in VLC**, with textures up to 4096
  ([record](docs/issues/2026-12-16-vlc-large-video-textures.md)).
- **Full-screen DOS games:** Doom and Duke Nukem 3D stay full screen, and Duke
  no longer jumps on the HD 4600. From sdz (GitHub PRs 57 and 58)
  ([record](docs/decisions/2026-12-16-dos-prs-57-58.md)).
- **Madagascar's footprints** draw as footprints, not white squares
  ([record](docs/issues/2026-12-14-hd2500-dx9-render-target-textures.md)).
- **`DebugOutput=0`** [turns off the debug files](#turning-off-the-debug-files).
- **Ten more cards install** on the code of a card with the same chip, not
  run: see [the list](#any-vesa-card).

New in 1.8.0:
- **New `vm` package for VMware (SVGA II) and QEMU's standard VGA**:
  - modes set through the adapters' own registers, from 640x480 to
    1920x1200 at 8, 16 and 32 bpp, 1366x768 included;
  - VMware draws the pointer itself;
  - QEMU flips DirectDraw pages;
  - full-screen DOS boxes work.

  VirtualBox is not yet supported
  ([records](docs/decisions/2026-12-14-vm-phase1-register-modes.md)).
- **HD 4600: window moves, scrolling and selection boxes on the
  blitter.** On the i5-4570, a screen copy is about 40 times faster and
  an inversion about 150 times. Contributed by sdz (GitHub PR 54)
  ([record](docs/decisions/2026-12-15-haswell-gdi-blitter-on-the-4570.md)).
- **HD 4600: the desktop comes back in place after a DOS game** that
  paged its display (GitHub PR 55)
  ([record](docs/decisions/2026-12-15-haswell-dos-display-origin.md)).
- **HD 4600 laptops:**
  - DirectDraw flips on the built-in panel;
  - a **Panel** page on the Velocity9x tab: size, scaling, backlight,
    contrast, saturation and gamma;
  - core and memory clocks reported.

  Contributed by sdz (GitHub PRs 51 and 52)
  ([record](docs/decisions/2026-12-14-haswell-memory-clock.md)).
- **OpenGL lighting on cards without hardware T&L**: 3D Flying Objects
  draws in colour
  ([issue](docs/issues/2026-12-14-gl-flying-objects-unlit.md)).
- **Direct3D: Ballance draws its sky** (DirectX 7 state blocks kept in
  the driver), and **Madagascar runs on the HD 2500**
  ([Ballance](docs/issues/2026-12-14-ballance-black-sky-spikes-hd4600.md),
  [Madagascar](docs/issues/2026-12-14-hd2500-dx9-render-target-textures.md)).
- **An optional 3D startup logo**, off by default
  ([record](docs/decisions/2026-12-13-startup-logo-first-runs.md)).

New in 1.7.0:
- **No more mouse pointers left behind** when a game or benchmark holds
  the screen through DirectDraw (3DMark 99's and 2000's splash, Flight
  Simulator 98), on the `vbe` package and the Radeons whose desktop goes
  through the screen copy; confirmed by an HD 7570 owner
  ([issue](docs/issues/2026-12-09-fs98-flip-cursor-trail.md)).
- **OpenGL: Minecraft 1.7.10's blocks are textured** again
  (`GL_TEXTURE_MAX_LEVEL`), on the reporter's HD 2500
  ([record](docs/decisions/2026-12-11-minecraft-1710-texture-max-level.md)).
- **The mobile HD 4600 (`8086:0416`) installs** with the desktop HD
  4600's code; not run on a machine we reach
  ([record](docs/decisions/2026-12-13-haswell-mobile-0416-alias.md)).
- **GMA 950 laptops whose BIOS has no mode for the panel:** the BIOS-slot
  patch of the GM965 laptops now runs on the 945GSE; a size the BIOS
  lacks is not yet run
  ([record](docs/decisions/2026-12-12-945gse-panel-slot-patch.md)).
- **Cezanne (Ryzen 5000 graphics): groundwork for 3D.** The command
  processor stays running and a startup self-check draws off screen; no
  Direct3D yet
  ([record](docs/decisions/2026-12-12-cezanne-first-3d-rectangle.md)).

New in 1.6.0:
- **HD 4600: DirectX 9 with pixel shader 3.0.** With the DirectX 9.0c
  runtime, DirectX 9's own interface with pixel shaders 2.0 and 3.0,
  stencil, volume textures, A8R8G8B8 targets and L16 textures; 3DMark03
  completes (766) ([record](docs/decisions/2026-12-11-haswell-3dmark03.md)).
- **OpenGL: cube maps, texture combine and dot3** on the HD 2500 to
  HD 4600 and the GMA 900 to 3150 (checked on the HD 4600
  and GMA 950), and a destination-alpha pixel format on the HD 4600. The
  Doom 3 demo starts and plays its first map on the HD 4600, dark and
  striped ([record](docs/decisions/2026-12-11-doom3-demo-in-game-hd4600.md)).
- **A fresh install starts at the screen's own size**, and the Radeon
  X1300 reaches a monitor's own size its BIOS lacks (1920x1080 on one
  owner's monitor) ([record](docs/decisions/2026-12-11-route-m-x1300-check3-owner-confirms.md)).
- **Every package:** dxdiag and 3DMark 2001 SE see DirectX 8 hardware on
  single-stage cards; a failed start no longer leaves Windows in 16
  colours; DirectDraw colour fills wider than 2048 pixels work; reports
  say whether the desktop reaches the display's own size.

New in 1.5.0:
- **ATI Radeon X600 (RV380), `ati` package:** DirectDraw, page flips and
  Direct3D at 16 and 32 bpp with 24-bit depth, stencil and two texture
  stages; 3DMark 2000 2153 and the Quake 3 demo at 34.4 fps on one card
  ([plan](docs/plans/ati-rv380-x600.md)).
- **ATI Mobility Radeon HD 4200 (RS880M), `ati` package:** DirectDraw,
  Direct3D, OpenGL and Glide on one Toshiba laptop, at its panel's own
  1366x768; 3DMark 2000 1267
  ([panel](docs/decisions/2026-12-09-rs880-panel-native.md),
  [release checks](docs/decisions/2026-12-10-1.5.0-release-checks-hd4200.md)).
- **GCN 1 Radeons:** 3DMark03's first game test draws right: compressed
  textures and every face of a cube map.
- **Every package:** OpenGL textures up to 1024 x 1024, so VLC's OpenGL
  video output plays video over 512 pixels; and a 3dfx card's own
  `GLIDE2X.DLL` is no longer replaced on install.

New in 1.4.1: **Check for updates installs it.** Updating to 1.4.0 stopped
at "Could not unpack v9xhal.dll" (nothing was changed); 1.4.1 is 1.4.0's
driver with a HAL file small enough for the installed updaters
([issue](docs/issues/2026-12-08-update-to-1.4.0-could-not-unpack-hal.md)).

New in 1.4.0:
- **DirectX 9.0c with pixel shader 3.0 on GCN 1 Radeons:** with the
  DirectX 9.0c runtime, the R7 250 offers DirectX 9's own interface,
  pixel shader 3.0, stencil, volume textures and point sprites; 3DMark03
  completes (1104) ([record](docs/decisions/2026-12-07-ps30-claim.md)).
  Vertex shaders run in DirectX's software vertex processing.
- **DirectX 9.0c with pixel shader 2.0 on the GMA 900 to 3150**, with
  DXT textures and A8R8G8B8 targets; measured on the GMA 950
  ([record](docs/decisions/2026-12-07-gen3-ps20-draw.md)).
- **NVIDIA GeForce FX 5200 (NV34), `nvidia` package:** 2D, page flips
  and Direct3D (DirectX 8 interface, no pixel shaders) on one owner's
  PCI card (GitHub issue 45)
  ([record](docs/decisions/2026-12-07-nv34-direct3d-hal.md)).
- **Ryzen 5000 series Radeon graphics (Cezanne), `ati` package:**
  DirectDraw on the SDMA engine, page flips and DisplayPort audio; no
  Direct3D yet.
- **HD 2500 and HD 4000: pixel shader 1.1** through DirectX 8's
  interface; 3DMark 2001 SE's shader tests run on the HD 2500.
- **Radeon HD 7570 at its full clocks** (3DMark 2000 2313 to 10010 on
  the reporter's card); **HD 4000/4600: the 3DMark 99 freeze fixed**;
  **Flight Simulator 98's sky** on Intel HD Graphics.
- **OpenGL fixes for Minecraft** (BGRA textures, `GL_RESCALE_NORMAL`,
  colour blend factors, the texture matrix) and **Glide 2 for the 3dfx
  MiniGL and Descent 3**, in every package.
- **GeForce G210 (`10DE:0A60`)** claimed, not run.

New in 1.3.0:
- **Direct3D draws kept inside the viewport**, in every package: 3DMark
  2001 SE's Advanced Pixel Shader water reflects the sky instead of
  drawing brown-red (FirePro W9000, GitHub issue 15)
  ([record](docs/issues/2026-12-03-si-aps-water-red.md)).
- **GCN and Evergreen Radeons whose BIOS marks video memory uncached:**
  the 3D engine's command and vertex area is now write-combined too. On
  an R7 250 in an i5-4570, 3DMark 2001 SE went from 2537 to 5299 (vsync
  off); Carrizo, Mullins and the Evergreen cards take the same change,
  not run ([record](docs/decisions/2026-12-04-r7-250-cp-window-uncached.md)).
- **OpenGL `glCopyTexImage2D` and `glCopyTexSubImage2D`:** Minecraft
  1.0's title screen no longer floods OpenGL errors (HD 2500).
- **GMA 3100 and 3150: 32 MiB of texture memory in system RAM**; on a
  G31 at 1280x1024x32, from 2 to 34 MiB. Not run on a GMA 3150.
- **Ironlake: Direct3D back**, lost in 1.1.0 when the engine's command
  area moved above 64 MB. Not run on an Ironlake.
- **GeForce 9500 GT:** 256-colour full-screen games drawn whole, and the
  Windows pointer shown over games that flip pages (`nvidia`, `ati` and
  `vbe` packages).
- **Voodoo5: specular lighting drawn** instead of the draw refused;
  3DMark 2000's Adventure scenery appears. Not run on a Voodoo4.
- **Pixel shaders: points and lines drawn.**

New in 1.2.0:
- **Stencil buffers in Direct3D and OpenGL** on the GMA 950/900 and the
  GeForce 9500 GT and 210: Tux Racer 1.1 now starts on the 9500 GT
  ([record](docs/decisions/2026-12-01-g96-stencil-tux-racer.md)).
- **OpenGL colour clears on the engine**, in every package: Tux Racer's
  menu went from 2.6 to about 300 fps on the 9500 GT.
- **Source colour-keyed blits**: Croc's textures draw
  ([record](docs/decisions/2026-11-29-source-colour-keyed-blits.md)), and
  on the Radeon 9200 SE its keyed and DECALALPHA/ADD draws too.
- **Age of Mythology's sea** on the GeForce 9500 GT, blue instead of grey.
- **Hardware gamma on the Radeon X1300** (and the X1200, not run): Quake
  3's brightness works.
- **RIVA 128: write-combined frame buffer and a screen shadow**, scrolls
  from over 80 ms to about 15.
- **Windows 95: the driver loads.** One build now serves Windows 95 and
  98; run on one Radeon 9200 SE under Windows 95. Windows 98 SE stays the
  supported system.

New in 1.1.0:
- **NVIDIA GeForce 9500 GT (G96), `nvidia` package:** DirectDraw, GDI,
  page flips, Direct3D with pixel shader 1.1, and OpenGL, on one owner's
  card through remote help (GitHub issue 30). The driver raises its core
  and shader clocks from the BIOS's 400/800 MHz to the card's rated
  550/1400, and write-combines its memory where the BIOS leaves no MTRR
  free: a profiled 3DMark 2001 SE run went from 1106 to 2077 and the
  Quake 3 demo from about 45 to 62.9 fps
  ([clocks](docs/decisions/2026-11-28-g96-clocks-measured.md),
  [write-combining](docs/decisions/2026-11-28-g96-pushbuffer-write-combined.md)).
- **Intel GMA 950 class: window drags and scrolls on the blitter, and a
  hardware cursor** (GitHub PR 32), measured on the GMA 950
  ([record](docs/decisions/2026-11-28-pr32-gen3-gdi-cursor-on-main.md)).
- **OpenGL display lists and texture coordinate generation**, in every
  package's OpenGL driver: Tux Racer draws its terrain and speed dial
  ([record](docs/decisions/2026-11-28-opengl-display-lists-and-texgen.md)).
- **32-bit textures an engine cannot sample are refused** instead of
  drawn black
  ([record](docs/decisions/2026-11-28-unpublished-32bit-textures-refused.md)).
- **Ironlake: 128 MiB for DirectDraw and Direct3D** instead of 16, not
  yet run on one.
- **Recognised from owners' surveys, not run:** the G41's GMA X4500, the
  Radeon HD 7570, and the FirePro W4100, W7000 and W9000.

New in 1.0.0:
- **Windows 98 SE only.** 1.0 supports Windows 98 SE; other Windows 9x
  versions install by design and are not supported. Every card below
  carries a 1.0 tier and the date it was last run; a nine-card round on
  one Pentium III machine and the remote-help fleet ran this release's
  code between 21 and 27 November
  ([plan](docs/plans/release-1.0.0.md)).
- **Fixes for the 1.0 blockers, in every package:** a Lock of the back
  buffer waits for a pending flip; two Direct3D programs at once no
  longer crash DirectDraw's helper; offscreen render targets give their
  memory back; the diagnostic logs are bounded; the Velocity9x tabs
  appear after a Have Disk install; S3 and Mach64 screens come back
  after Stand By (86Box only); the HD 7470 no longer hangs in Direct3D.
- **GMA 900: the texture pool**, so 3DMark 2000 completes in 8 MiB
  ([record](docs/decisions/2026-11-26-gma900-m8z30st-release-probes.md)).
- **GeForce 210: mipmaps, cube maps, signed and DXT textures**; V9XD32
  passes whole on it ([plan](docs/plans/nvidia-gt218-ps11.md)).
- **INSTALL.TXT rewritten for users**, and each package's README names
  the cards it was checked on.

### Known issues

- **Cezanne (Ryzen 5000 Radeon graphics), GTA San Andreas:** the radar
  sometimes glitches on entering a house. Switching away from the game
  during its intro crashes it, which is the game's own bug
  ([issue](docs/issues/2026-12-19-cezanne-gta-sa-quits-before-menu.md)).
- **Cezanne, video:** while a video plays the mouse pointer is jerky and
  leaves copies, with or without the overlay
  ([issue](docs/issues/2026-12-20-cezanne-pointer-trails-during-video.md)).
- **Radeon HD 5000 to HD 7000 on a 4K or 2560x1440 monitor, on Intel boards of the
  Ivy Bridge, Haswell, GM965 or G33 generation, and from 1.15.0 with AMD processors
  from the Athlon 64 to the FX:** 1.14.0 adds sizes by changing the timings in
  the BIOS's copy in memory, at the second start. 1.14.0 leaves a dark border
  round 1920x1080 and stretches smaller sizes inside it. From 1.15.0 both are right, by the
  owner of the one PC that has run it, an HD 7570; a full-screen DOS window may still show
  the border ([record](docs/decisions/2026-12-31-route-m-hd7570-4k-run.md)). If the
  screen stays dark after the second start, `RECOVER.TXT` in the package has the way
  back
  ([record](docs/decisions/2026-12-30-route-m-hd7570-phase0.md)).
- **Cezanne, Settlers II in DOS:** sound but no picture; not looked into
  ([issue](docs/issues/2027-01-01-cezanne-settlers-2-dos-no-picture.md)).
- **Assault Rigs for 3D Rage (3DCIF) on a 5:6:5 screen:** its logo is greenish and the
  menu the Escape key opens during play cannot be read
  ([issue](docs/issues/2027-01-01-assault-rigs-needs-400x300.md)).
- **HD 5450: 400x300 and 640x400 in 16-bit colour** show with a black border
  ([issue](docs/issues/2027-01-01-assault-rigs-needs-400x300.md)).
- **HD 5450, 3DMark03:** on one owner's card its Game Test 1 and CPU Test 1 stop all 3D
  until a restart, and once stopped the PC; another HD 5450 completes it
  ([issue](docs/issues/2026-12-31-hd5450-cp-stall-3dmark2001.md)).
- **Radeon X1200, 3DMark 2001 SE:** the PC stopped twice while our own frame capture tool
  was on, and in none of five runs without it
  ([issue](docs/issues/2027-01-01-x1200-offline-in-3dmark2001-z24.md)).
- **GeForce RTX 3080, games at the desktop's own resolution:** 94 MiB for textures there,
  and a game that needs more, such as F.E.A.R., can be very slow; a smaller size gives it
  up to 256 MiB
  ([issue](docs/issues/2027-01-01-rtx3080-games-reload-textures-every-frame.md)).
- **DirectX 9 volume textures without a pixel shader** are not drawn on the Radeon
  HD 5000 and later, the HD 2500 to HD 4600 and VMware; no game is known to do that
  ([issue](docs/issues/2026-12-30-volume-textures-without-a-shader-not-drawn.md)).
- **GMA 950, DirectX 9 volume textures:** one that a program fills itself and that
  has smaller copies is always drawn from the largest
  ([issue](docs/issues/2026-12-30-gen3-volume-textures-show-one-slice.md)).
- **Voodoo5:** Direct3D draws with fog turned on do not appear
  ([issue](docs/issues/2026-12-23-voodoo5-fogged-draws-vanish.md)).
- **HD 7570, Voodoo5 and RIVA 128ZX, DirectX 8:** an indexed draw with a
  negative base vertex draws nothing; the cause is not known
  ([issue](docs/issues/2026-12-23-dx8-negative-base-vertex-draws-nothing.md)).
- **GeForce FX 5200:** OpenGL and Glide are drawn by the CPU, and the
  card's memory is not write-combined (on the one SiS 630 board it froze
  the machine); Half-Life runs at 9.5 fps. Its Direct3D has not been run
  from the 1.4.0 archives: the machine was offline for the release
  checks.
- **QEMU:** Direct3D is the runtime's software HAL; DirectX 9 programs get
  no device there.
- **VMware, 3DMark03:** small holes in the elephant's ears in the Pixel
  Shader 2.0 test
  ([issue](docs/issues/2026-12-16-vm-3dmark03-elephant-ears.md)).
- **Intel 915G, DxDiag at 640x480:** on one owner's Windows Me PC a light
  blue bar flickers at the top and the cube spins fast. The 915GV's
  640x480 fix in 1.10.0 is on the same chip and has not been tried there
  ([issue](docs/issues/2026-12-20-github-75-915g-dxdiag-flicker.md)).
- **GMA 3150 (Acer NAV50):** the first restart after installing hung and
  needed a power-off; a game at 32 bpp can run out of video memory
  ([issue](docs/issues/2026-12-17-gma3150-texture-pool-refused-junk-gtt.md)).
- **Radeon HD 4670:** 3D is slower than the card can go. It stopped in 3DMark
  2001 SE when draws were queued, so each one is finished before the next.
  The cause is not known, and nobody has watched its picture in a game
  ([issue](docs/issues/2026-12-16-rv730-3dmark2001se-machine-hang.md)).
- **DirectX 6 and 7 games on the GeForce FX 5200, 210 and 9500 GT, the GCN 1
  Radeons and the HD 3000:** 1.9.0 starts them at a newer interface level,
  not run on those cards. If a game breaks, add `<program>=6` under
  `[Velocity9x.Direct3DDdi]` in `SYSTEM.INI`
  ([issue](docs/issues/2026-12-17-ddi8-over-a-ddi6-object-untextured.md)).
- **DirectX 9 programs on the HD 7660D, X1300 and older:** these
  engines offer DirectX 7's interface, which the DirectX 9 runtime gives
  no hardware device; unchanged from earlier releases.

- **`vbe` package, software OpenGL in a window:** each frame's present
  reads a back buffer kept in video memory, so it is slow where the
  screen is slow to read (about 70 ms for a small window on a Radeon R3E,
  1.5 s at 800x600 on one GTX 970)
  ([issue](docs/issues/2026-11-11-vbe-soft-gl-back-buffer-in-video-memory.md)).
  On one reporter's HD 3000 laptop `vbe` could not map the 16 MB frame
  buffer; a smaller retry is in but untested
  ([issue](docs/issues/2026-10-22-github-13-hd3000-vbe-dpmi-map.md)).
- **Full-screen DOS on cards other than the GMA 950, HD 4600, Radeon
  R7 250, the 86Box guests, VMware and QEMU:** the 0.45.0 fix is in
  every package but has not been run on them, including any physical S3
  card (left for a later release). If the desktop does not come back, keep DOS windowed.
  On the GMA 950 it has not been run since the 0.49.0 texture memory
  either.
- **Stand By and resume:** measured only on 86Box (`vbe`, `matrox`,
  `s3`, Mach64 VT2) and one desktop Radeon (Oland R7 250, APM), which
  come back to the desktop with the mode kept; the Oland slowly, as
  Windows' own driver does. Untested on any laptop
  ([issue](docs/issues/2026-11-06-no-mode-restore-after-resume.md)).
- **Glide and 3DCIF DLLs from 0.23.0 or earlier** do not work with this
  driver. Replace any copy in a game's folder with this release's.
- **GMA 950:** 3DMark 2001 SE's Advanced Pixel Shader test reports
  itself unsupported.
  Starting a Half-Life multiplayer game in OpenGL can leave the screen
  stuck; press Escape and resume
  ([issue](docs/issues/2026-10-26-gma950-hl-gl-multiplayer-start-stuck.md)).
  The GMA 950 and GMA 900 draw a colour-keyed texture's key colour
  ([issue](docs/issues/2026-10-15-gen3-draws-the-colour-key.md)) and
  refuse a 1024x256 texture
  ([issue](docs/issues/2026-10-14-gen3-refuses-1024x256-texture.md));
  GLQuake draws white beside its status bar
  ([issue](docs/issues/2026-10-09-glquake-white-beside-status-bar.md)),
  and with `-nomtex +gl_texsort 0` (not the default) its walls show
  only their lighting, no texture
  ([issue](docs/issues/2026-10-08-mach64-replace-fragment-alpha-refused.md)).
- **GMA 900:** one reporter's retail Carmageddon II exits after its
  intro; not reproduced on a GMA 950
  ([issue](docs/issues/2026-10-10-carmageddon2-exits-after-intro-gma900.md)).
- **HD 4600:** 3DMark 2001 SE's Nature draws its distant terrain white.
  On the VGA port into a 1080p screen, a boot with no display connected
  once left games drawn twice across. The driver has corrected that
  state since 0.56.0, and the correction has run on the chip with the
  state forced; nobody has yet watched the screen through it
  ([issue](docs/issues/2026-11-18-haswell-vga-1080p-pipe-source-left-at-native.md)).
- **HD 3000:** new in 0.58.0 and run on one machine. Not yet looked at:
  3DMark 2001 SE's Nature frames, cube maps with mipmaps, a Glide game,
  full-screen Quake 3, and leaving a full-screen DOS box. Its owner sees
  holes in Nature's mountain and brown blocks for 3DMark 2000's trees
  ([issue](docs/issues/2026-11-20-hd3000-3dmark-foliage-and-tree-billboards.md)).
- **GMA 4500MHD, Incoming demo:** Start Game can fault (exception at
  465973 after the pilot-name screen), and the game is slow with some
  render faults its reporter still sees; the cause is not found
  ([issue](docs/issues/2026-11-11-gen4-app-alpha-test-depth-write-draws-dropped.md)).
- **`ati` HD 5000-7000 and HD 2600 XT:** the desktop copy above is on by
  the same design as on the R3E and R7E but has not been measured on
  them. On an HD 5570, one reporter sees a small flickering square
  follow the mouse over a full-screen game; reproduced on an R7 250 and
  fixed in the 0.61.0 tree at 640x480. At 320x240 our test program no
  longer finds it on an HD 7570 or, since 2026-12-27, on an HD 5450; the
  reporter has not confirmed it
  ([issue](docs/issues/2026-11-13-evergreen-cursor-square-over-fullscreen-game.md)).
  The same reporter's Quake 2 "Angle" crosshair draws as one dot
  ([issue](docs/issues/2026-11-11-evergreen-gl-nonsquare-mip-textures-dropped.md)).
- **HD 2600 XT and HD 2400 Pro:** after the driver first starts the
  command processor on a boot, the depth buffer can hold one constant
  value, so 3D draws in the wrong order until the next restart
  ([issue](docs/issues/2026-11-13-rv630-depth-constant-z.md)).
- **GeForce 210:** page flips from 0.53.1. With vsync forced off
  (`VSync=2`) frames flash black or half black, because the buffer just
  flipped away is drawn into while still on screen; with vsync on, the
  default, frames are whole. The GeForce 9500 GT does the same. Changed in
  1.12.0; no owner has reported on it yet
  ([issue](docs/issues/2026-11-26-gt218-vsync-off-clears-scanned-buffer.md)).
  3DMark 2001 SE's Nature draws its lake flat grey-blue. At
  32 bpp ten of V9XD32's pixel shader checks draw wrong (older than
  0.54.0; at 16 bpp three do). In Quake 3 a wall texture can turn
  into streaks ([issue](docs/issues/2026-11-16-gt218-quake3-wall-texture-streaks.md)).
  In 3DMark 2001 SE's Car Chase High the ground by the robots draws
  near-white once DXT textures are used; still open
  ([issue](docs/issues/2026-11-25-gt218-car-chase-ground-white-on-dxtc.md)).
  Not yet working: a
  Lock of a depth buffer, 24-bit depth with stencil, cube maps, `texm3x3`
  shaders and some texture formats (3DMark 2001 SE leaves parts of its
  frames undrawn), and textured Glide draws (the Glide 2 probe's texture
  checks). No Glide game and no 3DCIF program has been run. 3DMark 2000
  ended in a crash in two runs of five, traced to 3DMark reading past one
  of its own arrays.
- **Radeon 9250:** one OpenGL probe's depth-tested quad is wrong in a
  narrow band ([issue](docs/issues/2026-11-15-rv280-gl-geomscan-band.md)).
  The Radeon 9200SE (`1002:5964`) is listed as the same chip; from 1.2.0
  it has run Croc on one owner's card under Windows 95, where the orange
  crate and a screen after the intro video are still reported wrong
  ([issue](docs/issues/2026-11-30-rv280-colour-keyed-draws-refused.md)).
- **S3 Trio64:** a second or two of cyan garbage at Windows shutdown,
  before the safe-to-turn-off screen; cosmetic
  ([issue](docs/issues/2026-11-07-s3-shutdown-garble-before-safe-screen.md)).
- **Radeon X1200:** 3DMark 2000's first game test tints some distant
  terrain red ([issue](docs/issues/2026-11-06-rs690-3dmark2000-pink-terrain.md)).
  3D is slow: 3DMark 2001 SE scores 543 on an HP t5730.
- **Radeon X1300:** run on one card.
- **GeForce RTX 3080, Hitman: Codename 47:** the game refuses 1920x1080 full
  screen
  ([issue](docs/issues/2026-12-28-rtx3080-first-games-faults.md)).
- **DOS games on the HD 4600:** one reporter's DOS programs stay at 60 Hz;
  the cause is not known (GitHub issue 91).
- **Diagnostic logs:** before 0.61.0, `C:\V9XDIAG\V9XGLD3.LOG` and the
  other appended logs grew without limit (64 MB after one evening on the
  X1300). From 0.61.0 each is renamed to `.OLD` at 2 MiB; the first such
  rename keeps the old, large log once, and it can be deleted.
- **Incoming:** the same exception at 465973 inside the game was seen
  once on the X1300, in its attract loop, and not again.
- **Radeon R3E:** the first OpenGL or Glide clear after a program starts
  sometimes times out and is skipped; later frames draw.
- **GMA 950:** the small mip levels of DXT-compressed cube maps are wrong; no
  game is known to show it ([issue](docs/issues/2026-12-29-gen3-dxt-cube-mips.md)).
- **RIVA 128ZX:** not finished. Most of 3DMark 2000 is refused and not
  drawn, and one Glide 2 probe check fails. Write masks other than RGB
  are refused
  ([issue](docs/issues/2026-11-07-riva128-render-interface-has-no-engine.md)),
  and its owner lists wrong lightmaps, seams and low frame rates in
  several games ([issue](docs/issues/2026-11-21-riva128-owner-game-notes-0.59.0.md)).
- **Oland XT:** 3DMark 2000 can crash in its own code (one run in three on any card
  here). Texture shapes the probes do not cover yet: non-square DXT
  chains, DXT cube maps
  ([issue](docs/issues/2026-11-17-oland-texture-shapes-unmeasured.md)).
- **Older, not rerun since:** on the HD 5450, trees vanish and reappear in
  3DMark 2000's Helicopter test (0.33.0; 0.54.0's MODULATE alpha fix is
  the likely cure, unmeasured); on the Rage 128, 3DMark 2000
  hung once in two runs, and on the Ironlake one early frame draws a piece
  of hillside over the helicopter (0.32.0).
- **Rage XL and Rage IIC:** on the Rage XL, Thief II shows a floor
  through a floor
  ([issue](docs/issues/2026-10-14-thief2-floor-visible-through-floor-rage-xl.md)),
  V9XD32's additive blend draws nothing, left for a later release
  ([issue](docs/issues/2026-11-26-rage-xl-v9xd32-add-blend-and-32bit-textures.md)),
  GLQuake with `-nomtex +gl_texsort 0` shows only lightmaps, as on the
  GMA 950,
  and one reporter's Rage XL AGP ran NFS II SE blind
  ([issue](docs/issues/2026-10-10-nfs2se-field-report-rage-xl-agp.md)).
  The Rage IIC blends one step low at 5:5:5
  ([issue](docs/issues/2026-10-14-rage-iic-blend-one-step-low-at-555.md)),
  refuses texel-times-vertex alpha (Quake 2's particles)
  ([issue](docs/issues/2026-10-03-rage-iic-texel-times-vertex-alpha-refused.md))
  and alpha-tested additive sprites (Half-Life's HUD numbers), which
  locked the machine when drawn
  ([issue](docs/issues/2026-10-03-a8u4i5-hard-lock-on-additive-sprites.md)),
  and skips pieces whose texture does not fit, leaving holes
  ([issue](docs/issues/2026-10-03-rage-iic-texture-fit-skips.md)).
  Its off-screen Direct3D render targets stay empty, and 3DMark 2000
  and 3DMark 99 stop partway when the engine wedges, left for a later
  release
  ([issue](docs/issues/2026-11-26-rage-iic-3dmark2000-depth-fill-loop-and-offscreen-targets.md)).
  Assault Rigs' menu shows boxes in 3DCIF
  ([issue](docs/issues/2026-10-16-assault-rigs-menu-boxes.md)).
- **S3 ViRGE and Trio3D:** the 3D engine offers only 1555 and 4444
  textures, so DxDiag's Direct3D test and Incoming fail
  ([issue](docs/issues/2026-09-02-dxdiag-fails-at-enumtextureformats.md),
  [issue](docs/issues/2026-09-05-incoming-refuses-the-hal-texture-formats.md)).
  The ViRGE claims vertex fog it does not draw
  ([issue](docs/issues/2026-10-15-virge-claims-vertex-fog-it-does-not-draw.md))
  and leaves stale streaks round 3DMark 2000's CPU test
  ([issue](docs/issues/2026-11-04-virge-3dmark-cpu-test-margin-streaks.md)).
  On the Trio3D/2X, 3DMark 99 shows black sprite boxes and magenta
  panels and partial alpha saturates, and 3DMark 2000 runs with engine
  timeouts ([issue](docs/issues/2026-11-26-trio3d2x-3dmark2000-engine-timeouts.md));
  the ViRGE/DX's 3DMark 2000 has them at 640x480 and not at 800x600,
  left for a later release
  ([issue](docs/issues/2026-11-27-virgedx-3dmark2000-640x480-engine-timeouts.md))
  ([issue](docs/issues/2026-09-03-3dmark99-on-the-trio3d-after-the-stride-fix.md),
  [issue](docs/issues/2026-09-03-trio3d-alpha-and-mip-differ-from-virge-dx.md)).
  Half-Life refuses Direct3D and OpenGL on the 2 MB Trio3D
  ([issue](docs/issues/2026-10-04-trio3d-half-life-refuses-d3d-and-gl.md)).
- **Matrox Millennium II:** Half-Life's OpenGL Multiplayer menu is
  corrupt ([issue](docs/issues/2026-10-19-mga2164w-hl-gl-multiplayer-menu-corrupt.md)),
  and the Velocity9x settings page shows 4 MB of its 8
  ([issue](docs/issues/2026-10-11-settings-page-shows-4mb-on-8mb-millennium-ii.md)).
- **Matrox Millennium II and Mystique:** the engine has no blending, so
  particles and sprites (3DMark 2000's smoke and explosions) draw as
  white boxes. On the 4 MB
  Mystique, 3DMark 2000 at 640x480 leaves large areas of the Adventure
  test black, left for a later release
  ([issue](docs/issues/2026-11-27-mystique-3dmark2000-adventure-areas-missing.md)).
- **32-bit textures on engines that cannot sample them:** before 1.1.0 the
  Voodoo4, SiS 6326, Rage 128 Pro (X8R8G8B8 only), Rage XL, Matrox cards,
  RIVA 128ZX and ViRGE accepted a 32-bit texture they do not list and drew
  it black. From 1.1.0 creating one fails, as for any format the driver
  does not list; measured on the RIVA 128ZX and the ViRGE, not yet run on
  the others
  ([record](docs/decisions/2026-11-28-unpublished-32bit-textures-refused.md)).
- **GMA 900:** not run on 1.1.0. The test laptop took the 1.1.0 files
  and restarted, then did not come back online; its owner has been
  asked what the screen shows. 1.1.0's new Gen3 code (blitter copies for
  GDI, the hardware cursor) runs on the GMA 950 after the same kind of
  restart; `GdiAccel=0` and `HwCursor=0` in SYSTEM.INI turn it off
  ([record](docs/decisions/2026-11-28-1.1-tree-checks.md)).
- **Seen once, not reproduced:** a hard lock on a Rage XL at UT99's
  first OpenGL frame
  ([issue](docs/issues/2026-10-07-ragexl-hardlock-first-gl-frame-after-boot.md));
  intermittent black-screen locks on a Rage Mobility-M laptop
  ([issue](docs/issues/2026-09-30-gateway-intermittent-black-screen-probe-lock.md));
  on the GMA 950 netbook, a fatal exception 0E at a restart and a USB
  bug check at an idle desktop
  ([issue](docs/issues/2026-11-14-netbook-fatal-exception-0e-at-agent-reset.md),
  [issue](docs/issues/2026-11-13-netbook-usb-bugcheck-fe-at-idle.md));
  a GM965 that stopped for hours in the first texture-pool mapping test
  and carried on
  ([issue](docs/issues/2026-11-14-gm965-pool-map-probe-machine-stops.md));
  86Box Trio64 and ViRGE/DX guests stuck at "Windows is shutting down"
  ([issue](docs/issues/2026-11-21-86box-s3-guests-stick-at-shutdown-in-mode-matrix.md)).

### Recent releases

- **0.60.0:** the ATI Radeon X1300 (RV515) with Direct3D and page flips;
  3dfx's Glide 3 demo running; Display Properties controls for 2D
  acceleration, write combining and per-program exceptions; the Oland
  6611 claimed from a survey.
- **0.59.0:** the Intel HD Graphics 2500 (Ivy Bridge GT1); write
  combining through the page attribute table on the GMA 900 to Ironlake;
  24-bit depth on GCN Radeons.
- **0.58.0:** the Intel HD Graphics 3000 (Sandy Bridge) with Direct3D,
  pixel shader 1.1, OpenGL and Glide; vsync off without half-drawn frames
  on GCN Radeons.
- **0.57.0:** vsync off without half-drawn frames on Haswell to RV280,
  with ordinary tearing on the HD 4600; HD 4600 textures in system
  memory; DirectX 8 mipmaps fixed.

- **0.56.2:** the Ironlake mobile HD Graphics (`8086:0046`) claimed,
  from a survey.
- **0.56.1:** the HD 4000 at its 1150 MHz top clock (3DMark 2001 SE 1743
  to 2555); the HD 7660D at 304 MHz with longer Direct3D batches (2001 SE
  1906 to 2628); XRGB8888 textures on Evergreen-class Radeons.
- **0.56.0:** longer Direct3D batches on the HD 4600 (2001 SE 3388 to
  3888); the Oland XT's clocks from its VBIOS (2001 SE 4234 to 4797); the
  `vbe` package's palette and line length on non-VGA adapters (Matrox
  P650).
- **0.55.0:** GCN Radeons with less driver work per frame (queued flips,
  a write-combined command window, 512-triangle batches sharing their
  fences, indexed lists whole on the Oland, CP clears): the Oland's
  3DMark 2001 SE from 2601 to 4234.
- **0.54.0:** the AMD Oland XT (GCN 1) with pixel shader 1.1, DXT and
  OpenGL; tree leaves that vanished under DX5's MODULATE, fixed on the
  Oland, GeForce 210 and HD 2400 Pro; the GCN command processor's read
  pointer read from memory, ending a 3DMark 2001 SE stall.
- **0.53.1:** page flips on the NVIDIA GeForce 210.
- **0.53.0:** the ATI Radeon 9250 (RV280); OpenGL games, pixel shader
  1.1 and two texture stages on the GeForce 210; a card's second head no
  longer puts the screen into text mode.
- **0.52.0:** the ATI Radeon HD 2400 Pro (RV610); the NVIDIA GeForce 210
  (GT218), the first Tesla-generation card.
- **0.51.0:** the HD 4600's core at its full 1150 MHz (3DMark 2001 SE
  2357 to 3159); environment and DOT3 bump mapping on the HD 4600 and GMA
  900 to 3150; 32 MiB of texture memory in system RAM on the GMA X3100.
- **0.50.0:** the Unreal Tournament 2004 demo runs on the HD 4600 (32.9
  fps in a 12-bot botmatch); lightmaps with the doubled blend on the GMA
  900 to 3150; write-combined video memory on the GMA X3100 and GMA 4500
  family.
- **0.49.0:** hardware acceleration on the Radeon HD 2600 XT; 32 MiB of
  texture memory in system RAM on the GMA 950; two texture stages in
  Direct3D on the GMA 900 to 3150; the HD 4600's Car Chase hang with
  compressed textures fixed.
- **0.48.0:** see-through textures that write depth draw on the GMA X3100
  and GMA 4500 family (Half-Life's grates and doors); the GMA X3100
  laptop's panel at its own 1280x800; surfaces wider than the screen on
  every package.
- **0.47.0:** DirectX 8 pixel shader 1.1 on the GMA 900, 950, 3100 and
  3150 (3DMark 2001 SE completes on the GMA 950, 528); the `ati`
  package's Radeons draw the desktop into a copy in system memory, and
  the R7E and R3E write the screen write-combined; the `vbe` software
  Direct3D renderer draws 32-bit textures; OpenGL non-square mipmaps draw
  on DirectX 6.1a.
- **0.46.0:** the `vbe` package draws the desktop into a copy in system
  memory, so moving windows and scrolling no longer read the screen
  (Radeon R3E reads 5 to 350-1,180 MB/s).
- **0.45.0:** leaving a full-screen DOS box brings the desktop back on
  every card (GMA 950, HD 4600 and ViRGE/DX tested); a program that dies
  holding DirectDraw surfaces no longer crashes the next one.
- **0.44.0:** colour-keyed Direct3D that writes depth is drawn on the
  Intel GMA X3100 to Ironlake (Forsaken).
- **0.43.0:** the `vbe` package write-combines the screen through the
  page attribute table where the BIOS blocks an MTRR; the full mode list
  returns after a Device Manager reinstall.
- **0.42.0:** OpenGL windows of some widths draw again at 16 bpp on the
  AMD Radeon HD 5450 to 7660D; Rage 128 render targets made after
  textures draw; OpenGL remakes a window the engine refuses.
- **0.41.0:** the AMD Radeon R3E (Mullins); write-combined screen writes
  on the Radeon HD 5450, 5570, 5770, 7470 and 7660D.
- **0.40.0:** Intel GMA 900, 950 and 3150 Direct3D 8 games no longer
  lose geometry; **Always off** vsync no longer shows half-cleared frames
  on Intel GMA 900 to Ironlake; the HD 5570 recognised.
- **0.39.0:** the `vbe` package writes to the screen write-combined (5 to
  80 times faster fills and uploads); the RIVA 128ZX's OpenGL, Glide and
  3DCIF draw on its 3D engine; the S3 Trio64V+ installs under its own
  name.
- **0.38.0:** `GL_EXT_compiled_vertex_array` on every card; OpenGL and
  Glide on the Radeon X1200's 3D engine.
- **0.37.0:** the ATI Radeon X1200 IGP (RS690).
- **0.36.0:** the Intel HD Graphics 4000 mobile; the S3 ViRGE/DX's
  Direct3D on real silicon.
- **0.35.0:** the AMD Radeon HD 7660D (Trinity) and the NVIDIA RIVA 128ZX.

Everything before that is in the [changelog](CHANGELOG.md).

> This is an engineering driver. Each card's results come from **one
> physical machine**: two for the Trio64, none for a card marked
> "recognised, untested". Read the [installation guide](docs/INSTALL.md), and keep a
> cold backup before installing.

## Start here

| If you want to | Go to |
|---|---|
| Download a built driver or the survey tool | [releases/](releases/README.md) |
| Find out whether your card is supported | [Supported cards](#supported-cards) |
| Install it on a test VM or machine | [docs/INSTALL.md](docs/INSTALL.md) |
| Try it on a card that is not listed | [Have an unsupported card?](#have-an-unsupported-card) |
| See how it compares to S3's own driver | [How it compares](docs/comparisons.md) |
| Get it onto a machine with no network | [Transfer disks](#transfer-disks) |
| Recover a machine that will not boot | [packaging/win98se/RECOVER.TXT](packaging/win98se/RECOVER.TXT) |
| Report a problem | [Reporting problems](#reporting-problems) |
| Build it from source | [docs/BUILDING.md](docs/BUILDING.md) |
| Run the standard Half-Life 1 benchmark | [HL1 benchmark](tests/benchmarks/hl1/README.md) |
| Help add support for your chip | [Helping add native support](#helping-add-native-support) |
| Understand the design | [docs/specifications/win9x-driver-boundaries.md](docs/specifications/win9x-driver-boundaries.md) |
| See what is verified and what is open | [docs/STATUS.md](docs/STATUS.md) |
| See what changed | [CHANGELOG.md](CHANGELOG.md) |

## Supported cards

Cards are grouped into *families*, one package each. A family's driver
serves every chip in it and picks the right one by PCI id at boot.
"Tested" means run on the physical machine named; a card that is only
"recognised" installs and binds by design and has not been run.

The **1.0 tier** column is what the project stands behind for 1.0
([plan](docs/plans/release-1.0.0.md), decision 3). *Supported*: run and
passing; where the evidence is other than our own probes on a recent
build, the cell says what it is. A Supported card whose last run is
older than the 0.61.0 tree (before 2026-11-21) was not run again for
1.0. *Experimental*: runs, with the failures the row names.
*Recognised*: binds by design, never run.
A date in the column is the card's last run here; a "from 0.x" in
the row says when that feature arrived, not when it was last checked.

Jump to: [Intel](#intel) · [AMD and ATI](#amd-and-ati) · [S3](#s3) ·
[Matrox](#matrox) · [NVIDIA, SiS and 3dfx](#nvidia-sis-and-3dfx) ·
[Virtual machines](#virtual-machines) · [Any VESA card](#any-vesa-card).
Within each, by GPU generation, then oldest chip first. To find
a card by its PCI id, search the page for it (for example `8086:2592`).

#### Intel

| Card | Package | 1.0 tier | 3D engine | Tested on hardware |
|---|---|---|---|---|
| Intel GMA 900 (915GM, `8086:2592`) | `intel-gma` | Supported (last run 2026-12-23) | Gen3 | Direct3D (including DirectX 8) at 16 and 32 bpp, on a tester's Acer laptop through remote help; a reporter runs Direct3D on a Lenovo. On the 0.61.0 tree (2026-11-26, a second tester's Lenovo 3000 C100 through remote help): every release probe passes, pixel shader 1.1 included, and with 32 MiB of texture memory in system RAM 3DMark 2000 completes ([record](docs/decisions/2026-11-26-gma900-m8z30st-release-probes.md)). From 1.11.0, 3DMark 2001 SE runs every test at 1024x768 in 32-bit colour on the Acer (288) ([record](docs/decisions/2026-12-23-gma900-vertex-buffer-draws.md)) |
| Intel GMA 950 (945GSE, `8086:27AE`) | `intel-gma` | Supported (last run 2026-12-30) | Gen3 | Direct3D, OpenGL, Glide 2 and 3, 3DCIF; DirectDraw on the blitter. From 0.40.0, 3DMark 2001 SE with no batch refused and no flicker with vsync on or off. From 0.47.0, pixel shader 1.1 through the DirectX 8 interface, 32-bit and 2048-pixel textures: 3DMark 2001 SE completes with its pixel shader tests (528), Advanced Pixel Shader reporting itself unsupported; the GMA 900, 3100 and 3150 get the same path, not run. From 0.49.0, 32 MiB of texture memory in system RAM (this chip; the GMA 900 too from the 0.61.0 tree), and two Direct3D texture stages (the GMA 900, 3100 and 3150 too, not run): Dragothic's sky and dragon draw. From 0.51.0, specular highlights and environment and DOT3 bump mapping: both 3DMark 2001 SE bump tests run. From 1.1.0 (GitHub PR 32), GDI's screen-to-screen copies (window drags, scrolling) on the blitter and a hardware cursor for the monochrome pointer; `GdiAccel=0` and `HwCursor=0` in SYSTEM.INI turn them off; the GMA 900, 3100 and 3150 take the same code, not run ([record](docs/decisions/2026-11-28-pr32-gen3-gdi-cursor-on-main.md)). From 1.4.0, with the DirectX 9.0c runtime, DirectX 9's interface with pixel shader 2.0, DXT1/3/5, A8R8G8B8 targets and depth buffers in system RAM when stolen memory is full: 3DMark03 drew its first three game tests, then stopped for want of a depth-stencil surface ([record](docs/decisions/2026-12-07-gen3-ps20-draw.md)); from 1.14.0 it completes (51), with more of DirectX 9 drawn: every blend, depth bias, border and mirror-once textures, anisotropic filtering and volume textures ([record](docs/decisions/2026-12-29-gen3-dx9-states.md), [volumes](docs/issues/2026-12-30-gen3-volume-textures-show-one-slice.md)); the GMA 900, 3100 and 3150 take the same path, not run. From 1.7.0, the GM965's BIOS-slot patch for the panel's own size runs on the 945GSE; on the netbook it wrote and used a slot at the panel's 1024x576, and a size the BIOS lacks (GitHub issue 49's 1280x800) is not yet run ([record](docs/decisions/2026-12-12-945gse-panel-slot-patch.md)). From 1.12.0 Unreal Tournament plays in 3dfx mode ([record](docs/decisions/2026-12-23-unreal-tournament-glide.md)). One HP Mini 110 netbook; a reporter runs 3D on a Nexcom NISE 3270 with an external VGA monitor |
| Intel GMA 3100 (G33/G31, `8086:29C2`) | `intel-gma` | Experimental (last run 2026-11-30) | Gen3 | The GMA 950's path unchanged, built from one survey of a G31 board. On one owner's G31 through remote help, 1.1.0 and the 1.2.0 code pass the Direct3D, OpenGL and Glide probes at 1280x1024x32; no game run ([record](docs/decisions/2026-10-26-g33-gma3100-from-a-survey.md)). From 1.3.0, 32 MiB of texture memory in system RAM: Direct3D's texture memory from 2 to 34 MiB at 1280x1024x32 ([record](docs/decisions/2026-12-03-g31-texture-pool.md)) |
| Intel GMA 3150 (Pineview, `8086:A011`) | `intel-gma` | Supported; last run 2026-10-20 | Gen3 | Direct3D at 16 and 32 bpp, the OpenGL and Glide 2 probes; DirectDraw on the blitter. 3DMark 2000 at 1024x600x16. One tester's Lenovo netbook (Atom N455) through remote help. The GMA 3100's 32 MiB texture pool from 1.3.0, taken on this chip from 1.10.0 where the BIOS leaves stray table entries: an Acer NAV50's 3DMark 2001 SE draws right, 1098 at 640x480x16, and its 1024x600 panel comes up after two restarts (reporter's account, [issue](docs/issues/2026-12-17-gma3150-texture-pool-refused-junk-gtt.md)) |
| Intel GMA X3100 (GM965, `8086:2A02`) | `intel-gma` | Supported (last run 2026-11-26) | Gen4 | Direct3D at 16 and 32 bpp with 16 and 24-bit Z, OpenGL with two texture units, the Glide 2 probe; DirectDraw on the blitter. 3DMark 2000 and Quake 2. One tester's HP laptop (Core 2 Duo T7250) through remote help. The alpha test with depth writes once hung this chip; from 0.48.0 it is drawn in two passes, as colour keys with depth writes have been since 0.44.0, and runs without a hang. From 0.48.0 the panel's own 1280x800, set unscaled by writing its timing into the BIOS's mode table ([record](docs/decisions/2026-11-12-gm965-panel-native-1280x800.md)). From 0.51.0, 32 MiB of texture memory in system RAM on machines with at least 512 MiB |
| Intel GMA X4500 (G45, `8086:2E22`), GMA 4500 (Q45, `8086:2E12`) | `intel-gma` | Supported, on a field report | Gen4 (G4x) | The GM965's path with G4x's encodings, built from one reporter's two surveys. That reporter ran Direct3D, OpenGL and Glide on both machines on 0.28.0, and 3DMark 2000 to 1942 (G45) and 1760 (Q45). No diagnostic files; no later release run ([record](docs/decisions/2026-11-04-g4x-g45-q45-field-report.md)) |
| Intel GMA X4500 (G41, `8086:2E32`), from 1.1.0 | `intel-gma` | Recognised | Gen4 (G4x) | The G45's path unchanged, from one owner's DOS survey (GitHub issue 34): the same BARs and "Eaglelake" BIOS. On 1.1.0 by the owner's files: the driver started on the chip's engine, 3DMark 99 completed at 4712 and 3DMark 2000 drew Direct3D on the chip at 16 bpp ([record](docs/decisions/2026-11-28-g41-gma-x4500-from-a-survey.md)) |
| Intel GMA 4500MHD (GM45/GL40, `8086:2A42`) | `intel-gma` | Supported; last run on 0.57.0 (2026-11-19), machine offline | Gen4 (G4x) | The G45's path unchanged, built from one survey of an HP t5740. That reporter's t5740 (GL40) ran 0.35.0: the desktop at 800x600x16 and Direct3D (3DMark 99, with flicker they put down to vsync off), by their account and a diagnostic report ([record](docs/decisions/2026-11-05-gm45-gl40-field-report.md)). From 0.44.0 the same machine is reached through remote help: Direct3D, OpenGL and Glide 2 probes pass, two-unit REPLACE and DECAL fail as on the GMA X3100 and Ironlake, and Forsaken's menu draws ([audit](docs/decisions/2026-11-08-w9qi3dab-gm45-gl40-audit.md), [issue](docs/issues/2026-11-08-gen4-keyed-depth-write-draws-dropped-forsaken.md)). From 0.48.0 Half-Life's grates and doors draw, in every renderer by its reporter's account ([issue](docs/issues/2026-11-11-gen4-app-alpha-test-depth-write-draws-dropped.md)) |
| Intel HD Graphics (Ironlake, `8086:0042`) | `intel-gma` | Supported; last run on 0.32.0, card gone | Gen5 | Direct3D at 16 and 32 bpp with 16 and 24-bit Z, the OpenGL and Glide 2 probes; DirectDraw on the blitter and page flips. 3DMark 2000. One tester's Clarkdale H55 desktop (i3-540) through remote help. No game run |
| Intel HD Graphics mobile (Ironlake, `8086:0046`), from 0.56.2 | `intel-gma` | Supported, on a field report | Gen5 | The desktop Ironlake's path, built from one DOS survey of an Acer Aspire 4740 ([GitHub issue 28](https://github.com/michaeldale/velocity9x/issues/28)). Its owner ran 0.56.2 on it: hardware Direct3D, page flips, and 3DMark 99 at 640x480x32 and 1366x768x32. Its BIOS lists 640x480, 800x600 and 1024x768 only, so the panel's 1366x768 needed the owner's own BIOS patch. From 1.1.0 the heap runs to 128 MiB instead of 16, which on 1.1.0 and 1.2.0 stopped the engine's ring from opening and withheld Direct3D (GitHub issue 28); fixed in 1.3.0, not yet run on an Ironlake ([record](docs/decisions/2026-11-19-ironlake-mobile-0046-from-a-survey.md), [issue](docs/issues/2026-12-04-ironlake-ring-refused-above-64-mib.md)) |
| Intel HD Graphics 3000 (Sandy Bridge, `8086:0112`), from 0.58.0 | `intel-gma` | Supported (last run 2026-11-27) | Gen6 | Direct3D at 16 and 32 bpp with two texture stages, and through the DirectX 8 interface pixel shader 1.1, DXT textures and cube maps; OpenGL (Quake 3 at 32-bit colour, 24-bit depth) and the Glide 2 probe; DirectDraw fills, copies and page flips on the blitter; the render clock at its 1100 MHz top. Every release probe passes. 3DMark 2000 and 2001 SE. One i3-2105 desktop through remote help. Other Sandy Bridge ids (GT1 parts, the mobile `0116`) are not claimed; 3DCIF not run |
| Intel HD Graphics 3000 (Sandy Bridge, `8086:0122`), from 0.60.0 | `intel-gma` | Recognised | Gen6 | The `0112` path unchanged; the second Sandy Bridge GT2 desktop id in the Linux driver. Claimed from the Linux tables without a survey; not run on one ([record](docs/decisions/2026-11-20-bus-siblings-claimed-unrun.md)) |
| Intel HD Graphics 3000 mobile (Sandy Bridge, `8086:0126`), from 1.14.0 | `intel-gma` | Experimental, on a field report (2026-12-29) | Gen6 | The `0112` path unchanged, for laptops ([GitHub issue 96](https://github.com/michaeldale/velocity9x/issues/96)). On its owner's HP EliteBook 8460p 3DMark 2001 SE completes (3535) and DxDiag's Direct3D 9 tests run; some white flicker, and noise around trees. That BIOS offers no more than 1024x768; the driver now adds the panel's 1366x768 after two restarts, not yet run ([record](docs/issues/2026-12-30-github-96-hd3000-laptop-panel-size.md)) |
| Intel HD Graphics 4000 (Ivy Bridge, `8086:0162`) | `intel-gma` | Supported (last run 2026-12-17) | Gen7 | Direct3D at 16 and 32 bpp with 16 and 24-bit Z, one texture stage per pass (0.36.0), the OpenGL and Glide 2 probes, a Glide 3 session; DirectDraw on the blitter and page flips. 3DMark 2000 and 2001 SE; the render clock at its 1150 MHz top (0.56.1). Every release probe passes on 0.56.0 (an i5-3570K desktop through remote help, 2026-11-19). From 1.9.0 (GitHub PRs 70 to 72): GDI screen copies, inversions and icon draws on the blitter, clocks reported, and Direct3D 8 textures no longer lost under an HTML desktop; on an i7-3770K through remote help the Direct3D probe passes with pixel shader 1.1, and the Glide 2 probe fails its two front-buffer reads ([record](docs/decisions/2026-12-17-github-prs-70-71-72-ivy-bridge.md)). From 1.14.0 (GitHub PR 97, measured by its author on an i7-3770K, vsync off): transform, lighting and vertex shaders on the chip, DirectX 9 with shader model 3.0, stencil and float textures; 3DMark 2001 SE 25827, 3DMark03's game tests 3369. 3DCIF not run |
| Intel HD Graphics 4000 mobile (Ivy Bridge, `8086:0166`), from 0.36.0 | `intel-gma` | Supported; last run 2026-11-05 | Gen7 | The desktop HD 4000's path, with the laptop panel (LVDS, 1366x768) behind the panel fitter: Direct3D at 16 and 32 bpp with 16 and 24-bit Z, the OpenGL and Glide 2 probes; DirectDraw on the blitter and page flips. 3DMark 2000. One tester's Lenovo laptop (i7-3632QM) through remote help; its NVIDIA GeForce (Optimus) is left alone. On 1.14.0, by one ThinkPad X230 owner's account only: 3DMark 2001 SE and 3DMark03 complete, with faults in DirectX 9 ([issue](docs/issues/2026-12-31-github-102-x230-hd4000-dx9.md)) |
| Intel HD Graphics 2500 (Ivy Bridge GT1, `8086:0152`), from 0.59.0 | `intel-gma` | Supported (last run 2026-12-30) | Gen7 | The HD 4000's path with GT1's 36 vertex and 48 pixel shader threads, from one owner's DOS survey of an ASRock board ([GitHub issue 29](https://github.com/michaeldale/velocity9x/issues/29), [record](docs/decisions/2026-11-20-ivybridge-gt1-hd2500.md)). That owner reports 3DMark 2001 SE completing on 0.59.0 (2696, settings not shown) by one screenshot, with no diagnostic files ([field report](docs/decisions/2026-11-20-hd2500-field-report.md)). From 1.4.0, run through remote help: pixel shader 1.1, DOT3 and bump mapping, DXT and two texture stages through the DirectX 8 interface, every release probe passing and 3DMark 2001 SE completing with its shader tests ([record](docs/decisions/2026-12-05-ivb-ddi8-ps11.md)); Minecraft 1.5.2 and 1.6.4 in OpenGL, by the owner's reports (GitHub issue 29). From 1.8.0, A8R8G8B8 render-target textures and DirectX 8 draws aimed at the page on screen rebound to the back buffer: Madagascar reaches its menu and plays without tearing on the owner's machine (GitHub issue 50). From 1.9.0 its footprints draw right ([issue](docs/issues/2026-12-14-hd2500-dx9-render-target-textures.md)), and GDI copies, inversions and icons go to the blitter, checked against the CPU at 16 bpp ([record](docs/decisions/2026-12-17-github-prs-70-71-72-ivy-bridge.md)). From 1.14.0 it takes the HD 4000's new DirectX 9 path: on the 1.14.0 release checks (2026-12-30) every probe passes but two float copies in V9XD9, which fail on the HD 4600 too; no game run ([record](docs/decisions/2026-12-30-1.14.0-release-checks.md)) |
| Intel HD Graphics mobile (Ivy Bridge GT1, `8086:0156`), from 1.15.0 | `intel-gma` | Recognised | Gen7 | The laptop HD 4000's path with the HD 2500's thread limits, from one owner's DOS survey of a Toshiba Satellite C870 with a Pentium 2020M; its BIOS offers the panel's 1600x900. Not run on one ([record](docs/decisions/2026-12-31-ivybridge-gt1-mobile-0156.md)) |
| Intel HD Graphics 4600 (Haswell, `8086:0412`) | `intel-gma` | Supported (last run 2026-12-29) | Gen7.5 | From 1.13.0, transform, lighting and vertex shaders 1.1 to 3.0 on the chip, pixel shaders 1.2 and 1.3 and float textures: 3DMark 2001 SE 5954, 3DMark03 1992 ([record](docs/decisions/2026-12-28-pr93-haswell-on-the-4570.md)). Direct3D with two texture stages, indexed draws, hardware culling and the guard band, DDI 7 by default; OpenGL with two texture units and transform and lighting on the card, the Glide 2 probe; DirectDraw on the blitter. 3DMark 2000, Half-Life (Direct3D and OpenGL), Quake 3. From 0.51.0, environment and DOT3 bump mapping in Direct3D 8 and 9, and the core at its full 1150 MHz instead of the BIOS's 400. From 0.56.0, Direct3D batches a slot long (3DMark 2001 SE 3388 to 3888). From 1.6.0, DirectX 9's interface with pixel shader 3.0 (3DMark03 766), and OpenGL cube maps, combine, dot3 and destination alpha (the Doom 3 demo in game). From 1.8.0 (GitHub PRs 54 and 55): GDI screen copies, inversions and icon draws on the blitter (a 256x256 copy 1,388 to 34 µs at 16 bpp; GDI pixel checks pass at 16 and 32 bpp), and the desktop back at its origin after a DOS game that paged its display ([GDI](docs/decisions/2026-12-15-haswell-gdi-blitter-on-the-4570.md), [DOS](docs/decisions/2026-12-15-haswell-dos-display-origin.md)). One Dell i5-4570 desktop. 3DCIF is not supported on it in 0.19.0 |
| Intel HD Graphics 4600 mobile (Haswell, `8086:0416`), from 1.7.0 | `intel-gma` | Supported (last run 2026-12-14) | Gen7.5 | The desktop HD 4600's path, with the 1.8.0 GDI and DOS changes. A user ran 1.6.0 on a Dell Precision M4800 with this id added by hand: OpenGL (Quake 2) and 3DMark worked ([record](docs/decisions/2026-12-13-haswell-mobile-0416-alias.md)). From 1.8.0, run on that M4800 through remote help: DirectDraw flips on the built-in eDP panel, which were all declined before; a **Panel** page (image size, scaling filter, backlight, contrast, saturation, gamma; backlight on listed machines only); core and memory clocks reported (GitHub PRs 51 and 52) ([flips](docs/issues/2026-12-13-haswell-edp-flips-declined.md), [panel and clocks](docs/decisions/2026-12-14-haswell-memory-clock.md)) |

#### AMD and ATI

| Card | Package | 1.0 tier | 3D engine | Tested on hardware |
|---|---|---|---|---|
| ATI Mach64 VT2 | `ati` | Supported, on an emulator only (last run 2026-11-24) | none | 2D through the BIOS, on an emulator |
| ATI Rage IIC and the Rage II class | `ati` | Supported (last run 2026-11-26) | Rage II, setup on the CPU | Rage IIC AGP: Direct3D, OpenGL, Glide 2 and 3, 3DCIF; on the 0.61.0 tree (2026-11-26) every release probe passes but V9XD32's two off-screen target tests, and 3DMark 2000 stops partway ([record](docs/decisions/2026-11-26-1.0-rageiic-a8u4i5.md)) |
| ATI Rage XL, Rage Pro, Rage Mobility (Rage Pro class) | `ati` | Supported (Rage XL, last run 2026-11-26) | Mach64 | Rage XL PCI: Direct3D (including DirectX 8), OpenGL, Glide 2 and 3, 3DCIF; on the 0.61.0 tree (2026-11-26) every release probe passes but two V9XD32 tests, and 3DMark 2000 runs ([record](docs/decisions/2026-11-26-1.0-ragexl-a8u4i5.md)). Rage Mobility-M: Direct3D and OpenGL, on one Gateway laptop |
| ATI Rage 128 Pro (`1002:5046`) | `ati` | Supported (run 2026-11-27) | Rage 128 (CCE) | Direct3D at 16 and 32 bpp with 16-bit Z, OpenGL, Glide 2 and 3; DirectDraw and page flips on the engine; GDI by the CPU. 3DMark 2000, Half-Life (Direct3D and OpenGL) and Diablo II (Glide). One Rage Fury Pro, 32 MiB AGP, of which 16 MiB is used. On the 0.61.0 tree (2026-11-27) every release probe passes but one V9XD32 texture check, and 3DMark 2000 runs ([record](docs/decisions/2026-11-27-1.0-rage128pro-a8u4i5.md)) |
| ATI Radeon 9250 (RV280, `1002:5960`), from 0.53.0 | `ati` | Supported; last run 2026-11-16 | R200, by register writes, command processor off | Direct3D at 16 and 32 bpp with 16-bit Z; OpenGL; the Glide 2 probe; DirectDraw fills and copies on the 2D engine and page flips; GDI by the CPU into a copy of the desktop. 3DMark 2000 and Quake 2. One tester's card through remote help; modes from the VBE; the second head is not claimed. 3DCIF not run |
| ATI Radeon 9200 (RV280, `1002:5961`, `1002:5962`), from 0.60.0 | `ati` | Recognised | R200, by register writes, command processor off | The Radeon 9250 path unchanged. Claimed from the Linux tables without a survey; not run on one ([record](docs/decisions/2026-11-20-bus-siblings-claimed-unrun.md)) |
| ATI Radeon X600 (RV380, `1002:5B62`), from 1.5.0 | `ati` | Supported (last run 2026-12-09) | R300-class, by register writes | Direct3D at 16 and 32 bpp with 16 and 24-bit Z, stencil, two texture stages in one pass, fog and colour keys; DirectDraw fills, copies and page flips on the engine; the whole 64 MiB in use. 3DMark 2000 2153 and the Quake 3 demo 34.4 fps; the 1.5.0 release checks pass. One tester's card through remote help ([plan](docs/plans/ati-rv380-x600.md), [3DMark and Quake 3](docs/decisions/2026-12-08-rv380-x600-3dmark2000-quake3.md), [release checks](docs/decisions/2026-12-10-1.5.0-release-checks.md)) |
| ATI Radeon X1200 IGP (RS690, `1002:791F`), from 0.37.0 | `ati` | Supported (last run 2027-01-01, by an owner) | R300-class, from 1.15.0 through a command ring | Direct3D at 16 and 32 bpp with 16-bit Z, from 1.15.0 24-bit Z with stencil and two texture stages (3DMark 2001 SE 740, [record](docs/decisions/2027-01-01-x1200-two-stages-z24.md)), specular, fog, colour keys and mipmaps; DirectDraw on the 2D engine and page flips. Rollcage and 3DMark 2000. From 0.38.0 OpenGL and Glide draw on the 3D engine: the OpenGL and Glide 2 probes pass; 3DCIF not run. One tester's Sempron machine through remote help, last on 0.51.0. From 1.13.0 an HP t5730 runs 3DMark 2001 SE (543), Age of Empires and Hard Truck 2 on the chip, by its owner's account and files, and the driver uses as much of the carve-out as the BIOS opens to the CPU, up to 64 MiB ([record](docs/issues/2026-12-28-github-94-t5730-x1200-no-engine.md)); modes from the VBE |
| ATI Radeon X1300 (RV515, `1002:7146`), from 0.60.0 | `ati` | Supported (last run 2026-12-27, by the owner) | R500, by register writes: the X1200's state through an R500 fixup, R500 fragment programs | Direct3D at 16 and 32 bpp with 16-bit Z, one texture stage, specular, fog, colour keys (alpha formats too) and mipmaps; DirectDraw on the 2D engine and page flips. V9XD32 passes at both depths; 3DMark 2000 completes. The owner reports Forsaken, GTA2, Half-Life, Quake 3, Incoming and 3dfx's Glide 3 demo running. One tester's card through remote help; modes from the VBE. From 1.6.0, a monitor's own size the BIOS lacks is written into the BIOS's timing table (1920x1080, confirmed by the owner) ([record](docs/decisions/2026-12-11-route-m-x1300-check3-owner-confirms.md)). 3DCIF not run ([record](docs/decisions/2026-11-21-rv515-d3d-hal.md)) |
| ATI Mobility Radeon X1300 (RV515, `1002:7149`), from 1.5.0 | `ati` | Recognised | R500, by register writes | The X1300 (`7146`) path unchanged. Surveyed from DOS on a ThinkPad T60: the same BAR layout, and a VBE listing the family's modes; not run. The panel is driven by the BIOS through VBE modes ([record](docs/decisions/2026-12-08-rv515-mobility-7149-survey.md)) |
| AMD Radeon HD 2600 XT (RV630, `1002:9588`), from 0.49.0 | `ati` | Supported; last run 2026-11-14, card gone | R600, through AMD's RV630 CP microcode | Direct3D at 16 and 32 bpp with 16-bit Z, fog and colour keys; OpenGL; DirectDraw on the DMA engine and page flips; GDI by the CPU into a copy of the desktop. 3DMark 2000, 3DMark 2001 SE and Quake 3. One tester's Gigabyte card through remote help; 128 MiB of its 256 MiB used; modes from the VBE. Glide and 3DCIF not run; the screen is not write-combined |
| ATI Radeon HD 2400 Pro (RV610, `1002:94C3`), from 0.52.0 | `ati` | Supported; last run on 0.54.0, card gone | R600, through AMD's RV610 CP microcode | As the HD 2600 XT: Direct3D, OpenGL, DirectDraw on the DMA engine and page flips. Every release probe passes and 3DMark 2000 completes. The same tester's Sapphire card through remote help; modes from the VBE; the screen is not write-combined |
| ATI Mobility Radeon HD 4200 (RS880M, `1002:9712`), from 1.5.0 | `ati` | Supported (last run 2026-12-10) | R600, through AMD's RS780 CP microcode | Direct3D, OpenGL and the Glide probes on the chip; DirectDraw on the engine. The panel's own 1366x768, where the video BIOS offers only 1024x768 stretched. 3DMark 2000 1267 at 1024x768x16; every 1.5.0 release check passes except a DirectDraw fill on a surface wider than about 2048 pixels, which fails as on the HD 2400 and HD 2600 ([issue](docs/issues/2026-12-09-r6-fill-fails-2080-wide-surface.md)). One tester's Toshiba laptop through remote help (GitHub issue 37) ([survey](docs/decisions/2026-12-09-rs880-hd4200-survey.md), [panel](docs/decisions/2026-12-09-rs880-panel-native.md), [release checks](docs/decisions/2026-12-10-1.5.0-release-checks-hd4200.md)) |
| ATI Radeon HD 4670 (RV730, `1002:9490`), from 1.9.0 | `ati` | Experimental (last run 2026-12-17) | R700, through AMD's RV730 CP microcode | Direct3D at 16 and 32 bpp with 16-bit Z; OpenGL; the Glide 2 probe; DirectDraw on the DMA engine and page flips. Every release probe passes. 3DMark 2001 SE completes (1241) with each draw finished before the next; queued draws stopped the card, cause unknown. Nobody has watched the picture. One tester's Dell card through remote help; modes from the VBE ([record](docs/decisions/2026-12-16-rv730-hd4670-direct3d.md), [issue](docs/issues/2026-12-16-rv730-3dmark2001se-machine-hang.md)) |
| ATI Mobility Radeon HD 4570 (M92, `1002:9553`), from 1.14.0 | `ati` | Experimental (last run 2026-12-29) | R700, through AMD's RV710 CP microcode | The HD 4670's path with the RV710's numbers: Direct3D at 16 and 32 bpp with 16-bit Z; OpenGL; the Glide 2 probe; DirectDraw on the DMA engine and page flips. 3DMark 2000 1671 at 1024x768x16, watched by the owner. No game run. Each draw is finished before the next, as on the HD 4670. One tester's HP laptop through remote help; modes from the VBE, which has none for the panel's 1920x1200 ([record](docs/decisions/2026-12-29-m92-mobility-hd4570.md)) |
| AMD Radeon HD 5770 (Juniper, `1002:68B8`), from 0.34.0 | `ati` | Supported (last run 2026-11-26) | Evergreen, through AMD's Juniper CP microcode | Direct3D at 16 and 32 bpp with 16-bit Z, one texture stage; OpenGL; DirectDraw on the DMA engine and page flips. 3DMark 2000 and Quake 3 up to 1600x1200. One tester's machine through remote help; modes from the VBE. The Glide 2 probe passes. On the 0.61.0 tree (2026-11-26) every release probe passes, 3DMark 2000 completes and DirectDraw has 128 MiB, where the card's VBE BIOS reports 16 ([record](docs/decisions/2026-11-26-1.0-trio3d2x-hd5770.md)) |
| AMD Radeon HD 5570 (Redwood, `1002:68D9`), from 0.40.0 | `ati` | Recognised | Evergreen, through AMD's Redwood CP microcode | Recognised, untested: the HD 5770's path with Redwood's numbers, from one reporter's survey. Nothing has run on one yet |
| AMD Radeon HD 5450 (Evergreen "Cedar", `1002:68F9`) | `ati` | Supported (last run 2026-12-30) | Evergreen, through AMD's CP microcode | Direct3D at 16 and 32 bpp with 16-bit Z, one texture stage, specular, fog and colour keys; OpenGL; the Glide 2 probe; DirectDraw on the DMA engine and page flips. 3DMark 2000 and Quake 3. One tester's card through remote help up to 0.33.0; on the 0.61.0 tree (2026-11-26, a Gigabyte card in an FX-6300) every release probe passes and 3DMark 2000 and Quake 3 run; on 1.13.0's tree (2026-12-27) the probes and 3DMark 2000 pass again (Quake 3 not rerun) and the cursor square is gone at 320x240 too ([record](docs/decisions/2026-12-27-hd5450-main-check.md)). From 1.13.0 DirectX 8 pixel shader 1.1, two texture stages, cube maps, DXT and 24-bit depth: 3DMark 2001 SE 3743, and the UT2004 demo plays ([record](docs/decisions/2026-12-28-terascale-ps11-step8-real-programs.md)). From 1.14.0 DirectX 9 with pixel shader 3.0, and a stencil buffer: the DirectX 9 probe passes; vertices are shaded by the card, with which 3DMark03 gives 1,694 and AquaMark 3 11,274 ([record](docs/decisions/2026-12-29-terascale-vertex-shaders.md)); the Far Cry demo's level draws right ([record](docs/decisions/2026-12-30-hd5450-far-cry-demo.md)) and opens at about 31 frames a second ([record](docs/decisions/2026-12-30-hd5450-far-cry-frame-time.md)); modes from the VBE |
| AMD Radeon HD 6250 (Wrestler, `1002:9804`), from 1.13.0 | `ati` | Experimental, on a field report (2026-12-28) | Evergreen, through AMD's Palm CP microcode | The HD 5450's path with its own microcode and memory registers, from one owner's account of a Lenovo G475 (GitHub issue 95). Modes from the VBE, up to 1024x768 there; the panel's 1366x768 is not set. On its owner's laptop, on a test build of 1.13.0, 3DMark 2000 completes (2141) with every scene right and DxDiag's tests pass; Grand Prix 4's menu text was solid blocks, which 1.14.0 should fix, and nothing 1.14.0 adds has run on it ([record](docs/decisions/2026-12-28-hd6250-palm-from-a-survey.md)) |
| AMD Radeon HD 7470 (Caicos, `1002:6778`), from 0.34.0 | `ati` | Supported (last run 2026-11-23) | Evergreen (BTC), through AMD's Caicos CP microcode | Direct3D at 16 and 32 bpp with 16-bit Z, one texture stage; OpenGL; DirectDraw on the DMA engine and page flips. Quake 3. One tester's machine through remote help; 2 GiB of video memory above 4 GiB in the GPU's address space; modes from the VBE, up to 1400x1050. The Glide 2 probe passes; 3DMark not run |
| AMD Radeon HD 7570 (Turks, `1002:675D`), from 1.1.0 | `ati` | Supported (last run 2026-12-29) | Evergreen (BTC), through AMD's Turks PFP and Caicos ME microcode | The HD 5570's path with Linux's Turks numbers, from one owner's DOS survey of a Dell OEM card (GitHub issue 36). A second owner's card runs the 1.5.0 release checks through remote help, all passing ([record](docs/decisions/2026-12-10-1.5.0-release-checks.md)). On 1.1.0 by the owner's report: Direct3D on the chip, Descent 3 in Direct3D drew correctly, 3DMark 2000 2316. Its BIOS boots it at 100 MHz engine and 150 MHz memory; from 1.4.0 the driver sets its PowerPlay performance level, 650/800 MHz at 1000 mV, measured on the owner's card (3DMark 2000 2316 to 10010). From 1.13.0 DirectX 8 pixel shader 1.1 as on the HD 5450: 3DMark 2001 SE 3691 ([record](docs/decisions/2026-12-28-terascale-ps11-hd7570.md)). From 1.14.0 DirectX 9 with pixel shader 3.0 as on the HD 5450: the DirectX 9 probe passes, no DirectX 9 game run ([record](docs/decisions/2026-12-29-terascale-vertex-shaders.md)) ([record](docs/decisions/2026-11-28-turks-hd7570-from-a-survey.md), [clocks](docs/decisions/2026-12-04-turks-clocks-from-the-vbios.md)) |
| AMD Radeon HD 7660D (Trinity, `1002:9901`), from 0.35.0 | `ati` | Supported (last run 2026-11-23) | Cayman (VLIW4), through AMD's Aruba CP microcode | Direct3D at 16 and 32 bpp with 16-bit Z, one texture stage; OpenGL; DirectDraw on the DMA engine and page flips. 3DMark 2000 and Quake 3 at 1280x1024x32. One tester's A10-5700 machine through remote help; modes from the VBE. The Glide 2 probe passes (0.41.0). Every release probe passes from 0.56.1, which also takes XRGB8888 textures and sets the engine clock to 304 MHz from the BIOS's 200; 3DMark 2001 SE 2628 |
| AMD Radeon Oland XT (GCN 1, `1002:6610`), from 0.54.0 | `ati` | Supported (last run 2026-12-26) | GCN 1 (SI), through AMD's CP microcode | Direct3D at 16 and 32 bpp with 16-bit Z, two texture stages, specular, fog and colour keys, and through the DirectX 8 interface pixel shader 1.1, cube maps, Q8W8V8U8 and V8U8, and DXT1-3; OpenGL and the Glide probes on the engine; DirectDraw fills, copies and page flips on the DMA engine. 3DMark 2000 and 2001 SE (with compressed textures; 2001 SE 4234 with vsync from 0.55.0, 4797 from 0.56.0, which sets the clocks its VBIOS allows: 400 MHz engine and 1000 MHz memory; from 1.3.0, 5299 with vsync off in an i5-4570, whose BIOS leaves video memory uncached ([record](docs/decisions/2026-12-04-r7-250-cp-window-uncached.md))), Quake 2 and Quake 3. From 1.4.0, with the DirectX 9.0c runtime, DirectX 9's interface with pixel shader 3.0 (vertex shaders in software), stencil, volume textures, point sprites and A8R8G8B8 targets: 3DMark03 completes (1101 on an R7 250 in an i5-4570, [record](docs/decisions/2026-12-07-r7-250-3dmark03.md)); the 6611 and the recognised Cape Verde, Pitcairn and Tahiti take the same path, not run. From 1.12.0 hardware vertex processing with vertex shader 2.0 for DirectX 9, 3DMark03 3170 ([record](docs/decisions/2026-12-24-oland-hardware-vertex-processing.md)). One Dell 2 GiB card; the driver maps 128 MiB of it (the VESA BIOS reports 16 MiB); modes from the VBE. 3DCIF not run |
| AMD Radeon Oland 6611 (HD 8570 / R7 240, `1002:6611`), from 0.60.0 | `ati` | Supported, on our probes (no game; last run 2026-11-23) | GCN 1 (SI), through AMD's CP microcode | The Oland XT path. One tester's Dell 2 GiB GDDR5 card, surveyed read-only: the same six compute units, two render backends, row size and BARs as the Oland XT. On this build its DirectDraw and Direct3D probes match the Oland XT's, the known specular-with-fog check included; no game run ([record](docs/decisions/2026-11-20-oland-6611-survey.md)). A card with fewer compute units under the same id is not covered |
| AMD FirePro W4100 (Cape Verde, `1002:682C`), from 1.1.0 | `ati` | Recognised | GCN 1 (SI), through AMD's CP microcode | The Oland XT path with Cape Verde's own microcode and Linux's setup for its two shader arrays, from one owner's DOS survey (GitHub issue 15). On 1.1.0 by the owner's report: the driver takes the engine and Direct3D tests run; GDI drawing is slower than the vbe package's ([record](docs/decisions/2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md)) |
| AMD FirePro W7000 (Pitcairn, `1002:6808`), from 1.1.0 | `ati` | Recognised | GCN 1 (SI), through AMD's CP microcode | The Oland XT path with Pitcairn's own microcode and Linux's setup for its two shader engines, from one owner's DOS survey (GitHub issue 15). On 1.1.0 by the owner's report: the driver takes the engine and Direct3D tests run; GDI drawing is slower than the vbe package's ([record](docs/decisions/2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md)) |
| AMD FirePro W9000 (Tahiti, `1002:6780`), from 1.1.0 | `ati` | Recognised | GCN 1 (SI), through AMD's CP microcode | The Oland XT path with Tahiti's own microcode and Linux's setup for its two shader engines, from one owner's DOS survey (GitHub issue 15). On 1.1.0 by the owner's report: the driver takes the engine and Direct3D tests run; GDI drawing is slower than the vbe package's ([record](docs/decisions/2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md)) |
| AMD Radeon R3E (Mullins, GCN 2, `1002:9854`), from 0.41.0 | `ati` | Supported (last run 2026-12-26) | GCN 2, through AMD's CP and SDMA microcode | Direct3D at 16 and 32 bpp, on the R7E's path with its shaders rewritten for GCN 2; from 1.12.0 DirectX 9 with pixel shader 3.0 and vertex shader 2.0 on the GPU ([record](docs/decisions/2026-12-26-mullins-hardware-vertices.md)): two texture stages, stencil, DXT, cube and volume textures and a 128 MiB heap, 3DMark 2001 SE and 3DMark03 (1742) complete ([record](docs/decisions/2026-12-26-mullins-directx9.md)); DirectDraw on the SDMA engine and page flips; GDI by the CPU, from 0.47.0 into a copy of the desktop, with the screen write-combined (scrolling 30 to 1,170 MB/s). OpenGL and the Glide 2 probe on the engine. 3DMark 2000 (0.42.0); no game yet. One tester's machine (AMD GX-412HC) through remote help; modes from the VBE. |
| AMD Radeon R7E (Carrizo, GCN 3, `1002:9874`) | `ati` | Supported (last run 2027-01-02) | GCN 3, through AMD's CP and SDMA microcode | Direct3D at 16 and 32 bpp with 16-bit Z, one texture stage, specular, fog and colour keys; from 1.10.0 DirectX 9 with pixel shader 3.0: two texture stages, D24S8 stencil, frame-buffer alpha, DXT, cube and volume textures, indexed draws on the engine and a 128 MiB heap, 3DMark03 287 and 3DMark 2001 SE 2083 at 1024x768 on an HP t630 ([3DMark03](docs/decisions/2026-12-20-carrizo-3dmark03.md)); from 1.11.0 hardware vertex processing with vertex shader 2.0 for DirectX 9, 3DMark03 2691 ([record](docs/decisions/2026-12-22-gcn-resident-vb-drawn-in-place.md)); from 1.12.0 AquaMark 3 drawn right, 12445 ([record](docs/decisions/2026-12-26-gcn-vertex-constant-rows.md)); OpenGL; DirectDraw on the SDMA engine and page flips; from 0.47.0 the screen write-combined and GDI drawn into a copy of the desktop (scrolling 8 to 630 MB/s). 3DMark 2000 and Quake 3 (windowed too, 18.7 fps). The Glide 2 probe passes (0.47.0). One tester's HP machine (AMD GX-420GI) through remote help; modes from the VBE, 16 and 32 bpp, and from 1.15.0 256 colours at six sizes and small 16-bit sizes, with the chip's own mouse pointer. From 1.8.0 the engine clock is held at its level 4, 480 MHz (DB3D's per-pixel rows 9 % faster at the median, run on that machine) ([record](docs/decisions/2026-12-13-carrizo-sclk-driver-final.md)) |
| AMD Ryzen 5000 Radeon graphics (Cezanne, GFX 9.3, `1002:1638`), from 1.4.0 | `ati` | Supported, by one owner (last run 2027-01-01) | GFX9, through AMD's CP and SDMA microcode loaded by the security processor | Modes from the VBE BIOS, as with `vbe`; from 1.10.0 every row a multiple of 256 bytes, so 800x600 and 1600x1200 at 16 bpp no longer shear ([record](docs/decisions/2026-12-18-cezanne-scanout-pitch-256.md)). DirectDraw fills and copies on the SDMA engine, page flips through the display hardware, and from 1.10.0 an overlay on the display's second pipe (Media Player 6.4). DisplayPort audio is turned on after every mode set. From 1.10.0 Direct3D up to DirectX 9 with pixel shader 3.0: textures in AMD's tiled layouts, mipmaps, two stages, 16- and 24-bit depth, stencil, cube and volume textures, DXT and anisotropic filtering, a 236 MiB heap; V9XD32 passes at 32 and 16 bpp and V9XD9 all 158 rows. GTA San Andreas plays; from 1.11.0 with its sky, characters and shadows right, hardware vertex processing for DirectX 9, and textured Glide draws ([Glide](docs/decisions/2026-12-23-cezanne-glide-textures-and-flat-shading.md)); from 1.12.0 the Unreal Tournament demo in 3dfx mode ([record](docs/decisions/2026-12-23-unreal-tournament-glide.md)); from 1.15.0 256 colours at six sizes, small 16-bit sizes and the chip's own mouse pointer, and Anno 1602, Need for Speed Porsche and Formula 1 (3DCIF) play by its owner's account ([256 colours](docs/issues/2026-12-31-no-256-colours-on-newer-radeons.md), [pointer](docs/issues/2026-12-31-software-pointer-lost-or-copied-by-directdraw.md)). One owner's Ryzen 9 5900HX through remote help ([Direct3D](docs/decisions/2026-12-19-cezanne-direct3d-first-light.md), [DirectX 9](docs/decisions/2026-12-19-cezanne-dx9-device-first-run.md), [engines](docs/decisions/2026-12-06-cezanne-psp-ring.md)) |

#### S3

| Card | Package | 1.0 tier | 3D engine | Tested on hardware |
|---|---|---|---|---|
| S3 Trio32/64 | `s3` | Supported; physical Trio64 last run 2026-11-04, 86Box guests 2026-11-24 | none | GDI and DirectDraw on the 8514/A engine, on PCI and on a VLB 486 under Windows 95 |
| S3 ViRGE/DX, Trio3D/2X, Trio3D | `s3` | Supported (Trio3D/2X last run 2026-11-26, ViRGE/DX 2026-11-27) | S3D | Trio3D/2X and Trio3D: Direct3D (a narrow path); on the 0.61.0 tree (2026-11-26) the Trio3D/2X fails only V9XD32 T21 and the Glide half blend and fog table among the release probes, and 3DMark 2000 completes at 640x480 ([record](docs/decisions/2026-11-26-1.0-trio3d2x-hd5770.md)). ViRGE/DX: GDI on the engine; Direct3D and OpenGL tested on an emulator and, from 0.36.0, on one physical card; on the 0.61.0 tree (2026-11-27) its release probes fail only as the emulator's do, 3DMark 2000 and Final Reality complete, and 1024x768x32 displays correctly ([record](docs/decisions/2026-11-27-1.0-virgedx-a8u4i5.md)) |

#### Matrox

| Card | Package | 1.0 tier | 3D engine | Tested on hardware |
|---|---|---|---|---|
| Matrox Millennium (MGA-2064W) | `matrox` | Supported (run 2026-11-27) | none | GDI (fills, copies, text), DirectDraw and page flips on the engine. On the 0.61.0 tree (2026-11-27) the 2D-side release probes pass on one card ([record](docs/decisions/2026-11-27-1.0-mill2064-a8u4i5.md)) |
| Matrox Mystique (MGA-1064SG, `102B:051A`) | `matrox` | Supported (run 2026-11-27) | MGA, 16-bit depth only | Direct3D, OpenGL and Glide as on the Millennium II; GDI, DirectDraw and page flips on the engine. One revision 02 card, 4 MiB. The Mystique 220 shares the id and has not run it. On the 0.61.0 tree (2026-11-27) every release probe passes but V9XD32's 32-bit textures and the known Glide blend, and 3DMark 2000 runs at 640x480 ([record](docs/decisions/2026-11-27-1.0-mystique-a8u4i5.md)) |
| Matrox Millennium II (MGA-2164W) | `matrox` | Supported; last run 2026-10-22 | MGA | Direct3D, OpenGL and Glide (the engine where exact, the CPU otherwise); GDI and DirectDraw on the engine |
| Matrox Mystique AGP (MGA-1064SG, `102B:051E`) and Millennium II AGP (MGA-2164W, `102B:051F`), from 0.60.0 | `matrox` | Recognised | MGA | The PCI cards' paths unchanged. Claimed from the Linux tables without a survey; not run on either ([record](docs/decisions/2026-11-20-bus-siblings-claimed-unrun.md)) |

#### NVIDIA, SiS and 3dfx

| Card | Package | 1.0 tier | 3D engine | Tested on hardware |
|---|---|---|---|---|
| NVIDIA RIVA 128ZX (NV3, `12D2:0018`), from 0.35.0 | `nvidia` | Experimental (last run 2026-12-29) | NV3, 16 bpp (5:5:5) only | Direct3D with 16-bit Z, one texture stage, mipmaps, colour keys, specular and fog; DirectDraw and GDI on the 2D engine at 8 and 32 bpp, page flips. Half-Life, Unreal Tournament, Thief. **Not finished:** 3DMark 2000 runs to the end, but almost all of its draws are refused and not drawn (unplaced textures, refused render targets; from 0.39.0 a texture with no room is refused at creation instead, which completed 3DMark 99 with every draw drawn, and 3DMark 2000 has not been rerun). One tester's STB card on Windows 98 first edition through remote help; modes from the VBE. OpenGL, Glide and 3DCIF draw on the 3D engine from 0.39.0: the OpenGL probe passes, the Glide 2 probe has one failure; no OpenGL or Glide game, and no 3DCIF program, run |
| NVIDIA GeForce FX 5200 (NV34, `10DE:0322`), from 1.4.0 | `nvidia` | Experimental (last run 2026-12-07) | NV34 (Rankine) | GDI and DirectDraw fills and copies at 8, 16 and 32 bpp, every GDI raster operation, pattern brushes and text on the 2D engine; page flips paced at 60 Hz; all 128 MiB of video memory mapped. Direct3D on the 3D engine with mipmaps, colour keys, DXT1/3/5, two texture stages, 16 and 24-bit Z and 8-bit stencil, through the DirectX 8 interface without pixel shaders: V9XD32 passes. Half-Life at 9.5 fps, half of each frame spent feeding PCI. OpenGL and Glide are drawn by the CPU. Video memory is not write-combined: on this board's SiS 630 that froze the machine. One owner's PCI card through remote help ([GitHub issue 45](https://github.com/michaeldale/velocity9x/issues/45), [2D](docs/decisions/2026-12-06-nv34-config-b-and-full-bar1.md), [Direct3D](docs/decisions/2026-12-07-nv34-direct3d-hal.md)) |
| NVIDIA GeForce 210 (GT218, `10DE:0A65`; `10DE:0A60` recognised from 1.4.0), from 0.52.0 | `nvidia` | Supported (last run 2026-11-26) | Tesla (NV50 class) | Direct3D at 16 and 32 bpp with 16-bit Z, drawn into tiled copies of the render targets and copied back; DirectDraw and GDI fills and copies on the 2D engine (GDI's pixels compared at 16 bpp only), GDI copies on the engine from logon from 0.53.0; page flips from 0.53.1 (before, frames were presented by DirectDraw's fallback). 3DMark 2000. From 0.53.0, pixel shader 1.1 through the DirectX 8 interface and two texture stages in one pass (3DMark 2001 SE completes with parts of its frames not drawn), and OpenGL games (Quake 3). One tester's card through remote help; modes from the VBE. The Glide 2 probe's texture checks fail; 3DCIF not run |
| NVIDIA GeForce 9500 GT (G96, `10DE:0640`), from 1.1.0 | `nvidia` | Experimental (last run 2026-12-30) | Tesla (NV50 class) | The GeForce 210's channel and 2D engine on a G9x chip: DirectDraw and GDI fills and copies, measured on the owner's card through remote help ([GitHub issue 30](https://github.com/michaeldale/velocity9x/issues/30)). Page flips through the same VGA start-address path as the GeForce 210, read from this card's video BIOS; paced at the retrace, the picture not yet seen. Direct3D on its own 3D class with the Z buffer kept at 24 bits (the chip has no 16-bit Z): V9XD32 passes at 16 and 32 bpp, pixel shader 1.1 included, but for its 16-bit precision check; DXT colours follow NVIDIA's own decode, up to 4 levels from the GeForce 210's. From 1.2.0 D24X8 and D24S8 with the stencil test in Direct3D and OpenGL (Tux Racer 1.1 starts), and Age of Mythology's sea drawn ([stencil](docs/decisions/2026-12-01-g96-stencil-tux-racer.md), [AoM](docs/issues/2026-11-29-g96-age-of-mythology-4-fps.md)). 3DMark 2001 SE runs every test to its score (frames not inspected). OpenGL on the GeForce 210's path: V9XGLP passes, and the Quake 3 demo draws correctly on the card; no Direct3D game run; modes from the VBE. The driver raises core and shader from the BIOS's 400/800 MHz to the card's 550/1400 at start-up; from 1.4.0 only when the card's own BIOS performance table asks for 550/1400, and from 1.14.0 to the board's own speed where its BIOS gives one and the voltage allows it: a second owner's card runs at 550/1350, no game run at that speed yet ([record](docs/issues/2026-12-05-g96-reclock-another-boards-level3.md)). From 1.14.0 window copies at 32 bpp are the card's, and programs can set the brightness. It write-combines the card's memory through the page attribute table: the Quake 3 demo then ran at 62.9 fps windowed, 44.1 before ([clocks](docs/decisions/2026-11-28-g96-clocks-measured.md), [write-combining](docs/decisions/2026-11-28-g96-pushbuffer-write-combined.md)) ([record](docs/decisions/2026-11-28-g96-2d-engine-first-run.md), [flips](docs/decisions/2026-11-28-g96-flips-from-the-vbios.md), [Direct3D](docs/decisions/2026-11-28-g96-direct3d.md), [DXT](docs/decisions/2026-11-28-g96-dxt-decode.md), [3DMark 2001 SE](docs/decisions/2026-11-28-g96-3dmark2001se.md), [OpenGL](docs/decisions/2026-11-28-g96-opengl.md)) |
| NVIDIA GeForce 9800 GT (G92, `10DE:0605`, `0601`, `0614`, `0414`), from 1.12.0, and GeForce GTS 250 (`10DE:0615`), from 1.14.0 | `nvidia` | Recognised | Tesla (NV50 class) | The GeForce 9500 GT's path. A GTS 250 owner's survey fits it; neither card has run ([record](docs/decisions/2026-12-30-gts250-g92-from-a-survey.md)) |
| NVIDIA GeForce GT 630 (GF108, `10DE:0F00` only), from 1.13.0 | `nvidia` | Early, our tests only | graphics engine (Fermi), with the nouveau project's own microcode, from 1.15.0 | Page flips paced by the monitor, 58 MiB of video memory for DirectDraw, and from 1.15.0 its fills and copies and Direct3D 7 to 9, OpenGL and Glide on the card, with pixel and vertex shaders 2.0 and hardware transform and lighting; no DirectX 9 game tried; the CPU draws the desktop. The 3D core runs at its rated clock, and a 1440x900 monitor gets that size. On one owner's card: 3DMark 2001 SE 5651, the Rollcage demo right in Direct3D and Glide, the Quake 3 demo right at 44 fps in 800x600, before the higher clock ([clock and 1440x900](docs/decisions/2026-12-31-gf108-clocks-filters-and-1440x900.md), [OpenGL, Glide and vertices](docs/decisions/2026-12-31-gf108-opengl-glide-and-vertices.md), [Direct3D](docs/decisions/2026-12-31-gf108-direct3d.md), [fills and copies](docs/decisions/2026-12-31-gf108-driver-2d.md), [flips](docs/decisions/2026-12-28-gf108-flips-and-cpu-direct3d.md), [plan](docs/plans/nvidia-gf108-gt630.md)) |
| NVIDIA GeForce RTX 3080 (GA102, `10DE:2216` only), from 1.13.0 | `nvidia` | Early, our tests only | copy engine, no firmware; 3D engine with [NVIDIA's firmware files](#geforce-rtx-3080-nvidias-firmware-files) | DirectDraw fills and copies at 8 and 32 bpp; 16 bpp modes converted to a 32 bpp screen and drawn by the CPU; from 1.14.0 DirectX 8 and 9 with pixel shaders up to 3.0, vertex shaders to 2.0 and hardware transform and lighting on the 3D engine, stencil, cube, volume, float and sRGB textures: 3DMark 2001 SE 13108, and Half-Life 2 and Portal run by its owner's account ([vertices](docs/decisions/2026-12-30-ga102-directx-7-and-8-vertices-on-the-chip.md), [pixel shaders](docs/decisions/2026-12-30-ga102-pixel-shaders-3.md)); page flips in hardware in the desktop's own mode, by copying in the others. Direct3D 7 on the 3D engine where the owner has fetched NVIDIA's firmware files, which we do not ship: V9XD32 passes at 16 and 32 bpp and 3DMark 99 completes; by its owner's account FIFA 2000 plays and Half-Life no longer shows whitish glitches at the place that had them, and Mortal Kombat 4 and Tarzan draw in Direct3D (Tarzan only without a dgVoodoo `GLIDE2X.DLL` in its folder), and Hitman: Codename 47 plays ([record](docs/decisions/2026-12-28-ga102-hitman-memory.md)); from 1.15.0 OpenGL and Glide on the 3D engine too, with the same files: the Quake 3 demo 98.9 fps in 800x600x32, Half-Life in OpenGL and Mortal Kombat 4 in Glide right in our tests, and without the files Glide reports no board ([OpenGL and Glide](docs/decisions/2026-12-31-ga102-opengl-and-glide.md), [Direct3D](docs/decisions/2026-12-28-ga102-direct3d-7.md)). Every byte right in our blit tests on one owner's card, where a copy inside video memory is up to 4,900 times faster than under `vbe`. Road Rash plays smoothly by its owner's account ([hardware flips](docs/decisions/2026-12-27-ga102-hardware-flips.md), [copied ones](docs/decisions/2026-12-27-copied-modes-for-cards-without-flips.md), [record](docs/decisions/2026-12-27-ga102-driver-copy-engine.md), [plan](docs/plans/nvidia-ga102-rtx3080.md)) |
| SiS 6326 | `sis` | Supported (run 2026-11-27) | SiS 3D | Direct3D, OpenGL; DirectDraw on the engine; on the 0.61.0 tree (2026-11-27) every release probe passes but one V9XD32 texture check, and 3DMark 2000 runs at 640x480 ([record](docs/decisions/2026-11-27-1.0-sis6326-a8u4i5.md)) |
| 3dfx Voodoo4 4500 (VSA-100) | `3dfx` | Supported (run 2026-11-27) | VSA-100 | Direct3D, OpenGL, and 3dfx's own Glide; GDI on the engine; on the 0.61.0 tree (2026-11-27) every release probe passes but V9XD32's 32-bit texture test, and 3DMark 2000 runs ([record](docs/decisions/2026-11-27-1.0-voodoo4-a8u4i5.md)) |

#### Virtual machines

| Card | Package | 1.0 tier | 3D engine | Tested on hardware |
|---|---|---|---|---|
| VMware SVGA II (`15AD:0405`), from 1.8.0 | `vm` | Supported, on VMware Workstation only (last run 2026-12-28) | SVGA3D, drawn by the host's graphics card (1.9.0) | Modes set through SVGA II's registers: 640x480 to 1920x1200 at 8, 16 and 32 bpp, 1366x768 included. The command FIFO is up with traces on. The host draws the pointer in colour (cursor bypass 3). DirectDraw presents by DirectDraw's own copy; a full-screen DOS box goes and comes back. From 1.9.0, with "Accelerate 3D graphics" on: Direct3D to DirectX 9 with pixel shader 3.0, 16- and 24-bit depth, stencil, cube and volume textures and DXT, page flips, and OpenGL and Glide on the same engine; 3DMark 99, 2001 SE and 03 complete with no draw refused, and the Aliens vs. Predator 2 demo plays ([DirectX 9](docs/decisions/2026-12-16-vm-directx9-shaders.md), [3DMark03](docs/decisions/2026-12-16-vm-3dmark03.md), [demo](docs/decisions/2026-12-16-vm-avp2-demo.md)). Without it, 3D is the runtime's software HAL. On VMware Workstation 26 ([modes](docs/decisions/2026-12-14-vm-phase1-register-modes.md), [FIFO](docs/decisions/2026-12-15-vm-svga-fifo-and-traces.md), [pointer](docs/decisions/2026-12-15-vm-host-cursor-bypass3.md), [DOS](docs/decisions/2026-12-15-vm-dos-box-round-trip.md)) |
| QEMU standard VGA (`1234:1111`), from 1.8.0 | `vm` (`vbe` before 1.8.0) | Supported, on QEMU 11 only (last run 2026-12-28) | none: the runtime's software Direct3D | Modes through the Bochs DISPI registers, as on VMware; 1366-wide modes scan out 1368 wide (DISPI takes widths in eights). DirectDraw page flips through DISPI's offsets. Full-screen DOS box round trip. V9XD32 passes on the software HAL ([QEMU](docs/decisions/2026-12-15-qemu-std-moves-to-vm.md), [1366](docs/decisions/2026-12-15-vm-1366-padded-pitch.md), [flips](docs/decisions/2026-12-15-vm-dispi-flips.md)) |

VirtualBox's adapter (`80EE:BEEF`) is not claimed: it has not been
measured. A full-screen DOS box shows its text from 1.11.0
([issue](docs/issues/2026-12-15-vm-dos-box-text-without-glyphs.md)).

#### Any VESA card

| Card | Package | 1.0 tier | 3D engine | Tested on hardware |
|---|---|---|---|---|
| Anything with a VESA 2.0 BIOS | `vbe` | Supported (last run 2026-11-24) | none: software rasterizer | Tested on a GMA 950 and a Trio3D, installed through Have Disk. Writes the screen write-combined from 0.39.0 (Radeon R3E, Radeon HD 8570, Rage 128 Pro), through the page attribute table from 0.43.0 when the BIOS blocks that (HD 4600). From 0.46.0 GDI draws into a copy of the desktop in system memory, so screen reads (window moves, scrolling) no longer cross the bus (Radeon R3E, HD 4600). From 0.47.0 the software Direct3D renderer draws 32-bit textures (Radeon R3E). From 0.56.0 the 256-colour palette goes through the VESA BIOS, and the BIOS's line length is kept, on adapters whose BIOS says they are not VGA compatible (Matrox Millennium P650; running, screen not yet seen) |

The driver also installs on some close relatives of the cards above,
which nobody has run it on yet, except where noted. Each one uses the code of a tested card
built on the same chip design:

- the other S3 Trio models;
- the rest of the Rage II and Rage Pro lines;
- the Voodoo5, using one of its two chips;
- the Intel HD Graphics 4400 (`8086:041E`), using the HD 4600's code;
- from 1.11.0, the Intel HD Graphics in low-power Haswell Celerons
  (`8086:0A0E`, such as the 2961Y), using the HD 4600's code;
- from 1.9.0, the desktop Intel GMA 900 (915G and 915GV, `8086:2582`),
  using the laptop GMA 900's code (one owner has run it: both 3DMarks and
  Quake 2 are right; from 1.10.0 Unreal Tournament and Might and Magic 8
  at 640x480 too);
- from 1.9.0, the Intel GMA 950 in 945GM laptops (`8086:27A2`, run by one
  owner on a Fujitsu P1620: the desktop at 1280x768, Quake III and 3DMark
  2001 SE are right) and 945G desktops (`8086:2772`, run by one owner:
  3DMark 2001 SE completes, and from 1.12.0 its picture is steady at
  640x480), using the 945GSE's code;
- from 1.9.0, the Radeon HD 6450, 7450 and R5 230 (`1002:6779`), using the
  HD 7470's code, and the HD 7350, 8350 and R5 220 (`1002:68FA`), using
  the HD 5450's;
- from 1.12.0, the Radeon R3 in the AMD A4-6210 (`1002:9850`), using the
  R3E's code (one owner has run it: Quake III and 3DMark 2001 SE are right
  at up to 1024x768, and 3DMark03 completes);
- from 1.9.0, the GeForce 205, 310, 315, 405, 505 and 8400 GS Rev. 3,
  using the GeForce 210's code.

These should start up, but are not supported. Their PCI ids are in each
family's manifest under [packaging/families/](packaging/families/), and
the reason for each is in
[docs/specifications/family-manifest.md](docs/specifications/family-manifest.md).

Modes come from each card's video BIOS, merged with the driver's own where
it sets modes itself: up to 1024x768 at 8 and 16 bpp on most cards, True
Color and 1280x1024 on the S3 cards, 1024x576 on the GMA 950's panel, 1024x600 on the GMA 3150's, and from 0.48.0 1280x800 on the GMA X3100 laptop's.
Each package's `INSTALL.TXT` lists them. GDI is drawn by the CPU except
where the table says otherwise. On the `vbe` package (0.46.0) and the
`ati` package's Radeon HD 5000-7000, R3E and R7E (0.47.0), HD 2600 XT (0.49.0) and Radeon 9250 (0.53.0) it draws into a
copy of the desktop in system memory, so reading the screen does not
cross the bus; `C:\V9XDIAG\NOSHADOW.TXT` turns that off. From 1.1.0 the
GMA 950 class copies GDI's screen-to-screen blits on the blitter and shows
the monochrome pointer with a hardware cursor (GitHub PR 32), and from
1.8.0 the HD 4600, and from 1.9.0 the HD 2500 and HD 4000, copy, invert and
draw icons on their blitter (GitHub PRs 54 and 71). Under VMware (1.8.0) the host draws the pointer; no other card has
a hardware cursor.

### GeForce RTX 3080: NVIDIA's firmware files

The RTX 3080's 3D engine only starts with firmware signed by NVIDIA. **We don't
ship these files:** as we read [their licence](https://gitlab.com/kernel-firmware/linux-firmware/-/blob/main/LICENSES/LICENCE.nvidia),
the owner of a card may use them, but we may not pass them on for Windows 98.
You fetch them once yourself.

- **Without them** the desktop, 2D and page flips work on the card. Direct3D is
  Windows' own software Direct3D, which is slow.
- **With them** the card draws Direct3D 7, 8 and 9.
- They are for the RTX 3080 with the PCI id `10DE:2216` only. No other card
  Velocity9x supports needs files you fetch yourself.

**To install them:**
1. On a PC with a current browser, open
   [linux-firmware's `nvidia/ga102` folder](https://gitlab.com/kernel-firmware/linux-firmware/-/tree/main/nvidia/ga102).
   Download these twelve files from its four subfolders. For each one, open it and
   press **Download**; "Save link as" can save a web page instead.

   | Subfolder | File | Size in bytes |
   |---|---|---|
   | `acr` | `ucode_ahesasc.bin` | 57,088 |
   | `acr` | `ucode_asb.bin` | 28,672 |
   | `gr` | `fecs_bl.bin` | 288 |
   | `gr` | `fecs_sig.bin` | 2,248 |
   | `gr` | `gpccs_bl.bin` | 288 |
   | `gr` | `gpccs_sig.bin` | 2,248 |
   | `gr` | `NET_img.bin` | 146,088 |
   | `nvdec` | `scrubber.bin` | 8,704 |
   | `sec2` | `desc.bin` | 660 |
   | `sec2` | `hs_bl_sig.bin` | 1,280 |
   | `sec2` | `image.bin` | 99,584 |
   | `sec2` | `sig.bin` | 2,248 |

2. On the Windows 98 PC make the folder `C:\WINDOWS\V9XGA102` and copy all twelve
   into it, without the subfolders. Keep the names exactly as they are.
3. Restart Windows. Velocity9x needs no setting: leave Direct3D on the Velocity9x
   Advanced tab as it is.

**To check that it works:** run DxDiag's Direct3D test or a game, then open
`C:\V9XDIAG\V9XGA3D.TXT` in Notepad.
- `Result=running` and `CheckResult=draws`: the card is drawing.
- No such file, or no new lines: a file is missing or has the wrong size, so the
  driver didn't try. Compare the sizes with the table. It isn't written either
  while the [debug files are turned off](#turning-off-the-debug-files).
- `MissingFile=` or `WrongFile=` names the file to download again.
- `Result=failed`: `Reason=` says why. Restart Windows before trying again, and
  please [report it](#reporting-problems).

The driver checks every file's size and SHA-256 before it touches the card. The
files in linux-firmware matched on 2026-12-30; if NVIDIA replaces one, the driver
refuses the new one until we have tested it
([record](docs/decisions/2026-12-28-ga102-3d-start-in-driver.md)).

### What each card runs

The interfaces each card has been tested running on physical hardware,
from the records the [changelog](CHANGELOG.md) links.

- **Yes:** tested.
- **Emulator:** tested only on an emulator.
- **Not run:** installed and expected to work, but nobody has tested
  it.
- **No:** not available on that card.

| Card | 2D on the engine | Direct3D | Direct3D 8 | OpenGL | Two texture units | Glide 2 and 3 | 3DCIF |
|---|---|---|---|---|---|---|---|
| Intel GMA 900 | Not run | Yes | Yes | Yes | Not run | Glide 2 probe only | Not run |
| Intel GMA 950 | DirectDraw | Yes | Yes; Direct3D 9 with pixel shader 2.0 (1.4.0; 3DMark03 completes from 1.14.0) | Yes | Yes | Yes | Yes |
| Intel GMA 3150 | DirectDraw | Yes | Not run | Yes | Probe | Glide 2 probe only | Not run |
| Intel GMA X3100 | DirectDraw | Yes | Not run | Yes | Yes | Glide 2 probe only | Not run |
| Intel GMA X4500, GMA 4500 (reported, 0.28.0) | Not recorded | Yes | Not run | Yes | Not recorded | Yes | Not run |
| Intel GMA 4500MHD | Not recorded | Yes | Not run | Probe | Probe, MODULATE and BLEND only | Glide 2 probe only | Not run |
| Intel HD Graphics (Ironlake) | DirectDraw, flips | Yes | Not run | Probe | Not run | Glide 2 probe only | Not run |
| Intel HD Graphics 3000 (0.58.0) | DirectDraw, flips | Yes | Yes, with pixel shader 1.1 | Yes | Yes | Glide 2 probe only | Not run |
| Intel HD Graphics 3000 mobile (1.14.0) | Not recorded | Yes (reported) | Yes (3DMark 2001 SE, reported) | Not run | Not run | Not run | Not run |
| Intel HD Graphics 4000 | DirectDraw, flips; GDI (1.9.0) | Yes | Yes; Direct3D 9 with pixel and vertex shader 3.0 (1.14.0, 3DMark03, reported) | Yes | Yes | Probe only, no game | Not run |
| Intel HD Graphics 4000 mobile (0.36.0) | DirectDraw, flips | Yes | Not run | Probe | Not run | Glide 2 probe only | Not run |
| Intel HD Graphics 2500 (0.59.0) | DirectDraw, flips; GDI (1.9.0) | Yes | Yes, with pixel shader 1.1 (1.4.0) | Yes (Minecraft, reported) | Yes | Glide 2 probe only | Not run |
| Intel HD Graphics 4600 | DirectDraw; GDI (1.8.0) | Yes | Yes, with pixel shader 3.0 (1.6.0) and vertex shader 3.0 (1.13.0) | Yes | Yes | Probe only, no game | No (0.19.0) |
| Intel HD Graphics 4600 mobile (1.7.0) | DirectDraw, flips (1.8.0) | Yes (reported, 3DMark) | Not run | Yes (Quake 2, reported) | Not run | Probe | Not run |
| ATI Mach64 VT2 | No | No | No | No | No | No | No |
| ATI Rage IIC | No | Yes | Not run | Yes | No | Yes | Yes |
| ATI Rage XL, Rage Pro | No | Yes | Yes | Yes | Yes | Yes | Yes |
| ATI Rage Mobility-M | No | Yes | Not run | Yes | Not run | Not run | Not run |
| ATI Rage 128 Pro | DirectDraw, flips | Yes | Not run | Yes | No | Yes | Not run |
| ATI Radeon 9250 (0.53.0) | DirectDraw, flips | Yes | Not run | Yes | No | Glide 2 probe only | Not run |
| ATI Radeon X600 (1.5.0) | DirectDraw, flips | Yes | Not run | Yes (Quake 3) | Yes | Glide 2 probe only | Not run |
| ATI Radeon X1200 (0.37.0) | DirectDraw, flips | Yes | Yes, no pixel shaders (3DMark 2001 SE, 1.13.0) | Probe (0.38.0) | Yes, Direct3D (1.15.0) | Glide 2 probe only (0.38.0) | Not run |
| ATI Radeon X1300 (0.60.0) | DirectDraw, flips | Yes | No | Reported (Quake 3) | No | Glide 3 (3dfx demo, reported) | Not run |
| AMD Radeon HD 2600 XT (0.49.0) | DirectDraw, flips | Yes | Not run | Yes | No | Not run | Not run |
| ATI Radeon HD 2400 Pro (0.52.0) | DirectDraw, flips | Yes | Not run | Probe | No | Glide 2 probe only | Not run |
| ATI Mobility Radeon HD 4200 (1.5.0) | DirectDraw | Yes | Not run | Probe | No | Glide 2 probe only | Not run |
| ATI Radeon HD 4670 (1.9.0) | DirectDraw, flips | Yes (3DMark 2001 SE, picture not seen) | Not run | Probe | No | Glide 2 probe only | Not run |
| ATI Mobility Radeon HD 4570 (1.14.0) | DirectDraw, flips | Yes (3DMark 2000) | Not run | Probe | No | Glide 2 probe only | Not run |
| AMD Radeon HD 5770 (0.34.0) | DirectDraw, flips | Yes | Not run | Yes | No | Glide 2 probe only | Not run |
| AMD Radeon HD 5570 (0.40.0, recognised, untested) | Not run | Not run | Not run | Not run | No | Not run | Not run |
| AMD Radeon HD 5450 | DirectDraw, flips | Yes | Yes; Direct3D 9 with pixel shader 3.0, GPU vertices (1.14.0, 3DMark03 and the Far Cry demo) | Yes | No | Glide 2 probe only | Not run |
| AMD Radeon HD 6250 (1.13.0) | Not recorded | Yes (3DMark 2000, reported) | Not run | Not run | No | Not run | Not run |
| AMD Radeon HD 7470 (0.34.0) | DirectDraw, flips | Yes | Not run | Yes | No | Glide 2 probe only | Not run |
| AMD Radeon HD 7570 (1.1.0) | DirectDraw, flips | Yes | Yes; Direct3D 9 with pixel shader 3.0, GPU vertices (1.14.0, probe only) | Probe | No | Glide 2 probe only | Not run |
| AMD Radeon HD 7660D (0.35.0) | DirectDraw, flips | Yes | Not run | Yes | No | Glide 2 probe only | Not run |
| AMD Radeon Oland XT (0.54.0) | DirectDraw, flips | Yes | Yes, with pixel shader 1.1; Direct3D 9 with pixel shader 3.0 (1.4.0, 3DMark03), GPU vertices (1.12.0) | Yes | Yes | Probes only, no game | Not run |
| AMD Ryzen 5000 Radeon (Cezanne, 1.4.0) | DirectDraw, flips, overlay | Yes (1.10.0) | Yes; Direct3D 9 with pixel shader 3.0 (1.10.0, V9XD9 and GTA San Andreas) | Probe (1.10.0) | Yes (1.10.0) | Glide 2: Unreal Tournament demo (1.12.0) | Formula 1, Assault Rigs (1.15.0) |
| AMD Radeon R3E (Mullins, 0.41.0) | DirectDraw, flips | Yes | Yes; Direct3D 9 with pixel shader 3.0 (1.12.0, 3DMark03) | Probe | Yes (1.12.0) | Glide 2 probe only | Not run |
| AMD Radeon R7E (Carrizo) | DirectDraw, flips | Yes | Yes; Direct3D 9 with pixel shader 3.0 (1.10.0, 3DMark03; 1.12.0, AquaMark 3) | Yes | Yes (1.10.0) | Glide 2 probe only | Assault Rigs (1.15.0) |
| S3 Trio32/64 | GDI, DirectDraw | No | No | No | No | No | No |
| S3 ViRGE/DX | GDI | Yes (0.36.0) | Not run | Probe | No | Probe fails | Not run |
| S3 Trio3D/2X, Trio3D | No | Yes, narrow | Not run | Not run | No | Not run | Not run |
| Matrox Millennium | GDI, DirectDraw, flips | No | No | No | No | No | No |
| Matrox Mystique | GDI, DirectDraw, flips | Yes | Not run | Yes | No | Probes | Not run |
| Matrox Millennium II | GDI, DirectDraw | Yes | Not run | Yes | No | Probes | Not run |
| NVIDIA RIVA 128ZX (0.35.0) | DirectDraw, GDI, flips (8 and 32 bpp) | Yes | Not run | Probe only | No | Glide 2 probe only | Not run |
| NVIDIA GeForce FX 5200 (1.4.0) | DirectDraw, GDI, flips | Yes | Yes, no pixel shaders | CPU only | Yes | CPU only | Not run |
| NVIDIA GeForce 210 (0.52.0) | DirectDraw, GDI, flips (0.53.1) | Yes | Yes, with pixel shader 1.1 (0.53.0) | Yes (0.53.0) | No | Glide 2 probe fails textured draws | Not run |
| NVIDIA GeForce 9500 GT (1.1.0) | DirectDraw, GDI, flips | Probe only | Yes, with pixel shader 1.1 (3DMark 2001 SE) | Yes (Quake 3) | No | Not run | Not run |
| NVIDIA GeForce GT 630 (1.15.0) | DirectDraw, flips | Yes | Yes, with GPU vertices (3DMark 2001 SE); Direct3D 9 with pixel shader 2.0 (probe only) | Yes (Quake 3) | No | Yes (Rollcage) | Not run |
| NVIDIA GeForce RTX 3080 (1.13.0, with NVIDIA's firmware files) | DirectDraw, flips | Yes | Yes; Direct3D 9 with pixel shader 3.0, GPU vertices (1.14.0, Half-Life 2) | Yes (1.15.0, Quake 3, Half-Life) | Not recorded | Yes (1.15.0, Mortal Kombat 4) | Not run |
| SiS 6326 | DirectDraw | Yes | Not run | Yes | No | Not run | Not run |
| 3dfx Voodoo4 4500 | GDI | Yes | Not run | Yes | Not run | 3dfx's own | Not run |
| VMware SVGA II (`vm`, 1.8.0) | Flips; host pointer | Yes (1.9.0) | Yes, with pixel shader 1.1; Direct3D 9 with pixel shader 3.0 (1.9.0, 3DMark03) | Probe | Yes | Glide 2 probe only | Not run |
| QEMU standard VGA (`vm`, 1.8.0) | Flips | Software HAL, V9XD32 passes | Not run | Probe | No | Glide 2 probe only | Not run |
| VESA 2.0 BIOS (`vbe`) | No | CPU rasterizer (Half-Life, 1.14.0) | Not run | CPU (Quake 2, 1.14.0) | No | Not run | Not run |

Limits found in testing:
- **Colour depth:** Direct3D renders at 32 bpp, with a 24- or 32-bit
  depth buffer as well as the 16-bit one, on the GMA 950/900/3150, the HD
  Graphics 4600, the Millennium II, from 0.59.0 the Oland XT, from 1.5.0 the Radeon X600, from 1.10.0 the R7E and the Cezanne, from 1.12.0 the R3E and, from 1.14.0, the RTX 3080 (from 1.13.0 the HD 5000 to HD 7000 cards with a 24-bit depth buffer too; the Mystique, the HD 2600 XT, the X1200, the X1300, the Radeon 9250 and the GeForce 210: 32 bpp, 16-bit depth only). OpenGL follows Direct3D's colour depths, with a 24-bit depth
  format (32-bit on the Millennium II) beside the 16-bit one. Every other
  card's 3D, and Glide and 3DCIF everywhere, is 16-bit colour with a
  16-bit depth buffer.
- **Two texture units** means one-pass multitexture: OpenGL's
  `GL_ARB_multitexture` and `GL_SGIS_multitexture`, and lightmaps in one
  pass.
- **Write-combining:** the CPU writes video memory write-combined on the
  Rage 128 Pro, the GMA 950/900/3150 and the Ironlake, from 1.13.0 on the
  Radeon X1200, on the HD 4600
  through the page attribute table (from 0.33.0, its BIOS leaving no
  memory-type range free) and, from 0.59.0, on the GMA 900 to Ironlake
  the same way when their BIOS leaves none (not yet run on one), on the SiS 6326 (0.34.0), the Radeon HD 5450
  to 7660D (0.41.0), the R7E and R3E (0.47.0), the Cezanne (1.10.0), and on any card on
  the `vbe` package (0.39.0; through the page attribute table when the
  BIOS's ranges refuse, 0.43.0); `C:\V9XDIAG\NOWC.TXT` turns it off on
  these two. `V9X3D OFF` turns it off on the others.
- **When an engine can't draw something:** it refuses the draw rather
  than drawing it wrong. The GMA 950, the two Matrox 3D chips and the
  Rage 128 Pro then draw it on the CPU.

### Tested frame rates

Recorded on each card as it shipped, at 640x480. They are not a
like-for-like comparison: the machines differ, and so do the versions.

| Card | Half-Life `mwd5`, Direct3D | Quake 2, OpenGL | Version |
|---|---|---|---|
| Intel HD Graphics 4600 (i5-4570) | 137.6 fps (windowed); UT2004 demo botmatch 32.9 fps (0.50.0 build) | not run; Half-Life `-gl` 174.4 fps (windowed); Quake 3 `demo001` 56.9 fps | 0.36.0 |
| Intel HD Graphics 3000 (i3-2105) | not run | not run; Quake 3 `demo001` 95.3 fps (windowed, 32 bpp, 24-bit depth) | 0.58.0 build |
| AMD Radeon HD 5450 | not run | not run; Quake 3 `demo001` 63.6 fps | 0.32.0 |
| AMD Radeon R7E (Carrizo, GX-420GI) | not run | not run; Quake 3 `demo001` 21.3 fps | 0.33.0 |
| AMD Radeon HD 7470 (A10-5700) | not run | not run; Quake 3 `demo001` 34.6 fps | 0.34.0 build |
| AMD Radeon HD 5770 (Core 2 Duo E7500) | not run | not run; Quake 3 `demo001` 49.3 fps at 1024x768x32, 50.6 at 1280x1024x32 | 0.34.0 build |
| AMD Radeon HD 7660D (A10-5700) | not run | not run; Quake 3 `demo001` 33.4 fps at 1280x1024x32 | 0.35.0 build |
| AMD Radeon HD 2600 XT (i5-3570K) | not run | not run; Quake 3 `demo001` 65.9 fps at 640x480x16 | 0.49.0 build |
| ATI Radeon 9250 | not run | 54.7 fps (demo, windowed, 16 bpp) | 0.53.0 build |
| NVIDIA GeForce 9500 GT (i3-3250) | not run | not run; Quake 3 `demo001` 62.9 fps (windowed, 32 bpp) | 1.1.0 build |
| AMD Radeon Oland XT (FX-6300) | not run | 246 fps (`demo1` `timerefresh`, windowed, 16 bpp); Quake 3 `demo001` 72.9 fps (windowed) | 0.54.0 build |
| Intel GMA 950 (Atom N280) | 42.4 fps | 19.6 fps (demo2) | 0.9.2 |
| ATI Rage 128 Pro (P3) | 34.4 fps (ATI's driver 59.2) | not run; Half-Life OpenGL 14.1 fps (ATI's 70.1) | 0.28.0 |
| 3dfx Voodoo4 4500 (P3) | 25.7 fps | 20.7 fps (`timerefresh`) | 0.17.0 |
| ATI Rage XL PCI (P3) | 18.1 fps | 11.6 fps | 0.10.1 |
| ATI Rage Mobility-M (P3 laptop) | 12.0 fps | about 8 fps | 0.9.2 |
| SiS 6326 (P3) | 8.6 fps | 7.8 fps (`timerefresh`) | 0.11.0 |
| Matrox Millennium II (P3) | 8.49 fps | | 0.16.0 |
| Matrox Mystique (P3) | 9.06 fps | not run; Half-Life OpenGL 6.03 fps | 0.20.0 |
| ATI Rage IIC (P3) | 5.57 fps (ATI's driver 6.63) | 4.4 fps | 0.10.0 |

The records behind each number are linked from the
[changelog](CHANGELOG.md).

## Direct3D

Velocity9x publishes a Direct3D HAL through DirectDraw, so DirectX games
see a hardware device. Behind it sit the chips' own 3D engines, listed in
the table above, and a **CPU rasterizer** for cards without one. The
rasterizer is on by default in the `vbe` package at 16 bpp and opt-in
elsewhere; it has only been timed on newer PCs, so expect it to be slow on
a period one. From 1.14.0 it draws perspective, fog, specular highlights,
every blend, see-through textures and mip levels. With VelocityCore
installed it draws on more CPU cores: see
[VelocityCore](#velocitycore-more-cpu-cores-for-3d).

Each engine draws only what testing showed it draws correctly. A draw an engine
cannot express is refused rather than drawn wrong. On the GMA 950 a
refused draw falls back to the CPU, into the same frame. Elsewhere it is
not drawn: see each card's records for what that leaves out. The S3D
in particular has no additive or multiplicative blend, so some 3DMark 99
tests draw plainer
([record](docs/decisions/2026-09-23-the-tunnel-texture-has-no-checker.md)).

A **Direct3D mode selector** on the Velocity9x Advanced tab chooses the
chip's engine, the CPU rasterizer, or none. With none, the driver
advertises no Direct3D, so applications fall back to Microsoft's software
rasterizers. That is useful with a second graphics card, or when a game
misbehaves. It takes effect after a restart.

### Direct3D 8 games (DDI 6)

DirectX 8 games need a newer driver interface than earlier games use,
DrawPrimitives2 (DDI 6). Without it, Direct3D 8 finds no hardware device
and games fail with "D3DERR_NOTAVAILABLE" (`0x8876086A`). Velocity9x
offers it on every card with a 3D engine.

The **DDI 6** selector on the Velocity9x Advanced tab sets this, and takes
effect the next time a program starts, with no restart:

- **Automatic** (the default): from 1.6.0, DDI 6 for every program. The
  chips that also offer the DirectX 8 interface itself, below, start every
  program at DDI 7: the HD 4600 since 0.32.0, the others from 1.9.0.
- **Never**: the older interface for every program. Direct3D 8 games then
  get no hardware device.
- **Always**: DDI 6 for every Direct3D program.

The same choice in `SYSTEM.INI`, `[Velocity9x]` section: no
`Direct3DDdi` line for Automatic, `Direct3DDdi=5` for Never,
`Direct3DDdi=6` for Always. One program can be set on its own in a
section of its own, by file name, `5` or `6`:

```ini
[Velocity9x.Direct3DDdi]
HL.EXE=6
```

What works so far, tested on the Rage XL and the GMA 950: DxDiag's
Direct3D 8 test, and 3DMark 2001 SE to a full score (111 and 244 3DMarks
at 640x480; its game tests are slow on cards of this age). Direct3D 8 is
offered 16-bit colour only: 16-bit display modes, 16-bit textures and a
16-bit depth buffer, with no stencil. A game that insists on 32-bit
colour, compressed textures or stencil will not start or will drop the
feature. Newer cards offer more, and some Direct3D 9's own interface
(DDI 9); see below.

On the HD 4600, from 0.34.0, DirectX 8 and 9 programs
get the DirectX 8 interface itself (DDI 8) with **pixel shader 1.1**,
cube textures, the signed bump formats and DXT1, DXT3 and DXT5
textures. 3DMark 2001 SE then runs every test, Nature and both pixel
shader tests included, to a full score. A shader beyond 1.1, or one the
driver cannot translate, fails to create rather than draw wrong. Known
issue: Nature's distant terrain and mountains draw white. DirectX 7
programs keep the older interface; `[Velocity9x.Direct3DDdi]
<program>=7` sets one program back if it breaks
([record](docs/decisions/2026-10-30-haswell-ddi8-ps11-record.md)).
From 0.50.0 DXT cube textures and the doubled blend (MODULATE2X) are
offered too, and the Unreal Tournament 2004 demo runs
([issue](docs/issues/2026-11-13-haswell-ut2004-demo-dxt5-cube-create-refused.md)).

On the HD 3000, from 0.58.0, DirectX 8 and 9 programs get DDI 8 with
**pixel shader 1.1** on the Gen6 engine, two texture stages, cube
textures and DXT textures. V9XD32's pixel shader checks pass, and 3DMark
2001 SE runs to a full score (3519) with compressed textures. Its Nature
frames have not been looked at
([record](docs/decisions/2026-11-20-sandybridge-ddi8-ps11.md)).

On the GMA 900, 950, 3100 and 3150, from 0.47.0, DirectX 8 programs get
DDI 8 with **pixel shader 1.1** on the Gen3 engine, four texture stages,
cube textures, the signed bump formats, 32-bit textures and textures up to
2048 pixels; DXT from 1.4.0. On the GMA 950, 3DMark 2001 SE runs every test to the
end (528), and its Advanced Pixel Shader test reports itself unsupported;
why was not measured. The other three chips have not run it
([first runs](docs/decisions/2026-11-11-gen3-ps11-netbook-first-runs.md),
[2048 textures](docs/decisions/2026-11-11-gen3-texture-size-2048.md)).

On the Radeon HD 5000 to HD 7000 cards that are not GCN or Trinity, from
1.13.0, DirectX 8 programs get DDI 8 with **pixel shader 1.1**, two texture
stages, cube maps, signed bump maps and DXT textures. 3DMark 2001 SE runs
to its score on an HD 5450 (3743) and an HD 7570 (3691), and the UT2004
demo plays on the HD 5450. The other cards of this kind have not run it
([HD 5450](docs/decisions/2026-12-28-terascale-ps11-step8-real-programs.md),
[HD 7570](docs/decisions/2026-12-28-terascale-ps11-hd7570.md)).

From 1.4.0, with the DirectX 9.0c runtime installed, some engines offer
DirectX 9's own interface (DDI 9); every other card keeps DDI 8 or older, and DirectX 8 programs see what they
saw before:

- **HD 4600 (from 1.6.0): pixel shader 3.0** on the Gen7.5 execution
  units, with flow control, the high constants, `vPos`, `vFace`, texture
  LOD and derivatives; stencil, volume textures, DirectX 9's blending,
  A8R8G8B8 targets with their alpha, and L16. From 1.13.0 the GPU runs
  vertex shaders up to 3.0, and transforms and lighting; before, DirectX's
  software vertex processing did. 3DMark03 completes (1992; 766 on 1.6.0).
  The HD 3000 keeps DDI 8. From 1.14.0 the HD 4000 and HD 2500 take this
  path too, by sdz (GitHub PR 97); the HD 2500 has run our tests only
  ([record](docs/decisions/2026-12-11-haswell-ps30-claimed-h5f7.md),
  [3DMark03](docs/decisions/2026-12-11-haswell-3dmark03.md)).

- **GCN 1 (Oland XT, measured; Oland 6611, Cape Verde, Pitcairn and
  Tahiti, not run): pixel shader 3.0**, with flow control, 512-slot
  shaders, `vPos`, `vFace` and depth output, two-sided stencil on D24S8,
  DirectX 9's blending, bias and sampler states, volume textures, point
  sprites, 4096-texel textures and A8R8G8B8 targets. From 1.12.0 the GPU
  runs vertex shaders up to 2.0, and transforms and lighting; before, DirectX's
  software vertex processing did. 3DMark03 completes on an R7 250 (3170; 1104
  before)
  ([record](docs/decisions/2026-12-07-ps30-claim.md),
  [vertices](docs/decisions/2026-12-24-oland-hardware-vertex-processing.md)).
- **GCN 2 (R3E, measured; the A4-6210's Radeon R3, by its owner's report),
  from 1.12.0: pixel shader 3.0** and vertex shader 2.0 on the GPU, as on the
  Carrizo below. V9XD9 passes all 158 rows on the R3E and 3DMark03 completes
  (1742) ([record](docs/decisions/2026-12-26-mullins-directx9.md),
  [vertices](docs/decisions/2026-12-26-mullins-hardware-vertices.md)).
- **GCN 3 (R7E Carrizo) and GFX9 (Cezanne), from 1.10.0, both measured:
  pixel shader 3.0** on the Oland's shader compiler, with D24S8 stencil,
  DXT, cube and volume textures. V9XD9 passes all 158 rows on both. From
  1.11.0 the GPU runs vertex shaders up to 2.0, and transforms and
  lighting, for DirectX 9 programs; before, and for DirectX 8, DirectX's
  software vertex processing does. On the Carrizo 3DMark03 completes
  (2691; 287 on 1.10.0), and from 1.12.0 AquaMark 3 is drawn right (12445);
  on the Cezanne GTA San Andreas plays
  ([Carrizo](docs/decisions/2026-12-22-gcn-resident-vb-drawn-in-place.md),
  [Cezanne](docs/decisions/2026-12-19-cezanne-dx9-device-first-run.md)).
- **Gen3 (GMA 950, measured; GMA 900, 3100 and 3150, not run): pixel
  shader 2.0** on the chip's fragment program, DXT1/3/5 and A8R8G8B8
  targets; from 1.14.0 every blend, depth bias, more texture addressing,
  anisotropic filtering and volume textures. 3DMark03 completes on the GMA 950
  from 1.14.0 (51)
  ([record](docs/decisions/2026-12-07-gen3-ps20-draw.md),
  [states](docs/decisions/2026-12-29-gen3-dx9-states.md)).
- **Radeon HD 5000 to HD 7000, not GCN or Trinity (HD 5450, measured; HD 7570,
  probe only; the others not run), from 1.14.0: pixel shader 3.0**, stencil,
  4096-texel textures, and vertex shaders 1.1 and 2.0, transforms and lighting
  on the card for DirectX 9 programs. 3DMark03 completes (1694), and the Far Cry
  demo's level draws right
  ([vertices](docs/decisions/2026-12-29-terascale-vertex-shaders.md),
  [demo](docs/decisions/2026-12-30-hd5450-far-cry-demo.md)).
- **GeForce RTX 3080, from 1.14.0: pixel shader 3.0** and vertex shaders to 2.0 on
  the card, with float and sRGB textures and targets. The DirectX 9 probe passes;
  Half-Life 2, its Episode Two and Portal run on its one owner's PC
  ([pixel shaders](docs/decisions/2026-12-30-ga102-pixel-shaders-3.md),
  [vertices](docs/decisions/2026-12-30-ga102-vertices-on-the-chip.md)).

## OpenGL

`V9XGL.DLL` is an **OpenGL 1.1 installable client driver**. Windows' own
OPENGL32.DLL finds it through the display driver and loads it in place of
Microsoft's software renderer, so any OpenGL program uses it without
configuration. The driver package installs and registers it.

It offers double-buffered pixel formats with a 16-bit and a 24-bit depth
buffer on a High Color desktop the card can draw into, 565 or 555, and on
a 32 bpp desktop wherever Direct3D draws 32 bpp. It draws through
the same engines as Direct3D, and on the GMA 950 the CPU draws what the
GPU cannot. Quake 2, Half-Life, Serious Sam: The First Encounter and UT99
run on one card or another. Textures go up to 4096 x 4096 from 1.9.0
(1024 x 1024 before), and programs are told the card's own largest size; a
texture larger than the card holds is drawn smaller.

Implemented: the matrix stacks, immediate mode, vertex arrays, clipping
(the scissor included), texture objects and images with the OpenGL 1.1
environments, fog, attribute stacks, state queries, `glReadPixels`,
`glCopyTexImage2D` and `glCopyTexSubImage2D` (1.3.0),
front-buffer drawing, and `GL_ARB_multitexture` and
`GL_SGIS_multitexture` on the Rage Pro, Gen3, Gen4, the HD 4600 and the
HD 4000. From 1.6.0, `GL_ARB_texture_cube_map`,
`GL_ARB_texture_env_combine` and `GL_ARB_texture_env_dot3`, drawn as
pixel shaders, on the HD 2500 to HD 4600 and the GMA 900 to 3150 (run
on the HD 4600, HD 2500 and GMA 950), and on the HD 4600 at 32
bpp a pixel format with 8 alpha bits beside D24S8. The Doom 3 demo plays
its first map on the HD 4600 with them, dark and with fine stripes not
yet explained
([record](docs/decisions/2026-12-11-doom3-demo-in-game-hd4600.md)).
`GL_EXT_compiled_vertex_array` on every card (0.38.0): the lock
is accepted and queried, and a locked draw is drawn as an unlocked one,
with nothing cached yet. Lighting (`glLight`, `glMaterial`,
`glColorMaterial`): on the HD 4600's card T&L, and from 1.8.0 on the CPU
in every package wherever the card's T&L does not take it (two-sided
lighting included). V9XGLP's lighting checks match 48 of 48 on the
HD 4600 and the GMA 950
([issue](docs/issues/2026-12-14-gl-flying-objects-unlit.md)). Display lists and texture coordinate generation
from 1.1.0, in the driver's shared OpenGL code, run on the GeForce
9500 GT and the HD 4600 ([record](docs/decisions/2026-11-28-opengl-display-lists-and-texgen.md));
image commands inside a list (`glTexImage2D` and the like) run when
called rather than when the list does. Not yet: evaluators, and feedback
and selection. The [requirements inventory](docs/plans/opengl-1.1-requirements.md)
tracks every entry point. The driver writes `C:\V9XDIAG\V9XGL.LOG`.

## Glide

`GLIDE2X.DLL` and `GLIDE3X.DLL` give games written for 3dfx Voodoo cards
their Glide path on any card with a 3D engine, drawing through the same
render core. Every package except `3dfx` installs both to SYSTEM, but
never over a newer copy, so a Voodoo add-on card keeps its own. The
Voodoo4's package ships none: the card runs 3dfx's own Glide, and the
driver hands the card to it and takes it back.

Tested:
- **Need for Speed II SE:** races on the GMA 950.
- **Unreal Tournament** (from 1.12.0): plays on the GMA 950, about 30 fps
  standing in DM-Deck16][, and its demo on the Cezanne
  ([record](docs/decisions/2026-12-23-unreal-tournament-glide.md)).
- **Carmageddon II:** its Glide option runs, menus and races, on the
  GMA 950.
- **Diablo II** (shareware demo): to the town on the Rage XL, the
  Rage IIC and the Rage 128 Pro.
- **Rollcage** (demo): menus and races on the Rage XL and the GMA 950.
- **HD 4600, HD 4000 and GMA X3100:** the Glide 2 probe passes every
  check, and a Glide 3 session opens and closes. No game has been run
  on them yet.
- **HD 5450 and the Ironlake:** the Glide 2 probe passes every check. No
  game has been run on them yet.
- **X1200:** from 0.38.0 the Glide 2 probe passes every check (0.37.0
  drew no triangles). No game has been run on it yet.
- **3dfx's 60/30/15 Hz demo** (Glide 3): from 0.60.0 it runs, menu
  included, on the X1300, by its owner's report.
- **RIVA 128ZX:** from 0.39.0 Glide draws on the 3D engine; the Glide 2
  probe has one failure, a 50 % blend one step dark at 5:5:5. No game has
  been run on it yet.

A game that carries its own Glide DLL in its folder loads that first.
The logs are `C:\V9XDIAG\V9XGLIDE.LOG` and `V9XGLD3.LOG`.

## ATI 3DCIF

`ATI3DCIF.DLL` is ATI's 3D Rage interface: a handful of late-90s games and
demos were written for ATI Rage cards and draw through it, as Glide games
draw through Glide. ATI's own copy talks to ATI's driver and cannot run
on Velocity9x. Ours draws through the same render core, so 3DCIF also
runs on cards ATI's never supported, the Rage XL PCI and the GMA 950
among them. Every package installs it to SYSTEM over any copy already
there.

All eight of ATI's SDK 4.1 demos draw on the Rage IIC, the Rage XL and the
GMA 950, VQ-compressed textures included. The HD 4600 is not supported in
0.19.0: it refuses every 3DCIF draw that uses a depth buffer, so most
demos draw only partly, and Laputa hangs. The HD 4000 takes the same path
and has not been run. Formula 1 (from 1.15.0, its menu and pictures too) and
Assault Rigs play on Ryzen 5000 graphics, by one owner's account. A tester tried
Tomb Raider on 0.18.0; it needs more work. Not yet done:
- mipmaps;
- the Rage Pro's tiled texture layout;
- meshes and TLVERTEX vertices.

On the ATI cards a few blended sprites that need two kinds of
transparency at once are not drawn. Titles written for ATI cards assume
a 5:5:5 desktop and show wrong colours on 5:6:5 (see below), unless they look for
ATI's own setting, which our DLL gives them from 1.15.0, as Formula 1 does: ATI's Cubes
demo clears blue instead of grey. The log is `C:\V9XDIAG\V9XCIF.LOG`,
and **Send report** includes it from 0.18.5.

## VelocityCore: more CPU cores for 3D

Windows 98 uses one CPU core, however many the PC has.
[VelocityCore](https://github.com/michaeldale/velocitycore) is a separate, free
driver that starts the others. From 1.14.0 Velocity9x shares the 3D it draws on
the CPU between them. It is not in the Velocity9x packages, and Velocity9x works
as before without it.

**VelocityCore is experimental and can lock up Windows.** Back up first, and read
its `README.TXT`. It has been tested on Windows 98 SE, on three real PCs and in
virtual machines. Don't use it together with w9xSMP, smp.vxd or Glidulator's
`GLSMP.VXD`.

**What gets faster:** 3D that Velocity9x draws on the CPU, in Direct3D, OpenGL,
Glide and ATI 3DCIF. That is:
- everything on the `vbe` package;
- OpenGL and Glide on the GeForce FX 5200;
- the `vm` package on QEMU, and on VMware without "Accelerate 3D graphics";
- Direct3D on another card, if you choose the CPU rasterizer for it on the
  Velocity9x Advanced tab.

It has been measured on the `vbe` package only:

| PC and program | Without | With VelocityCore |
|---|---|---|
| i5-4570, three extra cores: Half-Life, Direct3D, 400x300 window | 30 fps | 65 fps |
| The same: Quake 2, OpenGL, 640x480 window | 18 fps | 52 fps |
| The same: Quake 2, Glide, 640x480 | 14 fps | 43 fps |
| Atom N280, one hyperthread: Half-Life, Direct3D, 640x480 | 2.35 fps | 2.96 fps |

3DCIF uses the extra cores too, but was not timed. Up to three extra cores have
been tested; there is room for 16.

**What doesn't get faster:** games your graphics chip draws, windows and the
desktop, DOS programs, a game's own work such as its physics and sound, and
programs that use Microsoft's software renderers.

**To set it up:**
1. Download VelocityCore from its
   [releases page](https://github.com/michaeldale/velocitycore/releases), 0.1.2 or
   later, and run `VCSETUP.EXE`. Velocity9x needs no setting.
2. If your CPU has hyperthreading, such as an Atom, open the VelocityCore panel,
   choose **Use all** under Hyperthreads and press **Apply**.
3. If a game's folder has its own `GLIDE2X.DLL`, `GLIDE3X.DLL` or `ATI3DCIF.DLL`
   from an older Velocity9x, replace it with this release's.

**To check that it works:**
1. Open **VelocityCore** from the Start menu, under Programs. The panel shows how
   many extra cores it found. They sleep until a program needs them.
2. Start a game in a window with the panel beside it. While the game draws, the
   panel says the extra cores are running, and each shows a load.
3. Close the game and open `C:\V9XDIAG\V9XVC.INI` in Notepad. It describes the last
   program that used the extra cores, so check that the file's date is new:
   - `Workers` is how many extra cores VelocityCore offered;
   - `Running` is how many Velocity9x kept busy. It can be one lower than
     `Workers`, because one core is kept for short jobs;
   - `Shared` is how many batches of triangles were shared. **More than 0 means it
     works**;
   - `Lost` should be 0. Any other number means a core stopped answering.

If there is no such file, or its date is old, one of these is likely:
- VelocityCore is not installed or found no extra core: look in its panel;
- your graphics chip draws the game, so there is nothing to share;
- the [debug files are turned off](#turning-off-the-debug-files), and only the panel
  can show it.

`Shared=0` with a new date can also mean that the game crashed or was ended by
force, or that it drew only small triangles, which stay on one core.

**To turn it off** for Velocity9x alone, put `VelocityCore=0` under `[Velocity9x]` in
`C:\WINDOWS\SYSTEM.INI` and start the game again
([Direct3D](docs/decisions/2026-12-30-velocitycore-in-every-build.md),
[OpenGL, Glide and 3DCIF](docs/decisions/2026-12-30-opengl-and-glide-on-velocitycore.md)).

## 16-bit colour: 5:6:5 or 5:5:5

High Color comes in two layouts. Most cards and games use 5:6:5. The S3
ViRGE's and the NVIDIA RIVA 128ZX's 3D engines draw only 5:5:5, and ATI's
own driver ran 5:5:5, which titles written for ATI cards assume. So on the
ViRGE, the RIVA 128ZX, and ATI cards with hardware Direct3D, the driver
chooses 5:5:5 by itself. Glide games
that write the screen as 5:6:5 are converted.

The **16-bit colour** selector on the Velocity9x Advanced tab overrides
the choice, as does `[Velocity9x] HighColor=16` (or `15`) in
`SYSTEM.INI`. It takes effect after a restart.

## Turning off the debug files

The driver writes debug files to `C:\V9XDIAG` and sends a few lines of text
to the first serial port (COM1). They are how a problem on your machine gets
diagnosed, so they are on by default. From 1.9.0 you can turn both off:
open `C:\WINDOWS\SYSTEM.INI` in Notepad, find the `[Velocity9x]` section
(add it if it isn't there), put this line in it, and restart.

```
DebugOutput=0
```

- **Still written:** `V9XBOOT.INI`, `V9XHW.INI` and `V9XMODES.INI`, and on
  some GeForce cards `V9XN5CLK.INI`. The settings page reads them. They are
  a few kilobytes each and don't grow.
- **Old files stay.** Nothing is deleted; you can delete the rest of
  `C:\V9XDIAG` yourself. Leave `NOWC.TXT` and `NOSHADOW.TXT` if you put
  them there: they are settings.
- **Before you report a problem,** remove the line, restart and make the
  problem happen again. Without the files there is little to go on.

## Display Properties

Velocity9x adds the following tabs to Display Properties:
- **Velocity9x** reports the adapter, PCI id, video memory, the active
  mode and which acceleration paths are live, and has **Check for
  updates**.
- **Velocity9x Advanced** holds the Direct3D, DDI 6, vertical sync and
  16-bit colour selectors, shows the clocks, and has **Send report**.
- **Velocity9x Panel** appears where the driver drives a laptop's internal
  panel; today that is the mobile Intel HD 4600 (8086:0416) with the panel
  on its own pipe. It offers image size, scaling filter, contrast,
  saturation, gamma and red, green and blue gains, and the backlight on
  machines whose backlight wiring has been measured (so far the Dell
  Precision M4800). Each control starts at **Use firmware settings**, showing
  the firmware's value where the hardware reports it; uncheck the box to
  choose. The image size shows the fitted dimensions, since several options
  can give the same window. Apply changes the Windows display and keeps the
  choice for later Windows modes; the firmware keeps the boot screens and
  real-mode DOS.

Features the driver does not have yet are greyed out. `V9XSET.EXE` shows
the same status in its own window.

![The Velocity9x tab in Windows 98 Display Properties on an S3 ViRGE/DX at
1024x768x16: engine fill, copy and page flip, hardware Direct3D, and passing
GDI and DirectDraw tests](docs/images/velocity9x-display-properties.png)
![The Velocity9x Advanced tab: the Direct3D, DDI, vertical sync and 16-bit
colour selectors, greyed-out texture filtering and write combining, and a
56.079 MHz core and memory clock](docs/images/velocity9x-display-properties-advanced.png)

The screenshots are from the 86Box ViRGE/DX guest on build 2252df1; the
pages have gained the update and report buttons since.

## Where it started: the S3 Trio64

0.4.2 was the first release proven on a real card rather than an
emulator: a physical **S3 Trio64 (86C764, 2 MB)**. It was faster than S3's
own Windows 98 driver in Ironfield RTS at 640x480, 27 fps against 25 on
the direct back-buffer path, and GDI acceleration lifted CrystalMark
Retro's 2D scores
([record](docs/decisions/2026-08-27-crystalmark-barry-accelerated.md)).
Two bugs only real silicon exposed are written up in
[docs/issues/](docs/issues/). The same driver runs a Trio64 on VESA Local
Bus under Windows 95, installed by hand without the mini-VDD
([handover](docs/handoffs/2026-08-22-vlb-manual-select-handover.md)).
[How it compares](docs/comparisons.md) has the details.

## Have an unsupported card?

**Try the `vbe` package.** It needs nothing but a VESA 2.0 BIOS and a
linear framebuffer: the mode is set through the BIOS, and the CPU does all
the drawing, so it stands a fair chance on a card nobody here has seen. It
drove the GMA 950 at its panel's native 1024x576 on the first attempt,
before that chip had its own package. Its INF lists one PCI id, because
that is all anyone has tested. To use it on anything else, pick it
explicitly through **Have Disk** in the Display Properties adapter dialog
and accept the "not intended for this hardware" warning.

If it does not work, the failure should be legible rather than mysterious:
`C:\V9XDIAG\V9XBOOT.INI` records how far the driver got and a `VbeDetail` key
says which VESA step refused. Send that.

### Helping add native support

Writing a backend for a chip means knowing what is actually on the board.
`V9XSURV.EXE` collects it: the PCI identifiers and configuration space, the
video BIOS, the VBE mode list, your monitor's EDID and the raw VGA register
file.

**Download it from [releases/](releases/README.md)**: the newest version
folder holds `velocity9x-survey-<version>.zip`. It is a real-mode DOS
program: boot to DOS (`Start` → `Shut Down` → *Restart in MS-DOS mode*), run
`V9XSURV` (add `/rom` to include the video BIOS image), and send back the
`C:\V9XDIAG\V9XSURV.INI` it writes. A DOS box inside Windows also works; it
just sees less.

It reads; it does not write. There is no mode change, nothing is
installed, and nothing is left behind. The one step that writes anything
is the opt-in vendor probe, which sets documented unlock keys for your
chipset family, reads the registers behind them and restores the
originals. It is asked as a question, after the main report is on disk.
The report is plain text; the one identifying item in it is your
monitor's EDID, which carries its model and serial number. What it
captures and why is in
[docs/specifications/vga-survey.md](docs/specifications/vga-survey.md), and
reports are decoded by
[scripts/parse-vga-survey.ps1](scripts/parse-vga-survey.ps1).

## Transfer disks

**From 0.34.0 the floppy build is not maintained:** the shared HAL
outgrew a 1.44 MB disk, and the packages and the gate no longer build it.
Copy the zip's contents by CD, USB or network instead. The script and its
description below are kept for 0.33.0 and earlier, and may fail on a
newer tree.

For a machine with no network, each family that has a floppy build gets
two 1.44 MB disks:

```powershell
./scripts/build-floppy-package.ps1
```

```
build/floppy/S3/       disk 1: README.TXT, RECOVER.TXT, and S3\ with the
                       INF and every file the install copies
build/floppy/S3-2/     disk 2: README.TXT, and S3\ with the test tools
```

Copy both disks' `S3\` folders into one folder on the hard disk, and
install from there. Nothing is archived, because Windows 98 has no
built-in extractor; add `-Zip` for one archive per disk for network
transfer instead. Each disk carries a `SHA256.TXT` of its own files to
confirm nothing was corrupted in transit. The `intel-gma` package has no
floppy build; use its zip.

## Common questions

**Will my Direct3D games work?**
Compatibility is title-specific. Half-Life runs on every card with a 3D
engine. 3DMark 99 runs on the GMA 950, the Rage XL, Rage Mobility-M and
Rage IIC, the SiS 6326 and the Trio3D/2X, and Final Reality on most of
them. On the S3 hardware path some 3DMark tests draw
plainer for the S3D's missing blends, and Incoming refuses its texture
formats. Use the mode selector's Disabled setting to let a game
fall back to Microsoft's rasterizers.

**Will my OpenGL games work?**
Quake 2 and Half-Life run on most cards with a 3D engine, and Serious Sam
on the GMA 950. On the ViRGE only draws its S3D can express exactly are
drawn, so games that rely on non-square textures or additive and
multiplicative blends, the Quake 3 demo among them, are missing much of
their picture. Display lists and
texgen arrive in 1.1.0 (Tux Racer's terrain and speed dial); evaluators,
feedback and selection are not implemented yet.

**Will my Glide or ATI games work?**
See [Glide](#glide) and [ATI 3DCIF](#ati-3dcif) for what has run. Remove or
rename a game's own copy of the DLL from its folder so ours is used.

**Will it run on Windows 95 or Windows Me?**
Velocity9x supports Windows 98 SE only. Windows 95, the first edition of
Windows 98 and Windows Me are not supported; they are planned for a later
release. From 1.2.0 the same build loads on Windows 95 (before, Windows
95 refused its mini-VDD with Code 24): one owner runs it on a Radeon
9200 SE under Windows 95 C. A manual VLB install has run on one physical
Trio64 under Windows 95, without the mini-VDD, and one reporter runs
Windows Me; none is a tested configuration.

**Can I get 32-bit colour, or a resolution above 1024x768?**
On the S3 cards, yes: True Color at 640x480, 800x600 and 1024x768, and
1280x1024 at 256 colours and High Color, memory permitting. 1024x768 at
32 bpp needs 3 MB. The Matrox Millennium also runs 32 bpp, and modes to
1600x1200. Other cards offer their video BIOS's modes; there are no
packed 24-bpp modes. The 3D paths are 16-bit.

**Can I run this on real hardware, or only in an emulator?**
Both. Every card in the [table](#supported-cards) marked as tested ran on
a physical machine. Development and regression testing also use
[86Box](https://86box.net/) and QEMU. From 1.8.0 the `vm` package runs
Windows 98 in VMware Workstation and on QEMU's standard VGA with modes,
pointer and DOS boxes of its own. From 1.9.0 VMware draws 3D on the host's
graphics card; on QEMU it is the runtime's software renderer. Read
[docs/INSTALL.md](docs/INSTALL.md) first and have a recovery path.

**Do I uninstall the existing display driver first?**
No, and do not remove the display adapter in Device Manager either,
because Windows re-detects it and installs Microsoft's in-box driver
instead of this one. Install over the top with **Have Disk**, per step 6
of [docs/INSTALL.md](docs/INSTALL.md).

**My card is not in the table. Is it hopeless?**
No. Try the `vbe` package through Have Disk: see
[Have an unsupported card?](#have-an-unsupported-card).

## Reporting problems

Right after the program that went wrong, open Display Properties,
Settings, Advanced, the **Velocity9x Advanced** tab, and click **Send
report**. It runs `V9XTRACE.EXE`, lists the files it will send, and after
you click Send gives you a code such as `V9X-4F7K2Q`. Quote the code in
an issue at
[github.com/michaeldale/velocity9x/issues](https://github.com/michaeldale/velocity9x/issues).
Nothing is sent unless you click Send. If that machine has no network,
open http://michaeldale.com.au/v9update/report on any computer and attach
the files from `C:\V9XDIAG` there.

Also say the chip, the display mode in use and what the program did. **If
the picture is visibly wrong (shredded, repeated, missing, wrong
colours), say so,** even when the driver reports success, and include a
screenshot or photograph. If the machine failed to reach the desktop, a
COM1 serial capture is the most useful single artefact;
[docs/INSTALL.md](docs/INSTALL.md) explains how.

## Acknowledgements

Much of this hardware is documented only by the open-source drivers that
program it. Where a register value, packet encoding or sequence came from
one of them, the source comment beside it names the file.

Carried into the driver, under their own licences
([`packaging/win98se/NOTICES.TXT`](packaging/win98se/NOTICES.TXT) has the
notices, and it ships in every package):

- VelocityCore's library ([`src/velocitycore`](src/velocitycore/README.md),
  Michael Dale, MIT), unchanged.
- Linux nouveau's NV50 PGRAPH context generator (`ctxnv50.c`, Marcin
  Kościelnicki), ported with its body unchanged, and xf86-video-nouveau's
  Tesla 3D setup and EXA shader programs (Ben Skeggs).
- AMD's GCN clear-state, golden-register and tile tables from Linux radeon
  and amdgpu, and the Evergreen and Cayman default 3D state and blit
  shaders from Linux 3.9.
- xf86-video-ati 6.14.6's R6xx solid shaders and its R300/R200 3D engine
  and composite state.
- Linux nouveau's own microcode for the GeForce GT 630's graphics engine, and
  its start-up registers (Ben Skeggs, Red Hat, MIT), unchanged.
- Mesa's nvc0 driver (Christoph Bumiller, Ben Skeggs, MIT) for that card's shader
  instruction encodings, 3D setup and texture table.
- Linux rivafb's RIVA 128 register tables.
- AMD and ATI command-processor microcode from linux-firmware.

Followed for registers, encodings and sequences:

- Linux: radeon and amdgpu (including `atom.c`, which the AtomBIOS
  interpreter follows, and the HDMI audio setup), i915, nouveau, rivafb
  and matroxfb.
- Mesa: the i915, i965 (genxml, `brw_inst.h`), r128, mach64, r300, r600
  and nv50 drivers.
- X.Org: xf86-video-intel, xf86-video-ati, xf86-video-r128 and
  xf86-video-nouveau.
- envytools, for the RIVA 128's 3D object; 915resolution, for the Intel
  video BIOS mode table; LLVM's AMDGPU assembler tests, for GCN encodings.

Specifications: Intel's graphics programmer's reference manuals, ATI and
AMD register reference guides, Matrox's specifications, 3dfx's Glide 2.4
and Glide 3 reference manuals, VESA's VBE standard and FIPS 180-4.

Built with Open Watcom, and tested on 86Box and QEMU as well as on real
machines lent and run by testers.

## Safety and licensing

Always keep a standard-VGA fallback and a cold backup. Never install directly
from `packaging/win98se`; build the package and read the `FIRSTBOOT.TXT`,
`INSTALL.TXT` and `RECOVER.TXT` it contains.

Copyright (c) 2026 Michael Dale.

Velocity9x is free software: you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version.

It is distributed in the hope that it will be useful, but **without any
warranty** — without even the implied warranty of merchantability or fitness
for a particular purpose. See the [GNU General Public License](LICENSE) for
details.
