# RTX 3080: faults in the first Direct3D games

**Status: open; 1 not seen since the 16-bit Z buffer, longer play owed. 2 and 3
reported only.** By the owner of M-Y594FB in the remote-help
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
   mode they miss is not known.
3. **3DMark 99, "bump mapping, emboss, 1 pass"** is shown as unsupported and
   skipped, as the owner remembers its name. Which capability it asks for has
   not been looked up, so it may be right.

Next, for 2: a trace of what the games ask DirectDraw before giving up.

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
