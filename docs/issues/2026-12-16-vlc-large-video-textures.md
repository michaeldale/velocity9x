# VLC's OpenGL output was blank above 1024 pixels, and slow below it

Filed 2026-12-16 from
[GitHub issue 69](https://github.com/michaeldale/velocity9x/issues/69). Fixed in
source 2026-12-17; not run on the reporter's HD 2500. Follows
[the 512 limit](2026-12-09-gl-icd-512-texture-cap-vlc.md), the same fault one
step down.

## Report

Avon1, HD 2500, VLC 1.0 under KernelEx: "it can't play large > 720p mp4 clips.
Throws OPENGL errors". Their log, build `bb9dace6-dirty`: `0501 in
glTexImage2D`, then `0502 in glTexSubImage2D` for every frame, 1,870 in two
sessions, and nothing drawn textured.

VLC rounds a video up to a power of two and does not read
`GL_MAX_TEXTURE_SIZE`: 2048x1024 for 720p, 2048x2048 for 1080p, 4096x4096 for
4K. The ICD refused anything over 1024.

## The limit

- The ICD accepts up to 4096 (Michael: go high enough for 4K), thirteen levels.
- A card's own largest texture comes from the render interface, and an image
  past it is drawn reduced. So a card whose limit rises later needs no change
  in the ICD.
- `GL_MAX_TEXTURE_SIZE`, the cube query and the proxy now answer with the
  card's limit. They said 1024 on every card, the ones that stop at 512
  included.
- The ICD takes an image past what it reports. The specification would have it
  refused, which is what left VLC blank.

## The speed

With the limit raised, each 720p frame took 39 ms to convert on an i5-4570, and
each 1080p frame 90. The loop worked out every pixel's address and divided
three or four times for its fields. Rows of 8-bit RGB, BGR, RGBA and BGRA now
go by table. A host test holds them to the general path for every byte value.

VLC 0.8.6i, `-V opengl`, MPEG-2 test clips at 25 frames a second, over the ten
seconds of the ICD's own log:

| Machine | Clip | Conversion before | After | Frames shown before | After |
|---|---|---|---|---|---|
| i5-4570, HD 4600 | 1280x720 | 39 ms | 1.9 ms | 207 | 246 |
| | 1920x1080 | 90 ms | 4.2 ms | 90 | 245 |
| | 3840x2160 | 385 ms | 16 ms | 20 | 142 |
| Netbook, GMA 950 | 1280x720 | not run | 13 ms | - | 185 |
| | 1920x1080 | not run | 30 ms | - | 58 |

The table path serves every program that uploads 8-bit textures, not VLC alone.

Both machines: every release probe passes (boots 517 and 435).
`GL_MAX_TEXTURE_SIZE` reads 4096 and 2048. The HD 4600's `TnlResult=differ` is
the same 1,800 pixels as in each check since 2026-12-11.

## VLC faults when it is closed

Closing VLC 0.8.6i during OpenGL playback ends in an invalid page fault in
`KERNEL32.DLL` at `0177:bff7b9a6`, on freed memory: 2 of 2 with this change and
2 of 2 with the ICD from before it, 0 of 2 with `-V wingdi`. The ICD's log is
complete by then. Whose fault it is was not worked out.

## Not covered

- The HD 2500, VLC 1.0 and KernelEx.
- A 4096 image on a card that stops at 2048: host tests only.
- A draw by the CPU path is still reduced to 512.

## On the reporter's PC (2026-12-17)

M-KCC008 (HD 2500, boot 96) has this ICD, `7840EF24...`, copied over the one in
place without a restart: the render interface is unchanged, and nothing had it
loaded. The old file is `C:\V9XDIAG\V9XGLOLD.DLL`. Not tried there yet; asked on
the issue.
