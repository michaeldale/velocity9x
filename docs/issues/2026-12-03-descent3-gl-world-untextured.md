# Descent 3 under OpenGL draws its world untextured: no GL_EXT_packed_pixels, so it uploads mip chains that stop at 8x8

Date: 2026-12-03. Status: **fixed: Descent 3 Demo 2's first level draws
textured under OpenGL on the i5-4570's HD 5450 (main's ati set); the
reporter's cards not yet re-run.**
[GitHub issue 36](https://github.com/michaeldale/velocity9x/issues/36),
mesterak6271: Radeon HD 7570 and HD 5450, both on our ati driver, V9XGL
1.1.0 (`381bbe57`).

## Seen

"OpenGL looks terrible but the same on both cards with everything
looking as grey scale". In the reporter's three photos the menus, the HUD
and the cockpit bitmaps are textured and in colour; the 3D world (walls,
doors, the Guide-Bot) is flat vertex-lit polygons with no texture at all,
which reads as grey. Direct3D draws the same level correctly on both
cards.

The V9XGL.LOG (`MAIN.EXE`, 640x480, 16-bit depth): in the last context
`untextured=209137/8010008` against `hw=444555/2595874`, three triangles
in four drawn untextured. `glActiveTextureARB -> NULL` (one unit on this
engine). Every first-seen textured state (48, the table's limit) is from
the menus.

## Why

Descent 3's OpenGL renderer, in the released source
(DescentDevelopers/Descent3 `legacy/renderer/opengl.cpp`,
`opengl_Upload_bitmap`), has two upload paths, picked by
`opengl_CheckExtension("GL_EXT_packed_pixels")`:

- packed: level 0 and, for a mipped bitmap, `NUM_MIP_LEVELS + 3` levels
  in `UNSIGNED_SHORT_5_5_5_1` or `4_4_4_4`, the last three halving the
  8x8 level down to 1x1 ("ryan added +3", so a complete chain);
- RGBA bytes: `limit = NUM_MIP_LEVELS`, five levels, 128x128 down to
  8x8 (`lib/bitmap.h`: `NUM_MIP_LEVELS 5`).

A mipped bitmap gets `GL_LINEAR_MIPMAP_NEAREST` or
`GL_NEAREST_MIPMAP_NEAREST`. Our extension string never offered
`GL_EXT_packed_pixels`, so the game took the RGBA path, and a mipmap
filter over a chain that stops at 8x8 is an incomplete texture (3.8.9):
`v9x_gl_tex_complete` returns 0 and the draw goes untextured, as the
spec says. The menus and HUD are unmipped bitmaps (one level, a non-mip
filter), which is why they drew. The cards of the time offered the
extension, so the game never reached its incomplete path there.

Not chosen: sampling whatever levels an incomplete chain has. That breaks
the spec's rule, which our tests pin, for one game's fallback path.

## The change

- `gl_texture.c`: `glTexImage2D` and `glTexSubImage2D` take the five
  `EXT_packed_pixels` types (`UNSIGNED_BYTE_3_3_2`,
  `UNSIGNED_SHORT_4_4_4_4`, `UNSIGNED_SHORT_5_5_5_1`,
  `UNSIGNED_INT_8_8_8_8`, `UNSIGNED_INT_10_10_10_2`). The element is
  read little-endian (byte-swapped under `UNPACK_SWAP_BYTES`), its first
  field from the top bits, each field scaled to a byte and then stored as
  before. A format whose component count the type lacks is
  `INVALID_OPERATION`.
- `gl_icd.c`: `GL_EXT_packed_pixels` is in the extension string on every
  engine. Only the texture uploads take the packed types; `glDrawPixels`
  still takes `UNSIGNED_BYTE` alone.
- `tests/host/test_gl_texture.c` `test_packed_pixel_uploads`: each type's
  texels, the byte swap, a sub-image, both refusals, and an 8x8-to-1x1
  `5_5_5_1` chain with `LINEAR_MIPMAP_NEAREST` complete. Watched failing
  first (the upload refused, nothing stored).

Gates: build-host and run-checks passed.

## Test build (3927f7a6, 2026-12-03)

`velocity9x-1.2.0-3927f7a6-ati-gl-test.zip`: the ati package of v1.2.0
with this change's code cherry-picked (branch `gl-packed-pixels-1.2`,
commit 3927f7a6), so it carries none of main's untested PAT fallback
(the build that stopped the W9000,
[2026-12-02-ati-no-pat-write-combining.md](2026-12-02-ati-no-pat-write-combining.md)).
TESTBUILD.TXT asks whether the world is textured, for V9XGL.LOG and for
the card. SHA-256
`03369fe613937928e2d44291ccac3685250a07e2b00144ecc55d7df3ba585180`;
V9XGL.DLL `729886212baeba8e63a6179a9fb872cfdbcac314896e5ac5728ba3239c2bb55d`.
Attached to
[issue 36](https://github.com/michaeldale/velocity9x/issues/36#issuecomment-7359819509);
the attachment downloaded anonymously with the same hash.

## On hardware (2026-12-03)

The i5-4570 (W9QI5A83), HD 5450, boot 320, main's whole ati set from
`e7eaab0e` (this fix included). Descent 3 Demo 2 v1.2
(`descent3demo2.exe`, 38,149,632 bytes, MD5
`9eb56af02f7b09cda8816c6a3070de86`, from classicdosgames.com; Michael
approved the download) installed at `C:\Games\Descent3Demo2`. Its
launcher lists "OpenGL - Velocity9x Radeon HD 5450"; chosen, 640x480.

- Chapter 1's first room draws with its textures: walls, gratings,
  pillars and the cockpit
  ([../probe/2026-12-03-descent3-demo-gl-hd5450-w9qi5a83/level1-textured.png](../probe/2026-12-03-descent3-demo-gl-hd5450-w9qi5a83/level1-textured.png)),
  the view the reporter's third photo showed untextured.
- V9XGL.LOG for the game's process, in the level:
  `untextured=278/739 hw=3758220/14625587`, `hwtex live=170 creates=233`,
  `create-failed=0`, 303 swaps in 10 s. The reporter's 1.1.0 log had
  `untextured=209137/8010008` against `hw=444555/2595874`.
- Quake 3's demo001 on the same set: 1346 frames, 46.6 fps, menus
  intact; its log lists `GL_EXT_packed_pixels`
  (`q3-b320-qconsole.log` in the same folder).

Driving it: the launcher's "We have found many OpenGL drivers to be
incomplete or buggy" warning appears for every OpenGL choice, not for
this driver; it is the prompt the HD 7570's owner saw. The TELcom
briefing polls `KEY_STATE(KEY_ESC)` (`Descent3/TelCom.cpp`), which the
agent's tap never reaches and its mouse moves do not move; a held
Escape (`keybd_event` down, 600 ms, up, scan code 01h) left it.

## Not known

- Whether the reporter's HD 7570 and HD 5450 now draw it: the test
  build is the same code on 1.2.0, not run by them yet.
- The texture storage is still ARGB4444 for RGBA (`5_5_5_1` colour loses
  a bit per channel), as for every RGBA upload.
