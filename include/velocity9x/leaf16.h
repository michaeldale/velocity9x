#ifndef VELOCITY9X_LEAF16_H
#define VELOCITY9X_LEAF16_H

/*
 * LEAFCODE: a second code segment for leaf modules of the 16-bit driver.
 *
 * Win16's 64 KiB limit is per segment, and the ati family's _TEXT passed
 * its 57,344-byte budget when the screen shadow went in (2026-11-12:
 * 61,155 bytes). A family that names a leaf module in its manifest with
 * CodeSegment = 'LEAFCODE' compiles it there: modules called from a few
 * places, which call nothing in _TEXT but runtime.asm's FAR entries. They
 * are src\common\mtrr.c and edid.c, and the screen shadow's shadow.c and
 * shadow16.c, which call each other near and so must share the segment.
 * src\common\d3dmode.c joined them when the ati family's R6xx row took
 * _TEXT 49 bytes past its budget again (2026-11-13), and
 * src\common\vbe_parse.c when ddi.c's one-display guard took it 459 bytes
 * past (2026-11-15); the intel-gma and nvidia
 * families moved it for the same reason. src\common\vsync.c followed in
 * the ati family when the RV280 9200 and Oland 6611 rows took it 243 bytes
 * past (2026-11-20), with src\common\resources.c, which nothing in that
 * image calls. The intel-gma family's Gen3 GDI copies and hardware cursor
 * went there from the start (2026-11-24), with _TEXT 517 bytes short of
 * its budget and I9XXCODE full: src\display16\gdi_gen3.c and cursor16.c,
 * and the pure C they call near, src\chipsets\intel\i9xx_gdi.c,
 * i9xx_blt.c, i9xx_flip.c and i9xx_cursor.c. The nvidia family took the
 * screen shadow for the RIVA 128 (2026-11-30) and moved mtrr.c, edid.c and
 * palette16.c with it, when _TEXT went 1,065 bytes past its budget; then
 * pat.c and vbe16.c, as on ati, for the FX 5200's text (2026-12-07).
 * src\common\vbe_modes.c went there in the ati family when the Mobility
 * X1300's row took _TEXT 27 bytes past its budget (2026-12-08); its 32-bit
 * multiplies became V9X_LEAF_MUL16 and its one divide V9X_LEAF_DIV32BY16.
 * The 3dfx, intel-gma, matrox and nvidia families moved it there too when
 * the Display= report took _TEXT past the budget (2026-12-10: 3dfx by 613
 * bytes, intel-gma by 557; matrox and nvidia had 155 and 35 to spare).
 * The intel-gma family moved edid.c there when the Haswell GDI path took
 * _TEXT 689 bytes past its budget (2026-12-15), and pat.c the same day for
 * the 945G and 945GM rows, with 5 bytes of the budget left. The vm family
 * moved vbe_parse.c, edid.c and mtrr.c there that day too, when its SVGA3D
 * detection took _TEXT 145 bytes past. The nvidia family moved its rows'
 * memory arithmetic (gt218_reserve.c, gf108_fb.c, ga102_fb.c) when the
 * RTX 3080's row and the converted 16 bpp modes took _TEXT 872 bytes past
 * (2026-12-27), and the RIVA 128's 2D builder, nv3_2d.c, when _TEXT had 16
 * bytes left (2026-12-30).
 *
 * Open Watcom's compact model compiles every C call near, and a near call
 * cannot cross a segment (velocity9x\intel16.h says why that is a wild
 * jump at run time, not a link error). So every function called from
 * outside the segment is declared V9X_LEAF_FAR, in its header and at its
 * definition. A family that leaves the module in _TEXT still works: a far
 * call to the caller's own segment is only slower.
 *
 * The same sources build 32-bit (the HAL, the mini-VDD, probes, the host
 * tests), where there are no segments, so the qualifier is spelled
 * through a macro that expands to nothing there.
 */
#if defined(__WATCOMC__) && defined(_M_I86)
#define V9X_LEAF_FAR __far
#else
#define V9X_LEAF_FAR
#endif

/*
 * A 16 x 16 to 32-bit unsigned multiply, for code in LEAFCODE.
 *
 * In the compact model a 32-bit multiply is a near call to __U4M, and a
 * 32-bit divide or remainder to __U4D, both in clibc.lib, which declares
 * _TEXT; there is no far copy, so a module that calls one cannot leave
 * _TEXT (wlink E2052; docs\plans\intel-gma950-phase5.md found the same for
 * I9XXCODE). Every multiply in the leaf modules has operands that fit 16
 * bits - coordinates, pitches, heights, an EDID clock count - so on 16-bit
 * Watcom it is the one MUL instruction, inline, and plain C elsewhere.
 * Both forms take the low 16 bits of each operand.
 */
#if defined(__WATCOMC__) && defined(_M_I86)
unsigned long v9x_leaf_mul16(unsigned short a, unsigned short b);
#pragma aux v9x_leaf_mul16 = \
    "mul dx" \
    parm [ax] [dx] \
    value [dx ax] \
    modify exact [ax dx] nomemory;
#define V9X_LEAF_MUL16(a, b) \
    v9x_leaf_mul16((unsigned short)(a), (unsigned short)(b))
#else
#define V9X_LEAF_MUL16(a, b) \
    ((unsigned long)(unsigned short)(a) * (unsigned long)(unsigned short)(b))
#endif

/*
 * A 32 by 16 to 16-bit unsigned divide, for code in LEAFCODE, for the same
 * reason: a 32-bit divide is a near call to __U4D in _TEXT.
 *
 * On 16-bit Watcom it is the one DIV instruction, which raises a divide
 * fault (INT 0) when the quotient does not fit 16 bits or the divisor is
 * 0. The caller must prove both cannot happen; the plain C form elsewhere
 * would only truncate, so a host test cannot catch a broken bound.
 */
#if defined(__WATCOMC__) && defined(_M_I86)
unsigned short v9x_leaf_div32by16(unsigned long n, unsigned short d);
#pragma aux v9x_leaf_div32by16 = \
    "div bx" \
    parm [dx ax] [bx] \
    value [ax] \
    modify exact [ax dx] nomemory;
#define V9X_LEAF_DIV32BY16(n, d) \
    v9x_leaf_div32by16((unsigned long)(n), (unsigned short)(d))
#else
#define V9X_LEAF_DIV32BY16(n, d) \
    ((unsigned short)((unsigned long)(n) / (unsigned long)(unsigned short)(d)))
#endif

#endif
