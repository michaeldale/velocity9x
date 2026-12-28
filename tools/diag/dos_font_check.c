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
 * V9XFONT seconds count takes that many readings, one line each, so that one
 * run covers a box that goes to full screen, back to a window and out again.
 * Letters counts the characters 21h to 7Eh that have any dot set, 94 for a
 * whole font; Sum adds up the first 8 KiB of the plane. Write tells whether
 * a byte past the font can be written and read back (it is put back). Text
 * is the first cells of the second screen row, letter and colour.
 *
 * With a third argument it also tries a cure: once a whole font has been
 * seen and then three readings in a row lack one, it asks the video BIOS to
 * load its 8x16 font (INT 10h AX=1104h), and the readings after that show
 * whether it came back.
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

#define V9X_LETTERS_ALL 94u
/* The BIOS's 8x16 font, loaded without setting the mode; BL is the block. */
#define V9X_INT10_LOAD_8X16 0x1104
#define V9X_CURE_AFTER 3u
/* In font block 1 (4000h), which nothing shows. */
#define V9X_SPARE_BYTE 0x5fffu

/* One reading of the font plane for the series; returns how many letters it
 * found. Prints nothing on the screen. */
static unsigned v9x_font_line(FILE *out, unsigned long tick)
{
    unsigned char far *bda = (unsigned char far *)MK_FP(0x40, 0);
    unsigned char far *font = (unsigned char far *)MK_FP(0xa000, 0);
    unsigned char seq2;
    unsigned char seq3;
    unsigned char seq4;
    unsigned char gc4;
    unsigned char gc5;
    unsigned char gc6;
    unsigned char far *text = (unsigned char far *)MK_FP(0xb800, 160);
    unsigned char a8;
    unsigned char spare;
    unsigned char back1;
    unsigned char back2;
    unsigned letters = 0u;
    unsigned long sum = 0ul;
    unsigned i;
    unsigned row;

    _disable();
    seq2 = v9x_reg_read(V9X_SEQ, 2);
    seq3 = v9x_reg_read(V9X_SEQ, 3);
    seq4 = v9x_reg_read(V9X_SEQ, 4);
    gc4 = v9x_reg_read(V9X_GC, 4);
    gc5 = v9x_reg_read(V9X_GC, 5);
    gc6 = v9x_reg_read(V9X_GC, 6);
    v9x_reg_write(V9X_SEQ, 2, 4);
    v9x_reg_write(V9X_SEQ, 4, 7);
    v9x_reg_write(V9X_GC, 4, 2);
    v9x_reg_write(V9X_GC, 5, 0);
    v9x_reg_write(V9X_GC, 6, 0);
    for (i = 0u; i < 256u; ++i) {
        unsigned char any = 0u;

        for (row = 0u; row < V9X_GLYPH_STRIDE; ++row) {
            unsigned char bits = font[i * V9X_GLYPH_STRIDE + row];

            sum += bits;
            if (row < V9X_GLYPH_ROWS) {
                any |= bits;
            }
        }
        if (i > 0x20u && i < 0x7fu && any != 0u) {
            ++letters;
        }
    }
    a8 = font[(unsigned)'A' * V9X_GLYPH_STRIDE + 8u];
    spare = font[V9X_SPARE_BYTE];
    font[V9X_SPARE_BYTE] = 0x5a;
    back1 = font[V9X_SPARE_BYTE];
    font[V9X_SPARE_BYTE] = 0xa5;
    back2 = font[V9X_SPARE_BYTE];
    font[V9X_SPARE_BYTE] = spare;
    v9x_reg_write(V9X_SEQ, 2, seq2);
    v9x_reg_write(V9X_SEQ, 4, seq4);
    v9x_reg_write(V9X_GC, 4, gc4);
    v9x_reg_write(V9X_GC, 5, gc5);
    v9x_reg_write(V9X_GC, 6, gc6);
    _enable();

    fprintf(out, "Tick=%lu Mode=%02X Height=%u Rows=%u Seq2=%02X Seq3=%02X "
            "Seq4=%02X Gc4=%02X Gc5=%02X Gc6=%02X Letters=%u A8=%02X Sum=%lu "
            "Write=%02X%02X Text=",
            tick, bda[0x49], bda[0x85], bda[0x84] + 1u, seq2, seq3, seq4,
            gc4, gc5, gc6, letters, a8, sum, back1, back2);
    for (i = 0u; i < 16u; ++i) {
        fprintf(out, "%02X", text[i]);
    }
    fputc('\n', out);
    fflush(out);
    return letters;
}

/* Wait without holding the machine: give each slice back. */
static void v9x_wait_ticks(volatile unsigned long far *ticks,
                           unsigned long wait)
{
    unsigned long start = *ticks;

    while (*ticks - start < wait) {
        union REGS regs;

        regs.w.ax = 0x1680;
        int86(0x2f, &regs, &regs);
    }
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
    unsigned long wait;
    unsigned set_rows = 0u;
    unsigned i;
    FILE *out;

    /* Seconds to wait for the switch; 18 timer ticks to the second. */
    wait = (argc > 1 ? (unsigned long)atoi(argv[1]) : 10ul) * 18ul;
    if (argc > 2) {
        unsigned count = (unsigned)atoi(argv[2]);
        unsigned seen = 0u;
        unsigned bad = 0u;

        out = fopen("V9XFONT.TXT", "w");
        if (out == NULL) {
            return 2;
        }
        fprintf(out, "Build=" V9X_BUILD_ID "\n");
        /* Still in the window here, where this INT 10h changes nothing. */
        printf("\nV9XFONT test: The quick brown fox jumps over the lazy dog\n");
        for (i = 0u; i < count; ++i) {
            if (v9x_font_line(out, *ticks) == V9X_LETTERS_ALL) {
                seen = 1u;
                bad = 0u;
            } else if (seen != 0u && argc > 3 && ++bad == V9X_CURE_AFTER) {
                union REGS regs;

                regs.w.ax = V9X_INT10_LOAD_8X16;
                regs.w.bx = 0u;
                int86(0x10, &regs, &regs);
                fprintf(out, "Cure=%04X\n", regs.w.ax);
            }
            v9x_wait_ticks(ticks, wait);
        }
        fclose(out);
        return 0;
    }
    v9x_wait_ticks(ticks, wait);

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
