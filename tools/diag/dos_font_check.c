/*
 * V9XFONT.EXE: does a full-screen DOS box have a text font?
 *
 * Run it in a windowed DOS box and switch the box to full screen while it
 * waits. It then reads the letter A back from the VGA font plane (plane 2)
 * and writes what it found to V9XFONT.TXT in the current directory, for a
 * machine whose full-screen text nobody can photograph.
 *
 * It makes no INT 10h call and prints nothing until the file is closed: the
 * mini-VDD runs a mode set it has held back at the box's first INT 10h, and
 * that would load the font this program is looking for.
 *
 * VGA registers: FreeVGA, "Accessing the Font Information"; the sequencer
 * and graphics controller values are put back.
 */
#include <conio.h>
#include <dos.h>
#include <stdio.h>
#include <stdlib.h>

#define V9X_SEQ 0x3c4
#define V9X_GC  0x3ce

#define V9X_GLYPH_ROWS 16u
/* Each character has 32 bytes in the font plane. */
#define V9X_GLYPH_STRIDE 32u

static unsigned char v9x_reg_read(unsigned port, unsigned char index)
{
    outp(port, index);
    return (unsigned char)inp(port + 1u);
}

static void v9x_reg_write(unsigned port, unsigned char index,
                          unsigned char value)
{
    outp(port, index);
    outp(port + 1u, value);
}

int main(int argc, char **argv)
{
    volatile unsigned long far *ticks =
        (volatile unsigned long far *)MK_FP(0x40, 0x6c);
    unsigned char far *bda_mode = (unsigned char far *)MK_FP(0x40, 0x49);
    unsigned char far *font = (unsigned char far *)MK_FP(0xa000, 0);
    unsigned char glyph[V9X_GLYPH_ROWS];
    unsigned char seq2;
    unsigned char seq4;
    unsigned char gc4;
    unsigned char gc5;
    unsigned char gc6;
    unsigned long start;
    unsigned long wait;
    unsigned set_rows = 0u;
    unsigned i;
    FILE *out;

    /* Seconds to wait for the switch; 18 timer ticks to the second. */
    wait = (argc > 1 ? (unsigned long)atoi(argv[1]) : 10ul) * 18ul;
    start = *ticks;
    while (*ticks - start < wait) {
        union REGS regs;

        /* Give the slice back, or Windows cannot make the switch smoothly. */
        regs.w.ax = 0x1680;
        int86(0x2f, &regs, &regs);
    }

    _disable();
    seq2 = v9x_reg_read(V9X_SEQ, 2);
    seq4 = v9x_reg_read(V9X_SEQ, 4);
    gc4 = v9x_reg_read(V9X_GC, 4);
    gc5 = v9x_reg_read(V9X_GC, 5);
    gc6 = v9x_reg_read(V9X_GC, 6);
    v9x_reg_write(V9X_SEQ, 2, 4);
    v9x_reg_write(V9X_SEQ, 4, 7);
    v9x_reg_write(V9X_GC, 4, 2);
    v9x_reg_write(V9X_GC, 5, 0);
    v9x_reg_write(V9X_GC, 6, 0);
    for (i = 0u; i < V9X_GLYPH_ROWS; ++i) {
        glyph[i] = font[(unsigned)'A' * V9X_GLYPH_STRIDE + i];
    }
    v9x_reg_write(V9X_SEQ, 2, seq2);
    v9x_reg_write(V9X_SEQ, 4, seq4);
    v9x_reg_write(V9X_GC, 4, gc4);
    v9x_reg_write(V9X_GC, 5, gc5);
    v9x_reg_write(V9X_GC, 6, gc6);
    _enable();

    out = fopen("V9XFONT.TXT", "w");
    if (out == NULL) {
        return 2;
    }
    fprintf(out, "Build=" V9X_BUILD_ID "\nBiosMode=%02X\nSeq2=%02X\nSeq4=%02X\nGc4=%02X\nGc5=%02X\n"
            "Gc6=%02X\n", *bda_mode, seq2, seq4, gc4, gc5, gc6);
    for (i = 0u; i < V9X_GLYPH_ROWS; ++i) {
        unsigned bit;

        fprintf(out, "Row%02u=%02X ", i, glyph[i]);
        for (bit = 0x80u; bit != 0u; bit >>= 1) {
            fputc((glyph[i] & bit) != 0u ? '#' : '.', out);
        }
        fputc('\n', out);
        if (glyph[i] != 0u) {
            ++set_rows;
        }
    }
    /* A blank plane reads 0; a plane never loaded may read all ones. */
    fprintf(out, "Result=%s\n",
            set_rows >= 6u && set_rows < V9X_GLYPH_ROWS ? "PASS" : "FAIL");
    fclose(out);
    return 0;
}
