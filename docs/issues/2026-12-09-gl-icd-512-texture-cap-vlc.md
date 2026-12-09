# OpenGL ICD: textures above 512 are refused, so VLC's OpenGL output is blank

Date: 2026-12-09. Status: fixed in source 2026-12-09 (below); VLC plays on the
netbook; Avon's HD 2500 not run.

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

## The fix (2026-12-09)

- `V9X_GL_TEXTURE_SIZE_MAX` is now 1024 and `V9X_GL_TEXTURE_LEVELS` 11.
  `GL_MAX_TEXTURE_SIZE` reports 1024; 2048 and level 11 are refused.
- The hardware texture path takes the image as it is, up to the engine's
  `hw_texture_size_max`. Every engine with a limit of 1024 or more takes
  at least 12 levels (eg, r6, i9xx, hsw, nv50, vi).
- A draw that falls to the CPU path calls `v9x_gl_tex_fit_cpu`, which
  copies the levels to scratch and fits them to
  `V9X_GL_TEXTURE_CPU_MAX` (512): it drops the top of a chain, or
  box-filters a single level to half. The render interface stays at 10
  levels and unchanged, and the described array is left whole for the
  next draw. The T&L path already refuses CPU textures.
- Host tests: `test_1024_and_cpu_fit` (1024x512 accepted, 2048
  refused, single level and 11-level chain fitted to 512 and 10 levels,
  a 512 texture untouched); the limits in `test_gl_texture.c` and
  `test_gl_get.c` moved to 1024. `run-checks.ps1` passed.
- Netbook, only the ICD replaced (`V9XGL.DLL` SHA-256 `121D7BB4...`, build
  `18140a45-dirty`, over the released 1.4.1 file `3C0538F1...`): the
  640x360 clip plays. The log shows no 0501 or 0502 errors; the texture
  is made on the hardware path (`hwtex creates=1 upload-kb=1024`,
  `hw=108/216`, 0 refused); screenshot `netbook-vlc-640-fixed.png`.
  The release probes, run on the same install with nothing else changed,
  passed 7 of 7, V9XGLP and V9XGLIDP among them.
- Not run: Avon's HD 2500, a program that draws a 1024 texture through
  the CPU path (an engine without hardware textures), Quake 3 at high
  detail.
