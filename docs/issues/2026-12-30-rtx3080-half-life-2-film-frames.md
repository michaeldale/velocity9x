# RTX 3080: wrong-looking frames in Half-Life 2's opening film

Date: 2026-12-30. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package. Half-Life 2 build 2187 at
1920x1080. Boots 92 and 94 (`ga102-ps30-1`) and 93 (`ga102-mem-1`).
Status: **open. Whether either is the driver's is not known.**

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
