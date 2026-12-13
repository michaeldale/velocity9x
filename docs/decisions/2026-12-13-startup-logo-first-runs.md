# 3D startup logo: plays in Direct3D and OpenGL on the HD 4600 and in Glide 2 on the GMA 950; the game carries on after it in D3D and GL

Date: 2026-12-13

First Windows 98 runs of [the 3D startup logo](../plans/3d-startup-logo.md)
(branch `splash-3d`: the two splash commits from `codex/glide-3d-splash`
on today's main, plus a settings-page fix). Off by default; turned on for
these runs with `StartupLogo=1` in `[Velocity9x]` and put back off after.
Evidence: [startup-logo-2026-12-13/](../probe/startup-logo-2026-12-13/).

## Gates and installs

`run-checks.ps1` passed on the branch, before and after the settings-page
fix. The release runner installed the intel-gma package on the HD 4600
(i5-4570, boot 496) and the GMA 950 netbook. All probe runs exit 0 with
the logo off (9 of 9 and 7 of 7). The probes are on the logo's exclusion
list either way.

## Direct3D, HD 4600

DB3D (full-screen, exclusive, 640x480x16) with V9XTRACE's flip grab armed
at every 12th flip, ten frames:
[contact sheet](../probe/startup-logo-2026-12-13/hd4600-d3d-flip-grabs.png).
Grabs 0-5 are the logo: the 9 edge-on, turning to face, the trails, the
highlight on the face. Grabs 6-9 are DB3D's own fill frames. DB3D
completed and exited 0.

## OpenGL, HD 4600

Quake 3 demo, `+set r_fullscreen 1 +set r_mode 3`: V9XGL.LOG
`startup logo: frames=113 ms=2000` (56 a second, every draw, finish and
blit accepted), then the main menu, which rendered normally. A screenshot
burst every 2 s caught one all-black frame between the desktop and the
menu, too coarse to show the mark itself.

## Glide 2, GMA 950

NFS II SE with the branch's GLIDE2X.DLL in its folder (the old one kept
as GLIDE2X.OLD): V9XGLIDE.LOG `device: open 640x480 buffers=3`, target
565, then `startup logo: frames=103 ms=2065 ok=1`. The game then stopped
with "MOVIE FILE NOT FOUND": its disc image mounted as E: this boot, not
the D: it was installed from. So the game's own Glide frames after the
logo were not seen; the black frames the wrapper rotates through the
chain were presented without a refusal (`ok=1`).

## Not covered

Glide 3 (Diablo II and Rollcage live on A8U4I5); Escape and Alt-Tab during
playback; triple buffering, paused flips and return to GDI mid-logo in
Direct3D; 555 targets; any engine but Gen7.5 and Gen3; time to first game
frame.
