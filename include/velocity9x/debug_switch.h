/*
 * The user's switch for debug output (GitHub issue 48):
 *
 *   SYSTEM.INI
 *   [Velocity9x]
 *   DebugOutput=0
 *
 * With it the driver writes no debug file and sends nothing to COM1. No key,
 * or any other number, leaves both on, because those files are how a fault on
 * somebody else's machine gets diagnosed. Each part reads the key once, so a
 * change takes effect at the next start of Windows.
 *
 * Still written with it off, because the driver or its settings page reads
 * them back, each a few KiB at the most and rewritten in place:
 *
 *   V9XBOOT.INI, V9XHW.INI, V9XMODES.INI   the card, its modes and the last
 *                                          start, shown on the settings page
 *   V9XN5CLK.INI                           a GeForce's clocks, shown there
 *   INTELARM.TXT                           a development build's one-shot arm
 *
 * And what somebody asks for by running a tool: V9XTRACE.EXE's snapshots and
 * frame grabs, V9XSYNC.INI, a sent report's record.
 *
 * Four readers, one key: src\display16\debug16.c, V9XMINI.VXD's loader.asm
 * (its own spelling, checked by scripts\check-tree.ps1), the HAL's
 * ddhal_core.c, and v9x_debug_output_read below for OpenGL, Glide and 3DCIF.
 */
#ifndef VELOCITY9X_DEBUG_SWITCH_H
#define VELOCITY9X_DEBUG_SWITCH_H

#define V9X_DEBUG_INI     "SYSTEM.INI"
#define V9X_DEBUG_SECTION "Velocity9x"
#define V9X_DEBUG_KEY     "DebugOutput"
#define V9X_DEBUG_DEFAULT 1

/* The 32-bit read, for a file that has included <windows.h>. */
#define V9X_DEBUG_OUTPUT_READ() \
    (GetPrivateProfileIntA(V9X_DEBUG_SECTION, V9X_DEBUG_KEY, \
                           V9X_DEBUG_DEFAULT, V9X_DEBUG_INI) != 0u)

#endif
