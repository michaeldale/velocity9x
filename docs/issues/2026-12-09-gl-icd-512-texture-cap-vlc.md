# OpenGL ICD: textures above 512 are refused, so VLC's OpenGL output is blank

Date: 2026-12-09. Status: open; cause measured; nothing changed.

Source: report V9X-5811SB (Avon, HD 2500 `8086:0152`, 1.4.0 test set,
2026-12-07, "vlcopenglplaybacklog"). Reproduced on the GMA 950 netbook
(10.0.1.6, boot 410, released 1.4.1 ICD `93d112bf`) with VLC 0.8.6i
(`vlc-0.8.6i-win32.exe` from download.videolan.org, SHA-256
`afd20c08...3166`, the last VLC line for Windows 98), run as
`vlc.exe -V opengl <clip>`.

## What was measured

| Clip | VLC's texture (power of two) | V9XGL.LOG | Picture |
|---|---|---|---|
| 640x360 MPEG-1 | 1024x512 | `0501 in glTexImage2D`, then `0502 in glTexSubImage2D` every frame; draws untextured | video area white |
| 480x272 MPEG-1 | 512x512 | no 0501/0502; `hw=187/374`, `hwtex live=1 creates=1 uploads=187`, 0 refused | test pattern drawn |

Both runs also log one `0500 in glTexParameteri` before the texture is
made. That is an unsupported parameter enum and is harmless here: the
480x272 run draws despite it.

Cause: `V9X_GL_TEXTURE_SIZE_MAX` is 512 (`gl_texture.h`, "the
rasterizer's 512"), and `glTexImage2D` refuses any larger level-0 edge
with GL_INVALID_VALUE (`gl_texture.c`). VLC 0.8.6 rounds the video size
up to a power of two and does not check `GL_MAX_TEXTURE_SIZE`, so any
video wider or taller than 512 gets no texture. Avon's HD 2500 log has
the same sequence at an 854x480 window.

Captures: `V9XGL-before.LOG`, `V9XGL-480.LOG`,
`netbook-vlc-before.png` and `netbook-vlc-480.png` were kept in the
session scratchpad, not the tree.

## What a fix involves

- Raise the cap to 1024, and with it `V9X_GL_TEXTURE_LEVELS` to 11.
  The level arrays in `gl_icd.c` and the render-interface level lists
  are sized by it.
- Each engine keeps its own limit: the hardware texture paths already
  count `too-big` and fall back to the CPU. The CPU rasterizer is where
  the 512 comes from, and it must either take 1024 or the ICD must give
  it a reduced level.
- `GL_MAX_TEXTURE_SIZE` must report the new cap, and
  `tests\host\test_gl_texture.c` covers the limits.
- Any other program that asks for 1024 textures (Quake 3's high detail
  setting, for instance) is affected by the same cap. Not checked which
  ones.
