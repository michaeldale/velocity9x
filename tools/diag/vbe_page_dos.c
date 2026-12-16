/*
 * V9XPAGE: what a page-flipping DOS game does to the display start, for
 * checking that Windows comes back at the desktop's origin afterwards
 * (GitHub PR 55, docs\decisions\2026-12-15-haswell-dos-display-origin.md).
 *
 *   V9XPAGE [mode-hex] [seconds] [page]   default 111 (640x480x16), 3 s, 1
 *   V9XPAGE mode-hex seconds r            every advertised page in turn
 *
 * Sets the VBE mode (linear), moves the display start to the second page
 * or the one asked for (VBE 4F07h BL=00h, CX=0, DX=page * YResolution), reads
 * it back (BL=01h), waits,
 * then leaves by setting text mode 3 the way DOOM and Duke Nukem 3D do,
 * without putting the start back. Results go to C:\V9XDIAG\V9XPAGE.TXT
 * (written after the return to text mode, so the file I/O never runs in a
 * graphics mode). "r" instead goes round every page the BIOS advertises,
 * as Duke Nukem 3D does, for that many seconds, and counts the flips: a
 * driver that holds a flip for the retrace shows as a lower count.
 *
 * VBE 3.0: 4F01h Return Mode Information (YResolution at offset 14h),
 * 4F02h Set Mode (bit 14 linear), 4F07h Set/Get Display Start.
 */
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_PAGE_DEFAULT_MODE 0x111u
#define V9X_PAGE_DEFAULT_SECONDS 3u
#define V9X_PAGE_LINEAR 0x4000u
#define V9X_PAGE_VBE_OK 0x004fu
#define V9X_PAGE_YRES_OFFSET 0x14u
/* NumberOfImagePages: pages beyond the first (VBE 3.0, 4F01h). */
#define V9X_PAGE_IMAGES_OFFSET 0x1du
/* BIOS ticks per second, the 18.2 Hz timer, rounded down. */
#define V9X_PAGE_TICKS_PER_SECOND 18ul

static const char v9x_page_build[] = "V9XPAGE build=" V9X_BUILD_ID;
static unsigned char v9x_page_info[256];

static unsigned short v9x_page_vbe(unsigned short ax, unsigned short bx,
                                   unsigned short cx, unsigned short dx,
                                   unsigned short *cx_out,
                                   unsigned short *dx_out)
{
    union REGS regs;

    regs.w.ax = ax;
    regs.w.bx = bx;
    regs.w.cx = cx;
    regs.w.dx = dx;
    int86(0x10, &regs, &regs);
    if (cx_out != 0) {
        *cx_out = regs.w.cx;
    }
    if (dx_out != 0) {
        *dx_out = regs.w.dx;
    }
    return regs.w.ax;
}

static unsigned short v9x_page_mode_info(unsigned short mode)
{
    union REGS regs;
    struct SREGS sregs;
    void __far *buffer = (void __far *)v9x_page_info;

    segread(&sregs);
    sregs.es = FP_SEG(buffer);
    regs.w.ax = 0x4f01u;
    regs.w.cx = mode;
    regs.w.di = FP_OFF(buffer);
    int86x(0x10, &regs, &regs, &sregs);
    return regs.w.ax;
}

static void v9x_page_wait(unsigned short seconds)
{
    volatile unsigned long __far *ticks =
        (volatile unsigned long __far *)MK_FP(0x0040u, 0x006cu);
    unsigned long start = *ticks;

    while (*ticks - start < (unsigned long)seconds *
                                V9X_PAGE_TICKS_PER_SECOND) {
    }
}

/* Go round all the pages until the time is up; returns the flips made. */
static unsigned long v9x_page_ring(unsigned short seconds,
                                   unsigned short pages, unsigned short yres,
                                   unsigned short *errors)
{
    volatile unsigned long __far *ticks =
        (volatile unsigned long __far *)MK_FP(0x0040u, 0x006cu);
    unsigned long start = *ticks;
    unsigned long flips = 0ul;
    unsigned short page = 0u;

    while (*ticks - start < (unsigned long)seconds *
                                V9X_PAGE_TICKS_PER_SECOND) {
        if (v9x_page_vbe(0x4f07u, 0x0000u, 0u,
                         (unsigned short)(page * yres), 0, 0) !=
            V9X_PAGE_VBE_OK) {
            ++*errors;
        }
        ++flips;
        ++page;
        if (page >= pages) {
            page = 0u;
        }
    }
    return flips;
}

int main(int argc, char **argv)
{
    unsigned short page = 1u;
    unsigned short images = 0u;
    unsigned short errors = 0u;
    unsigned long flips = 0ul;
    int ring = 0;
    unsigned short mode = V9X_PAGE_DEFAULT_MODE;
    unsigned short seconds = V9X_PAGE_DEFAULT_SECONDS;
    unsigned short info_ax;
    unsigned short set_ax = 0u;
    unsigned short start_ax = 0u;
    unsigned short get_ax = 0u;
    unsigned short yres = 0u;
    unsigned short got_x = 0u;
    unsigned short got_y = 0u;
    FILE *out;

    if (argc > 1) {
        mode = (unsigned short)strtoul(argv[1], 0, 16);
    }
    if (argc > 2) {
        seconds = (unsigned short)atoi(argv[2]);
    }
    if (argc > 3) {
        ring = argv[3][0] == 'r' || argv[3][0] == 'R';
        page = ring ? 0u : (unsigned short)atoi(argv[3]);
    }
    info_ax = v9x_page_mode_info(mode);
    if (info_ax == V9X_PAGE_VBE_OK) {
        images = v9x_page_info[V9X_PAGE_IMAGES_OFFSET];
        yres = *(unsigned short *)(v9x_page_info + V9X_PAGE_YRES_OFFSET);
        set_ax = v9x_page_vbe(0x4f02u, mode | V9X_PAGE_LINEAR, 0u, 0u, 0, 0);
    }
    if (set_ax == V9X_PAGE_VBE_OK) {
        start_ax = v9x_page_vbe(0x4f07u, 0x0000u, 0u,
                                (unsigned short)(page * yres), 0, 0);
        get_ax = v9x_page_vbe(0x4f07u, 0x0001u, 0u, 0u, &got_x, &got_y);
        if (ring) {
            flips = v9x_page_ring(seconds, (unsigned short)(images + 1u),
                                  yres, &errors);
        } else {
            v9x_page_wait(seconds);
        }
    }
    /* Leave as a game does: text mode, the display start left alone. */
    v9x_page_vbe(0x0003u, 0u, 0u, 0u, 0, 0);

    out = fopen("C:\\V9XDIAG\\V9XPAGE.TXT", "w");
    if (out == 0) {
        out = stdout;
    }
    fprintf(out, "[V9xPage]\n%s\nMode=%03X\nInfoAx=%04X\nYResolution=%u\n"
                 "SetModeAx=%04X\nSetStartAx=%04X\nGetStartAx=%04X\n"
                 "StartX=%u\nStartY=%u\nSeconds=%u\nAdditionalPages=%u\n"
                 "AskedY=%u\nRing=%d\nFlips=%lu\nFlipErrors=%u\nResult=%s\n",
            v9x_page_build, mode, info_ax, yres, set_ax, start_ax, get_ax,
            got_x, got_y, seconds, images, (unsigned short)(page * yres),
            ring, flips, errors,
            (set_ax == V9X_PAGE_VBE_OK && start_ax == V9X_PAGE_VBE_OK &&
             got_y == (unsigned short)(page * yres)) ? "PAGED" : "NOT-PAGED");
    if (out != stdout) {
        fclose(out);
    }
    return 0;
}
