# RTX 3080: faults in the first Direct3D games

**Status: open; 1 not seen since the 16-bit Z buffer, longer play owed. 2 fixed
(boot 46), 4 fixed (boot 47). 3 reported only. 5 traced to
the game's sound loading, not ours. 6 fixed by measurement
(boot 51), the owner's look owed. 7 fixed (boot 62), confirmed by the owner. 8 (Max
Payne) walls fixed, confirmed by the owner. 9 (Hitman 2) and 10 (Max Payne's health
figure and black comic strips) fixed on boot 62, confirmed by the owner. 11
(Syberia 2's films) gone on boot 63 by the owner's account, by which change is
not known. 11 to 13 new from the owner's list
of 2026-12-29.** By the owner of M-Y594FB in the remote-help
chat, 2026-12-28 (GitHub issue 89).

Machine: GeForce RTX 3080 `10DE:2216`, Windows 98 SE, `nvidia` driver from
the tree of `a731a36b7`, boot 41, NVIDIA's firmware files fetched by the
owner. FIFA 2000 plays on the same boot
([record](../decisions/2026-12-28-ga102-direct3d-7.md)).

1. **Half-Life, Direct3D:** runs, with "some whitish glitches (artifacting)
   here and there during gameplay". One Direct3D context, about a minute.
   No engine fault. No picture of it yet.
2. **Mortal Kombat 4 and Disney's Tarzan: no Direct3D.** F6 should switch to
   it. Mortal Kombat 4 answers "Direct3D not available", Tarzan "Direct3D not
   available. It conflicts with a previous mode". Neither made a Direct3D
   context. Both run in a window with software drawing, and show black full
   screen; that was so before this driver had Direct3D. Which capability or
   mode they miss is not known. (Neither: see below.)
3. **3DMark 99, "bump mapping, emboss, 1 pass"** is shown as unsupported and
   skipped, as the owner remembers its name. Which capability it asks for has
   not been looked up, so it may be right.


## 1, looked at on boots 42 to 45

The owner left a quick save at a place that shows them, on the tram ride's
first map, and says to shake the view slightly left and right. Half-Life
45/1.1.0.8, 1024x768x16, a converted mode.

**Not reproduced by us before the change.** Agent screenshots at the save show no whitish
pixels. They read the 16-bit page in system memory, not the card's screen, so
a fault in the conversion to the 32-bit screen would not be in them.

**Half-Life presents by a copy**, never a flip, so the frame grab never fired.
An armed grab now takes a copy to the whole screen as the flip. Ten frames in
a row, the view turning, are clean, but the tram had by then left the save's
place for a dark tunnel. They say nothing about that place.

**Ruled out: `gl_clear 1`.** With it nearly the whole scene is red, which
looked like lost draws. The frame's draw list has one clear, of colour only
(flags 1): the game leaves the depth of the frame before. The HD 4600 shows
the same red.

**Ruled out for that red picture: the 32-bit float Z.** A 16-bit Z buffer is
now one on the card (`V9XD32`'s T5 passes), and the picture did not change.

**Not seen since.** On boot 45, with the 16-bit Z, the owner went back to the
save and did not see the whitish glitches. Six of ten frames in a row grabbed
there by us, the view turning, were looked at and are clean: every bright
speck found is a lamp or part of the lit office
([a frame](../probe/ga102-direct3d-2026-12-28/boot45-halflife-save.png)).

The likely cause is therefore the float Z: surfaces the game draws at one
depth tie in 16 bits and need not in a float. That is an inference. It rests
on one look by the owner, and the build before was not grabbed at that place
to show the glitches in it.

**The PC stopped answering** on boot 44 at 06:01:44 UTC with Half-Life
running. The owner thinks the internet connection dropped, and restarted it.

Next: the owner plays for longer and says whether any come back.

## 2, traced and fixed on boots 45 and 46

**The cause is our Glide, not Direct3D.** `V9XDDTR.EXE` (tools/diag) starts a
game with its DirectDraw, Glide and registry calls logged. Mortal Kombat 4
loads `glide2x.dll` before it looks for Direct3D. Ours answered one board. The
game took it, `grSstWinOpen` failed, and no Direct3D call was ever made
([log](../probe/ga102-direct3d-2026-12-28/boot45-mk4-V9XGLIDE.LOG)). The open
must fail on this card: the render interface under Glide refuses the RTX 3080's
engine until Step 6 of the plan.

**Shown by hiding Glide.** Told there is no `glide2x.dll`, both games enumerate
DirectDraw, set 640x480x16 and create a Direct3D device
([log](../probe/ga102-direct3d-2026-12-28/boot45-mk4-noglide-V9XDDTR.LOG)).
Ruled out by the same run: a missing texture format (they accept the five the
engine offers), the saved setup, and the 32 bpp desktop.

**Fix.** The render interface's describe answers UNSUPPORTED for this engine,
where it said NOT_READY, and Glide 2 and 3 then report no board. NOT_READY
still reports one, so a card in a mode it cannot draw is as before.

**On the card, boot 46.** Mortal Kombat 4 started plainly, straight after the
restart: `boards=0`, then its menu in Direct3D
([log](../probe/ga102-direct3d-2026-12-28/boot46-mk4-V9XGLIDE.LOG)). A second
run showed demo fights, films and menus for over a minute and closed normally
([a fight](../probe/ga102-direct3d-2026-12-28/boot46-mk4-fight.png)). In the
first run its window was gone after the title screen, about 25 s in, with no
fault log. Not explained, and not seen again.

**Tarzan needs one more step on this PC.** Its folder holds a `GLIDE2X.DLL` of
its own (262,144 bytes, dgVoodoo by the owner's other files), which Windows
loads instead of ours, and with it the window stays black. Sent to our Glide by
`V9XDDTR.EXE /sysglide` it takes Direct3D: menu, film and the first level draw
([the level](../probe/ga102-direct3d-2026-12-28/boot46-tarzan-level.png)). It
has not been run by us without the logger and that file. The owner was asked to
rename it, and answered: "Nice! Both work."

**A card that does serve Glide** is unchanged: on the HD 4600 (4570, boot 639)
the Glide probe with the new `GLIDE2X.DLL` finds a board, opens and draws 29 of
29. Its driver was the older one. Glide 3 is built, not run.

Seen by the way: `V9XD32.EXE /bpp16` faulted at exit twice on the 4570 (page
fault, module unknown, 75d91f93) after its report said PASS, with the logger
beside it and without. Not investigated.

## 4 and 5, reported by the owner on boot 46; 4 fixed on boot 47

4. **Tarzan: thin lines**, "nothing game breaking". In the owner's picture of
   the menu ([picture](../probe/ga102-direct3d-2026-12-28/boot46-tarzan-owner-lines.png))
   row 127 is wrong from about column 320 to 575 and row 255 from 320 to 448.
   Both are the last row before a multiple of 128, so they look like seams
   between the background's tiles, drawn from the wrong texel at a texture's
   edge. The draws, read on boot 46, confirm it. Fixed on boot 47: every
   background tile's last row now equals its own row above in the menu
   ([picture](../probe/ga102-direct3d-2026-12-28/boot47-tarzan-menu.png),
   [cause and fix](../decisions/2026-12-28-ga102-texel-ties.md)). Levels were
   not looked at, and the owner has not said yet.
5. **Mortal Kombat 4: stutters for a bit** between the menu and a fight. The
   owner wonders whether it is the loading. It is: the game stops drawing
   once, for about a second, while it sets up the fight's sounds.

## 5, measured on boot 47: DirectSound, not the display driver

`V9XPROF.EXE` samples the game's main thread about once a millisecond. In
three runs from the menu into a fight the only pause over 0.3 s was just
before the fight: 1382, 832 and 839 ms without one sample in `V9XHAL.DLL`,
so no frame was being drawn. The fights after it had no pause over 60 ms
([pauses](../probe/ga102-direct3d-2026-12-28/boot47-mk4-pauses.txt)).

Of the 639 samples in the last run's pause, 615 (96 %) were under two calls in
the game's code, both through an object's table of methods: at `004C2049`
method 3 with a description, a result pointer and 0 (511), and at `004C20E6`
method 5 with two objects (104). Those are IDirectSound's `CreateSoundBuffer`
and `DuplicateSoundBuffer`. That is read from the method numbers and
arguments; the object itself was not logged.

Ruled out, with `V9XDDTR.EXE` timing them: the disk (1206 reads and seeks for
3.6 MB, 8 ms in all) and the CD audio commands (under 0.2 ms each at that
point) ([log](../probe/ga102-direct3d-2026-12-28/boot47-mk4-files-and-cd.txt)).

Nothing to fix here. The owner has since turned the DirectSound hardware
acceleration down from Full to Basic in the multimedia properties, and "the
stutter isn't there" (Audigy 2 ZS, WDM drivers).

## 6, reported and measured on boot 49: Half-Life is choppy in Direct3D

The owner: "performance in Direct3D mode is lower compared to software mode.
The framerate is pretty choppy", with a quick save on the last boss's map
(`c4a3`). Boot 49 runs merged main (`7d81877d8`'s tree, build `merge-1`).

`V9XPROF.EXE` over that save, 1024x768: in lighter scenes the game reaches
its own limit of 72 frames a second. For the last 35 seconds of the run it
never waits, and 91 % of its main thread is in `V9XHAL.DLL`
([profile](../probe/ga102-direct3d-2026-12-28/boot49-half-life-profile.txt)).
No frame rate was read there. Of all samples in that stretch:

| Share | Where |
|---|---|
| 22 % | copying a triangle's vertices at the top of `v9x_d3d_ga102_screen_triangle` |
| 19 % | `v9x_ga102_3d_wait`, polling for the engine to finish |
| 13 % | `convert16`, turning the finished 16-bit frame into the 32-bit screen's |
| 10 % | copying command words in `v9x_ga102_3d_submit` |

This record first suspected a slow source for the vertices. That was wrong:
the 3D memory they go to was uncached, and the CPU waited for and converted
each frame. Both changed; on boot 51 the same save runs at the game's own
limit of 72 where it ran at 53 to 62
([cause and fix](../decisions/2026-12-28-ga102-half-life-frame-time.md)).

## 7, reported on boot 49: Hitman: Codename 47

The owner, before the change above. In a window it does not start: "Direct3D:
Unable to initialize Direct3D". Full screen it runs "at very low framerate and
with heavy artifacting" ([their video](https://youtu.be/f29SX0ux9o0), not
watched here). On boot 51, with item 6's change, the artifacts were the same.

Both faults were too little memory. On boot 52 the game starts and plays in a
window, and the owner sees no artifacts in play there or full screen
([cause and fix](../decisions/2026-12-28-ga102-hitman-memory.md)).

Open: a bright green background behind the briefing's text as it is written,
in both modes, which the owner says is not normal. The finished text has none
([capture](../probe/ga102-direct3d-2026-12-28/boot52-hitman-briefing.png)), so
it is there only during the typing, which is not captured. Ruled out: a refused
draw and a transparent colour (none is Hitman's), and text that takes only its
alpha from the texture, which this engine does not draw. Such a draw would lose
its texture and be counted in `NoHandleWithUv`, which stayed at 10 from before
the text to after it. Next: a frame grab during the typing.

At 1920x1080 the game found no Direct3D on boot 52. In a window it starts
since boot 53, build `heap-1`: the desktop now has one 46 MiB heap. Full
screen the game itself turns down that size, and 1360x768, though DirectDraw
offers both; the `Window` line in `Hitman.ini` is the way to run it there.
([record](../decisions/2026-12-28-ga102-hitman-memory.md)).

The owner on boot 53, in a window at 1920x1080: "The game plays nicely - only
that green background text oddity is there". The small dark rectangle our
screenshots showed in the opening film is not seen on the monitor.

## 8, Max Payne: the sky hides the walls (boot 58, build `heap-1`)

The owner: "heavy glitches/artifacts". In the first room most walls are
missing, with curved edges, and the sky shows where they were
([picture](../probe/ga102-direct3d-2026-12-28/boot58-max-payne-sky.png)).

**Cause.** One whole frame's states
([frame 102090](../probe/ga102-direct3d-2026-12-28/boot58-max-payne-frame.txt))
open with our render target switch turning depth writes on (`z 1/0 -> 1/1`).
The frame before ended with `ZWRITEENABLE=0`, and the game sends no
`ZWRITEENABLE` until after its sky, so the sky writes depth and the walls
behind it fail the test. It is the fault GTA San Andreas had
([record](2026-12-19-cezanne-gta-sa-quits-before-menu.md)), fixed then for a
DDI 8 context only. A DirectX 8 program on a DDI 7 card runs under the same
runtime, which owns the two depth states across a switch.

**Change.** A context made while the Direct3D 8 or 9 runtime is loaded keeps
both states at a target switch, whatever its DDI. DirectX 7 and older programs
keep the DDK's rule. It is front end code, so it reaches every card that runs
a DirectX 8 program at DDI 7. No host test covers it.

Ruled out: refused draws (none), and the malformed command counter, which did
not move while the game drew.

## 9, Hitman 2: very dark (boot 58)

The opening film's rooms are very dark
([picture](../probe/ga102-direct3d-2026-12-28/boot58-hitman2-dark.png)). It
has not been compared with another card, so part of that may be the game's.

**Suspected then; the next boot confirms the blend.** `Dp2Stage0Approximated` rose from 7 to 598,591 in
its run, so stage 0 asked for a blend this engine draws as plain MODULATE
([counters](../probe/ga102-direct3d-2026-12-28/boot58-hitman2-V9XSNA7.INI)).
The counter does not say which blend. MODULATE2X, which would come out at half
brightness, fits the picture; the capture has no stage state to confirm it.

**Change.** The engine now draws MODULATE2X itself, on one unit and on either
of two (`modulate2x`), as the HD 4600 does. The host tests run every pixel
program against Direct3D's arithmetic; they failed before the change and pass
after it. If the game is still dark, the blend is another one.

## 8 and 9 on the card, the next boot (build `rt8-2`, a dirty tree)

- **Max Payne: fixed.** The same room, resumed from the same place, has its
  walls, ceiling and doorway
  ([picture](../probe/ga102-direct3d-2026-12-28/boot59-max-payne-room.png)).
  No other level was looked at.
- **Hitman 2: the blend was MODULATE2X.** `Dp2Stage0Approximated` is 2 after
  about four minutes of the opening film, where it had been 598,591
  ([counters](../probe/ga102-direct3d-2026-12-28/boot59-hitman2-V9XSNA7.INI)).
  Four pictures of the film show no fault
  ([one](../probe/ga102-direct3d-2026-12-28/boot59-hitman2-gate.png)). The
  scenes are still dark, the room of the first picture was not met again, and
  no level was played. Whether the owner's glitches are gone is theirs to say.

3DMark and the other games were not run on this build, though the new
capability may change what they choose. No other card has run the change of
item 8.

The PC had a Syberia uninstaller's `NUL=` lines pending in `WININIT.INI`. They
were copied aside for the restart and put back after it, unchanged.

## Boot 49: the merged tree on the card

Nine of nine files by hash. V9XD32 passes at 32 bpp, 32 bpp with Z24 and
16 bpp with Z24, its texel ties as on boot 47
([report](../probe/ga102-direct3d-2026-12-28/boot49-V9XD32.txt)). Mortal
Kombat 4 to the opponent ladder, Tarzan's menu and cutscenes, and the save
above draw as expected, and the desktop comes back. A fight, Tarzan's levels
and full-screen DOS were not run on this build.

## The owner's list of 2026-12-29 (build `rt8-2`)

From a file on the PC's desktop the owner pointed to in the chat. The driver
offered DirectX 7 throughout. Nothing below has been traced yet.

- **8, Max Payne:** the sky no longer shows through the walls. Item 10 is new.
- **9, Hitman 2: still wrong.** The fog over the main menu's picture is
  divided into areas of different brightness with hard edges, where it should
  be smooth. The load game list's first save from the bottom, "Anathema",
  opens with a cutscene whose brightness and sky are wrong at once.
- **7, Hitman: Codename 47:** the green background is also behind the chosen
  weapon's name in the selection menu. The game finds no Direct3D device at
  1920x1080 full screen; 1024x768 and 1280x1024 work.
- **10, Max Payne: the health bar and the exclamation mark are always shown,**
  in cutscenes too, **and the comic strips are black,** with only their
  buttons visible. To see both: start a new game; the first strip follows the
  first cutscene.
- **11, Syberia 2:** plays, but its films (Bink) stick and stutter.
- **12, 3DMark:** 99 Max 14,704, emboss bump mapping in one pass "not
  supported"; 2001 SE 5,115, with Nature, environment bump mapping, DOT3 and
  the pixel shader "not supported".
- **13, Tomb Raider's installer (DOS, full screen):** lines in the top sixth
  of the screen and the rest blank.

Half-Life's OpenGL is refused, as expected: the driver has no OpenGL for this
card. Without a fault by the same list: KGEN98, Hercules, Road Rash, Mortal
Kombat Trilogy, Claw, Riven, Mortal Kombat 4, Tarzan, FIFA 2000, Half-Life
(Direct3D) and Syberia.

Pixel shaders and DirectX 8 (slice 2 of
[the plan](../plans/nvidia-ga102-dx8-dx9.md)) answer most of item 12. They
also give the core a program for any texture stage setting, where DirectX 7's
two-stage path approximates some. That may be items 9 and 10; it is a guess
until the build has run.

## 10, and part of 9: stage 0's alpha was dropped (boots 60 to 62)

**DirectX 8 alone did not fix them.** Boot 60 is the first with pixel shaders
(build `ps11-1`): V9XD32 passes with every shader program it has
([report](../probe/ga102-dx8-2026-12-29/boot60-V9XD32.txt)), but Max Payne's
figure still stood in the cutscenes
([picture](../probe/ga102-dx8-2026-12-29/boot60-max-payne-figure.png)) and the
comic strip was black
([picture](../probe/ga102-dx8-2026-12-29/boot60-max-payne-strip.png)).

**Cause, read from the draws.** The draw log now records each draw's stage
settings (`tools/diag/drawlog.py --stages`). Boot 61:

- The figure is the texture's colour with **alpha = texture x vertex** and a
  vertex alpha of 0, so nothing should show
  ([frame, draw 214](../probe/ga102-dx8-2026-12-29/boot61-max-payne-figure-frame.txt)).
- The strip is drawn, then covered by a shade whose **alpha is the vertex's
  alone**, over a texture that has none
  ([frame, draw 8](../probe/ga102-dx8-2026-12-29/boot61-max-payne-strip-frame.txt)).

A single stage is drawn as DirectX 5's texture blend. Its decal takes the
texture's alpha and can state neither of these, so the figure showed and the
shade was opaque.

Ruled out: the texture factor, suspected first, already goes to a program
(`v9x_d3d_ps_fixed_needs`); and refused draws, 2 in the whole run.

**Fix, in the front end every card shares.** Where a blend or the alpha test
reads an alpha the DirectX 5 blend cannot state, stage 0 is drawn by its own
pixel shader program (`v9x_d3d_state_stage0_alpha_lost`). It reaches every
engine that runs pixel shaders. Not covered: engines without them, draws with
a colour key, and MODULATE with its alpha op disabled. The RTX 3080's map also
reads the vertex-alpha flag for a decal now, which it had ignored.

**Boot 62** (build `ps11-3`):

- Max Payne: no figure in the cutscene
  ([picture](../probe/ga102-dx8-2026-12-29/boot62-max-payne-cutscene.png)) and
  the first comic strip draws
  ([picture](../probe/ga102-dx8-2026-12-29/boot62-max-payne-strip.png)).
- Hitman 2: the faint rectangle around "Io-Interactive"
  ([before](../probe/ga102-dx8-2026-12-29/boot60-hitman2-text-box.png)) is
  gone ([after](../probe/ga102-dx8-2026-12-29/boot62-hitman2-text.png)). Its
  menu fog and the "Anathema" save were not reached.
- Hitman: Codename 47's green text background (7) was the same: the owner,
  on boot 62, "the green background of the text is gone".

The HD 4600 (i5-4570) passes its 11 release probe runs with the fix, DirectX 9
included. No other card has run it.

## 12 on boot 62: 3DMark 2001 SE

One whole run at 1024x768x32, no hang: 5,984, against the owner's 5,115 on
DirectX 7 ([results](../probe/ga102-dx8-2026-12-29/boot62-3dmark2001-results.png)).
Environment bump mapping, DOT3 bump mapping
([picture](../probe/ga102-dx8-2026-12-29/boot62-3dmark2001-dot3.png)) and the
advanced pixel shader now run. **Nature and the plain pixel shader test are
still "not supported by hardware".** Cube maps, which the driver does not offer
here yet, are the likely reason; slice 3 of the plan will show it.

### The same with vsync set off, and a question for later

Michael asked for a run without vsync. Same boot, build and settings, with
`[Velocity9x] VSync=2` for the run and the owner's `VSync=1` (always on) put
back after it:

| | VSync=1 | VSync=2 |
|---|---|---|
| Score | 5,984 | 5,923 |
| Car Chase, low / high | 84.6 / 42.6 | 84.7 / 41.9 |
| Dragothic, low / high | 85.1 / 36.5 | 84.0 / 36.1 |
| Lobby, low / high | 135.5 / 67.5 | 134.4 / 66.6 |
| Environment bump / DOT3 | 106.5 / 91.7 | 106.5 / 90.7 |
| Vertex shader / advanced pixel shader | 42.2 / 43.6 | 41.6 / 42.9 |

([vsync off](../probe/ga102-dx8-2026-12-29/boot62-3dmark2001-vsync-off-results.png);
one run each, pictures and a snapshot taken during both.)

They are the same within a run's noise, because **"always on" does not
wait for the refresh in this mode.** On boot 60 with `VSync=1`, Max Payne at
1024x768 made 6,304 flips between two snapshots and `FlipStillDrawing` did not
move (18,285,700 in
[both](../probe/ga102-dx8-2026-12-29/snapshot-mp-hud.INI)
[of them](../probe/ga102-dx8-2026-12-29/snapshot-mp-strip.INI)); at 1920x1080
it had risen by millions
([snapshot](../probe/ga102-dx8-2026-12-29/snapshot-mp-ps2.INI)). A mode that is
copied or converted to the screen is shown at once (`v9x_flip_body`,
`ddhal_core.c`). So neither score is one with vsync. **Open, to review with
Michael:** whether "Always on" should wait in those modes too; as it is, they
can tear with it set.

## The owner on boot 62: the pictures are right

Max Payne: "no issues in my limited testing so far. UI is fine and so is the
comic view". Hitman: Codename 47: the green background is gone from the
briefing and the weapon menu. Hitman 2, each marked fixed: the menu's fog, the
"Anathema" level's brightness and sky, and two faults the list of the day did
not have, a newspaper's shadow that was solid black and credits that were
invisible.

Hitman 2 had meanwhile dropped to "around 1 fps". That is another fault, in
every card offered DirectX 8, fixed on boot 63 at 67 frames a second
([issue](2026-12-29-ddi8-windowed-presents-by-the-cpu.md)).

## 11, Syberia 2's films: gone on boot 63

The owner on build `present-1`: "Syberia 2 movies play just fine now - no more
stuttering". They had stuck on `rt8-2`, which offered DirectX 7. Between the
two lie DirectX 8 with pixel shaders, the stage 0 alpha and the windowed copies;
the films were not measured before, so which one did it is not known. The game
is full screen and flips, so the windowed copies are the least likely.

A profile of the two opening films on `present-1` agrees with the owner: the
program sleeps about 40 ms between pictures, and one stop of 821 ms, 5.8 seconds
in, may be the change from one film to the next.

## 12: Nature and the plain pixel shader test run

On boot 64, with cube maps: 7,007
([record](../decisions/2026-12-29-ga102-cube-maps-and-samplers.md)).
