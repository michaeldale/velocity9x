# Minecraft 1.0 on an HD 2500: INVALID_OPERATION every frame from a glCopyTexSubImage2D stub

Date: 2026-12-03. Status: **fixed on branch `gl-error-log`, measured on
the reporter's machine.**

Report V9X-SEW31Q from M-KCC008 (remote help; the 9500 GT removed the
day before, so its Ivy Bridge HD 2500 `8086:0152` drives the display),
on released 1.1.0: "minecraft in hd 2500 playable but throws a lot of
opengl error". The game is Minecraft 1.0 from the Minecraft9xLauncher
(Java, LWJGL), `C:\Minecraft9xLauncher\resources\versions\1.0`.

## Seen

Minecraft 1.0 run through the agent (`java.exe` with the launch
profile's arguments, stdout captured, 100 s) prints, after every frame
at its title screen, `########## GL ERROR ########## @ Post render
1282: Invalid operation` (3,638 in one run). V9XGL.LOG recorded no
refused draws and did not record GL errors at all.

## Finding the command

`ed5a877a` makes the ICD log each GL error with the command that raised
it: `v9x_gl_state_error` calls an optional hook (null in the host
tests), and the census forwarder remembers the last slot. After the
reporter's machine took main's intel-gma set (boot 51, release probes
passing), the log said `gl-error 0502 in glBindTexture`, with the eight
commands before it (glMatrixMode, glPopMatrix, glDepthMask, glEnable...)
showing the Begin/End state clear, so glBindTexture could not have
raised it. The cause was a call the census does not wrap: the same log
had `stub first-call slot=326 glCopyTexSubImage2D`. That entry was an
unimplemented stub, which records INVALID_OPERATION and does nothing.
Minecraft copies the frame into a texture after binding it, every frame
(the title screen's blurred background).

## The fix

- `glCopyTexImage2D` and `glCopyTexSubImage2D` implemented in the ICD:
  the rectangle read as `glReadPixels` reads it, as RGBA bytes, then
  specified through the `glTexImage2D` / `glTexSubImage2D` paths, the
  application's pack and unpack state set aside for the copy.
- A stub call now names itself in the error log, so its error is not
  laid on the command before it.

## Measured (M-KCC008, HD 2500, boot 54)

That boot runs main's intel-gma set with this branch's V9XGL.DLL
swapped by WININIT and hash-checked. Minecraft 1.0, 100 s: no GL ERROR
line on stdout; V9XGL.LOG has no `gl-error` line and no stub call for
the process (`stubs=0`), and 7,855 partial texture uploads, the copies.
The title screen draws with its blurred background (agent screenshot,
not committed: the game's art). V9XGLP PASS (Lit differ, as before).

## Not checked

- A world loaded and played; only the title screen ran.
- glCopyTexImage2D was not exercised by anything here.
- No probe checks either copy's pixels.
