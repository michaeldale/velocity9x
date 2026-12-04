# Minecraft 1.5.2 on an HD 2500 draws its title screen as blank boxes: BGRA, reversed packed types and the proxy texture refused

Date: 2026-12-04. Status: **fixed in the ICD (host tests); not run in
the game.**

GitHub issue 29 (Avon1, closed; comment of 2026-12-04) and report
V9X-QE89FR, driver 1.3.0 (`98d7ac50`), the HD 2500 `8086:0152` of
M-Z2T02D, Windows 98 SE. Description: "minecraft 1.5.2 did not draw
properly". The same owner's Minecraft 1.0 was fixed the day before
([record](2026-12-03-minecraft-copytexsubimage-stub.md)).

## Seen

The screenshot shows the 1.5.2 title screen laid out with every button,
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

## Not checked

- Minecraft 1.5.2 not run: M-Z2T02D has been offline since 2026-11-28
  and there is no copy here.
- The four glTexParameteri and two glGetIntegerv INVALID_ENUMs: their
  pnames are not in the log. Candidates are GL 1.2 names such as
  CLAMP_TO_EDGE or TEXTURE_MAX_LEVEL; not changed.
- The OUT_OF_MEMORY in glCopyTexSubImage2D and glClear, near the end of
  the session after the window was resized: not explained.
