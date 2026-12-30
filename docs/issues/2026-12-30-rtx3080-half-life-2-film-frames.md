# RTX 3080: wrong-looking frames in Half-Life 2's opening film

Date: 2026-12-30. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package. Half-Life 2 build 2187 at
1920x1080. Boots 92 and 94 (`ga102-ps30-1`) and 93 (`ga102-mem-1`).
Status: **closed 2026-12-30: neither is the driver's.** The evidence is at the end.

The driver's own grab took every 40th, then every 130th page of the film, on
both builds.

1. **Light where it should be dark.** Between the close view of the eye and the
   first view of the whole face, the picture is black with the eyes, brows, hair
   and background white or grey, hard-edged, and it fades
   ([boot 92](../probe/ga102-ps30-2026-12-30/hl2-light-for-dark-boot92.png),
   [boot 93](../probe/ga102-ps30-2026-12-30/hl2-light-for-dark-boot93-before.png)).
   A dimmer one was caught where the film changes to the train. It looks like a
   picture taken from a constant and clamped.
2. **Purple squares**, the game's own mark for a texture it does not have, on
   parts of one scene
   ([frame](../probe/ga102-ps30-2026-12-30/hl2-purple-boot94.png)).

Both builds draw both, at the same pages, so pixel shaders 3.0 did not bring
them. No build before `ga102-mem-1` was looked at in this part of the film, and
the records that called the game right had looked at the menu and the train.

## Not known

- What the game means to draw in 1. The same film on another card, the HD 5450
  or the GCN ones, would tell.
- Whether the textures of 2 are missing from this copy of the game, or were
  refused. The driver counts two refused batches a run, the same on both builds.

## Neither is the driver's (2026-12-30)

**The light-for-dark frames are the game's own effect.** Its console log
(`-condebug +developer 2`) has the map trigger `scene2_flash_mode_2` there, which
sets the film's blend mode. The film is mixed by the game's
`IntroScreenSpaceEffect` pixel shader, and one of its versions does just what is
seen: where the first picture's brightness is under 0.3 it writes one minus
that picture, and elsewhere one minus it times the brightness of the second
picture, which is black there. So the dark parts come out light and hard-edged,
and the rest black.

**The purple squares are files this copy of the game does not have.** The map
names 47 materials of the old laboratory (`halflife/`), and five of them are
not on the disk: `-2lab3_flr1b`, `c1a1dooredge`, `drkmtlt_bord11`, `generic015u`
and `generic028c`. The driver's draw list agrees: all 13 purple draws share one
32x32 texture and the game's plainest shader, where their neighbours use the one
for lit walls, so the game had put another material in their place before it
drew.
