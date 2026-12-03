# R7 250 in the i5-4570: a full 3DMark 2001 SE run after the viewport clip

Date: 2026-12-04

Status: a regression check of the viewport cut (950b01ec's
predecessors 28a96e46 and 06e3ddc4: every Direct3D draw cut to its
viewport; shader points and lines), which until now had run only
Advanced Pixel Shader and the release probes. Recorded, not compared
(no 3DMark performance chasing).

Machine: W9QI5A83, i5-4570, Radeon R7 250 (Oland XT `1002:6610`), boot
336, main's ati set from the shader points-and-lines build
(`0f92d53e-dirty`; the OpenGL changes since do not touch Direct3D).
1024x768x32, compressed textures, D3D software T&L, `VSync=0` in
SYSTEM.INI (vsync off: diagnostic, not Michael's playing setting).
`V9XTRACE -grab:2500x10` armed: three grabs, each stalling one flip.

## Result

The default benchmark, all 21 tests including the four Pro ones,
completed: **2537 3DMarks**.

| Test | Result |
|---|---|
| Car Chase low / high | 24.0 / 16.2 fps |
| Dragothic low / high | 28.3 / 12.3 fps |
| Lobby low / high | 51.2 / 29.1 fps |
| Nature | 17.5 fps |
| Fill rate single / multi | 599.4 / 1502.4 MTexels/s |
| High polygon 1 / 8 lights | 1.0 / 1.0 MTriangles/s |
| Environment / DOT3 bump | 12.4 / 11.9 fps |
| Vertex / Pixel / Advanced Pixel Shader | 15.7 / 57.7 / 4.3 fps |
| Point sprites | 0.5 MSprites/s |

## Counters after it

- `EngineIdleTimeouts=0`: no CP stall (the Oland's 2026-11-17 runs had
  one).
- Every `M64Policy` refusal 0, every `D3dTextureRefused*` 0,
  `Ps11KernelsRefused=0`, `DpRefused*` 0, `BatchesEngineRefused=0`.
- `V9XPS.LOG` ps-summary: no shader draw dropped in any context.
- The three grabs (flips 2,500, 5,000 and 7,500 of 9,185: Lobby and a
  feature test) draw as expected by eye. Not committed: 3DMark's art.

## Not covered

- Vsync on, which is how Michael plays; the score is not comparable
  with vsync-on runs.
- Other engines: only the SI path ran this.
