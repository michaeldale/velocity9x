# Flight Simulator 98 under Direct3D on the HD 4000: black sky, untextured buildings

Date: 2026-12-04. Status: **open; reported with two screenshots, not
investigated.**

## Seen

Roman (remote help M-P2BQPT, desktop Ivy Bridge HD 4000 `8086:0162`,
`intel-gma` 1.3.0 `98d7ac50`), in `v9x_issues.doc`, 2026-12-04, with two
1024x768 screenshots (the game maximised in a window, since a
full-screen screenshot came out black; he says full screen looks the
same):

- Without 3D acceleration: blue sky with clouds, textured buildings and
  ground.
- With Direct3D acceleration: the sky is black, buildings are flat
  white or grey blocks, the ground is plain green and grey. The cockpit
  panel (2D) is unchanged.

The screenshots are not committed (the owner's); they are in the
session scratchpad only.

## Reading

Every 3D surface lost its texture and the sky did not draw at all.
That fits textures the driver refuses or never receives (a texture
format FS98 asks for that the Gen7 path does not offer, or a texture
upload path it does not take), with the sky drawn as a textured
background. Nothing has been read on the machine yet.

## Next

On M-P2BQPT: run FS98 with Direct3D and read `V9XTRACE.INI`'s texture
refusal counters and `V9XSNAP.INI`, and the texture formats FS98
enumerates. Check whether other engines (GMA 950, Radeon) draw it
correctly.
