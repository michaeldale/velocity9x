# HD 4600: source colour keys, tested in the pixel kernel

Date: 2026-12-27
Machine: i5-4570, HD 4600 `8086:0412`, boots 626 (before) and 627 (after).
Builds: 1.12.0 `79c37149` before, `hswkey2` after (this commit's source,
built from a dirty tree).
Issue: [HD 4600 refuses every colour-keyed draw](../issues/2026-12-27-hd4600-incoming-colour-keyed-draws-refused.md).

## The change

A draw whose first texture carries a source key was refused. Its pixel
kernel now compares the sampled texel with the key and drops the pixel when
red, green and blue are all within half a step of a green field, the rule
the Evergreen path uses (`v9x_eg_key_test`). Alpha is not compared, so
1555, 4444 and 8888 textures need no rewriting.

- Haswell drops the pixel by predicating the final render-target write, as
  its pixel-shader kernels do. Ivy Bridge and Sandy Bridge put the result in
  the write header's pixel mask, as `hsw_ps11.c` does.
- The sampler's chroma key, which Gen4 uses, was not used: the kernel test
  is host-tested by running its instructions, and is the same on all three
  generations.
- A filtered texel that blends the key with another colour is kept, as on
  the Radeons, so a key-coloured fringe is possible with linear filtering.
- The kernel table's signature grew from 4 to 5 words, the fifth being the
  key. A keyed one-texture kernel uses the slot of its two-texture
  counterpart, so a scene that alternates keyed and plain draws does not
  rewrite a kernel each time.
- A batch of several hardware-transformed segments that would need two
  different kernels in one slot is now declined and drawn one at a time.
  General combines and fog colours had the same hazard before; read from the
  code, not seen.
- `D3DPTEXTURECAPS_TRANSPARENCY` is now claimed on Haswell only.

## Measured

V9XD32 T20: a 2x2-block texture, key green, over grey.

| Point | 1.12.0 | After | Expected |
|---|---|---|---|
| red block | `808080` | `FF0000` | `FF0000` |
| keyed block | `808080` | `808080` | `808080` |
| blue block | `808080` | `0000FF` | `0000FF` |
| white block | `808080` | `FFFFFF` | `FFFFFF` |

| Counter | 1.12.0, one run | After, six runs |
|---|---|---|
| `D3dColorKeySets` | 1 | 6 |
| `D3dColorKeyDraws` | 0 (not counted then) | 6 |
| `M64Policy07` (key refused) | 1 | 0 |
| `M64Policy04` | 2 | 12, the same 2 a run |

V9XD32's verdict had been PASS with the draw missing, because the row counts
only on a device that claims the capability. It counts now.

No regression: V9XD32 on DDI 5, 6, 7 and default, V9XGLP, V9XGLIDP,
V9XWPRS and V9XFBCMP pass, V9XR3DP completes, and V9XD9 passes 158 of 158 with all
1,123 report lines the same as on 1.12.0. A first V9XD9 run said FAIL on
`Sm3Temps` and `Sm3Long`: that was an old copy of the probe on the PC with
older pass rules; its pixels were the same.

Reports: [hsw-colour-key-2026-12-27](../probe/hsw-colour-key-2026-12-27/).

## Not covered

- **Incoming itself was not run**: there is no copy here.
- Ivy Bridge and Sandy Bridge draw keyed textures with this too, and no such
  machine has run it. They do not claim the capability.
- A key on the second texture is still refused.
- Sandy Bridge: modulate with specular, fog and a key does not fit a kernel
  slot and stays refused.

## Checks

Host tests, written first and failing against stubs; the full gate with all
nine packages.
