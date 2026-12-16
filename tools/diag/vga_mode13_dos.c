/*
 * V9XM13: whether a DOS program started in a window keeps the graphics mode
 * it sets, for GitHub PR 58 (docs\decisions\2026-12-16-dos-prs-57-58.md).
 *
 *   V9XM13 [mode-hex] [seconds]     default 13, 5 s
 *   V9XM13 mode-hex seconds p       note the mode, do not set it
 *
 * A DOS VM's own mode 3 is skipped while it is windowed and run later, at its
 * first INT 10h once it is full screen (loader.asm, the INT 10h guard). A
 * game that has set its graphics mode by then must not be put back in text.
 *
 * Sets the mode with AH=00h, then makes the kind of INT 10h call a game makes
 * next (AH=0Fh, get mode; AX=1010h, set one palette register), once every
 * BIOS tick. "p" writes the mode to 40:49h in place of the AH=00h, which is
 * what the guard sees when a mode was set by a route that did not pass it:
 * started full screen from a PIF, the VM's skipped mode 3 is still waiting.
 *
 * After each it notes the mode the BIOS data area holds (40:49h,
 * IBM PC/AT BIOS data area) and the mode AH=0Fh answers, and writes down
 * every change with the tick it was seen at. Results go to
 * C:\V9XDIAG\V9XM13.TXT, after the return to text mode.
 */
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_M13_DEFAULT_MODE 0x13u
#define V9X_M13_DEFAULT_SECONDS 5u
#define V9X_M13_TICKS_PER_SECOND 18ul
#define V9X_M13_CHANGES 16u

static const char v9x_m13_build[] = "V9XM13 build=" V9X_BUILD_ID;

static unsigned char v9x_m13_bda_mode(void)
{
    return *(volatile unsigned char __far *)MK_FP(0x0040u, 0x0049u);
}

static unsigned long v9x_m13_ticks(void)
{
    return *(volatile unsigned long __far *)MK_FP(0x0040u, 0x006cu);
}

static void v9x_m13_set_mode(unsigned char mode)
{
    union REGS regs;

    regs.w.ax = mode;
    int86(0x10, &regs, &regs);
}

static unsigned char v9x_m13_get_mode(void)
{
    union REGS regs;

    regs.w.ax = 0x0f00u;
    int86(0x10, &regs, &regs);
    return (unsigned char)(regs.h.al & 0x7fu);
}

/* Colour 1 to mid grey: harmless, and a call every game makes. */
static void v9x_m13_palette(void)
{
    union REGS regs;

    regs.w.ax = 0x1010u;
    regs.w.bx = 1u;
    regs.h.dh = 32u;
    regs.h.ch = 32u;
    regs.h.cl = 32u;
    int86(0x10, &regs, &regs);
}

int main(int argc, char **argv)
{
    unsigned char mode = V9X_M13_DEFAULT_MODE;
    unsigned short seconds = V9X_M13_DEFAULT_SECONDS;
    int poke = 0;
    unsigned char bda_before;
    unsigned char bda_set;
    unsigned char seen_bda[V9X_M13_CHANGES];
    unsigned char seen_bios[V9X_M13_CHANGES];
    unsigned long seen_tick[V9X_M13_CHANGES];
    unsigned short changes = 0u;
    unsigned char last_bda = 0xffu;
    unsigned char last_bios = 0xffu;
    unsigned char bda;
    unsigned char bios;
    unsigned long start;
    unsigned long now;
    unsigned short index;
    unsigned char __far *screen = (unsigned char __far *)MK_FP(0xa000u, 0u);
    FILE *out;

    if (argc > 1) {
        mode = (unsigned char)strtoul(argv[1], 0, 16);
    }
    if (argc > 2) {
        seconds = (unsigned short)atoi(argv[2]);
    }

    if (argc > 3) {
        poke = argv[3][0] == 'p' || argv[3][0] == 'P';
    }

    bda_before = v9x_m13_bda_mode();
    if (poke) {
        *(volatile unsigned char __far *)MK_FP(0x0040u, 0x0049u) = mode;
    } else {
        v9x_m13_set_mode(mode);
    }
    bda_set = v9x_m13_bda_mode();
    start = v9x_m13_ticks();
    do {
        now = v9x_m13_ticks();
        if (mode == V9X_M13_DEFAULT_MODE && !poke) {
            /* Vertical bars, so a person can see which mode is up. */
            for (index = 0u; index < 64000u; ++index) {
                screen[index] = (unsigned char)(index % 320u);
            }
        }
        v9x_m13_palette();
        bios = v9x_m13_get_mode();
        bda = v9x_m13_bda_mode();
        if ((bda != last_bda || bios != last_bios) &&
            changes < V9X_M13_CHANGES) {
            seen_bda[changes] = bda;
            seen_bios[changes] = bios;
            seen_tick[changes] = now - start;
            ++changes;
        }
        last_bda = bda;
        last_bios = bios;
        while (v9x_m13_ticks() == now) {
        }
    } while (now - start <
             (unsigned long)seconds * V9X_M13_TICKS_PER_SECOND);
    v9x_m13_set_mode(3u);

    out = fopen("C:\\V9XDIAG\\V9XM13.TXT", "w");
    if (out == 0) {
        out = stdout;
    }
    fprintf(out, "[V9xM13]\n%s\nMode=%02X\nPoke=%d\nBdaBefore=%02X\nBdaAfterSet=%02X\n",
            v9x_m13_build, mode, poke, bda_before, bda_set);
    for (index = 0u; index < changes; ++index) {
        fprintf(out, "Seen%02u=tick=%lu bda=%02X bios=%02X\n", index,
                seen_tick[index], seen_bda[index], seen_bios[index]);
    }
    fprintf(out, "Result=%s\n",
            last_bda == mode && last_bios == mode ? "KEPT" : "NOT-KEPT");
    if (out != stdout) {
        fclose(out);
    }
    return 0;
}
