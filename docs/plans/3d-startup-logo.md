# Velocity9x 3D startup logo

2026-12-13. Built for Glide 2 and 3, Direct3D and OpenGL. Host checks passed.
First Windows 98 runs the same day ([record](../decisions/2026-12-13-startup-logo-first-runs.md)):
plays in Direct3D and OpenGL on the HD 4600 and in Glide 2 on the GMA 950.
Glide 3, Escape and Alt-Tab are not yet run. The watermark is planned.

[Host preview from the C triangle list](../../logo/splash/glide-3d.mp4) ·
[Original concept animation](../../logo/splash/velocity9x.mp4)

![Two-second scene, looping for review](../../logo/splash/glide-3d.gif)

## First release

The silent full-screen splash is off by default. Enable **3D startup logo**
in **Display Properties → Velocity9x Advanced**, click Apply and launch
a full-screen game. A black field fills the screen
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

The [property sheet](../../tools/diag/settings_propsheet.c) writes
`StartupLogo=1` to `[Velocity9x]` in `SYSTEM.INI`. Clearing the checkbox
removes the key. Missing and invalid values leave the feature off. Existing
Glide opt-ins also enable Direct3D and OpenGL. The setting works without a
reboot and appears even on packages that leave vendor Glide in place.

The [shared scene](../../src/common/startup_logo.c) rotates the extruded
9 around its vertical axis. The CPU projects the vertices and computes
colours. The driver draws untextured, Gouraud-shaded triangles in order,
starting with a black quad. The scene needs about 14 KiB of vertex and
projection storage and no depth surface. Each batch contains at most
64 triangles. Elapsed time determines the pose so slow frames skip ahead.

## When the logo plays

- **Glide 2 and 3** each try once per loaded wrapper after
  [opening an exclusive device](../../src/glide/glide_surface.c) with
  foreground focus and 555 or 565 buffers. Escape skips the animation.
  On completion or skip, the wrapper clears the flip chain to black.
  The public `grSplash` export is unchanged.
- **OpenGL** waits for the first [SwapBuffers](../../src/opengl/gl_surface.c)
  after a successful back-buffer draw in a visible foreground window that
  fills the screen. This includes borderless windows. Clear-only frames
  and smaller windows leave playback pending. A private video surface
  feeds the window's clipper at up to 60 fps. Escape, loss of focus or
  rendering failure ends playback early. The normal swap then presents the
  game's original frame. The ICD tries once per device open.
- **Direct3D** requires a [live context](../../src/display32/d3d/d3d_core.c)
  belonging to the caller and targeting the exclusive full-screen back
  buffer. On a [primary flip](../../src/display32/ddhal_core.c), the HAL
  displays one pose from a pair of temporary video pages. It leaves the
  game's buffers intact and avoids a playback loop under the Win16 mutex.
  The game continues underneath. If flips pause, the last pose stays on
  screen until another flip or return to GDI. The first flip at or after
  two seconds shows the current game frame. There is no Escape handler in
  the HAL. It remembers the last process ID to avoid replay on mode changes.
  Windowed, blit-only, nonblocking and ordinary 2D DirectDraw presentations
  bypass the splash. Missing scanout support or insufficient video memory
  also skips playback.

Each API tracks its own attempt. A game that switches APIs could show the
scene again. [3DCIF](../../src/cif/cif_dll.c) leaves presentation to the
application and has no startup hook.

## Planned watermark

Give the watermark its own checkbox, off by default, so either feature can
be used alone or both together. Prototype it on a presentation copy with a
static orange 9, about 32 pixels high at 640 × 480, 30% opacity and an
8-pixel inset. Let the user move it to another corner to clear the HUD.
Exclude the trails at that size. Never accumulate blends on reused buffers
or change game readbacks. Glide flips the game's surfaces directly, so
first measure the cost of a separate copy and skip paths without a safe
destination. Keep all watermark work out of the disabled path.

## Checks before shipping

- [Host tests](../../tests/host/test_startup_logo.c) sample every millisecond
  at 320 × 200, 640 × 480, 1280 × 1024 and 1920 × 1080. They check bounds,
  depth, rotation, colours, the black endpoints and multi-batch submission,
  surface and raw targets, and early exit when a batch fails.
  The preview uses a host rasterizer. Actual driver timing and appearance
  still need a Windows 98 run.
- In Windows 98, try Need for Speed II SE (Glide 2) and Diablo II (Glide 3).
  Compare off/on opens, a second open in the same process, a new launch,
  Escape, Alt-Tab, failed open and missing or invalid settings. Test 555 and 565,
  low resolutions, 640 × 480 and a wide mode where supported.
- For OpenGL, test windowed-to-full-screen transitions, clear-only swaps,
  Escape, Alt-Tab and first-frame preservation. For Direct3D, test double
  and triple buffering, a paused menu, insufficient video memory, repeated
  flips, mode changes and exit to GDI during playback. Verify temporary
  pages are released only after scanout moves off them.
- Record time to first game frame, dropped frames, peak scratch memory and
  the first few game frames for stale pixels or flicker. Verify a 2D game
  and an unmodified vendor Glide install show nothing. Check watermark
  frame times, retained buffers, HUD clearance and readbacks separately.
