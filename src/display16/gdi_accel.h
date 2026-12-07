/*
 * GDI acceleration: the interface the rest of the 16-bit driver needs.
 *
 * The implementation is src\display16\gdi_accel.c, which links into every
 * family. Only the two S3 engines have primitives there, so for every other
 * family the decline path in that file is not scaffolding, it is the
 * shipping code. Everything here is written with that in mind: nothing
 * costs a family without an engine more than one flag test.
 *
 * See docs\plans\gdi-acceleration.md and
 * docs\plans\gdi-accel-000-and-harness.md.
 */
#ifndef VELOCITY9X_GDI_ACCEL_H
#define VELOCITY9X_GDI_ACCEL_H

/*
 * Pending engine work that the CPU must not cross.
 *
 * Read by the two deBeginAccess entries in runtime.asm as their fast-path
 * test, so it is a WORD and it lives in DGROUP. Non-zero means the engine has
 * been given a command that may not have completed.
 */
extern WORD v9x_gdi_engine_dirty;

/*
 * Session-long poison latch. Set when a bounded engine wait expires, and
 * never cleared except by a reboot: every later operation declines at the
 * first gate, so the desktop keeps rendering through the DIB Engine.
 *
 * In DGROUP rather than in the PDEVICE because ReEnable rebuilds the PDEVICE
 * in place on a live mode switch, and the latch is required to survive one.
 */
extern WORD v9x_gdi_poisoned;

/* Read the SYSTEM.INI keys and clamp them by what this chip's engine can do.
 * Called once per Enable, from v9x_build_pdevice. */
void v9x_gdi_accel_configure(void);

/* Flush a deferred poison report. The bounded waits run at interrupt time on
 * a software-cursor draw, where WritePrivateProfileString and the serial port
 * are both forbidden, so reporting is deferred to whichever comes first: the
 * next BitBlt, or Disable. */
void v9x_gdi_accel_flush_report(void);

/*
 * Effective acceleration state, for the Acceleration= diagnostics key.
 * Returns a static string; never null.
 */
const char *v9x_gdi_accel_state_text(void);

/*
 * The chip's engine capability bits as its descriptor reported them at this
 * Enable, as eight hex digits, for the EngineCaps= diagnostics key. Returns a
 * static string; never null. 00000000 for a chip with no descriptor.
 */
const char *v9x_gdi_accel_engine_caps_text(void);

/* Non-zero: another client owns the engine (3dfx Glide's exclusive), so
 * drain GDI's pending work and decline every primitive. Zero: give it
 * back. */
void v9x_gdi_accel_hold(WORD held);

/* V9X_GDIGETSTATS. Non-zero when the block was filled in. */
WORD v9x_gdi_accel_stats(void FAR *output);

/* V9X_GDIFAULTINJECT. Arms `count` forced bounded-wait timeouts. */
WORD v9x_gdi_accel_fault_inject(DWORD count);

/* V9X_GDITEXTDUMP. Non-zero when the block was filled in. */
WORD v9x_gdi_accel_text_dump(void FAR *output);

/* V9X_GDITEXTPROBE. Arms `count` text calls to take the engine path with
 * GdiAccelText off. */
WORD v9x_gdi_accel_text_probe(DWORD count);

/*
 * One realized string bitmap, as DIB_ExtTextOutExt hands it to the driver and
 * as the Trio64 primitive wants it: rows of width_bytes, contiguous, leftmost
 * pixel in the top bit of each byte, inside one selector. The clip is
 * inclusive and already in engine coordinates - the surface's base rows are
 * folded into y and into the two vertical clip edges alike. Here rather than
 * in gdi_accel.c since the FX 5200's text, in gdi_nv34.c, reads it too.
 */
typedef struct v9x_gdi_text_op {
    WORD source_selector;
    WORD source_offset;
    WORD width_bytes;
    WORD height;
    WORD x;
    WORD y;
    WORD clip_left;
    WORD clip_top;
    WORD clip_right;
    WORD clip_bottom;
    DWORD foreground;
    DWORD background;
    WORD transparent;
    /* The ViRGE addresses a surface by base and stride rather than folding
     * rows into y, so it carries these; the Trio64 ignores them and reads its
     * fold from y and the clip. */
    DWORD base;
    DWORD pitch;
    WORD bytes_per_pixel;
} V9X_GDI_TEXT_OP;

#endif /* VELOCITY9X_GDI_ACCEL_H */
