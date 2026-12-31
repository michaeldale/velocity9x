# Volume textures without a pixel shader are not drawn, on every card but Gen3

Date: 2026-12-30. Status: open, cause not looked into, no fix tried. The
HD 4600, the Carrizo and VMware have offered volumes since 1.6.0 to 1.10.0; on the
HD 5000 to HD 7000 and the HD 2500 volumes themselves are new in 1.14.0.

V9XD9's rows `Volume9Stage` and `Volume9Dynamic`, new this day, draw a volume texture
on fixed-function stage 0. On `e4467f5d8` all four pixels of each are the blue the
target was cleared to, so nothing was drawn, on:

| Card | Package |
|---|---|
| HD 5450, HD 7570 | `ati` |
| HP t630 (Carrizo) | `ati` |
| HD 4600, HD 2500 | `intel-gma` |
| VMware | `vm` |

LockBox answers a slice pitch there, and the same volumes draw right under a pixel
shader (`Volume9`). The GMA 950 passes both rows since
[its own fault](2026-12-30-gen3-volume-textures-show-one-slice.md) was fixed: the core
now gives such a stage to the stages' own program where an engine sets
`V9X_D3D_DX9_VOLUME_STAGES`. Whether the other engines' `draw_shader` samples a volume
was not read. No game is known to draw this way.

[Reports](../probe/1.14.0-release-checks-2026-12-30/).

## More cards, 2026-12-31

dispbench 05e7114, 640x480 at 16 bits, runs of 2026-12-31 under its `docs/results`.

dispbench's C5 has it too: 18 volume cases with nothing drawn through DirectX 9 on each of
the t630, HD 4600 and VMware, in A8R8G8B8, X8R8G8B8, R5G6B5, A1R5G5B5, A4R4G4B4 and L16.
