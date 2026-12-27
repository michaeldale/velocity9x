/*
 * V9XDTXT.EXE: what do a DOS box's text cells and VGA registers hold?
 *
 * For a DOS box whose text shows in the wrong colours or not at all
 * (docs\issues\2026-12-27-rtx3080-dos-window-and-full-screen-dos.md). It
 * writes text each way a DOS program can - straight to memory, through INT
 * 10h, through DOS - and records the character and colour bytes of the cells
 * after each, so the step that spoils them is named.
 *
 *   V9XDTXT [seconds [file]]
 *
 * With seconds, it waits first, giving time to switch the box to full
 * screen. The report goes to C:\V9XDIAG\V9XDTXT.TXT unless a file is named.
 * It waits for a key at the end, so the window can be photographed.
 *
 * Registers are read as the box sees them: in a window those are the ones
 * Windows keeps for it, in full screen the card's. Index registers are put
 * back. CR19-CRFF are read twice, the second time with NVIDIA's lock, CR3F,
 * opened (57h) and then put back: that is how the RTX 3080's BIOS reads them.
 */
#include <conio.h>
#include <dos.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define V9X_SEQ       0x3c4
#define V9X_GC        0x3ce
#define V9X_CRTC      0x3d4
#define V9X_ATC       0x3c0
#define V9X_ATC_READ  0x3c1
#define V9X_STATUS    0x3da
#define V9X_DAC_READ  0x3c7
#define V9X_DAC_WRITE 0x3c8
#define V9X_DAC_DATA  0x3c9

/* NVIDIA's lock on its extended CRTC registers. */
#define V9X_NV_LOCK   0x3fu
#define V9X_NV_UNLOCK 0x57u

#define V9X_CELLS     10u
#define V9X_STEPS_MAX 16u
#define V9X_ATC_COUNT 0x15u
/* Attribute controller index with the screen kept on. */
#define V9X_ATC_ON    0x20u

struct v9x_step {
    const char *name;
    unsigned char row;
    unsigned char column;
    unsigned char cell[V9X_CELLS * 2u];
};

static struct v9x_step v9x_steps[V9X_STEPS_MAX];
static unsigned v9x_step_count;
static unsigned char far *v9x_bda;
static unsigned char far *v9x_text;

static unsigned char v9x_reg_read(unsigned port, unsigned char index)
{
    unsigned char kept = (unsigned char)inp(port);
    unsigned char value;

    outp(port, index);
    value = (unsigned char)inp(port + 1u);
    outp(port, kept);
    return value;
}

static void v9x_reg_write(unsigned port, unsigned char index,
                          unsigned char value)
{
    unsigned char kept = (unsigned char)inp(port);

    outp(port, index);
    outp(port + 1u, value);
    outp(port, kept);
}

static void v9x_dump_registers(FILE *out, const char *name, unsigned port,
                               unsigned count)
{
    unsigned i;

    fprintf(out, "%s=", name);
    for (i = 0u; i < count; ++i) {
        fprintf(out, "%02X ", v9x_reg_read(port, (unsigned char)i));
    }
    fputc('\n', out);
}

/* The CRTC registers past the standard VGA's. */
static void v9x_dump_extended(FILE *out, const char *name)
{
    unsigned i;

    for (i = 0x10u; i < 0x100u; ++i) {
        if ((i & 0x0fu) == 0u) {
            fprintf(out, "%s%02X=", name, i);
        }
        fprintf(out, "%02X%s", v9x_reg_read(V9X_CRTC, (unsigned char)i),
                (i & 0x0fu) == 0x0fu ? "\n" : " ");
    }
}

/* The attribute registers, and the colour each of the 16 text colours comes
 * to through them and the DAC. */
static void v9x_dump_colours(FILE *out)
{
    unsigned char atc[V9X_ATC_COUNT];
    unsigned i;

    _disable();
    for (i = 0u; i < V9X_ATC_COUNT; ++i) {
        (void)inp(V9X_STATUS);
        outp(V9X_ATC, i | V9X_ATC_ON);
        atc[i] = (unsigned char)inp(V9X_ATC_READ);
    }
    (void)inp(V9X_STATUS);
    outp(V9X_ATC, V9X_ATC_ON);
    _enable();

    fprintf(out, "Atc=");
    for (i = 0u; i < V9X_ATC_COUNT; ++i) {
        fprintf(out, "%02X ", atc[i]);
    }
    fprintf(out, "\nDacMask=%02X\n", inp(0x3c6));
    for (i = 0u; i < 16u; ++i) {
        unsigned red;
        unsigned green;
        unsigned blue;

        outp(V9X_DAC_READ, atc[i]);
        red = inp(V9X_DAC_DATA);
        green = inp(V9X_DAC_DATA);
        blue = inp(V9X_DAC_DATA);
        fprintf(out, "Colour%X=%02X %02X %02X\n", i, red, green, blue);
    }
}

/* The cells from the start of the cursor's row, or of a row given. */
static void v9x_note_row(const char *name, unsigned char row)
{
    struct v9x_step *step;
    unsigned columns = *(unsigned far *)(v9x_bda + 0x4a);
    unsigned i;

    if (v9x_step_count >= V9X_STEPS_MAX) {
        return;
    }
    step = &v9x_steps[v9x_step_count++];
    step->name = name;
    step->row = row;
    step->column = v9x_bda[0x50];
    for (i = 0u; i < V9X_CELLS * 2u; ++i) {
        step->cell[i] = v9x_text[(unsigned)row * columns * 2u + i];
    }
}

static void v9x_note(const char *name)
{
    v9x_note_row(name, v9x_bda[0x51]);
}

static void v9x_new_line(void)
{
    (void)write(1, "\r\n", 2u);
}

static void v9x_tty(unsigned char character)
{
    union REGS regs;

    regs.h.ah = 0x0e;
    regs.h.al = character;
    regs.w.bx = 0x0007;
    int86(0x10, &regs, &regs);
}

int main(int argc, char **argv)
{
    volatile unsigned long far *ticks =
        (volatile unsigned long far *)MK_FP(0x40, 0x6c);
    void far *int10 = (void far *)_dos_getvect(0x10);
    void far *int29 = (void far *)_dos_getvect(0x29);
    unsigned char far *rom = (unsigned char far *)MK_FP(0xc000, 0);
    const char *path = argc > 2 ? argv[2] : "C:\\V9XDIAG\\V9XDTXT.TXT";
    union REGS regs;
    unsigned long start;
    unsigned long wait;
    unsigned long spent;
    unsigned columns;
    unsigned read_cell;
    unsigned char lock;
    unsigned i;
    unsigned j;
    FILE *out;

    v9x_bda = (unsigned char far *)MK_FP(0x40, 0);
    v9x_text = (unsigned char far *)MK_FP(0xb800, 0);

    wait = (argc > 1 ? (unsigned long)atoi(argv[1]) : 0ul) * 18ul;
    start = *ticks;
    while (*ticks - start < wait) {
        /* Give the slice back, or Windows cannot switch smoothly. */
        regs.w.ax = 0x1680;
        int86(0x2f, &regs, &regs);
    }

    out = fopen(path, "w");
    if (out == NULL) {
        return 2;
    }
    columns = *(unsigned far *)(v9x_bda + 0x4a);
    fprintf(out, "Build=" V9X_BUILD_ID "\nInt10=%Fp\nInt29=%Fp\nBda49=",
            int10, int29);
    for (i = 0x49u; i < 0x67u; ++i) {
        fprintf(out, "%02X ", v9x_bda[i]);
    }
    fprintf(out, "\nBda84=");
    for (i = 0x84u; i < 0x8bu; ++i) {
        fprintf(out, "%02X ", v9x_bda[i]);
    }
    fprintf(out, "\nRom100=");
    for (i = 0x100u; i < 0x108u; ++i) {
        fprintf(out, "%02X ", rom[i]);
    }
    fprintf(out, "\nMisc=%02X\nFeature=%02X\n", inp(0x3cc), inp(0x3ca));
    v9x_dump_registers(out, "Seq", V9X_SEQ, 5u);
    v9x_dump_registers(out, "Crtc", V9X_CRTC, 0x19u);
    v9x_dump_registers(out, "Gc", V9X_GC, 9u);
    v9x_dump_extended(out, "CrLocked");
    lock = v9x_reg_read(V9X_CRTC, V9X_NV_LOCK);
    v9x_reg_write(V9X_CRTC, V9X_NV_LOCK, V9X_NV_UNLOCK);
    v9x_dump_extended(out, "CrOpen");
    v9x_reg_write(V9X_CRTC, V9X_NV_LOCK, lock);
    v9x_dump_colours(out);
    fflush(out);

    v9x_note_row("top-row", 0u);
    v9x_note("before");

    v9x_new_line();
    v9x_note("dos-newline");
    v9x_text[(unsigned)v9x_bda[0x51] * columns * 2u] = 'M';
    v9x_text[(unsigned)v9x_bda[0x51] * columns * 2u + 1u] = 0x1f;
    v9x_note("memory-M-1F");

    v9x_new_line();
    v9x_tty('X');
    v9x_note("int10-0E-one");
    v9x_tty('Y');
    v9x_tty('Z');
    v9x_note("int10-0E-three");

    v9x_new_line();
    regs.h.ah = 0x09;
    regs.h.al = 'N';
    regs.w.bx = 0x001e;
    regs.w.cx = 3u;
    int86(0x10, &regs, &regs);
    v9x_note("int10-09-1E");
    regs.h.ah = 0x08;
    regs.h.bh = 0;
    int86(0x10, &regs, &regs);
    read_cell = regs.w.ax;

    v9x_new_line();
    (void)write(1, "hello", 5u);
    v9x_note("dos-write-five");
    (void)write(1, "Q", 1u);
    v9x_note("dos-write-one");
    regs.h.ah = 0x02;
    regs.h.dl = 'R';
    intdos(&regs, &regs);
    v9x_note("dos-char");

    /* Clear one row to colour 07 through the BIOS. */
    v9x_new_line();
    regs.w.ax = 0x0600;
    regs.h.bh = 0x07;
    regs.h.ch = regs.h.dh = v9x_bda[0x51];
    regs.h.cl = 0;
    regs.h.dl = 79;
    int86(0x10, &regs, &regs);
    v9x_note("int10-06-07");
    (void)write(1, "after", 5u);
    v9x_note("dos-after-clear");

    /* A BIOS call that changes nothing, timed: get the cursor. */
    start = *ticks;
    while (*ticks == start) {
    }
    start = *ticks;
    for (i = 0u; i < 2000u; ++i) {
        regs.h.ah = 0x03;
        regs.h.bh = 0;
        int86(0x10, &regs, &regs);
    }
    spent = *ticks - start;

    fprintf(out, "ReadCell=%04X\nTicksFor2000Calls=%lu\n", read_cell, spent);
    for (i = 0u; i < v9x_step_count; ++i) {
        fprintf(out, "%-16s row=%02u:", v9x_steps[i].name, v9x_steps[i].row);
        for (j = 0u; j < V9X_CELLS; ++j) {
            fprintf(out, " %02X/%02X", v9x_steps[i].cell[j * 2u],
                    v9x_steps[i].cell[j * 2u + 1u]);
        }
        fputc('\n', out);
    }
    fprintf(out, "Result=DONE\n");
    fclose(out);
    printf("\r\nDone. Press a key to close.\r\n");
    (void)getch();
    return 0;
}
