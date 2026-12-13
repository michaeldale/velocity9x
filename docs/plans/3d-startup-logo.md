# Velocity9x 3D startup logo

2026-12-13. Built for Glide 2 and 3. The scene passed host checks.
Playback still needs a Windows 98 run. The watermark is planned.

[Host preview from the C triangle list](../../logo/splash/glide-3d.mp4) ·
[Original concept animation](../../logo/splash/velocity9x.mp4)

![Two-second scene, looping for review](../../logo/splash/glide-3d.gif)

## First release

The silent full-screen splash is off by default. When enabled it plays
as the game opens Glide in exclusive mode. A black field fills the screen
at the game's resolution and the mark keeps its proportions on wide displays.

The [concept's leading 9](../../logo/velocity9x-logo-concept.png) turns
from edge-on, with a bevel and a copper side wall. Silver, teal and purple
trails catch up behind it. A highlight crosses the face, catches the upper
tip, then the mark holds and fades to black at two seconds. Only the preview
loops.

The [Glide 2 window-open code](https://sources.debian.org/src/glide/2002.04.10ds1-12/glide2x/cvg/glide/src/gsst.c/)
calls a splash at the end of setup and sets a flag to suppress repeats.
The [Glide 3 reference, grEnable, p. 73](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_3.0_199806.pdf#page=73)
also documents a separate optional per-frame logo, `GR_SHAMELESS_PLUG`.
I couldn't verify an equivalent driver switch in the published
[PowerVR Series 1 source](https://github.com/powervr-graphics/PowerVR-Series1).

## Real-time 3D implementation

The [1999 Windows splash](https://michidk.github.io/redguard-preservation/formats/GLIDE-SPLASH-DLL.html)
stores geometry and animation commands. The older [shield animation](https://michidk.github.io/redguard-preservation/formats/GLIDE-SPLASH.html)
uses mesh transforms. Velocity9x builds its own mesh directly from the
leading 9. The earlier [offline study](../../logo/splash/render.mjs)
measured 708,378 bytes for 60 indexed frames plus palette and offsets.
No image, animation file or codec is shipped for the 3D splash.

- **Setting.** In Display Properties, tick **Glide startup logo** on
  **Velocity9x Advanced**, then Apply. The [property sheet](../../tools/diag/settings_propsheet.c)
  writes `StartupLogo=1` to `[Velocity9x]` in `SYSTEM.INI`. Unticking removes
  the key. Missing and invalid values leave the feature off. The next Glide
  game picks it up without rebooting. A package without the wrappers omits
  the control.
- **Trigger.** Both wrappers reach [v9x_glide_device_open](../../src/glide/glide_surface.c)
  after choosing a resolution. The splash runs after exclusive mode, colour
  buffers, render interface and 555/565 checks succeed. The window must
  have foreground focus. Skip the Glide diagnostic and leave the public
  `grSplash` export alone. One attempt per loaded wrapper prevents a repeat
  on mode changes. A DLL reload or a game using both DLLs can play it again.
- **Scene.** [glide_splash.c](../../src/glide/glide_splash.c) rotates the
  extruded 9 around its vertical axis. The CPU projects the vertices and
  computes colours. The same render interface as Glide games draws the
  untextured, Gouraud-shaded triangles. Geometry draws in order, starting
  with a black quad, so the scene needs no depth surface. One temporary
  vertex list of about 12 KiB splits into batches of at most 64 triangles.
  The elapsed clock drives the turn, trails, glint and fade at up to 60 fps.
  A slow frame advances to the current pose.
- **Exit.** Escape skips playback. On a normal finish or skip, present
  black through the entire flip chain, including the extra buffer. Stop
  on focus loss, draw refusal, lost surfaces or a busy flip past the wait
  limit. These early exits can leave a buffer uncleared. Keep the game's
  Glide state, swap count and capture path separate. The Glide log records
  the number of animation frames, elapsed time and presentation status.

## Wider coverage and watermark

Next evaluate [OpenGL presentation](../../src/opengl/gl_surface.c). The ICD
uses a clipped blit with normal cooperative level. Require a visible,
foreground, screen-filling game drawable and preserve the first game frame.
Skip windowed tools and video. Direct3D needs evidence of an active 3D
target associated with the exclusive primary chain. A generic
[DirectDraw flip](../../src/display32/ddhal_core.c) also serves 2D games and
menus. Avoid delaying that callback. For [3DCIF](../../src/cif/cif_dll.c)
the application owns the flip. Defer playback where no safe presentation
point exists.

Give the watermark its own checkbox, off by default, so either feature can
be used alone or both together. Prototype it on a presentation copy with a
static orange 9, about 32 pixels high at 640 × 480, 30% opacity and an
8-pixel inset. Let the user move it to another corner to clear the HUD.
Exclude the trails at that size. Never accumulate blends on reused buffers
or change game readbacks. Glide flips the game's surfaces directly, so
first measure the cost of a separate copy and skip paths without a safe
destination. Keep all watermark work out of the disabled path.

## Checks before shipping

- [Host tests](../../tests/host/test_glide_splash.c) sample every millisecond
  at 320 × 200, 640 × 480, 1280 × 1024 and 1920 × 1080. They check bounds,
  depth, rotation, colours, the black endpoints and a multi-batch frame.
  The preview uses a host rasterizer. Actual driver timing and appearance
  still need a Windows 98 run.
- In Windows 98, try Need for Speed II SE (Glide 2) and Diablo II (Glide 3).
  Compare off/on opens, a second open in the same process, a new launch,
  Escape, Alt-Tab, failed open and missing or invalid settings. Test 555 and 565,
  low resolutions, 640 × 480 and a wide mode where supported.
- Record time to first game frame, dropped frames, peak scratch memory and
  the first few game frames for stale pixels or flicker. Verify a 2D game
  and an unmodified vendor Glide install show nothing. Check watermark
  frame times, retained buffers, HUD clearance and readbacks separately.
