# Minecraft 1.5.2 on an HD 2500 draws its title screen as blank boxes: BGRA, reversed packed types and the proxy texture refused

Date: 2026-12-04. Status: **fixed on main `4bb1ec14`, measured on the
reporter's machine.**

GitHub issue 29 (Avon1, closed; comment of 2026-12-04) and report
V9X-QE89FR, driver 1.3.0 (`98d7ac50`), the HD 2500 `8086:0152` of
M-KCC008 (remote help), Windows 98 SE. The game is OptiFine's
1.5.2 build (`OptiFine_1.5.2_HD_U_D5`) from the Minecraft9xLauncher,
`C:\Minecraft9xLauncher\resources\versions\1.5.2`. Description: "minecraft 1.5.2 did not draw
properly". The same owner's Minecraft 1.0 was fixed the day before
([record](2026-12-03-minecraft-copytexsubimage-stub.md)).

## Seen

The reporter's screenshot shows the 1.5.2 title screen laid out with every button,
the logo and the text drawn as flat white or grey boxes, and the game's
console printing `1282: Invalid operation` "@ Post render" every frame.
The glview report lists GL version 1.1.0 and renderer "Velocity9x HD
4000" on this HD 2500 (the name is wrong; not looked into).

V9XGL.LOG's error summary for the Minecraft process:

| Error | Command | Count |
|---|---|---|
| 0500 INVALID_ENUM | glTexImage2D | 76 of 78 calls |
| 0500 INVALID_ENUM | glGetTexLevelParameteriv | 18 |
| 0500 INVALID_ENUM | glTexParameteri | 4 |
| 0500 INVALID_ENUM | glGetIntegerv | 2 |
| 0502 INVALID_OPERATION | glCopyTexSubImage2D | 1,552 |
| 0505 OUT_OF_MEMORY | glCopyTexSubImage2D | 40 |
| 0505 OUT_OF_MEMORY | glClear | 8 |

Every draw took the untextured path (6,424 batches, `hw=0/0`,
`hwtex creates=0`): no texture had an image. The 1,552 copy errors
follow from that: the copy's target texture has no level 0, so its
sub-image is INVALID_OPERATION, the 1282 in the console.

## Cause

`v9x_gl_tex_format_checks` took formats ALPHA, LUMINANCE,
LUMINANCE_ALPHA, RED/GREEN/BLUE, RGB and RGBA, types UNSIGNED_BYTE,
UNSIGNED_SHORT and EXT_packed_pixels' five, and target TEXTURE_2D only.
Everything else was INVALID_ENUM.

The log names the command, not its arguments, so which enums Minecraft
passed is inferred, not measured: Minecraft 1.5 (as best known here)
uploads in BGRA with UNSIGNED_INT_8_8_8_8_REV (GL 1.2) and finds its
largest texture by `glTexImage2D(PROXY_TEXTURE_2D, ...)` halving from
16384, reading the width back with `glGetTexLevelParameteri`. The proxy
target is GL 1.1 core, and both its calls were refused (the 18 query
errors). Minecraft 1.0 used RGBA bytes, which is why it drew.

## The fix

- Formats BGR and BGRA (GL 1.2, EXT_bgra) for glTexImage2D and
  glTexSubImage2D.
- GL 1.2's packed types: UNSIGNED_SHORT_5_6_5 and the seven `_REV` types
  (first component in the least significant bits), through the same
  table as EXT_packed_pixels' types, now with each type's element size.
- PROXY_TEXTURE_2D for glTexImage2D and glGetTexLevelParameter: the
  image is checked and only its size and base format kept, per level, in
  the context's texture state. One this ICD cannot make (edge past 512,
  a border) leaves the level all zero with no error; arguments no image
  could have (a non-power-of-two edge, a bad format) are still errors.
  glTexSubImage2D on the proxy stays INVALID_ENUM.
- The extension string is unchanged: GL_EXT_bgra is not offered, since
  glDrawPixels and glReadPixels do not take BGRA.

Host tests `test_bgra_and_reversed_uploads` and `test_proxy_texture`
(tests/host/test_gl_texture.c) failed before the change (the BGRA
upload stored nothing) and pass after it; the proxy test runs
Minecraft's halving loop and gets 512.

## Measured (M-KCC008, HD 2500, boot 60)

`run-release-checks.ps1 -Machine hd2500` installed main's intel-gma set
(built `6f878b38-dirty` before the commit, the same code as
`4bb1ec14`): 8 of 8 files hash-checked, V9XGLP, V9XGLIDP, V9XD32,
V9XFBCMP and V9XWPRS PASS, V9XR3DP COMPLETE.

Minecraft 1.5.2 run through the agent (`java.exe` with the launch
profile's arguments, `-TimeoutSeconds 100`, stdout captured):

- OptiFine's startup lines read `Maximum texture size: 512x512`: the
  proxy probe now answers.
- One `1280: Invalid enum` "@ Pre render" at startup, then no GL ERROR
  line; before, `1282` after every frame.
- V9XGL.LOG for the process: no glTexImage2D, glGetTexLevelParameteriv
  or glCopyTexSubImage2D error; one glTexParameteri and one
  glGetIntegerv INVALID_ENUM (below). Textured draws on the hardware
  path, e.g. one 10 s interval: 107 frames, 11 hardware textures,
  `hw=261921/1360432` batches/triangles against 948 untextured, nothing
  refused.
- An agent screenshot of a second run shows the title screen drawn:
  logo, splash text, buttons with their labels, the blurred panorama
  (not committed: the game's art).

## Not checked

- A world loaded and played; only the title screen ran.
- The glTexParameteri and glGetIntegerv INVALID_ENUMs (one each per
  run, at startup): their pnames are not in the log. OptiFine prints
  `OpenGL Mipmap levels: Not available (GL12.GL_TEXTURE_MAX_LEVEL)`, so
  TEXTURE_MAX_LEVEL is the likely glTexParameteri one; not changed.
- The OUT_OF_MEMORY in glCopyTexSubImage2D and glClear in the
  reporter's session, after the window was resized: not seen here, not
  explained.
- The renderer string reads "HD 4000" on this HD 2500.
