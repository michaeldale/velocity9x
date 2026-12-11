# The Doom 3 demo in game on the HD 4600, through the ICD

Date: 2026-12-11. Step 4 of
[`docs/plans/opengl-doom3-arb-path.md`](../plans/opengl-doom3-arb-path.md),
and the start of step 5.

## What changed

`GL_EXTENSIONS` offers `GL_ARB_texture_cube_map`,
`GL_ARB_texture_env_combine` and `GL_ARB_texture_env_dot3` where the
engine has two units and describe's `shader_stages` is non-zero (the
HD 4600 today; the GCN engines by the same rule, unrun). They need no
entry points. `GL_ARB_texture_env_add` is left out: GL_ADD as a GL 1.1
mode is not taken.

## Measured on the i5-4570

Whole intel-gma set by `run-release-checks.ps1` (boot 482): every probe
passes; V9XGLP reports the new string and `ShaderResult=PASS`
([record](../probe/hd4600-doom3-extensions-2026-12-11/release-checks.md)).

Doom 3 demo (`DOOM3Q.EXE`, desktop 1024x768x32, windowed `r_mode 3`,
`r_shadows 0`):

- The log ([menu run](../probe/hd4600-doom3-extensions-2026-12-11/doom3-qconsole-run1.log)):
  `...PIXELFORMAT 4 selected`, then `...using GL_ARB_multitexture`,
  `_texture_env_combine`, `_texture_cube_map`, `_texture_env_dot3`,
  and `using ARB renderSystem`. The main menu draws
  ([screen](../probe/hd4600-doom3-extensions-2026-12-11/doom3-menu.png)).
  Clicks on it did nothing (the agent's mouse input; DirectInput, not
  established), so the map was started from the command line.
- `+map game/demo_mars_city1`: in game, "Mars City Hangar", the HUD at
  health 100, lit geometry
  ([screen](../probe/hd4600-doom3-extensions-2026-12-11/doom3-mars-city-hangar.png),
  [log](../probe/hd4600-doom3-extensions-2026-12-11/doom3-qconsole-map.log)).
  By eye the picture is dark and many surfaces show a fine striped
  pattern; no reference was compared, and the cause is not known (the
  16-bit texture copies' precision for normal maps, unit 1's
  per-vertex projective divide in the light pass, and the textures
  dropped for room below are candidates, none tested).
- V9XGL.LOG for that process: shader draw 358,527 batches, 11,007,069
  triangles; 1,927 unmapped and 5,303 declined (drawn the ordinary
  way); 352,411 batches with the stencil test on; hardware texture
  copies 922 made, 273 failed for room and 272 evicted; one draw failed
  (r4).
- Doom 3's own warnings: "vertex array range in virtual memory (SLOW)",
  "SetDeviceGammaRamp failed", and demo content ones (missing AAS
  files, BFG defs).

## Not done

- No frame rate or timedemo; no comparison with a reference picture.
- What the 1,927 unmapped and 5,303 declined batches were.
- Shadows (`r_shadows 1`), fullscreen, sound, input.
