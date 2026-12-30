# Pixie (3DCIF): the title is a grey box

Open. Seen 2026-12-30 on the i5-4570, `vbe` package, 3DCIF drawn on the CPU, 640x480.

ATI's Pixie demo shows "PIXIE DANCE" and its credits at the lower left and ATI's logo at the
lower right ([ATI's own driver](../probe/a8u4i5-rage-iic-3dcif-ati-2026-10-13/pixie-a.png)).
On this driver the lower left is a plain grey box of 256x64 and there is no logo
([grab](../probe/opengl-glide-velocitycore-4570-2026-12-30/pixie-without-velocitycore.png)).
The stones, grass, shadows, sky and moon are drawn.

- It is the same with VelocityCore and without, so sharing the drawing does not cause it.
- The cause is not known. `V9XCIF.LOG` has four textures registered and no refused draw. It
  also notes that the display is 5:6:5 and that titles written for ATI assume 5:5:5
  (`HighColor` in SYSTEM.INI); not tried.
- Not looked at on a hardware engine.
