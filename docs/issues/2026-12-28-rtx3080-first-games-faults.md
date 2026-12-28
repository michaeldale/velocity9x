# RTX 3080: faults in the first Direct3D games

**Status: open; 1 not seen since the 16-bit Z buffer, longer play owed. 2 fixed
(boot 46), 4 fixed (boot 47). 3 reported only. 5 traced to
the game's sound loading, not ours. 6 fixed by measurement
(boot 51), the owner's look owed. 7 open, not looked at.** By the owner of M-Y594FB in the remote-help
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

## Boot 49: the merged tree on the card

Nine of nine files by hash. V9XD32 passes at 32 bpp, 32 bpp with Z24 and
16 bpp with Z24, its texel ties as on boot 47
([report](../probe/ga102-direct3d-2026-12-28/boot49-V9XD32.txt)). Mortal
Kombat 4 to the opponent ladder, Tarzan's menu and cutscenes, and the save
above draw as expected, and the desktop comes back. A fight, Tarzan's levels
and full-screen DOS were not run on this build.
